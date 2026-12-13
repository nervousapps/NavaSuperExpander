#!/usr/bin/env python3
"""NAVA SysEx librarian.

Converts between .syx files captured from the unit and a restorable image, so a
setup can be archived and pushed back after a chip erase.

    # emit the one-message request that makes the unit dump its setup
    python3 tools/sysex_librarian.py request out.syx

    # decode a captured dump back into the 64-byte setup page (hex)
    python3 tools/sysex_librarian.py syx2bin dump.syx out.bin

    # build a restorable .syx from a setup page
    python3 tools/sysex_librarian.py hex2syx backup.hex out.syx

    # list MIDI outputs, then send it
    python3 tools/sysex_librarian.py ports
    python3 tools/sysex_librarian.py send restore.syx

The pattern bank this tool once spoke (CMD 0x10 / 0x01, ~1,800-message restores
of 128 patterns and 16 tracks) went with the expander-only build: the firmware
ships only the 64-byte setup page now, so a restore is a single message and the
old Wire-rate pacing caveat does not apply. See the firmware's
SysExHandler.h for the wire format this tool implements.

No third-party modules required.

**Both the EEPROM geometry and the SysEx wire constants are parsed from the
firmware**, not restated here. The page layout used to live in three
hand-maintained copies - Storage.cpp, SysExHandler.cpp and this file - and they
had already drifted: the firmware's SysEx handler addressed page 0 while the
sequencer used OFFSET_SETUP, so a dump restored the wrong page. The wire
constants drifted the same way: the firmware's setup message carried two
always-zero address words that this tool never sent, so a dump could not be
parsed back and a restore was silently dropped by the device. Deriving both
from the one definition makes that class of mistake impossible rather than
merely unlikely.

The firmware headers are found by name, not by a hard-coded path, so moving a
header does not break the tool at runtime without the firmware build noticing.
They are also read on first use rather than at import time: a module that
raises SystemExit while being imported takes down everything that imports it
with a complaint about a file it never asked for.
"""
import ast
import os
import re
import sys

# --------------------------------------------------------------------------
# Geometry, read from the firmware's single source of truth.


def _find_firmware_header(repo_root, filename):
    """Find a firmware header by name, wherever it lives.

    The tool used to hard-code src/nava/<name>.h, which coupled the offline
    tooling to one folder's layout: reorganizing the firmware broke the tool
    at runtime, and the firmware build said nothing about it. Searching by
    name follows the header instead of the folder.

    A name that matches nothing, or matches more than one header, is a hard
    failure: guessing which one is authoritative is how the two sides drift
    apart in the first place.
    """
    roots = [os.path.join(repo_root, "src")]
    matches = []
    for root in roots:
        if not os.path.isdir(root):
            continue
        for dirpath, dirnames, filenames in os.walk(root):
            # Skip hidden and vendored directories; they never hold the
            # firmware's own headers.
            dirnames[:] = [d for d in dirnames
                           if not d.startswith(".") and d not in ("lib", "build")]
            if filename in filenames:
                matches.append(os.path.join(dirpath, filename))
    if not matches:
        raise SystemExit(
            "%s not found under %s - the firmware's %s defines the protocol "
            "this tool speaks, and this tool refuses to guess."
            % (filename, os.path.join(repo_root, "src"), filename)
        )
    if len(matches) > 1:
        raise SystemExit(
            "%s found in more than one place (%s) - this tool cannot tell "
            "which one is authoritative."
            % (filename, ", ".join(sorted(matches)))
        )
    return matches[0]


# Only the operators the geometry macros use: + - * / and parentheses. Anything
# else in a #define is a bug in the header, not something to silently tolerate.
_ALLOWED_BINOPS = {
    ast.Add: lambda a, b: a + b,
    ast.Sub: lambda a, b: a - b,
    ast.Mult: lambda a, b: a * b,
    ast.FloorDiv: lambda a, b: a // b,
}


def _eval_int_expr(node):
    """Evaluate a parsed arithmetic expression, allowing nothing else."""
    if isinstance(node, ast.Constant):
        if not isinstance(node.value, int):
            raise SystemExit("non-integer constant %r in geometry macro" % node.value)
        return node.value
    if isinstance(node, ast.BinOp):
        op = _ALLOWED_BINOPS.get(type(node.op))
        if op is None:
            raise SystemExit("unsupported operator in geometry macro: %s"
                             % type(node.op).__name__)
        return op(_eval_int_expr(node.left), _eval_int_expr(node.right))
    if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.USub):
        return -_eval_int_expr(node.operand)
    raise SystemExit("unexpected expression in geometry macro: %s"
                     % type(node).__name__)


