#include "MidiFx.h"
#include "types.h"
#include <Arduino.h>
#include <MIDI.h>
#include "Display.h"
#include "InputManager.h"
#include "LedManager.h"
#include "VoiceSelection.h"
#include "Encoder.h"
#include "SequencerConfig.h"
#include "TriggerGate.h"
#include "HardwareIO.h"
#include "Storage.h"

MidiFx midiFx;

// ============================================================================
// MidiFx (thin UI layer): panel gestures, parameter screens, LEDs, patch
// save/recall, idle galaxy, MIDI drain. State + DSP live in the FxEngine base.
// ============================================================================

// ============================================================================
// Event loop (was MidiFx::ExpanderStep)
// ============================================================================

// Drain the whole RX ring, not a fixed number of messages: any byte left in
// the ring waits until the next drain before its callback runs, which is
// exactly the input latency the expander must not add on top of the master's
// own clock jitter. Clock/note callbacks fire from inside MIDI.read(), so
// roll, scatter, stutter and incoming notes are all serviced here, immediately.
// No guard cap: MIDI is bursty, not endless, and the 128-byte ring (kept at
// 128 on purpose - see platformio.ini) is emptied long before it can fill, so
// the vendored parser's flush-the-ring panic branch stays unreachable.
// Every drain is followed by a ProcessQueue() (see ExpanderStep): the drain
// itself must stay byte-cheap - parse and queue, fire later - so a clock byte
// is never stuck behind a note's DAC/strobe/DOUT/TX fire path (~40 us each).
void MidiFx::DrainMidi() {
  while (USE_SERIAL_PORT.available()) {
    MIDI.read();
  }
}

void MidiFx::ResetAll() {
  // Per-instrument values.
  DefaultProbValues();
  DefaultHumanizeValues();
  DefaultEchoValues();
  DefaultDivideValues();
  DefaultVelRampValues();
  DefaultFlamValues();

  // Activation: every effect off, every instrument mask cleared, every
  // selection back to the first slot.
  m_fx.prob.global = FALSE;
  m_fx.prob.instMask = 0;
  m_fx.prob.perInstSel = 0;
  m_fx.humi.global = FALSE;
  m_fx.humi.instMask = 0;
  m_fx.humi.perInstSel = 0;
  m_fx.echo.global = FALSE;
  m_fx.echo.instMask = 0;
  m_fx.echo.perInstSel = 0;
  m_fx.divide.global = FALSE;
  m_fx.divide.instMask = 0;
  m_fx.divide.perInstSel = 0;
  m_fx.velramp.global = FALSE;
  m_fx.velramp.instMask = 0;
  m_fx.velramp.perInstSel = 0;
  m_fx.flam.global = FALSE;
  m_fx.flam.instMask = 0;
  m_fx.flam.perInstSel = 0;

  // Which parameter of a multi-parameter effect the encoder is bound to.
  m_fx.humi.boundParam = 0;
  m_fx.echo.boundParam = 0;
  m_fx.flam.boundParam = 0;
  m_fx.stutter.boundParam = 0;
  m_fx.scatter.boundParam = 0;

  // Per-instrument mode: none, no instrument picked yet.
  m_fxPerInstMode = 0;
  m_fxPerInstSelectionActive = FALSE;
  m_heldFx = FX_COUNT;

  // Patch save/recall: no slot selected, no status yet.
  m_patchMode = FALSE;
  m_patchSaveMode = FALSE;
  m_patchSlot = 0;
  m_patchStatus = MSG_NONE;
  m_patchStatusMs = 0;

  // MIDI clock phase (transport state, reset with the engine in tests).
  m_fx.clockPulses = 0;

  // Scatter, stutter and roll.
  m_fx.scatter.depth = 1;
  m_fx.scatter.type = 1;
  m_fx.scatter.latched = FALSE;
  m_fx.scatter.firstCycleSkipped = FALSE;
  m_fx.scatter.fillBars = 0;
  m_fx.scatter.instMask = 0;
  m_fx.scatter.activationPulse = 0;
  m_fx.scatter.fillStartBar = 0;
  m_fx.scatter.wasActive = FALSE;
  m_fx.scatter.firedCount = 0;
  m_fx.scatter.ringHead = 0;
  m_fx.scatter.ringCount = 0;
  m_fx.stutter.active = FALSE;
  m_fx.stutter.rate = 1;
  m_fx.stutter.velDrop = 10;
  m_fx.stutter.hit = 0;
  m_fx.roll.armed = FALSE;
  m_fx.roll.instMask = 0;
  m_fx.roll.vel = 100;
  m_fx.roll.rate = 7;
  m_fx.roll.noteOnMask = 0;
  m_fx.roll.hitFlag = FALSE;

  // Bookkeeping.
  for (byte i = 0; i < 16; i++)
    m_fx.divide.counterByInst[i] = 0;
  m_fx.lastInst = 255;
  m_fx.lastVel = 0;
  m_fx.lastMidiNote = 0;
  m_fx.queueCount = 0;
}

void MidiFx::EnterPerInstMode(byte fxId) {
  if (fxId >= FX_COUNT)
    return;
  m_fxPerInstMode = kFxDefs[fxId].mode;
  m_fxPerInstSelectionActive = FALSE;
  // LED bookkeeping merged from the old FxUi wrapper: entering a latched
  // per-instrument mode hides the trig/bank LEDs. Mute mode is NOT cleared:
  // an FX gesture in mute mode only suspends it (the effect is prioritary on
  // screen/encoder/pads), the mute latch stays underneath and resumes when
  // the mode exits - MUTE press remains the way to leave mute mode.
  m_voiceSelection->SetShowTrigLeds(FALSE);
  m_voiceSelection->SetBankLed(FALSE);
}

void MidiFx::ExitPerInstMode() {
  m_fxPerInstMode = 0;
  m_fxPerInstSelectionActive = FALSE;
  // LED bookkeeping merged from the old FxUi wrapper.
  m_leds->m_stepLeds = 0;
  m_display->MsgLineClear();
  m_display->SetNeedLcdUpdate(true);
}

