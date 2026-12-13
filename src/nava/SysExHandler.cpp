//---------------------------------------------
//                  NAVA v1.x
//                    SysExHandler.cpp
//---------------------------------------------
//
// SysEx librarian protocol: setup dump and restore only.
// The on-wire format is documented inline below.

#include "SysExHandler.h"
#include "Display.h"
#include "MidiHandler.h"
#include "Storage.h"
#include <MIDI.h>

// v2 EEPROM geometry (from types.h; shared with Storage.cpp so the SysEx page
// and the sequencer's own setup page are always the same page).
#define MAX_PAGE_SIZE ((unsigned long)EEP_PAGE_SIZE)

// Wire format
//   F0 7D 4E <cmd> [payload...] F7
//
//   7D is the MIDI "non-commercial / educational" manufacturer ID, reserved for
//   exactly this kind of private work, so it cannot collide with a real
//   manufacturer's SysEx. 4E ('N') identifies NAVA inside it.
//
// Host -> device
//   01                          dump the global setup
//   11 00 00 <74 enc>           write the 64-byte global setup page
//
// Device -> host
//   11 in the same layout, then 7F to mark the end of a dump.
//
// One message carries exactly one 64-byte EEPROM page. That is deliberate: the
// 24LC1025 wraps writes within a page rather than spilling into the next one,
// so page-aligned messages make a restore incapable of straddling a boundary.
//
// Payload encoding: MIDI data bytes carry 7 bits, EEPROM bytes carry 8. Each
// group of up to 7 source bytes is sent as one byte holding their high bits
// followed by the 7-bit remainders, so 64 bytes become 74.

// SYSEX_ID / SYSEX_DEV / SYSEX_CMD_* / SYSEX_ENC_MAX now live in
// SysExHandler.h with the rest of the wire-format documentation.

// Page I/O via storage.EepRead/EepWrite.
#define EEpromReadPage(adress, dst)                                            \
  storage.EepRead((adress), (dst), (byte)MAX_PAGE_SIZE)
#define EEpromWritePage(adress, src)                                           \
  storage.EepWrite((adress), (src), (byte)MAX_PAGE_SIZE)

/////////////////////Function//////////////////////

// 8-bit -> 7-bit, returns the encoded length----------------------------------
byte SysExHandler::SysExEncode(const byte *src, byte n, byte *dst) {
  byte o = 0;
  byte i = 0;
  while (i < n) {
    const byte g = ((byte)(n - i) < 7) ? (byte)(n - i) : 7;
    byte msb = 0;
    for (byte k = 0; k < g; k++)
      if (src[i + k] & 0x80)
        msb = (byte)(msb | (1 << k));
    dst[o++] = msb;
    for (byte k = 0; k < g; k++)
      dst[o++] = src[i + k] & 0x7F;
    i = (byte)(i + g);
  }
  return o;
}

// 7-bit -> 8-bit, returns the decoded length----------------------------------
byte SysExHandler::SysExDecode(const byte *src, byte n, byte *dst,
                               byte maxOut) {
  byte o = 0;
  byte i = 0;
  while (i < n && o < maxOut) {
    const byte msb = src[i++];
    for (byte k = 0; k < 7 && i < n && o < maxOut; k++) {
      byte v = src[i++] & 0x7F;
      if (msb & (1 << k))
        v |= 0x80;
      dst[o++] = v;
    }
  }
  return o;
}

// Send one page as a SysEx message--------------------------------------------
void SysExHandler::SysExSendPage(byte cmd, const byte *data) {
  byte msg[3 + SYSEX_ENC_MAX];
  byte n = 0;
  msg[n++] = SYSEX_ID;
  msg[n++] = SYSEX_DEV;
  msg[n++] = cmd;
  n = (byte)(n + SysExEncode(data, MAX_PAGE_SIZE, &msg[n]));
  MIDI.sendSysEx(n, msg, false);
}

// End-of-dump marker----------------------------------------------------------
void SysExHandler::SysExSendEnd() {
  byte msg[3];
  msg[0] = SYSEX_ID;
  msg[1] = SYSEX_DEV;
  msg[2] = SYSEX_CMD_END;
  MIDI.sendSysEx(3, msg, false);
}