# C spellings that Python does not understand. The geometry chain casts its
# products to unsigned long, because on AVR an int is 16 bits and 896 * 128
# does not fit - the header has to say so in C, and this parser has to read it.
_C_CAST_RE = re.compile(r"\(\s*(?:unsigned\s+)?(?:long|int|short|char)\s*\)")
_C_SUFFIX_RE = re.compile(r"\b(0[xX][0-9a-fA-F]+|\d+)[uUlL]+\b")


def _c_to_python_expr(text):
    """Rewrite a C arithmetic expression into the Python this parser evaluates.

    Drops C casts and integer suffixes. Nothing else is translated: a cast to
    something other than an integer type, or an operator this tool does not
    model, still fails loudly instead of being quietly reinterpreted.
    """
    text = _C_CAST_RE.sub("", text)
    text = _C_SUFFIX_RE.sub(lambda m: m.group(1), text)
    return text


def _firmware_constants(repo_root):
    """Parse the EEPROM_* #defines out of the firmware's types.h.

    The header expresses the geometry as a chain of macros (OFFSET_SETUP ->
    EEP_BANK_OFFSET + EEP_PAGE_SIZE, EEP_BANK_OFFSET -> EEP_TRACK_OFFSET +
    ...), so this expands them and evaluates the arithmetic. Returns
    {name: int}.

    Missing definitions are a hard failure: silently falling back to a
    remembered value is exactly the drift this replaced.
    """
    header = _find_firmware_header(repo_root, "types.h")
    try:
        with open(header, encoding="utf-8") as fh:
            text = fh.read()
    except OSError as exc:
        raise SystemExit(
            "cannot read %s - the EEPROM geometry lives there and this tool "
            "refuses to guess: %s" % (header, exc)
        )

    # Strip comments so a commented-out define cannot look like a live one.
    # The original is kept: OFFSET_SETUP carries its historical value in a
    # trailing comment, which is checked below against the computed chain.
    original = text
    # Join backslash-continued lines first: a #define may wrap onto a second
    # line, and the parser has to see the whole body. Then strip comments, so
    # a commented-out define cannot look like a live one.
    text = re.sub(r"\\\n", " ", text)
    text = re.sub(r"//[^\n]*", "", text)

    # Collect only the geometry macros. Anything else the header defines is
    # deliberately ignored: this is not a C preprocessor.
    macros = {}
    for m in re.finditer(r"^\s*#define\s+([A-Za-z_]\w*)\s+(.+?)\s*$",
                         text, re.M):
        name, body = m.group(1), m.group(2)
        if name.startswith(("EEP_", "OFFSET_")):
            macros[name] = body

    wanted = ("EEP_PAGE_SIZE", "EEP_MAX_PTRN", "EEP_MAX_TRACK",
              "EEP_PTRN_SIZE", "EEP_TRACK_SIZE", "OFFSET_SETUP")
    missing = [n for n in wanted if n not in macros]
    if missing:
        raise SystemExit(
            "%s not defined in %s - the firmware's EEPROM geometry changed and "
            "this tool does not know how to read it. Update this parser (and "
            "its test) rather than hard-coding old values."
            % (", ".join(missing), header)
        )

    resolved = {}

    def resolve(name, seen=()):
        """Expand a macro chain, guarding against cycles."""
        if name in resolved:
            return resolved[name]
        if name in seen:
            raise SystemExit("macro cycle in types.h at %s" % name)
        body = macros[name]
        # Substitute known macro names, then evaluate the arithmetic.
        expr = re.sub(r"\b([A-Za-z_]\w*)\b",
                      lambda m: str(resolve(m.group(1))) if m.group(1) in macros
                      else m.group(1), body)
        expr = _c_to_python_expr(expr)
        try:
            tree = ast.parse(expr, mode="eval")
        except SyntaxError as exc:
            raise SystemExit("cannot evaluate %s = %r from %s: %s"
                             % (name, body, header, exc))
        value = _eval_int_expr(tree.body)
        resolved[name] = value
        return value

    for name in wanted:
        resolve(name)

    # Sanity: the setup page must sit inside the modeled EEPROM and past the
    # pattern/track region, or a dump would be writing into another region.
    if resolved["OFFSET_SETUP"] < 0:
        raise SystemExit("OFFSET_SETUP is negative")

    # The header records the historical value as a trailing comment
    # ("... // 122944 - do not change"). Because every value here is derived
    # from the macro chain, an internal inconsistency cannot occur - but
    # silently *moving* the page still would, and that relocates every user's
    # saved setup. Comparing against the header's own reference number turns
    # such an edit into a loud failure. The check reads the un-stripped text.
    ref = re.search(r"#define\s+OFFSET_SETUP\b.*?//\s*([0-9]+)", original)
    if ref:
        historical = int(ref.group(1))
        if resolved["OFFSET_SETUP"] != historical:
            raise SystemExit(
                "OFFSET_SETUP computes to %d but types.h's reference comment "
                "says %d. Moving the setup page relocates every saved setup; "
                "if that really is intended, update the comment and this "
                "check together." % (resolved["OFFSET_SETUP"], historical)
            )

    return {n: resolved[n] for n in wanted}