void MidiFx::SelectInst(byte fxId, byte inst) {
  if (inst >= NBR_INST)
    inst = 0;
  m_fxPerInstSelectionActive = TRUE;
  switch (fxId) {
  case FX_PROB:
    m_fx.prob.perInstSel = inst;
    break;
  case FX_HUMI:
    m_fx.humi.perInstSel = inst;
    break;
  case FX_ECHO:
    m_fx.echo.perInstSel = inst;
    break;
  case FX_DIV:
    m_fx.divide.perInstSel = inst;
    break;
  case FX_VELR:
    m_fx.velramp.perInstSel = inst;
    break;
  case FX_FLAM:
    m_fx.flam.perInstSel = inst;
    break;
  default:
    break;
  }
}

// Clear the per-instrument param target: scope returns to NONE, line 1 stops
// showing a single instrument's value, and all instrument step LEDs are
// disabled. SHIFT+pad on an already-selected instrument uses this to deselect
// without touching its mask bit.
void MidiFx::DeselectInst(byte fxId) {
  (void)fxId;
  m_fxPerInstSelectionActive = FALSE;
  // No instrument is selected anymore: clear every step LED so no instrument
  // pad is lit while the scope is NONE. Mirrors ExitPerInstMode().
  m_leds->m_stepLeds = 0;
}

byte MidiFx::GetSelectedInst(byte fxId) const {
  return (m_fxPerInstMode && m_fxPerInstSelectionActive) ? GetPerInstSel(fxId) : 0;
}

void MidiFx::SetSelectedInst(byte fxId, byte v) {
  if (v >= NBR_INST) v = 0;
  SetPerInstSel(fxId, v);
  m_fxPerInstSelectionActive = TRUE;
}

// ============================================================================
// UI: gestures, rendering, LEDs (was FxUi.cpp)
// ============================================================================

// Widest decimal int plus its terminator. itoa() writes into a caller-owned
// buffer, and the buffers below used to be six bytes - enough for a 16-bit
// AVR int's largest positive value but not for a negative one, and not for a
// 32-bit host int at all ("-2147483648" plus a terminator is twelve bytes).
#define FX_NUM_BUF 12

// Param names avoid the global instance names (display/inputs/leds/encoder/
// config) - shadowing them trips -Wshadow and reads ambiguously at call sites.
void MidiFx::Init(Display *dpy, InputManager *in, LedManager *ledMgr,
                  VoiceSelection *voiceSel, Encoder *enc, SequencerConfig *cfg) {
  m_display = dpy;
  m_inputs = in;
  m_leds = ledMgr;
  m_voiceSelection = voiceSel;
  m_encoder = enc;
  m_config = cfg;
}

// --- FX Gesture Handling ---

void MidiFx::OnButtonPress(byte fxId, boolean shiftHeld) {
  if (shiftHeld) {
    // SHIFT + button: arm this effect's release toggle. Released within
    // MOMENTARY_TIME it switches the effect on/off for ALL instruments (the
    // global flag); a longer hold runs the hold gesture instead and the
    // release then does nothing.
    m_fxTapPending |= kFxDefs[fxId].button;
  } else {
    // Plain press arms the per-instrument ("instruments") mode toggle,
    // consumed on release: enter the mode, or exit it when latched.
    m_fxModeTapPending |= kFxDefs[fxId].button;
  }
}

void MidiFx::OnButtonRelease(byte fxId, unsigned long holdMs) {
  const byte tapBit = kFxDefs[fxId].button;
  if ((m_fxTapPending & tapBit) && holdMs <= MOMENTARY_TIME) {
    // SHIFT tap: toggle the effect for ALL instruments via the global flag.
    SetGlobal(fxId, !GetGlobal(fxId));
    Render(fxId);
    m_display->MsgLineArmFull(true);
    if (fxId == FX_PROB)
      m_display->MsgLineArmProb(true);
  }
  if ((m_fxModeTapPending & tapBit) && holdMs <= MOMENTARY_TIME) {
    if (GetFxPerInstMode() == kFxDefs[fxId].mode) {
      // Quit per-instrument mode only
      ExitPerInstMode();
      m_display->FxShowScreenTxt(kFxDefs[fxId].name, "MODE", "ALL", "OFF");
      m_display->MsgLineArmFull(true);
      if (fxId == FX_PROB)
        m_display->MsgLineArmProb(true);
    } else {
      // Enter the per-instrument mode for this effect. Leave a latched mode
      // first: the step LEDs, the message line and the LCD flag belong to the
      // mode being left, and a stale step-LED mask would survive into the
      // new one.
      if (GetFxPerInstMode() != 0)
        m_inputs->QuitFxPerInstMode();
      EnterPerInstMode(fxId);
      Render(fxId);
      m_display->MsgLineArmFull(true);
      if (fxId == FX_PROB)
        m_display->MsgLineArmProb(true);
    }
  }
  m_fxTapPending = (byte)(m_fxTapPending & ~tapBit);
  m_fxModeTapPending = (byte)(m_fxModeTapPending & ~tapBit);
}

void MidiFx::OnPadPress(byte fxId, byte inst, boolean shiftHeld) {
  if (GetFxPerInstMode() != kFxDefs[fxId].mode)
    return;

  m_display->MsgLineArmFull(true);
  if (fxId == FX_PROB)
    m_display->MsgLineArmProb(true);

  if (fxId == FX_FLAM && !InstFlamCapable(inst)) {
    Render(fxId);
    return;
  }

  if (shiftHeld) {
    // SHIFT + pad: set as param target and print current field. Re-pressing
    // the already-selected instrument deselects it (scope returns to ALL) so
    // an instrument can be unselected without leaving per-instrument mode.
    if (m_fxPerInstSelectionActive && GetSelectedInst(fxId) == inst)
      DeselectInst(fxId);
    else
      SelectInst(fxId, inst);
    Render(fxId);
  } else {
    // Pad press: toggle the mask bit for that instrument, and let the
    // selection follow the mask - arming an instrument makes it the param
    // target, removing the selected instrument deselects it (scope back to
    // ALL). Without the deselect arm a plain re-press toggled the mask off
    // but kept the instrument selected (scope label + pad LED stuck on).
    if (ToggleInstMask(fxId, inst))
      SelectInst(fxId, inst);
    else if (m_fxPerInstSelectionActive && GetSelectedInst(fxId) == inst)
      DeselectInst(fxId);
    Render(fxId);
  }
}

