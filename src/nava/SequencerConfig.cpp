#include "SequencerConfig.h"
#include "Display.h"
#include "Encoder.h"
#include "InputManager.h"
#include "LedManager.h"
#include "MidiFx.h"
#include "MidiHandler.h"
#include "Storage.h"
#include "SysExHandler.h"
#include "VoiceSelection.h"
#include <MIDI.h>

void SequencerConfig::SeqConfiguration() {
  if (m_seq.setupNeedSaved && inputs.m_enterBtn.justPressed && !m_isRunning) {
    // Only claim the save if the EEPROM actually took it. A NACK from the
    // 24LC1025 used to be swallowed here and answered with "SETUP SAVED".
    const boolean saved = storage.SaveSeqSetup();
    m_seq.setupNeedSaved = !saved; // stay dirty until it really lands
    display.MsgShow(saved ? MSG_SETUP : MSG_SAVE_FAILED);
  }

  if (m_seq.configMode && m_seq.configPage == CONF_PAGE_SYSEX) {
    static boolean dumpArmed = FALSE;
    if (inputs.m_enterBtn.justPressed)
      dumpArmed = TRUE;
    if (dumpArmed && inputs.m_enterBtn.hold) {
      dumpArmed = FALSE;
      // A dump is only worth sending if the page could be read.
      const boolean dumped = sysex.SysExDumpSetup();
      if (dumped) {
        display.MsgShow(MSG_SETUP_DUMPED);
      } else {
        display.MsgShow(MSG_SAVE_FAILED);
      }
      display.m_needLcdUpdate = TRUE;
    }
    if (inputs.m_enterBtn.justRelease)
      dumpArmed = FALSE;
  }

  if (!m_seq.configMode)
    m_seq.setupNeedSaved = FALSE;
}

void SequencerConfig::SeqConfigurationExpander() {
  if (inputs.m_shiftBtn) {

    if (inputs.m_tempoBtn.justPressed) {
      m_seq.configMode = TRUE;
      m_seq.configPage++;
      display.m_curIndex = 0;
      voiceSelection.SetBankLed(FALSE);
      voiceSelection.SetMuteLed(FALSE);
      midiFx.ExitPerInstMode();
      leds.m_stepLeds = 0;
      display.m_needLcdUpdate = TRUE;
      if (m_seq.configPage > MAX_CONF_PAGE) {
        ExitConfigMenu();
        display.LcdUpdate();
      }
    }
  }

  if (m_seq.configMode) {

    inputs.ButtonGet();
    encoder.EncGet();

    if (inputs.m_encBtn.justPressed) {
      display.m_curIndex++;
      if (display.m_curIndex >= MAX_CUR_POS)
        display.m_curIndex = 0;
      display.m_needLcdUpdate = TRUE;
    }

    // PLAY (start) leaves the config menu straight to the idle screen.
    // STOP is not an exit: in this expander-only build it belongs to TRIG-1
    // only - it is TRIG-1's instrument button (mute/gate/per-inst mask, see
    // the PadsOwnedByFx() guard in InputManager::PanelModes), so a config-page press
    // must never leave the menu, and must never eat the TRIG-1 gesture
    // either.
    if (inputs.m_playBtn.justPressed) {
      // ExitConfigMenu() first: GalaxyTick() holds the idle countdown reset
      // while configMode is set, so the menu must close before ExitAllToIdle()
      // primes m_idleSince. The exit-all also clears any panel mode that could
      // still own the screen after the menu (e.g. patch mode entered just
      // before SHIFT+TEMPO).
      ExitConfigMenu();
      midiFx.ExitAllToIdle();
    }

    SeqConfiguration();
    if (inputs.m_enterBtn.justRelease)
      display.m_needLcdUpdate = TRUE;
    display.LcdUpdate();
  }
}

// Leave the config menu and land on the idle screen immediately: prime the
// idle timer so GalaxyTick() — which owns the idle state machine and runs
// before the render gate in LcdUpdate() — flips m_idleActive on the same
// loop, and arm the render flag so the galaxy draws instead of leaving the
// last config page frozen on screen.
void SequencerConfig::ExitConfigMenu() {
  m_seq.configPage = 0;
  m_seq.configMode = FALSE;
  m_seq.setupNeedSaved = FALSE;
  // MidiFx owns the idle timer on this build (the expander screen moved there).
  midiFx.m_idleSince = millis() - MidiFx::IDLE_DELAY_MS - 1;
  display.m_needLcdUpdate = TRUE;
}

// Wire this unit up to run as an expander: notes in, clock in, nothing out
// except through the panel's own outputs.
//
// This used to be called SetSeqSync() and switch on seq.sync, configuring the
// timer and the MIDI callbacks differently for master, slave and expander.
// Two of those modes are gone, and the sync field itself is set elsewhere
// (setup() forces EXPANDER), so the name said more than the function did.
// The trigger-gate timer belongs to HardwareIO, started in setup().
void SequencerConfig::ApplyExpanderMode() {
  MIDI.disconnectCallbackFromType(Start);
  MIDI.disconnectCallbackFromType(Stop);
  MIDI.disconnectCallbackFromType(Continue);
  midi.ConnectMidiHandleNote();
  leds.m_stepLeds = 0;
  leds.m_configLed = 0;
  leds.m_menuLed = 0;
}
