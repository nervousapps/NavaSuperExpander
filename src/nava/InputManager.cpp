#include "InputManager.h"
#include "Display.h"
#include "Encoder.h"
#include "MidiFx.h"
#include "HardwareIO.h"
#include "LedManager.h"
#include "HardwareIO.h"
#include "SequencerConfig.h"
#include "VoiceSelection.h"
#include "FxGestures.h"
#include "TriggerGate.h"


void InputManager::InputScan() {
  if (m_inChordDone) {
    m_inChordDone = FALSE;
    m_inChordMask = 0;
    m_inChordPeak = 0;
  }

  m_inStepPrev = m_inStepNow;
  m_inStepNow = ((unsigned int)hardware.m_dinSr[1] << 8) | hardware.m_dinSr[0];

  const unsigned int changed = m_inStepNow ^ m_inStepPrev;
  m_inStepPressed = changed & m_inStepNow;
  m_inStepReleased = changed & ~m_inStepNow;

  const unsigned int now = (unsigned int)millis();
  byte down = 0;

  for (byte a = 0; a < NBR_STEP_BTN; a++) {
    if (bitRead(m_inStepNow, a)) {
      down++;
      if (bitRead(m_inStepPressed, a))
        m_inStepTime[a] = now;
      else if ((unsigned int)(now - m_inStepTime[a]) > HOLD_TIME)
        bitSet(m_inStepHeld, a);
    } else
      bitClear(m_inStepHeld, a);
  }
  m_inStepCount = down;

  if (m_inStepNow) {
    m_inChordMask |= m_inStepNow;
    if (down > m_inChordPeak)
      m_inChordPeak = down;
  } else if (m_inChordMask)
    m_inChordDone = TRUE;
}

void InputManager::ButtonGet() {
  hardware.ScanDin();
  InputScan();
  byte firstByte = hardware.m_dinSr[2];
  byte secondByte = hardware.m_dinSr[3];
  byte thirdByte = hardware.m_dinSr[4];

  ButtonGetInternal(&m_instLatchBtn, firstByte & BTN_INST);
  ButtonGetInternal(&m_shiftLatchBtn, firstByte & BTN_SHIFT);
  m_instBtn = (firstByte & BTN_INST) ? 1 : (m_instLatchBtn.latched ? 1 : 0);
  // Raw only, same rule as ScanPanel(): the SHIFT latch must not leak
  // into the config path - a latched SHIFT would make plain TEMPO page the
  // menu and would veto the idle galaxy for as long as it stays latched.
  m_shiftBtn = (firstByte & BTN_SHIFT) ? 1 : 0;

  ButtonGetInternal(&m_clearBtn, firstByte & BTN_CLEAR);
  ButtonGetInternal(&m_trkBtn, secondByte & BTN_TRK);
  ButtonGetInternal(&m_ptrnBtn, secondByte & BTN_PTRN);
  ButtonGetInternal(&m_tapBtn, secondByte & BTN_TAP);
  ButtonGetInternal(&m_dirBtn, secondByte & BTN_DIR);
  ButtonGetInternal(&m_playBtn, firstByte & BTN_PLAY);
  ButtonGetInternal(&m_stopBtn, firstByte & BTN_STOP);
  ButtonGetInternal(&m_guideBtn, secondByte & BTN_GUIDE);

  ButtonGetInternal(&m_lastStepBtn, firstByte & BTN_LASTSTEP);

  ButtonGetInternal(&m_shufBtn, firstByte & BTN_SHUF);
  ButtonGetInternal(&m_backBtn, secondByte & BTN_BACK);
  ButtonGetInternal(&m_fwdBtn, secondByte & BTN_FWD);
  ButtonGetInternal(&m_tempoBtn, thirdByte & BTN_TEMPO);
  ButtonGetInternal(&m_numBtn, secondByte & BTN_NUM);
  ButtonGetInternal(&m_muteBtn, thirdByte & BTN_MUTE);
  ButtonGetInternal(&m_bankBtn, thirdByte & BTN_BANK);

  ButtonGetInternal(&m_encBtn, encoder.m_encSwState);
  ButtonGetInternal(&m_enterBtn, thirdByte & BTN_ENTER);
}