void MidiFx::OnEncoderTurn(byte fxId, int delta) {
  if (GetFxPerInstMode() == kFxDefs[fxId].mode) {
    // Per-instrument mode: with a selected instrument the turn adjusts that
    // instrument's bound value alone; with scope ALL (no selection) it
    // writes every instrument, like the hold gesture - AdjustBoundParam
    // alone would keep editing the stale selection after a deselect.
    if (m_fxPerInstSelectionActive)
      AdjustBoundParam(fxId, delta);
    else
      AdjustGlobalBoundParam(fxId, delta);
    Render(fxId);
    if (fxId == FX_PROB)
      m_display->MsgLineArmProb(true);
  }
}

void MidiFx::OnEncoderPress(byte fxId, boolean shiftHeld) {
  if (GetFxPerInstMode() != kFxDefs[fxId].mode)
    return;

  if (shiftHeld) {
    // SHIFT + encoder press: unselect the selected instrument, clear its mask,
    // scope back to NONE, all instrument LEDs off.
    ClearInstMask(fxId);
    DeselectInst(fxId);
    Render(fxId);
    m_display->MsgLineArmFull(true);
    if (fxId == FX_PROB)
      m_display->MsgLineArmProb(true);
  } else {
    // Encoder press cycles the bound parameter
    CycleBoundParam(fxId);
    Render(fxId);
  }
}

void MidiFx::SetHeldFx(byte fxId) {
  if (fxId != m_heldFx && m_display)
    m_display->SetNeedLcdUpdate(true);
  m_heldFx = fxId;
}

void MidiFx::OnHold(byte fxId) {
  if (!GetGlobal(fxId)) {
    EnableGlobalIfDisabled(fxId);
    Render(fxId);
  }
  m_display->MsgLineArmFull(true);
  if (fxId == FX_PROB)
    m_display->MsgLineArmProb(true);
}

// --- Patch save/recall -------------------------------------------------------
// DIR (load) / SHIFT+DIR (save): encoder selects the slot, encoder press
// performs the operation, DIR again leaves patch mode. A status confirmation
// ("SAVED"/"LOADED"/"EMPTY"/"FAILED") stays on line 1 for ~1 s.

void MidiFx::EnterPatchMode(boolean saveMode) {
  m_patchSaveMode = saveMode;
  m_patchMode = TRUE;
  m_patchSlot = 0;
  m_patchStatus = MSG_NONE;
  m_patchStatusMs = 0;
  m_heldFx = FX_COUNT;
  m_display->SetNeedLcdUpdate(true);
}

void MidiFx::ExitPatchMode() {
  m_patchMode = FALSE;
  m_patchSaveMode = FALSE;
  m_patchSlot = 0;
  m_patchStatus = MSG_NONE;
  m_patchStatusMs = 0;
  m_heldFx = FX_COUNT;
  m_display->SetNeedLcdUpdate(true);
}

// PLAY/START "exit all": leave every panel mode and prime the idle timer so
// GalaxyTick() — which LcdUpdate() runs before the render gate, later this same
// loop — flips m_idleActive on the press loop itself. PLAY is absent from the
// GalaxyTick() veto, so the held button does not block the takeover. Modes
// only: effect activations (global flags, per-inst masks, scatter latch,
// stutter, roll arm) and their values are untouched, and the mute/gate masks
// stay latched exactly like a MUTE-button exit (the dim LED keeps blinking).
void MidiFx::ExitAllToIdle() {
  ExitPerInstMode();
  ExitPatchMode();
  m_fxTapPending = 0;
  m_fxModeTapPending = 0;
  SetHeldFx(FX_COUNT);
  if (m_voiceSelection) {
    m_voiceSelection->SetMuteLed(FALSE);
    m_voiceSelection->SetBankLed(FALSE);
    // A physically held LAST_STEP re-latches on the next FxGestures::Poll()
    // frame; this only clears the flag when it is not held.
    m_voiceSelection->SetLastStepHeld(FALSE);
  }
  if (m_inputs) {
    // Latched SHIFT/INST veto the idle countdown in GalaxyTick(); clear them
    // so nothing latched keeps the idle screen out after the exit.
    m_inputs->m_instLatchBtn.latched = FALSE;
    m_inputs->m_shiftLatchBtn.latched = FALSE;
  }
  if (m_leds)
    m_leds->m_stepLeds = 0;
  if (m_display) {
    m_display->MsgLineClear();
    m_display->SetNeedLcdUpdate(true);
  }
  m_idleSince = millis() - IDLE_DELAY_MS - 1;
}

void MidiFx::PatchEncoderTurn(int delta) {
  if (delta > 0)
    m_patchSlot = (byte)((m_patchSlot + 1) % NBR_PATCH_SLOTS);
  else if (delta < 0)
    m_patchSlot = (byte)((m_patchSlot + NBR_PATCH_SLOTS - 1) % NBR_PATCH_SLOTS);
  m_patchStatus = MSG_NONE; // status clears when the user moves the slot
  m_patchStatusMs = 0;
  m_display->SetNeedLcdUpdate(true);
}

void MidiFx::PatchEncoderPress() {
  boolean ok = m_patchSaveMode ? SavePatch(m_patchSlot) : LoadPatch(m_patchSlot);
  m_patchStatus = ok ? (m_patchSaveMode ? MSG_PATCH_SAVED : MSG_PATCH_LOADED)
                     : MSG_PATCH_FAILED;
  m_patchStatusMs = millis();
  m_display->SetNeedLcdUpdate(true);
}

