#include "FxGestures.h"
#include "MidiFx.h"
#include "InputManager.h"
#include "Encoder.h"
#include "Display.h"
#include "HardwareIO.h"
#include "VoiceSelection.h"
#include "SequencerConfig.h"

FxGestures fxGestures;

// ============================================================================
// FxGestures: the FX gesture policy layer. InputManager::ScanPanel() only
// publishes raw panel edges; this class decides which gesture each edge is
// and drives the MidiFx gesture API. ExpanderLoop::Step() orchestrates the
// order: inputs.ScanPanel() -> fxGestures.Poll() -> inputs.PanelModes().
// ============================================================================

// --- Scatter gesture helpers (shared by the momentary and latched paths) ---
// Depth / type / fill are named and rendered by the kFxDefs descriptor table
// (Display::FxRender), so every scatter gesture prints the same full screen.

// SHUF held: step buttons toggle instruments in the scatter mask
void FxGestures::ScatterInstSelect() {
  if (!inputs.m_inStepPressed)
    return;
  for (byte a = 0; a < NBR_STEP_BTN; a++) {
    if (bitRead(inputs.m_inStepPressed, a)) {
      byte inst = hardware.m_padToInst[a];
      unsigned int mask = midiFx.GetScatterInstMask();
      InstToggle(mask, inst);
      midiFx.SetScatterInstMask(mask);
      display.FxShowScreenTxt("SCATTER", "MASK", display.FxInstLabel(inst),
                              InstIn(mask, inst) ? "ON" : "OFF");
      display.MsgLineArmFull(true);
      break;
    }
  }
}

// SHUF held: encoder press cycles depth/type/fill, encoder adjusts the
// selected parameter (all three are wired; fill 0 = unlimited)
void FxGestures::ScatterParamControl(boolean encFree) {
  byte param = midiFx.GetScatterParam();
  if (encFree && inputs.m_encBtn.justPressed) {
    param = (byte)((param + 1) % 3);
    midiFx.SetScatterParam(param);
    midiFx.Render(FX_SCAT);
  }
  if (encFree) {
    if (param == 0) {
      int newDepth = encoder.EncAdjust((int)midiFx.GetScatterDepth(), 1);
      newDepth = constrain(newDepth, 1, 10);
      if (newDepth != midiFx.GetScatterDepth()) {
        midiFx.SetScatterDepth((byte)newDepth);
        midiFx.Render(FX_SCAT);
      }
    } else if (param == 1) {
      int newType = encoder.EncAdjust((int)midiFx.GetScatterType(), 1);
      newType = constrain(newType, 1, 10);
      if (newType != midiFx.GetScatterType()) {
        midiFx.SetScatterType((byte)newType);
        midiFx.Render(FX_SCAT);
      }
    } else {
      int newFill = encoder.EncAdjust((int)midiFx.GetScatterFillBars(), 1);
      newFill = constrain(newFill, 0, 64);
      if (newFill != midiFx.GetScatterFillBars()) {
        midiFx.SetScatterFillBars((byte)newFill);
        midiFx.Render(FX_SCAT);
      }
    }
  }
}

// --- Hold gesture: global parameter adjust ----------------------------------
// Holding an FX button past MOMENTARY_TIME enables the effect when disabled
// (MidiFx::OnHold) and owns the encoder for this frame: a press cycles which
// parameter a turn adjusts (multi-param effects, same as per-inst mode), a
// turn adjusts the bound parameter for ALL instruments (scope "ALL") via the
// global-scope twin of AdjustBoundParam. The encOwner id gates both so
// exactly one effect consumes the encoder per frame - roll, scatter and a
// latched per-inst mode own it instead when active.
void FxGestures::HoldGesture(byte fxId, byte ownId, byte encOwner) {
  midiFx.OnHold(fxId);
  if (encOwner != ownId)
    return;
  if (inputs.m_encBtn.justPressed) {
    midiFx.CycleBoundParam(fxId);
    midiFx.Render(fxId);
    if (fxId == FX_PROB)
      display.MsgLineArmProb(true);
  }
  if (encoder.m_encStep) {
    midiFx.AdjustGlobalBoundParam(fxId, encoder.m_encStep);
    midiFx.Render(fxId);
    if (fxId == FX_PROB)
      display.MsgLineArmProb(true);
  }
}

