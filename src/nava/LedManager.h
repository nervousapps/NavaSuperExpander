#ifndef LedManager_h
#define LedManager_h

#include "types.h"

// DOUT config-register LED bit positions (HardwareIO::SetDoutLed word 3).
// One LED per button; an FX button's LED is solid while its effect is enabled
// for ALL instruments (global) or while its per-instrument edit mode is
// latched, and DIMMED (blinkVeryFast, see m_dimLedMask) while the effect is
// armed on some instruments only.
enum ConfigLedBit {
  CFG_LED_ECHO = 0,
  CFG_LED_TRK = 5,
  CFG_LED_BACK = 6,
  CFG_LED_FWD = 7,
  CFG_LED_SETUP_SAVED = 8,
  CFG_LED_PTRN = 9,
  CFG_LED_TAP = 10,
  CFG_LED_DIR = 11,
  CFG_LED_GUIDE = 12,
  CFG_LED_BANK = 13,
  CFG_LED_MUTE = 14,
  CFG_LED_TEMPO = 15
};

// DOUT menu-register LED bit positions (HardwareIO::SetDoutLed word 5).
enum MenuLedBit {
  MENU_LED_STOP = 0,
  MENU_LED_SHIFT = 1,
  MENU_LED_INST = 2,
  MENU_LED_SHUF = 4,
  MENU_LED_LAST_STEP = 5,
  MENU_LED_PLAY = 7
};

class LedManager {
public:
  void SetLedsExpander();
  unsigned int MuteLedsFromMask(unsigned int mask);

  // Configuration state.
  unsigned int m_stepLeds = 0;
  byte m_menuLed = 0;
  unsigned int m_configLed = 0;
  // The step-LED word last written to the shift register (pad state |
  // roll-hit hold), so the Timer1 ISR can rewrite the register when only the
  // dim bits change.
  unsigned int m_displayStepLeds = 0;
  // Config-register bits currently dimmed (the blinkVeryFast phase): the
  // mute bit outside mute mode with mutes latched, plus any FX button whose
  // effect is armed on some instruments but is neither global nor in its
  // per-instrument mode. The Timer1 ISR flips exactly these bits while the
  // loop is stalled, so the dim stays steady during an LCD repaint.
  unsigned int m_dimLedMask = 0;
};

extern LedManager leds;

#endif