void InputManager::ButtonGetInternal(Button *button, unsigned int pin) {
  button->justRelease = 0;
  button->justPressed = 0;
  button->curState = ((pin) ? 1 : 0);
  if (button->curState != button->prevState) {
    if (button->pressed == LOW && button->curState == HIGH) {
      button->justPressed = HIGH;
      button->curTime = millis();
      if (button->canLatch) {
        if (button->latched)
          button->latched = FALSE;
        else if ((button->curTime - button->tapTime) < DOUBLE_TAP_TIME)
          button->latched = TRUE;
      }
      button->tapTime = button->curTime;
    }
    if (button->pressed == HIGH && button->curState == LOW) {
      button->justRelease = HIGH;
      button->hold = LOW;
    }
    button->pressed = button->curState;
  }
  button->prevState = button->curState;

  if (button->pressed && (millis() - button->curTime) > HOLD_TIME)
    button->hold = HIGH;
}

void InputManager::ScanDin() { hardware.ScanDin(); }

// Quit the latched per-instrument FX mode and reset the transient FX-mode
// display state (step LEDs + both LCD message gates). Per-instrument
// parameter values and selections are preserved so re-entering the effect
// restores them. Every FX mode exit AND every FX mode entry calls this, so
// switching directly between effects can never leave the previous effect's
// mode, instrument LEDs or LCD overlay active (same behavior as MUTE).
void InputManager::QuitFxPerInstMode() {
  midiFx.ExitPerInstMode();
  leds.m_stepLeds = 0;
  display.MsgLineClear();
  display.m_needLcdUpdate = TRUE;
}

// Pad press inside a per-instrument FX mode toggles the instrument's mask
// bit and immediately re-renders the parameter screen: line 0 keeps showing
// the effect with the instrument at its right end, line 1 keeps the selected
// instrument's parameters. No separate "ACT <inst> ON/OFF" overlay anymore.

void InputManager::GateButtonGet() {
  if (!m_inStepPressed)
    return;

  for (byte a = 0; a < NBR_STEP_BTN; a++) {
    if (bitRead(m_inStepPressed, a)) {
      const byte inst = hardware.m_padToInst[a];
      voiceSelection.ToggleGate(inst);
      // The press also plays the voice exactly like an incoming MIDI note:
      // the same ProcessNoteOn() call MidiHandler::HandleNoteOn makes in
      // expander mode - the FX chain runs (echo, probability, humanize, ...),
      // and the note is queued and fired by ProcessQueue() (local trigger/CV
      // voice + a note-on/note-off pair on MIDI TX) within one loop stage. The
      // queue is what makes the effects exist; firing raw here would skip
      // them. Every pad instrument has a note, so the guard is belt-and-braces.
      const byte note = NoteForInst(inst);
      if (note != 0)
        midiFx.ProcessNoteOn(config.RxChannel(), note, GATE_TRIG_VELOCITY);
    }
  }
}

void InputManager::MuteButtonGet() {
  if (!m_inStepPressed)
    return;

  for (byte a = 0; a < NBR_STEP_BTN; a++) {
    if (bitRead(m_inStepPressed, a)) {
      voiceSelection.ToggleMute(hardware.m_padToInst[a]);
      voiceSelection.UpdateLastStepLeds(voiceSelection.GetLastStepLeds() ^ VoiceSelection::kMuteLedsOrder[a]);

      if (config.m_seq.muteModeHH) {
        if (a == 12) {
          voiceSelection.ToggleMute(hardware.m_padToInst[13]);
          voiceSelection.UpdateLastStepLeds(voiceSelection.GetLastStepLeds() ^ VoiceSelection::kMuteLedsOrder[13]);
        } else if (a == 13) {
          voiceSelection.ToggleMute(hardware.m_padToInst[12]);
          voiceSelection.UpdateLastStepLeds(voiceSelection.GetLastStepLeds() ^ VoiceSelection::kMuteLedsOrder[12]);
        }
      }
    }
  }
}