boolean MidiFx::SavePatch(byte slot) {
  if (slot >= NBR_PATCH_SLOTS)
    return FALSE;
  const unsigned long slotBase =
      OFFSET_PATCH_BASE + (unsigned long)slot * PATCH_PAGES_PER_SLOT *
                              EEP_PAGE_SIZE;

  // --- Page 0: metadata -----------------------------------------------------
  byte page0[EEP_PAGE_SIZE];
  for (byte i = 0; i < EEP_PAGE_SIZE; i++)
    page0[i] = 0xFF;

  page0[0] = PATCH_MAGIC;

  // Byte 1: global flags.
  byte flags = 0;
  if (GetGlobal(FX_PROB))    bitSet(flags, 0);
  if (GetGlobal(FX_HUMI))    bitSet(flags, 1);
  if (GetGlobal(FX_ECHO))    bitSet(flags, 2);
  if (GetGlobal(FX_DIV))     bitSet(flags, 3);
  if (GetGlobal(FX_VELR))    bitSet(flags, 4);
  if (GetGlobal(FX_FLAM))    bitSet(flags, 5);
  if (m_fx.scatter.latched)     bitSet(flags, 6);
  if (m_fx.stutter.active)      bitSet(flags, 7);
  page0[1] = flags;

  // Instrument masks (two bytes each, little-endian).
  unsigned int masks[6] = {
    m_fx.prob.instMask,
    m_fx.humi.instMask,
    m_fx.echo.instMask,
    m_fx.divide.instMask,
    m_fx.velramp.instMask,
    m_fx.flam.instMask,
  };
  byte base = 2;
  for (byte i = 0; i < 6; i++) {
    page0[base + i * 2] = (byte)(masks[i] & 0xFF);
    page0[base + i * 2 + 1] = (byte)(masks[i] >> 8);
  }
  // Roll mask at slots 14-15.
  page0[14] = (byte)(m_fx.roll.instMask & 0xFF);
  page0[15] = (byte)(m_fx.roll.instMask >> 8);

  // Scatter instrument mask at slots 16-17.
  page0[16] = (byte)(m_fx.scatter.instMask & 0xFF);
  page0[17] = (byte)(m_fx.scatter.instMask >> 8);

  // Scatter / stutter / roll scalars.
  page0[22] = m_fx.scatter.depth;
  page0[23] = m_fx.scatter.type;
  page0[24] = m_fx.scatter.fillBars;
  page0[25] = m_fx.stutter.rate;
  page0[26] = m_fx.stutter.velDrop;
  page0[27] = m_fx.roll.rate;

  // Bound-param indices packed (2 bits each): humi, echo, flam, stutter.
  byte packed = GetBoundParam(FX_HUMI) & 0x03;
  packed |= (GetBoundParam(FX_ECHO) & 0x03) << 2;
  packed |= (GetBoundParam(FX_FLAM) & 0x03) << 4;
  packed |= (GetBoundParam(FX_STUT) & 0x03) << 6;
  page0[28] = packed;
  page0[29] = GetBoundParam(FX_SCAT) & 0x03; // scatter bound-param index

  // Per-instrument mode: effect id in the high nibble, selection-active flag
  // as bit 0 of the low nibble.
  byte mode = GetFxPerInstMode();
  byte selActive = GetFxPerInstSelectionActive() ? 1 : 0;
  page0[30] = (byte)((mode & 0x0F) << 4 | selActive);
  page0[31] = GetPerInstSel(mode);

  if (!storage.EepWrite(slotBase, page0, (byte)EEP_PAGE_SIZE))
    return FALSE;

  // --- Page 1: per-inst values part 1 --------------------------------------
  // [0-15]  prob_value_by_inst
  // [16-31] humi vel_jitter_by_inst   (bound param 0 = VEL)
  // [32-47] humi timing_jitter_ms_by_inst (bound param 1 = TIM)
  // [48-63] echo echo_repeats_by_inst (bound param 0 = REPEAT)
  byte page1[EEP_PAGE_SIZE];
  for (byte i = 0; i < EEP_PAGE_SIZE; i++)
    page1[i] = 0xFF;
  for (byte i = 0; i < NBR_INST; i++) {
    page1[i] = m_fx.prob.valueByInst[i];
    page1[16 + i] = m_fx.humi.velJitterByInst[i];
    page1[32 + i] = m_fx.humi.timingJitterMsByInst[i];
    page1[48 + i] = m_fx.echo.repeatsByInst[i];
  }
  if (!storage.EepWrite(slotBase + EEP_PAGE_SIZE, page1, (byte)EEP_PAGE_SIZE))
    return FALSE;

  // --- Page 2: per-inst values part 2 --------------------------------------
  // [0-15]  echo echo_gap_ms_by_inst   (bound param 1 = GAP)
  // [16-31] echo echo_vel_drop_by_inst (bound param 2 = VELDROP)
  // [32-47] divide_every_by_inst
  // [48-63] flam_delay_ms (bound param 0 = DELAY)
  byte page2[EEP_PAGE_SIZE];
  for (byte i = 0; i < EEP_PAGE_SIZE; i++)
    page2[i] = 0xFF;
  for (byte i = 0; i < NBR_INST; i++) {
    page2[i] = m_fx.echo.gapMsByInst[i];
    page2[16 + i] = m_fx.echo.velDropByInst[i];
    page2[32 + i] = m_fx.divide.everyByInst[i];
    page2[48 + i] = m_fx.flam.delayMs[i];
  }
  if (!storage.EepWrite(slotBase + 2 * EEP_PAGE_SIZE, page2, (byte)EEP_PAGE_SIZE))
    return FALSE;

  // --- Page 3: per-inst values part 3 --------------------------------------
  // [0-15]  flam_vel_drop (bound param 1 = VELDROP)
  // [16-31] vel_ramp_amount_by_inst
  byte page3[EEP_PAGE_SIZE];
  for (byte i = 0; i < EEP_PAGE_SIZE; i++)
    page3[i] = 0xFF;
  for (byte i = 0; i < NBR_INST; i++) {
    page3[i] = m_fx.flam.velDrop[i];
    page3[16 + i] = m_fx.velramp.amountByInst[i];
  }
  if (!storage.EepWrite(slotBase + 3 * EEP_PAGE_SIZE, page3, (byte)EEP_PAGE_SIZE))
    return FALSE;

  // Verify page 0 magic landed (catches bus/NACK failures).
  byte verify[EEP_PAGE_SIZE];
  if (!storage.EepRead(slotBase, verify, (byte)EEP_PAGE_SIZE))
    return FALSE;
  if (verify[0] != PATCH_MAGIC)
    return FALSE;

  return TRUE;
}