def _wire_constants(repo_root):
    """Parse the SysEx wire constants out of the firmware's SysExHandler.h.

    The header is the firmware's own definition of the protocol, so the tool
    reads the numbers from it instead of keeping a copy. A copy is exactly how
    the two sides ended up disagreeing about the shape of a setup message.

    Missing definitions are a hard failure, for the same reason the geometry
    parser fails hard: a remembered number is a number that can be wrong.
    """
    header = _find_firmware_header(repo_root, "SysExHandler.h")
    try:
        with open(header, encoding="utf-8") as fh:
            text = fh.read()
    except OSError as exc:
        raise SystemExit(
            "cannot read %s - the SysEx wire format lives there and this tool "
            "refuses to guess: %s" % (header, exc)
        )

    text = re.sub(r"\\\n", " ", text)
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)

    macros = {}
    for m in re.finditer(r"^\s*#define\s+([A-Za-z_]\w*)\s+(\S+)\s*$", text, re.M):
        macros[m.group(1)] = m.group(2)

    wanted = ("SYSEX_ID", "SYSEX_DEV", "SYSEX_CMD_DUMP_REQ", "SYSEX_CMD_ID_REQ",
              "SYSEX_CMD_SETUP", "SYSEX_CMD_ID", "SYSEX_CMD_END",
              "SYSEX_ENC_MAX")
    missing = [n for n in wanted if n not in macros]
    if missing:
        raise SystemExit(
            "%s not defined in %s - the firmware's SysEx protocol changed and "
            "this tool does not know how to read it. Update this parser (and "
            "its test) rather than hard-coding old values."
            % (", ".join(missing), header)
        )

    values = {}
    for name in wanted:
        body = macros[name]
        try:
            values[name] = int(body, 0)
        except ValueError:
            raise SystemExit("%s = %r in %s is not a number this tool can read"
                             % (name, body, header))
    return values


_REPO_ROOT = (
    os.environ.get("NAVA_REPO_ROOT")
    or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
)


# The firmware's numbers, read on first use.
#
# These used to be module-level constants, which meant importing this module
# read the firmware's headers and could raise SystemExit from module scope.
# An import that fails takes down whatever imported it - a test runner, a
# linter, another tool - with a complaint about a file it never asked for.
# Now the first access to one of these names does the reading, and the
# failure lands on the code that actually wanted the number.
class _FirmwareConstants:
    """The firmware's own numbers, read out of its headers on first use."""

    _FROM_GEOMETRY = {
        "PAGE": "EEP_PAGE_SIZE",       # 64
        "SETUP_OFFSET": "OFFSET_SETUP",  # 122944 - where the setup page lives
    }
    _FROM_WIRE = {
        "SYSEX_ID": "SYSEX_ID",         # non-commercial / educational
        "SYSEX_DEV": "SYSEX_DEV",       # 'N'
        "CMD_DUMP_REQ": "SYSEX_CMD_DUMP_REQ",  # "send me your setup"
        "CMD_ID_REQ": "SYSEX_CMD_ID_REQ",      # "what are you?"
        "CMD_SETUP": "SYSEX_CMD_SETUP",        # one 64-byte setup page
        "CMD_ID": "SYSEX_CMD_ID",              # the answer to ID_REQ
        "CMD_END": "SYSEX_CMD_END",            # end-of-dump marker
        "ENC_MAX": "SYSEX_ENC_MAX",     # 74 encoded bytes for a 64-byte page
    }

    def __init__(self, repo_root):
        self._root = repo_root
        self._values = None

    def _load(self):
        if self._values is None:
            geom = _firmware_constants(self._root)
            wire = _wire_constants(self._root)
            values = {name: geom[key] for name, key in self._FROM_GEOMETRY.items()}
            values.update({name: wire[key] for name, key in self._FROM_WIRE.items()})
            self._values = values
        return self._values

    def __getattr__(self, name):
        # PEP 562 for instances: called only for attributes not found normally.
        values = self._load()
        if name in values:
            return values[name]
        raise AttributeError("no firmware constant named %r" % name)


