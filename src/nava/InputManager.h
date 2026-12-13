#ifndef InputManager_h
#define InputManager_h

#include "types.h"


class InputManager {
public:
  void InputScan();
  void ButtonGet();
  void ButtonGetInternal(Button *button, unsigned int pin);
  void ScanDin();
  void GateButtonGet();
  void MuteButtonGet();
  // Raw panel scan (expander, outside the config menu): publishes button/pad
  // edges only — the FX gesture policy lives in FxGestures::Poll().
  void ScanPanel();
  // The non-FX panel modes (BANK/MUTE/GUIDE + mute/bank pad paths).
  void PanelModes();
  void InitButtonCounter();
  void QuitFxPerInstMode();

  Button m_playBtn = {};
  Button m_stopBtn = {};
  Button m_encBtn = {};
  Button m_guideBtn = {};
  Button m_tapBtn = {};
  Button m_dirBtn = {};
  Button m_tempoBtn = {};
  Button m_shufBtn = {};
  Button m_enterBtn = {};
  Button m_numBtn = {};
  Button m_lastStepBtn = {};
  Button m_backBtn = {};
  Button m_fwdBtn = {};
  Button m_muteBtn = {};
  Button m_bankBtn = {};
  Button m_ptrnBtn = {};
  Button m_trkBtn = {};
  Button m_clearBtn = {};
  Button m_instLatchBtn = {};
  Button m_shiftLatchBtn = {};
  Button m_instBtnExpander = {};
  boolean m_instBtn = FALSE;
  boolean m_shiftBtn = FALSE;
  unsigned int m_inStepNow = 0;
  unsigned int m_inStepPrev = 0;
  unsigned int m_inStepPressed = 0;
  unsigned int m_inStepReleased = 0;
  unsigned int m_inStepHeld = 0;
  byte m_inStepCount = 0;
  unsigned int m_inChordMask = 0;
  byte m_inChordPeak = 0;
  boolean m_inChordDone = FALSE;
  unsigned int m_inStepTime[NBR_STEP_BTN] = {0};
  // Raw LAST_STEP level, published by ScanPanel(); the roll gesture
  // edge-detects on it in FxGestures::Poll().
  boolean m_lastStepNow = FALSE;
};

extern InputManager inputs;

#endif