boolean MidiFx::LoadPatch(byte slot) {
  if (slot >= NBR_PATCH_SLOTS)
    return FALSE;
  const unsigned long slotBase =
      OFFSET_PATCH_BASE + (unsigned long)slot * PATCH_PAGES_PER_SLOT *
                              EEP_PAGE_SIZE;

  byte page0[EEP_PAGE_SIZE];
  if (!storage.EepRead(slotBase, page0, (byte)EEP_PAGE_SIZE))
    return FALSE;
  if (page0[0] != PATCH_MAGIC)
    return FALSE;

  // Global flags.
  byte flags = page0[1];
  SetGlobal(FX_PROB,   (flags >> 0) & 1);
  SetGlobal(FX_HUMI,   (flags >> 1) & 1);
  SetGlobal(FX_ECHO,   (flags >> 2) & 1);
  SetGlobal(FX_DIV,    (flags >> 3) & 1);
  SetGlobal(FX_VELR,   (flags >> 4) & 1);
  SetGlobal(FX_FLAM,   (flags >> 5) & 1);
  SetScatterLatched((flags >> 6) & 1);
  SetStutterActive((flags >> 7) & 1);

  // Instrument masks.
  unsigned int masks[6];
  byte base = 2;
  for (byte i = 0; i < 6; i++)
    masks[i] = (unsigned int)page0[base + i * 2] |
               ((unsigned int)page0[base + i * 2 + 1] << 8);
  SetInstMask(FX_PROB,   masks[0]);
  SetInstMask(FX_HUMI,   masks[1]);
  SetInstMask(FX_ECHO,   masks[2]);
  SetInstMask(FX_DIV,    masks[3]);
  SetInstMask(FX_VELR,   masks[4]);
  SetInstMask(FX_FLAM,   masks[5]);
  m_fx.roll.instMask = (unsigned int)page0[14] | ((unsigned int)page0[15] << 8);

  // Scatter instrument mask at slots 16-17.
  m_fx.scatter.instMask = (unsigned int)page0[16] | ((unsigned int)page0[17] << 8);

  // Scatter / stutter / roll scalars.
  m_fx.scatter.depth = page0[22];
  m_fx.scatter.type = page0[23];
  m_fx.scatter.fillBars = page0[24];
  m_fx.stutter.rate = page0[25];
  m_fx.stutter.velDrop = page0[26];
  m_fx.roll.rate = page0[27];

  // Bound-param indices.
  byte packed = page0[28];
  SetBoundParam(FX_HUMI,  packed & 0x03);
  SetBoundParam(FX_ECHO,  (packed >> 2) & 0x03);
  SetBoundParam(FX_FLAM,  (packed >> 4) & 0x03);
  SetBoundParam(FX_STUT,  (packed >> 6) & 0x03);
  SetBoundParam(FX_SCAT,  page0[29] & 0x03);

  // Per-instrument mode.
  byte mode = page0[30] >> 4;
  boolean selActive = (page0[30] & 0x01) != 0;
  if (mode == 0 || mode > FX_COUNT)
    mode = 0;
  SetFxPerInstMode(mode);
  SetFxPerInstSelectionActive(selActive);
  if (selActive) {
    byte sel = page0[31];
    SetPerInstSel(mode, sel);
  } else {
    SetPerInstSel(mode, 0);
  }

  // Page 1: prob / humi / echo_repeats per-instrument values.
  byte page1[EEP_PAGE_SIZE];
  if (!storage.EepRead(slotBase + EEP_PAGE_SIZE, page1, (byte)EEP_PAGE_SIZE))
    return FALSE;
  for (byte i = 0; i < NBR_INST; i++) {
    m_fx.prob.valueByInst[i] = page1[i];
    m_fx.humi.velJitterByInst[i] = page1[16 + i];
    m_fx.humi.timingJitterMsByInst[i] = page1[32 + i];
    m_fx.echo.repeatsByInst[i] = page1[48 + i];
  }

  // Page 2: echo_gap / echo_vel_drop / divide / flam_delay per-instrument values.
  byte page2[EEP_PAGE_SIZE];
  if (!storage.EepRead(slotBase + 2 * EEP_PAGE_SIZE, page2, (byte)EEP_PAGE_SIZE))
    return FALSE;
  for (byte i = 0; i < NBR_INST; i++) {
    m_fx.echo.gapMsByInst[i] = page2[i];
    m_fx.echo.velDropByInst[i] = page2[16 + i];
    m_fx.divide.everyByInst[i] = page2[32 + i];
    m_fx.flam.delayMs[i] = page2[48 + i];
  }

  // Page 3: flam_vel_drop / vel_ramp per-instrument values.
  byte page3[EEP_PAGE_SIZE];
  if (!storage.EepRead(slotBase + 3 * EEP_PAGE_SIZE, page3, (byte)EEP_PAGE_SIZE))
    return FALSE;
  for (byte i = 0; i < NBR_INST; i++) {
    m_fx.flam.velDrop[i] = page3[i];
    m_fx.velramp.amountByInst[i] = page3[16 + i];
  }

  return TRUE;
}

// --- Per-instrument mode management ---
// EnterPerInstMode / ExitPerInstMode / CurrentPerInstFx live with the engine
// section above (the old FxUi wrappers only added LED bookkeeping, now merged
// into the engine's versions).


// --- Display Rendering ---

void MidiFx::Render(byte fxId) {
  if (fxId >= FX_COUNT)
    fxId = FX_PROB;
  RenderParamScreen(fxId);
}

