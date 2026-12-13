#include "Storage.h"
#include "MidiFx.h"
#include "SequencerConfig.h"
#include <WireN.h>

// EEPROM geometry comes from types.h (EEP_PAGE_SIZE, OFFSET_SETUP, ...) so the
// page layout cannot drift out of sync with SysExHandler.cpp again.

#define HRDW_ADDRESS 0x50
#define HRDW_ADDRESS_UP (0x50 | B100)

// EEPROM layout constants used from types.h; kept as aliases so the arithmetic
// below reads the same way it always has.
#define MAX_PAGE_SIZE ((unsigned long)EEP_PAGE_SIZE)

static inline byte EepDevice(unsigned long addr) {
  return (addr > 65535UL) ? HRDW_ADDRESS_UP : HRDW_ADDRESS;
}

static void EepAddr(unsigned long addr) {
  Wire.beginTransmission(EepDevice(addr));
  Wire.write((byte)((addr >> 8) & 0xFF));
  Wire.write((byte)(addr & 0xFF));
}

// TRUE when the device ACKs. beginTransmission/endTransmission return 0 on
// success and nonzero on a NACK or a bus error; discarding that value is what
// made a bus failure look like a successful read of 0xFF.
static boolean EepWaitReady(unsigned long addr) {
  const byte dev = EepDevice(addr);
  for (unsigned int tries = 0; tries < 400; tries++) {
    Wire.beginTransmission(dev);
    if (Wire.endTransmission() == 0)
      return TRUE;
  }
  return FALSE;
}

static boolean EepReadStatic(unsigned long addr, byte *data, byte len) {
  EepAddr(addr);
  if (Wire.endTransmission() != 0)
    return FALSE;
  // requestFrom returns the number of bytes actually available; fewer than
  // requested means the device stopped mid-page.
  const byte got = (byte)Wire.requestFrom(EepDevice(addr), len);
  if (got < len)
    return FALSE;
  for (byte i = 0; i < len; i++) {
    const int b = Wire.read();
    // read() returns -1 only when nothing was buffered, so a -1 means the bus
    // gave up, not that the chip holds 0xFF.
    if (b < 0)
      return FALSE;
    data[i] = (byte)b;
  }
  return TRUE;
}

static boolean EepWriteStatic(unsigned long addr, const byte *data, byte len) {
  EepAddr(addr);
  for (byte i = 0; i < len; i++)
    Wire.write(data[i]);
  if (Wire.endTransmission() != 0)
    return FALSE;
  // A write is only durable once the internal write cycle has finished; that
  // is what makes the device NACK until it is done.
  return EepWaitReady(addr);
}

boolean Storage::EepRead(unsigned long addr, byte *data, byte len) {
  return EepReadStatic(addr, data, len);
}

boolean Storage::EepWrite(unsigned long addr, const byte *data, byte len) {
  return EepWriteStatic(addr, data, len);
}

// --- Setup page field map ----------------------------------------------------
// ONE table generates BOTH directions of the 64-byte setup page, so a field
// can never be saved but not loaded (or at the wrong offset) again. The wire
// format is byte-identical to the hand-maintained version: same slots, same
// per-slot transforms, same zeroed page, same sentinel. Slot 0 (sync) is
// save-only on this expander-only build: written but never read back.
//
// Each row: SeqConfig field, page slot, load-side min/max clamp (loadOnly
// skips the row on load). ohSelect uses an offset transform, handled by the
// special-case rows below. FX parameter fields are NOT in this table - they
// are serialized from the engine's live state in a separate loop, so the
// config page and the FX engine share one value.
//
// Slot 11 is intentionally absent: it held the clock->TRIG-1 rate, retired
// 2026-11-30 when TRIG-1 became a note-fired voice. SaveSeqSetup zeroes the
// whole page first, so the slot now saves as 0 and is never read back; a setup
// written by an older build keeps whatever byte it had, which load ignores.
// Leaving the slot empty (rather than shifting the FX block down into it) is
// what keeps every setup already in the field loadable. Do not reuse it.
#define SETUP_FIELDS(X)                                                        \
  X(sync, 0, 0, 0, TRUE) /* written, never read back (expander-only) */        \
  X(defaultBpm, 1, MIN_BPM, MAX_BPM, FALSE)                                    \
  X(TXchannel, 2, 1, MIDI_CHAN_OFF, FALSE)                                     \
  X(RXchannel, 3, 1, MIDI_CHAN_OFF, FALSE)                                     \
  X(muteModeHH, 4, 0, 1, FALSE)                                                \
  X(hhPriority, 5, 0, 1, FALSE)                                                \
  X(singleTrig, 6, 0, 1, FALSE)                                                \
  X(bpmFine, 7, 0, 9, FALSE)                                                   \
  X(tapOverMute, 8, 0, 1, FALSE)                                               \
  X(cymAccent, 10, 0, 1, FALSE)

