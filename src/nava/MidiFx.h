#ifndef MidiFx_h
#define MidiFx_h

#include "types.h"
#include "FxEngine.h"

class MidiHandler;
class TriggerGate;
class SequencerConfig;
class Display;
class InputManager;
class LedManager;
class VoiceSelection;
class Encoder;

// The FX panel/UI layer: gestures, parameter screens, LEDs, patch save/recall,
// idle galaxy, MIDI drain. All per-effect state + DSP live in the FxEngine
// base class; this class only adds the panel-facing behaviour.
class MidiFx : public FxEngine {
public:
  // Return the whole engine to its constructed state: every effect off, every
  // per-instrument value back to its default, every selection and bound
  // parameter cleared.
  void ResetAll();


  // --- Per-effect behaviour interface (seam for the gesture path) ---
  // Enter/exit the latched per-instrument edit mode for an effect.
  void EnterPerInstMode(byte fxId);
  void ExitPerInstMode();
  // Effect id for the currently latched mode, else FX_COUNT.
  byte CurrentPerInstFx() const { return FxIdForMode(m_fxPerInstMode); }


  // Select the instrument whose parameters the encoder edits.
  void SelectInst(byte fxId, byte inst);
  // Clear the per-instrument param target: scope returns to NONE. Used by
  // SHIFT+pad on an already-selected instrument so it can be unselected
  // without touching its mask bit.
  void DeselectInst(byte fxId);

  byte GetSelectedInst(byte fxId) const;
  void SetSelectedInst(byte fxId, byte v);

  byte GetFxPerInstMode() const { return m_fxPerInstMode; }
  void SetFxPerInstMode(byte v) { m_fxPerInstMode = v; m_fxPerInstSelectionActive = FALSE; }
  boolean GetFxPerInstSelectionActive() const { return m_fxPerInstSelectionActive; }
  void SetFxPerInstSelectionActive(boolean v) { m_fxPerInstSelectionActive = v; }

  // --- Panel UI (gestures, rendering, LEDs; merged from FxUi) ---
  // Initialize with panel dependencies (called once at boot)
  void Init(Display *dpy, InputManager *in, LedManager *ledMgr,
            VoiceSelection *voiceSel, Encoder *enc, SequencerConfig *cfg);

  // FX gestures, called from FxGestures::Poll (the gesture policy layer)
  void OnButtonPress(byte fxId, boolean shiftHeld);
  void OnButtonRelease(byte fxId, unsigned long holdMs);
  void OnPadPress(byte fxId, byte inst, boolean shiftHeld);
  void OnEncoderTurn(byte fxId, int delta);
  void OnEncoderPress(byte fxId, boolean shiftHeld);
  void OnHold(byte fxId);

  // FX button currently held past MOMENTARY_TIME (FX_COUNT = none), published
  // every frame by InputManager from the same hold detection that picks
  // encOwner, so the held effect can own the display. Defined in the .cpp: a
  // change re-arms the render gate so the screen repaints when the hold ends
  // (the release loop has no gesture of its own to open the gate).
  void SetHeldFx(byte fxId);
  byte HeldFx() const { return m_heldFx; }

  // Display rendering
  void Render(byte fxId);
  void RenderExpanderScreen();
  // One per-loop galaxy advance, called outside the render gate
  void GalaxyTick();

  // PLAY/START "exit all" gesture: leave every panel mode (per-instrument FX
  // mode, patch save/recall, mute/bank mode, LAST_STEP roll hold, latched
  // SHIFT/INST) and land on the idle screen on the same loop. Modes only:
  // effect activations, effect values and the mute/gate masks are preserved.
  void ExitAllToIdle();

  // LED updates (called from LedManager::SetLedsExpander)
  void UpdateLeds();

  boolean IsInPerInstMode() const { return m_fxPerInstMode != 0; }

  // Helpers for Display (scope labels, etc.)
  const char *FxScopeInst(boolean inMode, boolean selActive, byte selInst) const;
  const char *FxScopeMask(unsigned int mask) const;

  // Galaxy idle state (public like the other shared state homes in this
  // firmware: Display's boot prime, the host harness and the layout tests
  // all touch it directly).
  static unsigned long m_galaxyPRNG;
  static byte m_galaxyFrame;
  static byte m_galaxyOffset;
  static unsigned long m_galaxyTimer;
  static unsigned long m_idleSince;
  static boolean m_idleActive;
  static const unsigned long IDLE_DELAY_MS = 1500;

  // Patch save/recall state (DIR + encoder, gated on !configMode)
  boolean m_patchMode = FALSE;     // patch screen owns the panel
  boolean m_patchSaveMode = FALSE; // TRUE = save, FALSE = load
  byte m_patchSlot = 0;            // selected slot 0..NBR_PATCH_SLOTS-1
  byte m_patchStatus = MSG_NONE;   // last save/load status message
  unsigned long m_patchStatusMs = 0; // when the status was shown

  void EnterPatchMode(boolean saveMode);
  void ExitPatchMode();
  boolean IsPatchMode() const { return m_patchMode; }
  byte GetPatchSlot() const { return m_patchSlot; }
  void PatchEncoderTurn(int delta);
  void PatchEncoderPress();
  boolean SavePatch(byte slot);
  boolean LoadPatch(byte slot);
  void RenderPatchScreen();

  // One iteration of the expander event loop (loop() and the host tests both
  // pump this seam).
  // Drain the MIDI RX ring; ExpanderStep() calls it at four points so a byte's
  // wait is bounded by one loop stage, not a whole loop.
  void DrainMidi();

private:
  // Per-instrument mode state
  byte m_fxPerInstMode = 0;
  boolean m_fxPerInstSelectionActive = FALSE;


  // Panel dependencies (merged from the old FxUi)
  Display *m_display = nullptr;
  InputManager *m_inputs = nullptr;
  LedManager *m_leds = nullptr;
  VoiceSelection *m_voiceSelection = nullptr;
  Encoder *m_encoder = nullptr;
  SequencerConfig *m_config = nullptr;

  // Gesture arming, deferred to release so a press held past MOMENTARY_TIME
  // (the hold gesture) can never be mistaken for a tap. A SHIFT+button press
  // arms m_fxTapPending: released short, it toggles the effect for ALL
  // instruments (the global flag). A plain (no-shift) press arms
  // m_fxModeTapPending: released short, it toggles the per-instrument
  // ("instruments") mode - entering it, or exiting it when already latched.
  byte m_fxTapPending = 0;
  byte m_fxModeTapPending = 0;

  // The held FX button, or FX_COUNT when none is held. RenderExpanderScreen()
  // display priority: held > latched per-inst mode > a single active effect.
  // With several active and no gesture there is no owned screen: the neutral
  // state wins (latched mute/bank marker, then the idle screen).
  byte m_heldFx = FX_COUNT;

  // UI helpers
  void RenderParamScreen(byte fxId);
  void UpdateFxButtonLeds();

};

extern MidiFx midiFx;

#endif