void MidiFx::RenderParamScreen(byte fxId) {
  const FxEffectDef *e = &kFxDefs[fxId];

  // Live effect state. Which parameter the encoder is adjusting (bound) lives
  // in FxEngine, so whichever gesture printed last the screen still names the
  // live one.
  byte state = FX_ST_OFF;
  byte bound = 0;
  const char *scope = "ALL";
  const char *vals[FX_NPARAMS] = {0, 0, 0};
  int nums[FX_NPARAMS] = {0, 0, 0};
  char numBuf[FX_NPARAMS][FX_NUM_BUF];
  char nameBuf[FX_NPARAMS][8];

  // Unified access replaces the per-effect switch.
  // Per-instrument effects (fxId < FX_SCAT) share the same pattern.
  const boolean inMode = GetFxPerInstMode() == e->mode;
  const boolean selActive = GetFxPerInstSelectionActive();
  const byte selInst = inMode && selActive ? GetSelectedInst(fxId) : 0;

  if (fxId < FX_SCAT) {
    // Six per-inst effects: global flag, mask, selection, bound param, values.
    state = (IsEffectActive(fxId) || inMode) ? FX_ST_ON : FX_ST_OFF;
    bound = GetBoundParam(fxId);
    nums[0] = GetBoundValue(fxId, selInst);
    if (e->nParams > 1) {
      // For multi-param effects, we need the other params too
      const byte *arr = GetInstValueArray(fxId, 1);
      if (arr) nums[1] = arr[selInst];
      if (e->nParams > 2) {
        arr = GetInstValueArray(fxId, 2);
        if (arr) nums[2] = arr[selInst];
      }
    }
    vals[0] = FxValText(numBuf[0], &e->params[0], nums[0], TRUE);
    if (e->nParams > 1)
      vals[1] = FxValText(numBuf[1], &e->params[1], nums[1], bound == 1);
    if (e->nParams > 2)
      vals[2] = FxValText(numBuf[2], &e->params[2], nums[2], bound == 2);
    scope = FxScopeInst(inMode, selActive, FxSelInst(selInst));
  } else if (fxId == FX_SCAT) {
    // Scatter: mask scope, three params (depth, type, fill)
    if (!IsScatterActive())
      state = FX_ST_OFF;
    else
      state = IsScatterLatched() ? FX_ST_LATCH : FX_ST_HOLD;
    bound = GetBoundParam(fxId);
    nums[0] = GetScatterDepth();
    nums[1] = GetScatterType();
    nums[2] = GetScatterFillBars();
    vals[0] = FxValText(numBuf[0], &e->params[0], nums[0], bound == 0);
    strcpy_P(nameBuf[1], GetScatterTypeName((byte)nums[1]));
    vals[1] = nameBuf[1];
    vals[2] = FxValText(numBuf[2], &e->params[2], nums[2], bound == 2);
    scope = FxScopeMask(GetScatterInstMask());
  } else if (fxId == FX_STUT) {
    // Stutter: no scope, two params (rate, veldrop)
    state = IsStutterActive() ? FX_ST_HOLD : FX_ST_OFF;
    bound = GetBoundParam(fxId);
    nums[0] = GetStutterRate();
    nums[1] = GetStutterVelDrop();
    vals[0] = FxValText(numBuf[0], &e->params[0], nums[0], bound == 0);
    vals[1] = FxValText(numBuf[1], &e->params[1], nums[1], bound == 1);
    scope = "-- ";
  } else if (fxId == FX_ROLL) {
    // Roll: mask scope, rate name from PROGMEM
    const unsigned int mask = GetRollInstMask();
    state = mask ? FX_ST_ON : FX_ST_OFF;
    strcpy_P(nameBuf[0],
             (char *)pgm_read_word(&(nameRoll[(byte)GetRollRate()])));
    vals[0] = nameBuf[0];
    nums[0] = GetRollRate();
    scope = FxScopeMask(mask);
  }

  byte header[FX_LINE_COLS + 1];
  byte strip[FX_LINE_COLS + 1];
  // Line 0 always shows the full effect name with the scope at the right end.
  FxHeader((char *)header, e, state, scope);
  FxStrip((char *)strip, e, bound, vals);
  m_display->LcdWriteRow(0, header, FX_LINE_COLS);
  m_display->LcdWriteRow(1, strip, FX_LINE_COLS);
  m_display->LcdFlush();
}

// Scope label for a per-instrument FX mode: the selected instrument's name
// whenever one is selected (m_fxPerInstSelectionActive), else "-- " (NONE).
const char *MidiFx::FxScopeInst(boolean inMode, boolean selActive, byte selInst) const {
  return (inMode && selActive) ? m_display->FxInstLabel(selInst) : "-- ";
}

// Scope slot from an instrument mask: "ALL", "+N" or "--".
const char *MidiFx::FxScopeMask(unsigned int mask) const {
  byte count = 0;
  byte firstInst = 255;
  for (byte i = 0; i < 16; i++) {
    if (mask & (1U << i)) {
      count++;
      if (firstInst == 255)
        firstInst = i;
    }
  }
  if (count == 0)
    return "-- ";
  if (count == 16)
    return "ALL";
  if (count == 1)
    return m_display->FxInstLabel(firstInst);
  static char buf[4];
  buf[0] = '+';
  buf[1] = (char)('0' + count);
  buf[2] = 0;
  return buf;
}

// --- LED Updates ---

void MidiFx::UpdateLeds() {
  UpdateFxButtonLeds();
}

void MidiFx::UpdateFxButtonLeds() {
  // This is called from LedManager::SetLedsExpander() to set config register LEDs
  // The actual LED register writing stays in LedManager; this just provides the FX state
  // LedManager reads FxEngine state directly via the unified accessors
}