// FX parameter slots: (fxId, bound, pageSlot)
// These are serialized from the engine's live per-instrument arrays.
#define FX_SLOTS(X)                                                            \
  X(FX_PROB,   0, 12)  /* probValue */                                         \
  X(FX_HUMI,   0, 13)  /* humanizeVjit */                                      \
  X(FX_HUMI,   1, 14)  /* humanizeTjit */                                      \
  X(FX_ECHO,   0, 15)  /* echoReps */                                          \
  X(FX_ECHO,   2, 17)  /* echoVdrp (slot 16 is echoGap, wider) */              \
  X(FX_DIV,    0, 18)  /* divideEvery */                                       \
  X(FX_VELR,   0, 19)  /* velRampAmt */                                        \
  X(FX_FLAM,   0, 20)  /* flamDly */                                           \
  X(FX_FLAM,   1, 21)  /* flamVdrp */

boolean Storage::SaveSeqSetup() {
  byte page[MAX_PAGE_SIZE];
  for (byte i = 0; i < MAX_PAGE_SIZE; i++)
    page[i] = 0;
  // Slot 1 doubles as the "this page has been written" sentinel: a page
  // written here always holds a defaultBpm clamped to MIN_BPM..MAX_BPM, so 0
  // or 0xFF means erased or never written. See ApplySetupPage.
  page[0] = (byte)config.m_seq.sync;
#define SAVE_ROW(field, slot, lo, hi, saveOnly)                                \
  page[slot] = (byte)config.m_seq.field;
  SETUP_FIELDS(SAVE_ROW)
#undef SAVE_ROW
  // Per-slot transforms that don't fit the plain byte copy:
  page[9] = (byte)(config.m_seq.ohSelect + 1);   // ohSelect stored +1
  page[16] = (byte)config.m_seq.echoGap;         // echoGap is wider than byte
  // Slot 22 holds the idle-screen flag INVERTED (1 = disabled): a page
  // written by an older build leaves the slot 0, which loads as "enabled",
  // so flashing this build never takes an existing setup's idle screen away.
  page[22] = config.m_seq.idleScreenOn ? 0 : 1;
  // FX parameters: serialize from config.m_seq (kept in sync by encoder & load)
  // This maintains backward compatibility with tests and any code that writes
  // config.m_seq directly. The engine is the source of truth at runtime.
  // probValue (slot 12)
  page[12] = config.m_seq.probValue;
  // humanizeVjit (slot 13)
  page[13] = config.m_seq.humanizeVjit;
  // humanizeTjit (slot 14)
  page[14] = config.m_seq.humanizeTjit;
  // echoReps (slot 15)
  page[15] = config.m_seq.echoReps;
  // echoVdrp (slot 17)
  page[17] = config.m_seq.echoVdrp;
  // divideEvery (slot 18)
  page[18] = config.m_seq.divideEvery;
  // velRampAmt (slot 19)
  page[19] = config.m_seq.velRampAmt;
  // flamDly (slot 20)
  page[20] = config.m_seq.flamDly;
  // flamVdrp (slot 21)
  page[21] = config.m_seq.flamVdrp;
  return EepWriteStatic(OFFSET_SETUP, page, (byte)MAX_PAGE_SIZE);
}

boolean Storage::LoadSeqSetup() {
  byte page[MAX_PAGE_SIZE];
  // Default to "never written" so a bus failure leaves the page all-0xFF, which
  // the blank-page test below rejects instead of loading.
  for (byte i = 0; i < MAX_PAGE_SIZE; i++)
    page[i] = 0xFF;

  if (!EepReadStatic(OFFSET_SETUP, page, (byte)MAX_PAGE_SIZE)) {
    // Keep the constructed defaults rather than letting a failed read clobber
    // them, and record why so the UI can say so.
    m_setupStatus = SETUP_IO_ERROR;
    return FALSE;
  }
  return ApplySetupPage(page);
}