// Raw edge publication only — the gesture policy that consumes these
// edges lives in FxGestures::Poll() (FX gestures) and PanelModes()
// (mute/bank/gate panel modes). This method reads the panel and publishes
// state; it never calls midiFx and never renders. Skipped while the config
// menu owns the panel (the config pages scan through ButtonGet() instead).
void InputManager::ScanPanel() {
  if (!config.m_seq.configMode) {
    ScanDin();
    InputScan();
    m_shiftBtn = ((hardware.m_dinSr[2] & BTN_SHIFT) ? 1 : 0);
    ButtonGetInternal(&m_guideBtn, hardware.m_dinSr[3] & BTN_GUIDE);
    ButtonGetInternal(&m_bankBtn, hardware.m_dinSr[4] & BTN_BANK);
    ButtonGetInternal(&m_muteBtn, hardware.m_dinSr[4] & BTN_MUTE);
    ButtonGetInternal(&m_tempoBtn, hardware.m_dinSr[4] & BTN_TEMPO);
    ButtonGetInternal(&m_stopBtn, hardware.m_dinSr[2] & BTN_STOP);
    ButtonGetInternal(&m_playBtn, hardware.m_dinSr[2] & BTN_PLAY);

    // INST button - hardware.m_dinSr[2] bit 4 = BTN_INST
    ButtonGetInternal(&m_instLatchBtn, hardware.m_dinSr[2] & BTN_INST);
    ButtonGetInternal(&m_instBtnExpander, hardware.m_dinSr[2] & BTN_INST);
    m_instBtn =
        (hardware.m_dinSr[2] & BTN_INST) ? 1 : (m_instLatchBtn.latched ? 1 : 0);

    // SHUF/BACK/FWD/NUM buttons - hardware.m_dinSr[2] bit 5 = BTN_SHUF,
    // hardware.m_dinSr[3] bits 2/1/0 = BTN_BACK/BTN_FWD/BTN_NUM
    ButtonGetInternal(&m_shufBtn, hardware.m_dinSr[2] & BTN_SHUF);
    ButtonGetInternal(&m_backBtn, hardware.m_dinSr[3] & BTN_BACK);
    ButtonGetInternal(&m_fwdBtn, hardware.m_dinSr[3] & BTN_FWD);
    ButtonGetInternal(&m_numBtn, hardware.m_dinSr[3] & BTN_NUM);
    ButtonGetInternal(&m_ptrnBtn, hardware.m_dinSr[3] & BTN_PTRN);
    ButtonGetInternal(&m_tapBtn, hardware.m_dinSr[3] & BTN_TAP);
    ButtonGetInternal(&m_dirBtn, hardware.m_dinSr[3] & BTN_DIR);
    ButtonGetInternal(&m_trkBtn, hardware.m_dinSr[3] & BTN_TRK);
    ButtonGetInternal(&m_encBtn, encoder.m_encSwState);

    // Raw LAST_STEP level: the roll gesture edge-detects on it in
    // FxGestures::Poll(), which also publishes voiceSelection.IsLastStepHeld.
    m_lastStepNow = (hardware.m_dinSr[2] & BTN_LASTSTEP) != 0;
  }
}