// Patch save/recall screen: line 0 = "SAVE PATCH 3" / "LOAD PATCH 3", line 1
// = slot status ("EMPTY" / "--") plus confirmation ("SAVED"/"LOADED"/"FAILED"
// for ~1 s after an encoder press).
void MidiFx::RenderPatchScreen() {
  char line0[FX_LINE_COLS + 1];
  char line1[FX_LINE_COLS + 1];

  // Line 0: mode word + slot number, left-justified.
  const char *modeTxt = m_patchSaveMode ? "SAVE PATCH " : "LOAD PATCH ";
  byte len = 0;
  while (modeTxt[len] && len < FX_LINE_COLS - 2) {
    line0[len] = modeTxt[len];
    len++;
  }
  line0[len++] = '0' + m_patchSlot;
  while (len < FX_LINE_COLS)
    line0[len++] = ' ';
  line0[FX_LINE_COLS] = 0;

  // Line 1: slot status then confirmation.
  byte col = 0;
  if (m_patchStatus != MSG_NONE && millis() - m_patchStatusMs < MSG_TIME) {
    // Confirmation takes the whole line while it is fresh.
    const char *statusTxt = "";
    switch (m_patchStatus) {
    case MSG_PATCH_SAVED:   statusTxt = "   SAVED   "; break;
    case MSG_PATCH_LOADED:  statusTxt = "  LOADED   "; break;
    case MSG_PATCH_EMPTY:   statusTxt = "  EMPTY    "; break;
    case MSG_PATCH_FAILED:  statusTxt = "  FAILED   "; break;
    default:                statusTxt = "           "; break;
    }
    while (*statusTxt && col < FX_LINE_COLS)
      line1[col++] = *statusTxt++;
  } else {
    // Slot status: "EMPTY" or "HAS DATA". Check the EEPROM regardless of
    // save/load mode so a just-saved slot shows "HAS DATA".
    boolean hasData = FALSE;
    {
      byte probe[EEP_PAGE_SIZE];
      if (storage.EepRead(OFFSET_PATCH_BASE +
                          (unsigned long)m_patchSlot * PATCH_PAGES_PER_SLOT *
                              EEP_PAGE_SIZE,
                          probe, (byte)EEP_PAGE_SIZE))
        hasData = probe[0] == PATCH_MAGIC;
    }
    const char *slotTxt = hasData ? "SLOT HAS DATA" : "SLOT EMPTY   ";
    while (*slotTxt && col < FX_LINE_COLS)
      line1[col++] = *slotTxt++;
  }
  while (col < FX_LINE_COLS)
    line1[col++] = ' ';
  line1[FX_LINE_COLS] = 0;

  m_display->LcdWriteRow(0, (const byte *)line0, FX_LINE_COLS);
  m_display->LcdWriteRow(1, (const byte *)line1, FX_LINE_COLS);
  m_display->LcdFlush();
}

// --- Full expander screen rendering ---

void MidiFx::RenderExpanderScreen() {
  // Patch save/recall owns the panel entirely while active.
  if (m_patchMode) {
    RenderPatchScreen();
    return;
  }

  // Skip expander screen rendering while a message line is active
  // (direct FX message writes from InputManager take precedence)
  if (m_display->MsgLineIsActive())
    return;

  // Focus: a held FX button owns the screen first, then the latched
  // per-instrument mode; otherwise exactly one active effect gets its
  // parameter screen. With several active and no gesture there is
  // deliberately no screen listing their names - the neutral state below
  // owns the LCD instead (latched mute/bank marker, then the idle screen),
  // so the idle takeover works whether or not effects are running.
  byte focus = m_heldFx;
  if (focus >= FX_COUNT)
    focus = CurrentPerInstFx();
  if (focus >= FX_COUNT) {
    // No gesture: count the active set. A lone effect is still the effect
    // screen; two or more hand the LCD back to the neutral state.
    byte firstActive = FX_COUNT;
    byte nActive = 0;
    for (byte i = 0; i < FX_COUNT; i++) {
      if (IsEffectActive(i)) {
        if (nActive == 0)
          firstActive = i;
        nActive++;
      }
    }
    focus = (nActive == 1) ? firstActive : FX_COUNT;
  }

  if (focus < FX_COUNT) {
    // One owner: a held button, a latched per-inst mode, or the single active
    // effect. That effect alone is shown, even when others are running.
    Render(focus);
  } else {
    // No effect owns the screen: either nothing is active, or several are and
    // no gesture is holding one (there is no multi-effect screen). A latched
    // mute/bank mode keeps its marker on line 1; only with neither mode
    // latched does the idle screen take over (the galaxy, or the placard
    // when idl = OFF).
    if (m_voiceSelection && m_voiceSelection->IsMuteLed()) {
      static const char muteLine[FX_LINE_COLS + 1] = "      MUTE      ";
      m_display->LcdWriteRow(1, (const byte *)muteLine, FX_LINE_COLS);
      m_display->LcdFlush();
    } else if (m_voiceSelection && m_voiceSelection->IsBankLed()) {
      static const char gateLine[FX_LINE_COLS + 1] = "      GATE      ";
      m_display->LcdWriteRow(1, (const byte *)gateLine, FX_LINE_COLS);
      m_display->LcdFlush();
    } else if (m_idleActive) {
    // Idle: the HAT page (idl) picks the content. OFF draws the two-line
    // placard centred in the 16 columns; ON is the pixel galaxy animation.
    // The idle state machine (button veto + IDLE_DELAY_MS countdown) lives
    // in GalaxyTick(), which LcdUpdate() calls every loop BEFORE the render
    // gate — a machine that only ran inside the gate could never re-arm
    // the gate once it closed (the config-exit loop consumes the gate while
    // PLAY/STOP is still held) and the screen froze on the last config
    // page. Here we only draw when the galaxy owns the screen.
      if (!config.m_seq.idleScreenOn) {
        // Pre-centred strings from types.h: line 0 fills all 16 columns
        // exactly, line 1 keeps the odd leftover column as padding.
        for (byte r = 0; r < 2; r++) {
          char line[FX_LINE_COLS + 1];
          strcpy_P(line, (char *)pgm_read_word(&(nameIdlePlacard[r])));
          m_display->LcdWriteRow(r, (const byte *)line, FX_LINE_COLS);
        }
        m_display->LcdFlush();
      } else {
      // Draw using current galaxy state (PRNG advanced every loop,
      // drift every 200 ms outside the render gate).

      // All 8 density levels map to star glyphs — no plain pixels, except the
      // brightest density which renders as a literal '*' character.
      // Glyph 7 (m_fontStarFull, the full fill) and glyph 6
      // (m_fontStarBright, the circle character) are removed; density 6 falls
      // back to glyph 4 (m_fontStarMed), density 7 is written as '*'.
      static const byte starGlyphs[8] = {2, 3, 4, 4, 4, 4, 4, '*'};

      for (byte r = 0; r < 2; r++) {
        m_display->m_lcd.setCursor(0, r);
        for (byte c = 0; c < 16; c++) {
          byte cc = (byte)((c + m_galaxyOffset) % 16);
          unsigned long val =
              m_galaxyPRNG + (unsigned long)(cc * 7 + r * 31 + m_galaxyFrame * 13);
          val ^= val << 13;
          val ^= val >> 17;
          val ^= val << 5;
          byte density = val & 7; // 0-7, all map to star glyphs
          m_display->m_lcd.write((uint8_t)starGlyphs[density]);
        }
      }
      m_display->LcdFlush();
      }
    }
  }
}