FW = _FirmwareConstants(_REPO_ROOT)


def __getattr__(name):
    # PEP 562 for modules: called only for attributes this module does not
    # define. Forwards the firmware's constants so callers can keep writing
    # librarian.PAGE.
    if name in _FirmwareConstants._FROM_GEOMETRY or \
            name in _FirmwareConstants._FROM_WIRE:
        return getattr(FW, name)
    raise AttributeError("module %r has no attribute %r" % (__name__, name))


def encode7(src):
    """8-bit -> 7-bit. Each group of up to 7 bytes becomes a high-bit byte
    followed by the 7-bit remainders. 64 bytes -> 74."""
    out = bytearray()
    for i in range(0, len(src), 7):
        group = src[i:i + 7]
        msb = 0
        for k, b in enumerate(group):
            if b & 0x80:
                msb |= 1 << k
        out.append(msb)
        out.extend(b & 0x7F for b in group)
    return bytes(out)


def decode7(src):
    """7-bit -> 8-bit, the inverse of encode7()."""
    out = bytearray()
    i = 0
    while i < len(src):
        msb = src[i]
        i += 1
        for k in range(7):
            if i >= len(src):
                break
            v = src[i] & 0x7F
            i += 1
            if msb & (1 << k):
                v |= 0x80
            out.append(v)
    return bytes(out)


def message(cmd, payload=b""):
    """F0 7D 4E <cmd> [payload] F7 - the whole wire format, four bytes of
    overhead. Every message has this shape: the command byte, then whatever
    payload that command defines. The setup command used to carry two
    always-zero address words in front of the page while this tool never sent
    them, which meant a dump could not be parsed back and the device silently
    dropped a restore."""
    return bytes(bytearray([0xF0, FW.SYSEX_ID, FW.SYSEX_DEV, cmd]) + payload +
                 bytearray([0xF7]))


def setup_message(page):
    """Wrap one 64-byte setup page as a CMD_SETUP message."""
    if len(page) != FW.PAGE:
        raise SystemExit(
            "setup page must be exactly %d bytes, got %d" % (FW.PAGE, len(page))
        )
    return message(FW.CMD_SETUP, encode7(page))


def request_message():
    """The one message that asks the unit to dump its setup."""
    return message(FW.CMD_DUMP_REQ)


def _strip_address_words(payload):
    """Drop the two always-zero address words a setup payload may carry.

    Firmware older than the one-address-word cleanup put two zero bytes in
    front of the encoded page. Captures taken with it are still worth reading,
    so a payload two bytes longer than the page is treated as that older
    shape. Everything else is left alone: a payload of the wrong length is a
    malformed capture, not a page with a different framing.
    """
    if len(payload) == FW.ENC_MAX + 2 and payload[0] == 0 and payload[1] == 0:
        return payload[2:]
    return payload


def parse_setup(blob):
    """Extract the setup page(s) from a captured .syx.

    Returns a list of bytes, each PAGE long. Raises on a malformed capture
    rather than returning a short page the caller would restore as garbage.
    """
    pages = []
    i = 0
    n = len(blob)
    while i < n:
        if blob[i] != 0xF0:
            i += 1
            continue
        # Locate EOX; a SysEx payload never contains 0xF7.
        j = blob.find(b"\xf7", i)
        if j < 0:
            raise SystemExit("truncated SysEx message starting at offset %d" % i)
        body = blob[i + 1:j]
        i = j + 1
        if len(body) < 3 or body[0] != FW.SYSEX_ID or body[1] != FW.SYSEX_DEV:
            continue
        cmd = body[2]
        payload = body[3:]
        if cmd == FW.CMD_SETUP and payload:
            page = decode7(_strip_address_words(payload))
            if len(page) != FW.PAGE:
                raise SystemExit(
                    "CMD_SETUP payload decoded to %d bytes, expected %d" %
                    (len(page), FW.PAGE)
                )
            pages.append(page)
    return pages


# --------------------------------------------------------------------------
# Intel HEX image (.hex <-> .syx). The EEPROM image is byte-addressed, so the
# page is placed at FW.SETUP_OFFSET, which is where the firmware reads it from.