boolean Storage::ApplySetupPage(const byte *page) {
  // A page written by this firmware can never hold a defaultBpm of 0 or 0xFF
  // (SaveSeqSetup always stores MIN_BPM..MAX_BPM). Either value means the chip
  // was never written or the region is corrupt. This is deliberately a byte
  // that real setups always populate, so an existing saved setup still loads -
  // the alternative, a checksum over a new byte, would reject every setup
  // already in the field.
  const byte bpmByte = page[1];
  if (bpmByte == 0 || bpmByte == 0xFF) {
    m_setupStatus = SETUP_BLANK;
    return FALSE;
  }
  m_setupStatus = SETUP_OK;

  // Slot 0 holds the sync mode, and it is written but never read back: this
  // build only runs as an expander, and setup() forces that mode. Applying the
  // stored byte would let a restored page switch the unit out of the only
  // mode it supports, so the field keeps the value it already has.
#define LOAD_ROW(field, slot, lo, hi, saveOnly)                                \
  if (!saveOnly)                                                               \
    config.m_seq.field =                                                       \
        (decltype(config.m_seq.field))constrain(page[slot], lo, hi);
  SETUP_FIELDS(LOAD_ROW)
#undef LOAD_ROW
  // Per-slot transforms that don't fit the plain clamp:
  config.m_seq.ohSelect =
      page[9] ? (byte)constrain(page[9] - 1, 0, 1) : OH_SEL_2ND; // stored +1
  config.m_seq.echoGap = (unsigned int)constrain(page[16], 0, 200);
  // Stored inverted (see SaveSeqSetup): 0 = idle screen enabled.
  config.m_seq.idleScreenOn = (page[22] == 0);

  // FX parameters: load directly into the engine (one owner, no SeqConfig copy)
// The setup page stores the global value; on load we push it to all instruments
// to match the original behavior where the config page value was global.
// Also populate config.m_seq for backward compatibility with tests and UI.
  // probValue (slot 12)
  midiFx.SetBoundParam(FX_PROB, 0);
  {
    byte fxVal = page[12];
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_PROB, i, fxVal);
    config.m_seq.probValue = fxVal;
  }
  // humanizeVjit (slot 13) - bound 0 = VEL
  midiFx.SetBoundParam(FX_HUMI, 0);
  {
    byte fxVal = page[13];
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_HUMI, i, fxVal);
    config.m_seq.humanizeVjit = fxVal;
  }
  // humanizeTjit (slot 14) - bound 1 = TIM
  midiFx.SetBoundParam(FX_HUMI, 1);
  {
    byte fxVal = page[14];
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_HUMI, i, fxVal);
    config.m_seq.humanizeTjit = fxVal;
  }
  // echoReps (slot 15) - bound 0 = REPEAT
  midiFx.SetBoundParam(FX_ECHO, 0);
  {
    byte fxVal = page[15];
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_ECHO, i, fxVal);
    config.m_seq.echoReps = fxVal;
  }
  // echoGap (slot 16) - wider, load into engine's per-inst array and config
  {
    byte fxVal = (byte)constrain(page[16], 0, 200);
    for (byte i = 0; i < 16; i++) midiFx.SetEchoGapMsByInst(i, fxVal);
    config.m_seq.echoGap = (unsigned int)fxVal;
  }
  // echoVdrp (slot 17) - bound 2 = VELDROP
  midiFx.SetBoundParam(FX_ECHO, 2);
  {
    byte fxVal = page[17];
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_ECHO, i, fxVal);
    config.m_seq.echoVdrp = fxVal;
  }
  // divideEvery (slot 18)
  midiFx.SetBoundParam(FX_DIV, 0);
  {
    byte fxVal = page[18];
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_DIV, i, fxVal);
    config.m_seq.divideEvery = fxVal;
  }
  // velRampAmt (slot 19)
  midiFx.SetBoundParam(FX_VELR, 0);
  {
    byte fxVal = page[19];
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_VELR, i, fxVal);
    config.m_seq.velRampAmt = fxVal;
  }
  // flamDly (slot 20) - bound 0 = DELAY
  midiFx.SetBoundParam(FX_FLAM, 0);
  {
    byte fxVal = page[20];
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_FLAM, i, fxVal);
    config.m_seq.flamDly = fxVal;
  }
  // flamVdrp (slot 21) - bound 1 = VELDROP
  midiFx.SetBoundParam(FX_FLAM, 1);
  {
    byte fxVal = page[21];
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_FLAM, i, fxVal);
    config.m_seq.flamVdrp = fxVal;
  }
  return TRUE;
}