// Galaxy idle state (moved from Display)
// One per-loop galaxy advance, called from Display::LcdUpdate() BEFORE the
// render gate, so the idle state machine below runs every loop even when the
// gate is closed. It used to live inside RenderExpanderScreen() (inside the
// gate): on the loop where PLAY/STOP leaves the config menu the gate is
// consumed while the button is still held, the veto reset the primed
// m_idleSince, and with the gate closed nothing ever re-armed it — the LCD
// stayed frozen on the last config page and the galaxy never engaged.
// The xorshift PRNG advances every loop while idle for fresher stars; the
// drift step itself is rate-limited to 200 ms.
void MidiFx::GalaxyTick() {
  if (config.m_seq.sync != EXPANDER)
    return;

  // The HAT config page picks what the idle takeover shows (idl): ON is the
  // pixel galaxy, OFF is the two-line placard ("NERVOUS RECORDED" /
  // "VOLTAGE"). Both take the LCD over on the same schedule, so the
  // countdown below runs either way and only the drawing branch in
  // RenderExpanderScreen() differs; when the setting flips, a running galaxy
  // hands the screen straight back (re-arm the render gate so the panel
  // redraws this loop).
  const boolean galaxyIdle = config.m_seq.idleScreenOn;
  if (!galaxyIdle && m_idleActive) {
    m_idleActive = FALSE;
    m_display->SetNeedLcdUpdate(true);
  }

  // While the config menu is open the countdown is held reset; leaving via
  // PLAY primes m_idleSince (SequencerConfig::ExitConfigMenu) so the galaxy
  // takes over on the very loop that exits the menu.
  if (config.m_seq.configMode) {
    m_idleSince = millis();
    m_idleActive = FALSE;
    return;
  }

  // PLAY/STOP are deliberately absent from the veto: in expander mode
  // PLAY is only the config-exit gesture and its hold must not block the
  // idle screen on the exit loop itself; STOP belongs to TRIG-1 (mute/gate
  // /per-inst mask) and is inert while the config menu is open.
  // SHIFT+TEMPO is the other exit gesture (last config page): while the menu
  // is open the configMode branch above already holds the countdown, so a
  // pair still held with the menu closed can only be the spent exit gesture
  // and must not veto the idle takeover on the exit loop either. Every other
  // SHIFT combination brings a second button that still vetoes on its own
  // (pad -> m_inStepNow, FX button -> its .pressed, ENTER -> m_enterBtn...).
  // A latched mute/bank mode vetoes the idle screen like a held button: the
  // mode marker must stay on the LCD, not be eaten by the galaxy countdown.
  const boolean spentConfigExit =
      m_inputs->m_shiftBtn && m_inputs->m_tempoBtn.pressed;
  const boolean anyBtnActive =
      m_inputs->m_inStepNow != 0 ||
      (m_inputs->m_shiftBtn && !spentConfigExit) ||
      m_inputs->m_instBtn || m_inputs->m_instLatchBtn.latched ||
      m_inputs->m_shiftLatchBtn.latched || m_inputs->m_bankBtn.pressed ||
      m_inputs->m_muteBtn.pressed ||
      (m_inputs->m_tempoBtn.pressed && !spentConfigExit) ||
      (m_voiceSelection &&
       (m_voiceSelection->IsMuteLed() || m_voiceSelection->IsBankLed())) ||
      m_inputs->m_guideBtn.pressed || m_inputs->m_shufBtn.pressed ||
      m_inputs->m_backBtn.pressed || m_inputs->m_fwdBtn.pressed ||
      m_inputs->m_numBtn.pressed || m_inputs->m_dirBtn.pressed ||
      m_inputs->m_trkBtn.pressed || m_inputs->m_ptrnBtn.pressed ||
      m_inputs->m_tapBtn.pressed || m_inputs->m_encBtn.pressed ||
      m_inputs->m_enterBtn.pressed || m_inputs->m_clearBtn.pressed;

  const boolean wasIdle = m_idleActive;
  if (anyBtnActive) {
    m_idleSince = millis();
    m_idleActive = FALSE;
  } else if (!m_idleActive && millis() - m_idleSince > IDLE_DELAY_MS) {
    m_idleActive = TRUE;
  }

  // Re-arm the render gate on a transition so the gate below (same
  // LcdUpdate() call) redraws this loop: galaxy on, or screen handed back.
  if (m_idleActive != wasIdle)
    m_display->SetNeedLcdUpdate(true);

  if (!m_idleActive)
    return;

  // The placard (idl = OFF) is static text: no PRNG/drift to advance. It is
  // written whole by RenderExpanderScreen() on the takeover loop and needs no
  // per-loop work, so nothing below applies to it.
  if (!galaxyIdle)
    return;

  m_galaxyPRNG ^= m_galaxyPRNG << 13;
  m_galaxyPRNG ^= m_galaxyPRNG >> 17;
  m_galaxyPRNG ^= m_galaxyPRNG << 5;

  unsigned long now = millis();
  if (now - m_galaxyTimer < 200)
    return;
  m_galaxyTimer = now;
  m_galaxyFrame++;

  byte drift = (byte)((m_galaxyPRNG % 5) - 2); // -2..+2
  m_galaxyOffset = (byte)(m_galaxyOffset + drift);

  // Re-arm the render gate so the LcdUpdate() gate redraws the drift.
  m_display->SetNeedLcdUpdate(true);
}

unsigned long MidiFx::m_galaxyPRNG = 123456789;
byte MidiFx::m_galaxyFrame = 0;
byte MidiFx::m_galaxyOffset = 0;
unsigned long MidiFx::m_galaxyTimer = 0;
unsigned long MidiFx::m_idleSince = 0;
boolean MidiFx::m_idleActive = FALSE;
const unsigned long MidiFx::IDLE_DELAY_MS;