def load_ihex(path):
    """Read an Intel-HEX file into a bytearray indexed by address.

    Handles the type 04 (extended linear address) record, because a 128 KB
    EEPROM image exceeds the 16-bit address field of a data record - the setup
    page at 122944 cannot be expressed without it.
    """
    image = bytearray()
    upper = 0

    def grow(addr):
        while len(image) < addr:
            image.append(0xFF)

    with open(path) as fh:
        for lineno, line in enumerate(fh, 1):
            line = line.strip()
            if not line:
                continue
            if not line.startswith(":"):
                raise SystemExit("%s:%d: not an Intel HEX record" %
                                 (path, lineno))
            try:
                rec = bytes.fromhex(line[1:])
            except ValueError:
                raise SystemExit("%s:%d: bad hex digits" % (path, lineno))
            if len(rec) < 5:
                raise SystemExit("%s:%d: short record" % (path, lineno))
            count = rec[0]
            addr = (rec[1] << 8) | rec[2]
            rtype = rec[3]
            data = rec[4:4 + count]
            if rtype == 0x00:                     # data
                addr |= upper << 16
                grow(addr + count)
                image[addr:addr + count] = data
            elif rtype == 0x01:                   # EOF; ignore the rest
                break
            elif rtype == 0x04:                   # extended linear address
                if len(data) < 2:
                    raise SystemExit("%s:%d: short extended-address record" %
                                     (path, lineno))
                upper = (data[0] << 8) | data[1]
            elif rtype == 0x02:                   # extended segment address
                if len(data) < 2:
                    raise SystemExit("%s:%d: short segment-address record" %
                                     (path, lineno))
                upper = ((data[0] << 8) | data[1]) << 4
            elif rtype in (0x03, 0x05):           # start addresses: ignorable
                continue
    return image


def write_ihex(image, path):
    """Write an Intel-HEX image, emitting type 04 records whenever the address
    crosses a 64 KB boundary (a 128 KB part always does)."""
    with open(path, "w") as fh:
        upper = None

        def emit(count, addr, rtype, data):
            nonlocal upper
            rec = bytearray([count, (addr >> 8) & 0xFF, addr & 0xFF, rtype])
            rec.extend(data)
            chk = (-sum(rec)) & 0xFF
            fh.write(":%s%02X\n" % (rec.hex().upper(), chk))

        def set_upper(value):
            nonlocal upper
            if upper == value:
                return
            emit(2, 0, 0x04, bytearray([(value >> 8) & 0xFF, value & 0xFF]))
            upper = value

        for base in range(0, len(image), 32):
            set_upper(base >> 16)
            chunk = image[base:base + 32]
            emit(len(chunk), base & 0xFFFF, 0x00, chunk)
        emit(0, 0, 0x01, b"")


# --------------------------------------------------------------------------
# Verbs


_VERBS = ("request", "hex2syx", "syx2bin", "ports", "send")


def cmd_request(args):
    if len(args) != 1:
        raise SystemExit("usage: sysex_librarian.py request OUT.syx")
    with open(args[0], "wb") as fh:
        fh.write(request_message())
    print("wrote %s - play it to the unit to get its setup dump back" % args[0])


def cmd_hex2syx(args):
    if len(args) != 2:
        raise SystemExit("usage: sysex_librarian.py hex2syx IN.hex OUT.syx")
    image = load_ihex(args[0])
    if len(image) <= FW.SETUP_OFFSET:
        raise SystemExit(
            "%s holds no setup page: the image is %d bytes but the setup page "
            "lives at %d" % (args[0], len(image), FW.SETUP_OFFSET)
        )
    page = bytes(image[FW.SETUP_OFFSET:FW.SETUP_OFFSET + FW.PAGE])
    blob = bytearray()
    blob.extend(setup_message(page))
    blob.extend(message(FW.CMD_END))
    with open(args[1], "wb") as fh:
        fh.write(blob)
    print("wrote %s - 1 setup message (%d bytes of EEPROM) from %s"
          % (args[1], FW.PAGE, args[0]))


