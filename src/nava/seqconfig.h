#ifndef seqconfig_h
#define seqconfig_h

// SeqConfig — the setup-page struct — was a section of types.h; types.h includes this file
// at the cut point, after the base types it needs.

// SeqConfig struct
struct SeqConfig {
  byte sync;
  byte TXchannel;
  byte RXchannel;
  unsigned int bpm;
  unsigned int defaultBpm;
  byte configPage;
  boolean configMode;
  boolean setupNeedSaved;
  boolean muteModeHH;
  boolean hhPriority;
  boolean singleTrig;
  byte bpmFine;
  boolean tapOverMute;
  byte ohSelect;
  boolean cymAccent;
  byte probValue;
  byte humanizeVjit;
  byte humanizeTjit;
  byte echoReps;
  unsigned int echoGap;
  byte echoVdrp;
  byte divideEvery;
  byte velRampAmt;
  byte flamDly;
  byte flamVdrp;
  // SETUP_PAGE_SLOT_CLK2TRIG (EEPROM page slot 11) used to hold the
  // clock->TRIG-1 rate. The feature is retired (TRIG-1 is an instrument now,
  // fired by its own note TRIG1_NOTE through the same gate as the drums), so
  // the slot is deliberately left out of the SeqConfig/SETUP_FIELDS pair: a
  // setup saved by an older build still carries a byte there, it is simply
  // ignored on load, and the FX slots at 12.. never move. Do not reuse it.
  boolean idleScreenOn; // HAT page (4th field): idle screen content - ON = the
                        // pixel galaxy, OFF = the "NERVOUS RECORDED" placard
};


#endif // seqconfig_h