// Say what this is------------------------------------------------------------
//  The handshake any host-side tool needs before it sends anything: which
//  device, which firmware. A restore aimed at the wrong version is the one
//  mistake that costs somebody their setup, and it is cheap to make impossible
//  to walk into.
void SysExHandler::SysExSendIdentity() {
  byte msg[4 + sizeof(FW_VERSION)];
  byte n = 0;
  msg[n++] = SYSEX_ID;
  msg[n++] = SYSEX_DEV;
  msg[n++] = SYSEX_CMD_ID;
  for (byte i = 0; i < sizeof(FW_VERSION) - 1; i++)
    msg[n++] = (byte)(FW_VERSION[i] & 0x7F);
  MIDI.sendSysEx(n, msg, false);
}

// Dump the global setup page--------------------------------------------------
// FALSE returns mean the page could not be read, and a dump of an unread page
// is worse than no dump at all: the host would archive it as a valid setup.
// A successful dump ends with the end-of-dump marker, so the capture is
// complete without the caller having to remember to close it.
boolean SysExHandler::SysExDumpSetup() {
  // A failed read leaves the buffer as 0xFF, which is byte-identical to a blank
  // chip. Zeroing it here distinguishes "nothing read" from a real page.
  byte page[MAX_PAGE_SIZE];
  for (byte i = 0; i < MAX_PAGE_SIZE; i++)
    page[i] = 0xFF;
  if (!EEpromReadPage(OFFSET_SETUP, page))
    return FALSE;
  SysExSendPage(SYSEX_CMD_SETUP, page);
  SysExSendEnd();
  return TRUE;
}

// Handle an incoming SysEx message via callback wrapper ----------------------
// Static trampoline for MIDI callback wiring - routes to sysex instance.
void SysExHandler::HandleSystemExclusive_cb(byte *array, byte size) {
  sysex.HandleSystemExclusive(array, size);
}

// Handle an incoming SysEx message--------------------------------------------
// Called from MIDI.read() in the main loop. System messages bypass the channel
// filter in this library version, so this works whatever RX channel is set.
void SysExHandler::HandleSystemExclusive(byte *array, byte size) {
  byte i = 0;
  if (size && array[0] == 0xF0)
    i = 1; // the library includes the status byte
  if (size < (byte)(i + 3))
    return;
  if (array[i] != SYSEX_ID || array[i + 1] != SYSEX_DEV)
    return;

  const byte cmd = array[i + 2];
  const byte *p = &array[i + 3];
  byte plen = (byte)(size - i - 3);
  if (plen && p[plen - 1] == 0xF7)
    plen--; // trim EOX if the library kept it

  byte page[MAX_PAGE_SIZE];

  switch (cmd) {
  case SYSEX_CMD_ID_REQ:
    SysExSendIdentity();
    break;

  case SYSEX_CMD_DUMP_REQ:
    // A dump that could not be read is not sent at all: an unreadable page
    // would be archived by the host as if it were a real setup.
    SysExDumpSetup();
    break;

  case SYSEX_CMD_SETUP:
    // The payload is always exactly SYSEX_ENC_MAX bytes. Anything shorter (or
    // longer) is not a page, and restoring half a page would write garbage
    // over a setup that is still intact in the EEPROM.
    if (plen == SYSEX_ENC_MAX &&
        SysExDecode(p, SYSEX_ENC_MAX, page, MAX_PAGE_SIZE) == MAX_PAGE_SIZE) {
      // Only report a restore that actually landed. A failed write used to
      // leave the unit reporting "restored" while the EEPROM still held
      // whatever was there before.
      const boolean written = EEpromWritePage(OFFSET_SETUP, page);
      if (written) {
        // A restore that only reached the EEPROM leaves the unit running the
        // old setup until the next power cycle - exactly what the user thinks
        // they just undid. The restored page is applied to the running unit
        // as well, so the panel and the FX engine follow the restore.
        if (storage.ApplySetupPage(page)) {
          // The restored page may carry a different RX channel, and the MIDI
          // library filters on one channel: without this the restored setup
          // would be half applied.
          midi.ApplyRxChannel();
          display.MsgShow(MSG_SETUP_RESTORED);
        } else {
          display.MsgShow(MSG_RESTORE_FAILED);
        }
      } else {
        display.MsgShow(MSG_RESTORE_FAILED);
      }
    }
    break;
  }
}