def cmd_syx2bin(args):
    if len(args) != 2:
        raise SystemExit("usage: sysex_librarian.py syx2bin IN.syx OUT.bin")
    with open(args[0], "rb") as fh:
        blob = fh.read()
    pages = parse_setup(blob)
    if not pages:
        raise SystemExit(
            "%s contains no setup page - capture a dump first ('request')" %
            args[0]
        )
    if len(pages) > 1:
        print("warning: %d setup messages in capture, restoring the last" %
              len(pages), file=sys.stderr)
    # Rebuild the image around the chosen page so the address is unambiguous.
    image = bytearray(b"\xff" * (FW.SETUP_OFFSET + FW.PAGE))
    image[FW.SETUP_OFFSET:FW.SETUP_OFFSET + FW.PAGE] = pages[-1]
    write_ihex(image, args[1])
    print("wrote %s - setup page at offset %d" % (args[1], FW.SETUP_OFFSET))


def _winmm():
    import ctypes

    return ctypes.windll.winmm


def _check(mm, rc, what):
    if rc != 0:
        import ctypes

        buf = ctypes.create_unicode_buffer(256)
        mm.midiOutGetErrorTextW(rc, buf, 256)
        raise SystemExit("%s: %s" % (what, buf.value))


def cmd_ports(args):
    if sys.platform != "win32":
        raise SystemExit("ports/send need Windows' own winmm; on other systems "
                         "use amidi or your MIDI librarian")
    import ctypes

    mm = ctypes.windll.winmm
    ndevs = mm.midiOutGetNumDevs()
    if not ndevs:
        raise SystemExit("no MIDI outputs found")
    for i in range(ndevs):
        caps = ctypes.create_unicode_buffer(32)
        mm.midiOutGetDevCapsW(i, caps, 32)
        print("%d: %s" % (i, caps.value))


def cmd_send(args):
    if sys.platform != "win32":
        raise SystemExit("ports/send need Windows' own winmm; on other systems "
                         "use amidi or your MIDI librarian")
    import ctypes
    import time

    if len(args) < 1:
        raise SystemExit("usage: sysex_librarian.py send FILE.syx [--port N]")
    path = args[0]
    port = 0
    if "--port" in args:
        port = int(args[args.index("--port") + 1])
    with open(path, "rb") as fh:
        blob = fh.read()

    mm = ctypes.windll.winmm
    h = ctypes.c_void_p()
    _check(mm, mm.midiOutOpen(ctypes.byref(h), port, 0, 0, 0), "open output")

    class Hdr(ctypes.Structure):
        _fields_ = [("lpData", ctypes.c_char_p),
                    ("dwBufferLength", ctypes.c_ulong),
                    ("dwFlags", ctypes.c_ulong)]

    try:
        # Send each complete message, waiting for the interface to clock it out
        # before the next one so a capture never outruns the DIN wire.
        i = 0
        sent = 0
        while i < len(blob):
            if blob[i] != 0xF0:
                i += 1
                continue
            j = blob.find(b"\xf7", i)
            if j < 0:
                raise SystemExit("truncated SysEx at offset %d" % i)
            msg = blob[i:j + 1]
            i = j + 1
            hdr = Hdr(ctypes.c_char_p(msg), len(msg), 0)
            _check(mm, mm.midiOutPrepareHeader(h, ctypes.byref(hdr),
                                               ctypes.sizeof(hdr)),
                   "prepare header")
            _check(mm, mm.midiOutLongMsg(h, ctypes.byref(hdr),
                                         ctypes.sizeof(hdr)),
                   "send message")
            mm.midiOutUnprepareHeader(h, ctypes.byref(hdr),
                                      ctypes.sizeof(hdr))
            # Wait for the interface to clock it out before the next one.
            deadline = time.time() + 10
            while (hdr.dwFlags & 1) == 0 and time.time() < deadline:
                time.sleep(0.005)
            sent += 1
    finally:
        mm.midiOutClose(h)
    print("sent %d message(s)" % sent)


def main(argv):
    if len(argv) < 2 or argv[1] in ("-h", "--help", "help"):
        print(__doc__)
        print("commands:")
        for verb in _VERBS:
            doc = globals()["cmd_" + verb].__doc__ or ""
            print("  %-16s %s" % (verb, doc.strip().splitlines()[0]
                                  if doc.strip() else ""))
        print("\nEEPROM geometry (parsed from the firmware's types.h):")
        print("  PAGE          = %d" % FW.PAGE)
        print("  SETUP_OFFSET  = %d" % FW.SETUP_OFFSET)
        return 0
    verb, rest = argv[1], argv[2:]
    fn = globals().get("cmd_" + verb)
    if fn is None or not callable(fn) or verb not in _VERBS:
        raise SystemExit("unknown command %r - try --help" % verb)
    fn(rest)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