// The non-FX panel modes: BANK / MUTE / GUIDE buttons plus the pad,
// STOP and encoder gestures those modes own. Suppressed while the config
// menu or an FX patch mode owns the panel (FxGestures::FxOwnsPanel()), and
// the pad paths yield to an active FX gesture via PadsOwnedByFx() — the
// effect is prioritary, exactly as before the C4 split.
void InputManager::PanelModes() {
  if (config.m_seq.configMode || fxGestures.FxOwnsPanel())
    return;

  if (m_bankBtn.justPressed) {
    QuitFxPerInstMode();
    if (voiceSelection.IsMuteLed()) {
      voiceSelection.SetBankLed(TRUE);
      voiceSelection.SetMuteLed(FALSE);
    } else {
      voiceSelection.SetBankLed(!voiceSelection.IsBankLed());
    }

    if (voiceSelection.IsBankLed()) {
      display.m_lcd.setCursor(0, 1);
      display.m_lcd.print(F("      GATE      "));
    } else {
      display.m_lcd.setCursor(0, 1);
      display.m_lcd.print(F("                "));
    }
  }

  if (m_muteBtn.justPressed) {
    const boolean wasInFxMode = midiFx.GetFxPerInstMode() != 0;
    QuitFxPerInstMode();
    if (voiceSelection.IsBankLed()) {
      voiceSelection.SetBankLed(FALSE);
      voiceSelection.SetMuteLed(TRUE);
    } else if (wasInFxMode) {
      // Exiting an effect via MUTE: go to mute mode (mute stays/enabled)
      // rather than toggling it off. Mute mode is the home the effect
      // returns to.
      voiceSelection.SetMuteLed(TRUE);
    } else {
      boolean wasInMute = voiceSelection.IsMuteLed();
      voiceSelection.SetMuteLed(!voiceSelection.IsMuteLed());
      if (!voiceSelection.IsMuteLed() && wasInMute) {
        leds.m_stepLeds = 0;
      }
    }

    if (voiceSelection.IsMuteLed()) {
      display.m_lcd.setCursor(0, 1);
      display.m_lcd.print(F("      MUTE      "));
    } else {
      display.m_lcd.setCursor(0, 1);
      display.m_lcd.print(F("                "));
    }
  }

  if (m_guideBtn.justPressed) {
    voiceSelection.SetShowTrigLeds(!voiceSelection.GetShowTrigLeds());
  }

  if (voiceSelection.IsMuteLed()) {
    // Pads belong to an FX gesture while one is active (per-inst mode,
    // roll arm, scatter mask): the effect is prioritary, so the mute pad
    // path is suspended - not the mute state itself.
    if (m_inStepPressed && !fxGestures.PadsOwnedByFx()) {
      if (m_shiftBtn) {
        // SHIFT + step = toggle solo for that instrument
        for (byte a = 0; a < NBR_STEP_BTN; a++) {
          if (bitRead(m_inStepPressed, a)) {
            byte inst = hardware.m_padToInst[a];
            voiceSelection.SetSolo(inst); /* sole selection: exact mask */
            for (byte i = 0; i < NBR_STEP_BTN; i++) {
              byte otherInst = hardware.m_padToInst[i];
              if (otherInst != inst)
                voiceSelection.SetMute(otherInst, TRUE);
            }
            display.m_needLcdUpdate = TRUE;
            display.m_lcd.setCursor(0, 1);
            display.m_lcd.print(F("  SOLO: "));
            // Same label table as every FX line (selectInstString), so the
            // same instrument never renders as two different names.
            display.m_lcd.print(display.FxInstLabel(inst));
            display.LcdFlush();
            break;
          }
        }
      } else if (voiceSelection.GetSoloMask()) {
        // Solo active: press the soloed instrument's own pad -> clear solo
        // so it can be muted/unmuted normally again (other instruments keep
        // their mute state). Press any other pad -> toggle that
        // instrument's mute.
        for (byte a = 0; a < NBR_STEP_BTN; a++) {
          if (bitRead(m_inStepPressed, a)) {
            byte inst = hardware.m_padToInst[a];
            if (voiceSelection.GetSoloMask() & (1U << inst)) {
              voiceSelection.ClearSolo();
              display.m_lcd.setCursor(0, 1);
              display.m_lcd.print(F("  SOLO CLEARED "));
              display.LcdFlush();
              display.MsgLineArmFull(true);
            } else {
              voiceSelection.ToggleMute(inst);
            }
            display.m_needLcdUpdate = TRUE;
            break;
          }
        }
      } else {
        MuteButtonGet();
      }
    }
    // STOP/CONT is TRIG-1's instrument button, so it follows the pad rule:
    // while an FX gesture owns the panel (latched per-inst mode, roll arm,
    // scatter hold) the press belongs to the effect, not to mute mode.
    if (m_stopBtn.justPressed && !fxGestures.PadsOwnedByFx()) {
      voiceSelection.ToggleMute(TRIG_OUT);
    }
    if (m_encBtn.justRelease && fxGestures.EncOwner() == 0) {
      // Encoder release in mute mode clears every mute and every solo:
      // it is the same question - which voices can be heard. But when an
      // FX gesture owns the encoder this frame (hold adjust, per-inst mode,
      // roll, scatter) the press was an effect gesture, so the release must
      // not wipe the mutes.
      voiceSelection.ClearAllMutes();
      voiceSelection.ClearSolo();
      display.m_needLcdUpdate = TRUE;
      display.m_lcd.setCursor(0, 1);
      display.m_lcd.print(F("  ALL CLEARED  "));
      display.LcdFlush();
      display.MsgLineArmFull(true);
    }
  } else if (voiceSelection.IsBankLed()) {
    GateButtonGet();
    // Same rule as the mute path: an FX gesture owns the STOP press.
    if (m_stopBtn.justPressed && !fxGestures.PadsOwnedByFx()) {
      voiceSelection.ToggleGate(TRIG_OUT);
      // STOP is TRIG-1's instrument button: same note path as a pad - TRIG1_NOTE
      // maps back to TRIG_OUT, so the FX chain (per-instrument ones only), the
      // local pulse and the MIDI TX echo all behave like a played note 60.
      midiFx.ProcessNoteOn(config.RxChannel(), TRIG1_NOTE, GATE_TRIG_VELOCITY);
    }
    if (m_encBtn.pressed)
      voiceSelection.SetGate(0, FALSE);
  }
}

void InputManager::InitButtonCounter() {
  m_lastStepBtn.canLatch = FALSE;
  m_clearBtn.canLatch = TRUE;
  m_shufBtn.canLatch = FALSE;
  m_guideBtn.canLatch = FALSE;
  m_instLatchBtn.canLatch = TRUE;
  m_shiftLatchBtn.canLatch = TRUE;
}