// --- FX global enable -------------------------------------------------------
// The press-toggle path flips the global flag directly. The seeding that used
// to live in per-effect helper functions here moved into MidiFx, because the
// 300 ms hold-to-enable rule needs the identical OFF->ON seeding: a hold
// enables a disabled effect so the global-adjust gesture tunes a live effect,
// never a dead one. MidiFx::EnableGlobalIfDisabled() owns that logic now.

void FxGestures::Poll() {
  // No FX hold is active while the config menu owns the panel; the scan below
  // republishes the hold every frame while an FX button is held.
  midiFx.SetHeldFx(FX_COUNT);
  m_padsOwnedByFx = FALSE;
  m_fxOwnsPanel = FALSE;
  m_encOwner = 0;
  if (config.m_seq.configMode)
    return;

  // PLAY/START is the exit-all gesture outside the config menu (the menu owns
  // its own PLAY in SequencerConfig::SeqConfigurationExpander): leave every
  // panel mode and land on the idle screen on this loop. Checked before the
  // patch-mode branch below so PLAY also exits patch save/recall.
  if (inputs.m_playBtn.justPressed) {
    midiFx.ExitAllToIdle();
    return;
  }

  // Track LAST_STEP button (hardware.m_dinSr[2] bit 6 = BTN_LASTSTEP)
  const boolean lastStepNow = inputs.m_lastStepNow;
  if (lastStepNow && !voiceSelection.IsLastStepHeld()) {
    voiceSelection.SetLastStepHeld(TRUE);
    // Show the roll screen on press even when no instrument is armed yet,
    // like scatter/stutter do (the arm block below refreshes it on toggle).
    midiFx.Render(FX_ROLL);
    display.MsgLineArmFull(true);
  } else if (!lastStepNow && voiceSelection.IsLastStepHeld()) {
    voiceSelection.SetLastStepHeld(FALSE);
    // Restore mute for all instruments whose mute was lifted for roll
    for (byte inst = 0; inst < NBR_INST; inst++) {
      if (InstIn(m_rollUnmutedInstMask, inst)) {
        voiceSelection.SetMute(inst, TRUE);
      }
    }
    m_rollUnmutedInstMask = 0;
    midiFx.DisarmRoll();
  }

  // [GAP-13] Step button click disarms a rolled instrument's roll.
  // Not when LAST_STEP is held: the roll arm block below toggles arming.
  if (!voiceSelection.IsLastStepHeld() && inputs.m_inStepPressed && midiFx.IsRollArmed()) {
    for (byte a = 0; a < NBR_STEP_BTN; a++) {
      if (bitRead(inputs.m_inStepPressed, a)) {
        byte inst = hardware.m_padToInst[a];
        if (midiFx.IsRollInstArmed(inst)) {
          // Restore the mute that was lifted for this roll, if we lifted it.
          if (InstIn(m_rollUnmutedInstMask, inst)) {
            voiceSelection.SetMute(inst, TRUE);
            InstRemove(m_rollUnmutedInstMask, inst);
          }
          midiFx.DisarmRollInst(inst);
          // Like scatter, roll renders straight through the descriptor
          // screen: line 0 keeps ROLL + scope, line 1 the rate.
          midiFx.Render(FX_ROLL);
          display.MsgLineArmFull(true);
          break;
        }
      }
    }
  }

  // Patch save/recall owns the panel: encoder turns the slot, encoder press
  // saves/loads, DIR again leaves. All normal FX gestures are suppressed.
  if (midiFx.IsPatchMode()) {
    m_fxOwnsPanel = TRUE;
    if (inputs.m_dirBtn.justPressed) {
      midiFx.ExitPatchMode();
      return;
    }
    if (encoder.m_encStep)
      midiFx.PatchEncoderTurn(encoder.m_encStep);
    if (inputs.m_encBtn.justPressed)
      midiFx.PatchEncoderPress();
    return;
  }

  // Encoder ownership: roll gesture > latched per-instrument mode > held FX
  // button (global adjust). Per-instrument mode takes priority over holds so
  // that encoder turns in per-inst mode always adjust the selected instrument,
  // not the global value. A hold only owns the encoder when NO per-inst mode
  // is active.
  byte encOwner = 0;
  byte heldFx = FX_COUNT;
  if (voiceSelection.IsLastStepHeld()) {
    encOwner = ENC_OWN_ROLL;
    heldFx = FX_ROLL;
  } else if (midiFx.GetFxPerInstMode()) {
    encOwner = (byte)(ENC_OWN_MODE + midiFx.GetFxPerInstMode());
    heldFx = midiFx.CurrentPerInstFx();
  } else if (BtnHeldFor(&inputs.m_trkBtn, MOMENTARY_TIME)) {
    encOwner = ENC_OWN_HOLD_PROB;
    heldFx = FX_PROB;
  } else if (BtnHeldFor(&inputs.m_backBtn, MOMENTARY_TIME)) {
    encOwner = ENC_OWN_HOLD_HUMI;
    heldFx = FX_HUMI;
  } else if (BtnHeldFor(&inputs.m_numBtn, MOMENTARY_TIME)) {
    encOwner = ENC_OWN_HOLD_ECHO;
    heldFx = FX_ECHO;
  } else if (BtnHeldFor(&inputs.m_fwdBtn, MOMENTARY_TIME)) {
    encOwner = ENC_OWN_HOLD_DIV;
    heldFx = FX_DIV;
  } else if (BtnHeldFor(&inputs.m_shufBtn, MOMENTARY_TIME)) {
    encOwner = ENC_OWN_HOLD_SCAT;
    heldFx = FX_SCAT;
  } else if (BtnHeldFor(&inputs.m_ptrnBtn, MOMENTARY_TIME)) {
    encOwner = ENC_OWN_HOLD_VELR;
    heldFx = FX_VELR;
  } else if (BtnHeldFor(&inputs.m_instBtnExpander, MOMENTARY_TIME)) {
    encOwner = ENC_OWN_HOLD_STUT;
    heldFx = FX_STUT;
  } else if (BtnHeldFor(&inputs.m_tapBtn, MOMENTARY_TIME)) {
    encOwner = ENC_OWN_HOLD_FLAM;
    heldFx = FX_FLAM;
  }
  midiFx.SetHeldFx(heldFx);
  m_encOwner = encOwner;

  // DIR (load) / SHIFT+DIR (save): enter patch save/recall mode. Effects are
  // prioritary - if an FX hold, per-instrument mode or roll owns the panel,
  // DIR is ignored and the effect keeps the encoder/display.
  if (!config.m_seq.configMode && inputs.m_dirBtn.justPressed && encOwner == 0 &&
      !midiFx.GetFxPerInstMode() && !voiceSelection.IsLastStepHeld())
    midiFx.EnterPatchMode(inputs.m_shiftBtn != 0);

  // Pad ownership while in mute mode: a latched per-inst FX mode, a held
  // LAST_STEP (roll arm) or a held SHUF (scatter mask) are effect parameter
  // gestures and take the pads over from mute mode. The mute mode itself is
  // only suspended, never exited - the mute mask stays latched underneath.
  m_padsOwnedByFx =
      midiFx.GetFxPerInstMode() != 0 || voiceSelection.IsLastStepHeld() ||
      BtnHeldFor(&inputs.m_shufBtn, MOMENTARY_TIME);

  // FX effect buttons (all scanned in ScanPanel): the six per-effect press
  // gestures, one justPressed edge each, driven by kFxDefs. Delegate to
  // MidiFx for gesture handling: a plain press arms
  // the per-instrument mode toggle, a SHIFT press arms the global (ALL
  // instruments) toggle. The edge gate is what makes one press arm one
  // gesture: without it every handler runs every frame and the last one in
  // the list wins.
  if (inputs.m_trkBtn.justPressed)
    midiFx.OnButtonPress(FX_PROB, inputs.m_shiftBtn);
  if (inputs.m_backBtn.justPressed)
    midiFx.OnButtonPress(FX_HUMI, inputs.m_shiftBtn);
  if (inputs.m_numBtn.justPressed)
    midiFx.OnButtonPress(FX_ECHO, inputs.m_shiftBtn);
  if (inputs.m_fwdBtn.justPressed)
    midiFx.OnButtonPress(FX_DIV, inputs.m_shiftBtn);
  if (inputs.m_ptrnBtn.justPressed)
    midiFx.OnButtonPress(FX_VELR, inputs.m_shiftBtn);
  if (inputs.m_tapBtn.justPressed)
    midiFx.OnButtonPress(FX_FLAM, inputs.m_shiftBtn);

  // Button releases
  if (inputs.m_trkBtn.justRelease) {
      midiFx.OnButtonRelease(FX_PROB, millis() - inputs.m_trkBtn.curTime);
  }
  if (inputs.m_backBtn.justRelease) {
      midiFx.OnButtonRelease(FX_HUMI, millis() - inputs.m_backBtn.curTime);
  }
  if (inputs.m_numBtn.justRelease) {
      midiFx.OnButtonRelease(FX_ECHO, millis() - inputs.m_numBtn.curTime);
  }
  if (inputs.m_fwdBtn.justRelease) {
      midiFx.OnButtonRelease(FX_DIV, millis() - inputs.m_fwdBtn.curTime);
  }
  if (inputs.m_ptrnBtn.justRelease) {
      midiFx.OnButtonRelease(FX_VELR, millis() - inputs.m_ptrnBtn.curTime);
  }
  if (inputs.m_tapBtn.justRelease) {
      midiFx.OnButtonRelease(FX_FLAM, millis() - inputs.m_tapBtn.curTime);
  }
  if (inputs.m_shufBtn.justRelease) {
      midiFx.OnButtonRelease(FX_SCAT, millis() - inputs.m_shufBtn.curTime);
  }


  // Per-instrument mode pad/encoder handling
  if (midiFx.GetFxPerInstMode()) {
      byte fxId = midiFx.CurrentPerInstFx();
      if (fxId < FX_COUNT) {
          // Pad press: toggle mask bit for that instrument. Yields to roll
          // arming while LAST_STEP is held - the pads belong to roll then.
          if (inputs.m_inStepPressed && !inputs.m_shiftBtn && !voiceSelection.IsLastStepHeld()) {
              for (byte a = 0; a < NBR_STEP_BTN; a++) {
                  if (bitRead(inputs.m_inStepPressed, a)) {
                      byte inst = hardware.m_padToInst[a];
                      if (fxId == FX_FLAM && !InstFlamCapable(inst)) {
                          midiFx.Render(fxId);
                          break;
                      }
                      midiFx.OnPadPress(fxId, inst, false);
                      break;
                  }
              }
          }
          // SHIFT + pad: set as param target. Yields to roll arming while
          // LAST_STEP is held.
          if (inputs.m_inStepPressed && inputs.m_shiftBtn && !voiceSelection.IsLastStepHeld()) {
              for (byte a = 0; a < NBR_STEP_BTN; a++) {
                  if (bitRead(inputs.m_inStepPressed, a)) {
                      byte inst = hardware.m_padToInst[a];
                      if (fxId == FX_FLAM && !InstFlamCapable(inst)) {
                          midiFx.Render(fxId);
                          break;
                      }
                      midiFx.OnPadPress(fxId, inst, true);
                      break;
                  }
              }
          }
          // STOP/CONT is TRIG-1's instrument button. TRIG-1 has no pad (its
          // output is PORTA bit 2, not a trigger-lane LED), so in a
          // per-instrument mode this button stands in for the pad a drum
          // would use and gets exactly the same two gestures: a plain press
          // toggles TRIG-1's mask bit for this effect, SHIFT+press sets it as
          // the parameter target. Flam keeps its pad rule - not flam-capable,
          // so the press only re-renders. Yields to roll arming while
          // LAST_STEP is held.
          if (inputs.m_stopBtn.justPressed && !voiceSelection.IsLastStepHeld()) {
            if (fxId == FX_FLAM && !InstFlamCapable(TRIG_OUT)) {
              midiFx.Render(fxId);
            } else {
              midiFx.OnPadPress(fxId, TRIG_OUT, inputs.m_shiftBtn != 0);
            }
          }
          // Encoder press
          if (inputs.m_encBtn.justPressed &&
              encOwner == (byte)(ENC_OWN_MODE + midiFx.GetFxPerInstMode())) {
              if (inputs.m_shiftBtn) {
                  midiFx.OnEncoderPress(fxId, true);
              } else {
                  midiFx.OnEncoderPress(fxId, false);
              }
          }
          // Encoder turn: yields to roll when LAST_STEP is held, roll owns
          // the encoder-turn-for-rate then (rate adjust block below).
          if (encoder.m_encStep && !voiceSelection.IsLastStepHeld() &&
              encOwner == (byte)(ENC_OWN_MODE + midiFx.GetFxPerInstMode())) {
              midiFx.OnEncoderTurn(fxId, encoder.m_encStep);
          }
      }
  }


  // Hold gesture: enable-if-disabled plus global parameter adjust, one
  // effect button at a time. encOwner says which hold owns the encoder
  // this frame.
  if (BtnHeldFor(&inputs.m_trkBtn, MOMENTARY_TIME))
    HoldGesture(FX_PROB, ENC_OWN_HOLD_PROB, encOwner);
  if (BtnHeldFor(&inputs.m_backBtn, MOMENTARY_TIME))
    HoldGesture(FX_HUMI, ENC_OWN_HOLD_HUMI, encOwner);
  if (BtnHeldFor(&inputs.m_numBtn, MOMENTARY_TIME))
    HoldGesture(FX_ECHO, ENC_OWN_HOLD_ECHO, encOwner);
  if (BtnHeldFor(&inputs.m_fwdBtn, MOMENTARY_TIME))
    HoldGesture(FX_DIV, ENC_OWN_HOLD_DIV, encOwner);
  if (BtnHeldFor(&inputs.m_ptrnBtn, MOMENTARY_TIME))
    HoldGesture(FX_VELR, ENC_OWN_HOLD_VELR, encOwner);
  if (BtnHeldFor(&inputs.m_tapBtn, MOMENTARY_TIME))
    HoldGesture(FX_FLAM, ENC_OWN_HOLD_FLAM, encOwner);
  if (BtnHeldFor(&inputs.m_instBtnExpander, MOMENTARY_TIME))
    HoldGesture(FX_STUT, ENC_OWN_HOLD_STUT, encOwner);

  // SHUF -> Scatter: momentary hold = active; SHIFT+SHUF toggles latch.
  // Momentary semantics are unchanged (holding activates, releasing stops
  // it) - only the display follows the shared two-line layout.
  // The latch toggle sits outside BtnHeldFor: justPressed is only HIGH on
  // the press-edge iteration, where the elapsed time is still ~0, so inside
  // a >300ms hold gate the latch toggle could never fire.
  if (inputs.m_shiftBtn && inputs.m_shufBtn.justPressed) {
    if (!midiFx.IsScatterLatched()) {
      midiFx.SetScatterLatched(TRUE);
      midiFx.SetScatterInstMask(0xFFFF);
      midiFx.ResetScatterFirstCycle();
      display.FxShowScreenTxt("SCATTER", "MODE", "ALL", "LATCH");
      display.MsgLineArmFull(true);
    } else {
      midiFx.SetScatterLatched(FALSE);
      midiFx.SetScatterInstMask(0);
      midiFx.ResetScatterFirstCycle();
      display.FxShowScreenTxt("SCATTER", "MODE", "ALL", "OFF");
      display.MsgLineArmFull(true);
    }
  }
  if (BtnHeldFor(&inputs.m_shufBtn, MOMENTARY_TIME)) {
    if (!midiFx.IsScatterLatched()) {
      // momentary: active while held
      display.MsgLineArmFull(true);
      if (!midiFx.IsScatterActive()) {
        midiFx.SetScatterInstMask(0xFFFF);
        midiFx.ResetScatterFirstCycle();
        midiFx.Render(FX_SCAT);
        display.MsgLineArmFull(true);
      }
      ScatterInstSelect();
      ScatterParamControl(encOwner == ENC_OWN_HOLD_SCAT);
    } else {
      // latched: allow depth/type/fill adjust via encoder too
      display.MsgLineArmFull(true);
      ScatterInstSelect();
      ScatterParamControl(encOwner == ENC_OWN_HOLD_SCAT);
    }
  }
  // Releasing SHUF only stops a momentary scatter: a latched scatter stays
  // active, so holding/releasing SHUF can never disable it.
  if (inputs.m_shufBtn.justRelease) {
    if (midiFx.IsScatterLatched()) {
      // latched: stay active, refresh display
      display.FxShowScreenTxt("SCATTER", "MODE", "ALL", "LATCH");
      display.MsgLineArmFull(true);
    } else if (midiFx.IsScatterActive()) {
      midiFx.SetScatterInstMask(0);
      midiFx.Render(FX_SCAT);
      display.MsgLineArmFull(true);
    }
  }

  // [F33] LAST_STEP + instruments -> arm MIDI clock-synced roll (multi-inst)
  // Roll is prioritary over a latched per-instrument FX mode: while
  // LAST_STEP is held the pads arm roll for the pressed instrument instead
  // of toggling that instrument's mask in the per-instrument mode.
  if (voiceSelection.IsLastStepHeld() && inputs.m_inStepPressed &&
      !voiceSelection.IsBankLed()) {
    boolean anyChanged = FALSE;
    for (byte a = 0; a < NBR_STEP_BTN; a++) {
      if (bitRead(inputs.m_inStepPressed, a)) {
        byte inst = hardware.m_padToInst[a];
        if (midiFx.IsRollInstArmed(inst)) {
          // Disarm this instrument: toggle roll off
          midiFx.DisarmRollInst(inst);
          // Restore the mute that was lifted for this roll
          if (InstIn(m_rollUnmutedInstMask, inst)) {
            voiceSelection.SetMute(inst, TRUE);
            InstRemove(m_rollUnmutedInstMask, inst);
          }
        } else {
          // Arm this instrument: lift mute if muted (so roll is audible)
          if (voiceSelection.IsMuted(inst)) {
            voiceSelection.SetMute(inst, FALSE);
            InstAdd(m_rollUnmutedInstMask, inst);
          }
          midiFx.ArmRoll(inst, midiFx.GetRollRate(), MAX_VEL);
        }
        anyChanged = TRUE;
      }
    }
    if (anyChanged) {
      midiFx.Render(FX_ROLL);
      display.MsgLineArmFull(true);
    }
  }

  // [F33] LAST_STEP + encoder -> adjust roll rate
  // Roll owns the encoder-turn-for-rate while LAST_STEP is held, even if a
  // per-instrument FX mode is latched.
  if (voiceSelection.IsLastStepHeld() && !voiceSelection.IsBankLed()) {
    if (encOwner == ENC_OWN_ROLL) {
      int newRate = encoder.EncAdjust((int)midiFx.GetRollRate(), 1);
      newRate = constrain(newRate, ROLL_OFF, ROLL_MAX);
      if (newRate != midiFx.GetRollRate()) {
        midiFx.SetRollRate((byte)newRate);
        midiFx.Render(FX_ROLL);
        display.MsgLineArmFull(true);
      }
    }
  }

}
