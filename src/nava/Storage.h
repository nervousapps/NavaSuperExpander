#ifndef Storage_h
#define Storage_h

#include "types.h"

// Result of touching the setup page. A bus failure and a blank chip used to be
// indistinguishable - both produced an all-0xFF buffer - so a disconnected or
// dead 24LC1025 booted "successfully" with garbage clamped into range. These
// codes let the caller tell the three situations apart.
enum SetupStatus {
  SETUP_OK = 0,       // page read and applied
  SETUP_BLANK = 1,    // page was never written (erased 0xFF)
  SETUP_IO_ERROR = 2, // the I2C transaction failed
};

class Storage {
public:
  // Return TRUE when the transaction completed without an I2C error.
  boolean SaveSeqSetup();
  boolean LoadSeqSetup();
  // Apply one setup page to the running unit: the configuration fields and
  // the FX engine's per-instrument values both follow the page.
  //
  // LoadSeqSetup() reads the page and calls this. A SysEx restore calls it
  // directly, because a restore that only reached the EEPROM would leave the
  // unit running the old setup until the next power cycle.
  //
  // FALSE means the page was not applied: a blank page (never written) or a
  // page that does not hold a usable setup. The running unit is left alone.
  boolean ApplySetupPage(const byte *page);
  boolean EepRead(unsigned long addr, byte *data, byte len);
  boolean EepWrite(unsigned long addr, const byte *data, byte len);

  // Outcome of the last LoadSeqSetup or ApplySetupPage, so the UI can report
  // it.
  SetupStatus GetSetupStatus() const { return m_setupStatus; }
  boolean SetupLoaded() const { return m_setupStatus == SETUP_OK; }

private:
  SetupStatus m_setupStatus = SETUP_BLANK;
};

extern Storage storage;

#endif
