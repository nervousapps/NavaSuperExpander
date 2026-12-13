#ifndef SequencerConfig_h
#define SequencerConfig_h

#include "types.h"

class SequencerConfig {
public:
  // Boot defaults, assigned by NAME (never a positional list: adding a
  // SeqConfig field once silently shifted every value into the wrong member
  // and booted straight into config mode). Guarded by tests/layout_test.cpp.
  SequencerConfig() {
    m_seq.sync = EXPANDER;
    m_seq.TXchannel = 1;
    m_seq.RXchannel = 1;
    m_seq.bpm = DEFAULT_BPM;
    m_seq.defaultBpm = DEFAULT_BPM;
    m_seq.idleScreenOn = TRUE; // idle (galaxy) screen on by default
    // 0, same as ExitConfigMenu(): the entry gesture does configPage++, so the
    // first SHIFT+TEMPO lands on BEHAV(1) exactly like every re-entry after an
    // exit (booting at 1 made the first-ever entry skip straight to HAT(2)).
    m_seq.configPage = 0;
    m_seq.configMode = FALSE;
    m_seq.setupNeedSaved = FALSE;
    m_seq.muteModeHH = FALSE;
    m_seq.hhPriority = HH_PRIO_CH;
    m_seq.singleTrig = FALSE;
    m_seq.bpmFine = 0;
    m_seq.tapOverMute = TRUE;
    m_seq.ohSelect = OH_SEL_BOTH;
    m_seq.cymAccent = FALSE;
    m_seq.probValue = 0;
  }

  void SeqConfiguration();
  void SeqConfigurationExpander();
  // Wire the MIDI callbacks up for expander mode. The sync field itself is
  // set by whoever decides it (setup() forces EXPANDER on this build).
  void ApplyExpanderMode();

  // --- Config accessor seam --------------------------------------------------
  // The seam callers read through instead of reaching into m_seq directly.
  // The sync mode is a settled fact on this build (always EXPANDER); asking
  // through SyncMode() keeps mode-dispatch branches out of unrelated modules.
  byte SyncMode() const { return m_seq.sync; }
  boolean IsExpanderMode() const { return m_seq.sync == EXPANDER; }
  byte TxChannel() const { return m_seq.TXchannel; }
  byte RxChannel() const { return m_seq.RXchannel; }

  SeqConfig m_seq{}; // remaining fields zero-initialized
  boolean m_isRunning = FALSE;

private:
  void ExitConfigMenu();
};

extern SequencerConfig config;

#endif
