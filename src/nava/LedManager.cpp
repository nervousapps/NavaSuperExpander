#include "LedManager.h"
#include "HardwareIO.h"
#include "InputManager.h"
#include "MidiFx.h"
#include "HardwareIO.h"
#include "SequencerConfig.h"
#include "TriggerGate.h"
#include "VoiceSelection.h"

// CH/OH are decay variants of the one HH voice: carrying any of the three in
// a mask must carry all three. This is now in TriggerGate::ExpandHatVoices.

unsigned int LedManager::MuteLedsFromMask(unsigned int mask) {
  unsigned int ledBits = 0; // not `leds`: that name is the global instance
  for (byte a = 0; a < NBR_STEP_BTN; a++) {
    if (mask & (1U << hardware.m_padToInst[a]))
      ledBits |= VoiceSelection::kMuteLedsOrder[a];
  }
  return ledBits;
}

// One FX button's config-LED bit: solid while the button is held (tactile
// feedback), solid while the effect is enabled for ALL instruments (the
// global flag), and solid while its per-instrument edit mode is latched.
// An effect armed on some instruments only (mask set, not global, mode not
// latched) is NOT solid here - its bit joins the dim mask further down,
// exactly like the mute button outside mute mode with mutes latched.
static unsigned int FxLedBit(boolean held, boolean active, boolean inMode,
                             byte bitPos) {
  return (unsigned int)((held || active || inMode) ? 1U : 0U) << bitPos;
}

// Which of the six per-instrument FX buttons is physically held right now.
// The dim mask must not dim a held button: held stays solid (tactile).
static boolean FxButtonHeld(byte fxId) {
  switch (fxId) {
  case FX_ECHO: return inputs.m_numBtn.pressed;
  case FX_PROB: return inputs.m_trkBtn.pressed;
  case FX_HUMI: return inputs.m_backBtn.pressed;
  case FX_DIV:  return inputs.m_fwdBtn.pressed;
  case FX_VELR: return inputs.m_ptrnBtn.pressed;
  case FX_FLAM: return inputs.m_tapBtn.pressed;
  default:      return FALSE;
  }
}

void LedManager::SetLedsExpander() {
  // Config register: one LED per button, plus the tempo/config LED while a
  // config page is open and the setup-saved indicator.
  const byte fxMode = midiFx.GetFxPerInstMode();
  m_configLed =
      FxLedBit(inputs.m_tempoBtn.pressed, config.m_seq.configMode, FALSE,
               CFG_LED_TEMPO) |
      FxLedBit(config.m_seq.setupNeedSaved, FALSE, FALSE,
               CFG_LED_SETUP_SAVED) |
      FxLedBit(inputs.m_guideBtn.pressed, voiceSelection.GetShowTrigLeds(), FALSE,
               CFG_LED_GUIDE) |
      FxLedBit(voiceSelection.IsBankLed(), FALSE, FALSE, CFG_LED_BANK) |
      FxLedBit(inputs.m_numBtn.pressed, midiFx.GetGlobal(FX_ECHO),
               fxMode == kFxDefs[FX_ECHO].mode, kFxDefs[FX_ECHO].ledBit) |
      FxLedBit(inputs.m_trkBtn.pressed, midiFx.GetGlobal(FX_PROB),
               fxMode == kFxDefs[FX_PROB].mode, kFxDefs[FX_PROB].ledBit) |
      FxLedBit(inputs.m_backBtn.pressed, midiFx.GetGlobal(FX_HUMI),
               fxMode == kFxDefs[FX_HUMI].mode, kFxDefs[FX_HUMI].ledBit) |
      FxLedBit(inputs.m_fwdBtn.pressed, midiFx.GetGlobal(FX_DIV),
               fxMode == kFxDefs[FX_DIV].mode, kFxDefs[FX_DIV].ledBit) |
      FxLedBit(inputs.m_ptrnBtn.pressed, midiFx.GetGlobal(FX_VELR),
               fxMode == kFxDefs[FX_VELR].mode, kFxDefs[FX_VELR].ledBit) |
      FxLedBit(inputs.m_tapBtn.pressed, midiFx.GetGlobal(FX_FLAM),
               fxMode == kFxDefs[FX_FLAM].mode, kFxDefs[FX_FLAM].ledBit) |
      // DIR LED: lit while the button is held, and while patch save/recall
      // mode is active so the user can see which mode owns the panel.
      FxLedBit(inputs.m_dirBtn.pressed, midiFx.IsPatchMode(), FALSE,
               CFG_LED_DIR);

  // Menu register: SHIFT always, PLAY while held (tactile feedback; the play
  // button has no other function in expander mode), LAST_STEP while held, SHUF
  // per scatter latch state, INST per stutter state.
  //
  // The STOP LED is NOT here: it is TRIG-1's instrument button and it is written
  // from TRIG-1's own state further down, exactly like a pad LED. It used to
  // also carry a "held" bit ("the button lights while you press it"), which made
  // it behave differently from every other instrument button - and because the
  // bit was OR-ed in, the state-driven light could never turn OFF while the
  // button was held. A press that produces no state change now produces no
  // light, which is what a pad does.
  const byte baseMenuLed = (byte)(inputs.m_shiftBtn << MENU_LED_SHIFT);
  const byte playLedBit = inputs.m_playBtn.pressed ? (1 << MENU_LED_PLAY) : 0;
  const byte lastStepLedBit =
      voiceSelection.IsLastStepHeld() ? (1 << MENU_LED_LAST_STEP) : 0;
  byte shufLedBit = 0;
  if (midiFx.IsScatterLatched()) {
    // Latched: blink (m_blinkFast is inverted by Expander()).
    shufLedBit = voiceSelection.GetBlinkFast() ? (1 << MENU_LED_SHUF) : 0;
  } else if (inputs.m_shufBtn.pressed || midiFx.IsScatterActive()) {
    shufLedBit = (1 << MENU_LED_SHUF);
  }
  byte stutterLedBit = 0;
  if (inputs.m_instBtnExpander.pressed || midiFx.IsStutterActive())
    stutterLedBit = (1 << MENU_LED_INST);
  m_menuLed = baseMenuLed | playLedBit | lastStepLedBit | shufLedBit |
              stutterLedBit;

  // [F37] Read the roll hit flag BEFORE clearing it, then light the armed
  // instruments' pads for a fixed hold so a roll is visible, not just audible.
  const boolean rollHit = midiFx.IsRollHitFlag();
  midiFx.ClearRollHitFlag();

  unsigned int rollHitLeds = 0;
  const unsigned long now = millis();

  static unsigned long rollHitSince = 0;
  if (midiFx.IsRollArmed()) {
    if (rollHit)
      rollHitSince = now; // refresh on each new hit
    const unsigned int mask = midiFx.GetRollInstMask();
    for (byte inst = 0; inst < NBR_INST; inst++) {
      if (!((mask >> inst) & 1))
        continue;
      const byte stepIdx = TriggerGate::kInstToStepIdx[inst];
      if (stepIdx >= NBR_STEP_BTN)
        continue;
      if (rollHitSince && (now - rollHitSince) < EXPANDER_ROLL_LED_HOLD)
        rollHitLeds |= VoiceSelection::kMuteLedsOrder[stepIdx];
    }
  }

  // Mute button LED: solid in mute mode, otherwise dimmed while any
  // instrument is muted (blinkVeryFast - at loop-rate toggling it reads as a
  // steady dim light, the same "dim" upstream v1.0.1 used; blinkTempo at 2 Hz
  // is a visible blink instead). While an FX gesture owns the panel in mute
  // mode (a held FX button or a latched per-inst mode) it blinks fast
  // instead: the effect is prioritary on screen and encoder, the mute mode
  // itself stays latched underneath. Outside mute mode the dim goes through
  // m_dimLedMask below, so the Timer1 ISR can keep flipping it while the
  // loop is stalled.
  const boolean fxOwnsPanel =
      midiFx.HeldFx() < FX_COUNT || midiFx.GetFxPerInstMode() != 0;
  if (voiceSelection.IsMuteLed()) {
    const byte muteLed = fxOwnsPanel ? voiceSelection.GetBlinkFast() : HIGH;
    m_configLed = (m_configLed & ~(1U << CFG_LED_MUTE)) |
                  ((unsigned int)muteLed << CFG_LED_MUTE);
  }

  // Dim mask (blinkVeryFast phase): every config-register bit that dims
  // rather than lights solid - the MUTE button outside mute mode while any
  // instrument is muted, and any per-instrument FX button whose effect is
  // armed on some instruments but is neither global (ALL) nor in its own
  // mode, i.e. left enabled after the instruments mode was exited. A held
  // button stays solid. This loop writes the current phase into those bits;
  // the Timer1 ISR flips exactly m_dimLedMask afterwards, so the dim stays
  // steady even when the loop stalls on an LCD repaint.
  unsigned int dimMask = 0;
  if (!voiceSelection.IsMuteLed() && voiceSelection.GetMuteMask())
    dimMask |= 1U << CFG_LED_MUTE;
  for (byte i = 0; i < FX_COUNT; i++) {
    const byte bit = kFxDefs[i].ledBit;
    if (bit == 0xFF || kFxDefs[i].mode == 0)
      continue; // no config-register LED / no per-instrument mode
    if (midiFx.GetInstMask(i) && !midiFx.GetGlobal(i) &&
        fxMode != kFxDefs[i].mode && !FxButtonHeld(i))
      dimMask |= 1U << bit;
  }
  m_dimLedMask = dimMask;
  m_configLed = (m_configLed & ~dimMask) |
                (voiceSelection.GetBlinkVeryFast() ? dimMask : 0U);

  // Which pad LEDs to show: the per-instrument FX mode owns them while it is
  // latched (the selected instrument's pad LED solid on top of the effect's
  // mask - no blinking in this mode), mute mode shows the active mute set
  // with a solo exclusion, and bank mode shows the gate set. Everything else
  // keeps the trigger/pad state.
  unsigned int displayStepLeds = m_stepLeds;
  const byte fxModeId = FxIdForMode(fxMode);

  if (fxMode != 0 && fxModeId < FX_COUNT) {
    // The armed-instrument mask LEDs always reflect the effect's per-instrument
    // mask, even when no instrument is currently selected as the param target.
    // Deselecting the last selected instrument (DeselectInst clears
    // m_fxPerInstSelectionActive) must not darken the other armed instruments'
    // LEDs - the effect is still applied to them, only the line-1 scope returns
    // to NONE.
    unsigned int fxMask = midiFx.GetInstMask(fxModeId);
    displayStepLeds = MuteLedsFromMask(fxMask);
    if (midiFx.GetFxPerInstSelectionActive()) {
      byte fxSelInst = midiFx.GetPerInstSel(fxModeId);
      // The selection is an instrument index, so it must go through the
      // instrument -> pad table before indexing the pad -> LED table; slot 0
      // (TRG) and the hat voice have no pad LED (sentinel NBR_STEP_BTN).
      if (fxSelInst != 255) {
        const byte stepIdx = TriggerGate::kInstToStepIdx[fxSelInst];
        if (stepIdx < NBR_STEP_BTN)
          displayStepLeds |= VoiceSelection::kMuteLedsOrder[stepIdx];
      }
    }
  } else if (voiceSelection.IsMuteLed()) {
    // In mute mode: show ActiveMute() (considers solo) like the main
    // sequencer. The soloed instrument's own LED is never enabled - it is the
    // one voice that is NOT muted, so it must stay dark.
    displayStepLeds = MuteLedsFromMask(voiceSelection.GetActiveMuteMask());
    if (voiceSelection.GetMutePending() && voiceSelection.GetBlinkFast())
      displayStepLeds ^= MuteLedsFromMask(voiceSelection.GetMutePending());
  } else if (voiceSelection.IsBankLed()) {
    // GATE mode is a trigger mode: the pad LEDs are momentary - lit while the
    // pad is held, off on release. The gate set itself stays a routing state
    // (which voices a note-off chops) but is deliberately NOT displayed here,
    // so a press can never leave a light on.
    for (byte a = 0; a < NBR_STEP_BTN; a++) {
      if (bitRead(inputs.m_inStepNow, a))
        displayStepLeds |= VoiceSelection::kMuteLedsOrder[a];
    }
    // The ~2 ms trigger pulse still lights the pad, so any fire - panel pad or
    // MIDI note - shows on the LED, like the GUIDE monitor.
    for (byte inst = 0; inst < NBR_INST; inst++) {
      if (!triggerGate.IsGated(inst))
        continue;
      const byte stepIdx = TriggerGate::kInstToStepIdx[inst];
      if (stepIdx < NBR_STEP_BTN)
        displayStepLeds |= VoiceSelection::kMuteLedsOrder[stepIdx];
    }
  }
  // TRIG-1's instrument button: the STOP/CONT LED mirrors what a pad LED shows
  // for the other instruments in each mode - solid while TRIG-1 is in the FX
  // mask (or is the selected parameter target) in a per-instrument mode, solid
  // while it is muted in mute mode, solid while it is gated in gate mode. It has
  // no pad LED (no trigger-lane bit), so this is its equivalent feedback, and
  // it is why the STOP button lights the moment a gesture touches it.
  {
    boolean trig1Led = FALSE;
    const byte trig1FxId = fxModeId;
    if (fxMode != 0 && trig1FxId < FX_COUNT) {
      trig1Led = InstIn(midiFx.GetInstMask(trig1FxId), TRIG_OUT);
      if (!trig1Led && midiFx.GetFxPerInstSelectionActive() &&
          midiFx.GetPerInstSel(trig1FxId) == TRIG_OUT)
        trig1Led = TRUE; // selected param target, like a selected pad
    } else if (voiceSelection.IsMuteLed()) {
      trig1Led = InstIn(voiceSelection.GetActiveMuteMask(), TRIG_OUT);
    } else if (voiceSelection.IsBankLed()) {
      // Momentary, like a pad: lit while STOP is held, off on release.
      trig1Led = inputs.m_stopBtn.pressed;
      // The trigger pulse flashes the STOP LED as well, like a pad LED.
      if (!trig1Led && triggerGate.IsGated(TRIG_OUT))
        trig1Led = TRUE;
    }
    if (trig1Led)
      m_menuLed |= (byte)(1 << MENU_LED_STOP);
  }

  // Muted-but-not-in-mute-mode deliberately shows no pad LEDs: only the mute
  // button LED is lit, dimmed. [B-02]

  // One write per loop: the four LED states above differ only in which pad
  // mask they show, so they no longer each repeat the same SPI call.
  m_displayStepLeds = displayStepLeds | rollHitLeds;
  hardware.SetDoutLed(m_displayStepLeds, m_configLed, m_menuLed);

  voiceSelection.UpdateLastStepLeds(m_stepLeds);
}

