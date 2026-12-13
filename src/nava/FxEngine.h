#ifndef FxEngine_h
#define FxEngine_h

#include "types.h"

// ============================================================================
// FX state: one struct per effect, aggregated in FxState. The Effect trait
// receives the aggregate as its state slice (FxState&), so the effect classes
// need no friend access to the engine — each reads only its own sub-struct
// (fx.prob, fx.scatter, ...).
// ============================================================================

// Event queue entry for deferred note events (note-offs from echo, stutter,
// roll, scatter; since ProcessNoteOn queues the note-on itself, every note
// passes through here).
struct FxEvent {
  unsigned long at;
  byte inst;
  byte velocity;
  byte midiNote;
};

// --- Per-effect state structs ----------------------------------------------

struct ProbState {
  boolean global = FALSE;
  unsigned int instMask = 0;
  byte perInstSel = 0;
  byte valueByInst[NBR_INST];
};

struct HumiState {
  boolean global = FALSE;
  unsigned int instMask = 0;
  byte perInstSel = 0;
  byte velJitterByInst[NBR_INST];
  byte timingJitterMsByInst[NBR_INST];
  byte boundParam = 0;
};

struct EchoState {
  boolean global = FALSE;
  unsigned int instMask = 0;
  byte perInstSel = 0;
  byte repeatsByInst[NBR_INST];
  byte gapMsByInst[NBR_INST];
  byte velDropByInst[NBR_INST];
  byte boundParam = 0;
};

struct DivideState {
  boolean global = FALSE;
  unsigned int instMask = 0;
  byte perInstSel = 0;
  byte everyByInst[NBR_INST];
  byte counterByInst[NBR_INST] = {};
};

struct VelRampState {
  boolean global = FALSE;
  unsigned int instMask = 0;
  byte perInstSel = 0;
  byte amountByInst[NBR_INST];
};

struct FlamState {
  boolean global = FALSE;
  unsigned int instMask = 0;
  byte perInstSel = 0;
  byte delayMs[NBR_INST];
  byte velDrop[NBR_INST];
  byte boundParam = 0;
};

struct ScatterState {
  byte depth = 1;
  byte type = 1;
  boolean latched = FALSE;
  boolean firstCycleSkipped = FALSE;
  unsigned long activationPulse = 0; // clock phase at the last arm
  struct RingNote {
    byte inst;
    byte velocity;
    byte midiNote;
  };
  RingNote ringBuffer[SCATTER_RING_SIZE] = {};
  byte ringHead = 0;
  byte ringCount = 0;
  byte fillBars = 0;
  unsigned long fillStartBar = 0;
  boolean wasActive = FALSE;
  byte firedCount = 0;
  unsigned int instMask = 0;
  byte boundParam = 0;
};

struct StutterState {
  boolean active = FALSE;
  byte rate = 1;
  byte velDrop = 10;
  byte hit = 0; // hits since activation, for the velocity decay
  byte boundParam = 0;
};

struct RollState {
  boolean armed = FALSE;
  unsigned int instMask = 0;
  byte vel = 100;
  byte rate = 7;
  unsigned int noteOnMask = 0;
  byte note[NBR_INST] = {};
  boolean hitFlag = FALSE;
};

// All FX state in one aggregate: the shared clock / last-note / event-queue
// parts plus one sub-struct per effect.
struct FxState {
  static const byte EVENT_QUEUE_CAPACITY = 64;
  // Free-running MIDI clock phase (see GetClockPulses). Single timing source
  // for every clock-domain effect; never reset by arming or re-rating.
  unsigned long clockPulses = 0;
  // Last note info for stutter/scatter/flam
  byte lastInst = 255;
  byte lastVel = 0;
  byte lastMidiNote = 0;
  // Event queue for deferred note-offs (echo, stutter, roll).
  // 64, not 16: every note-on and its compensating note-off now pass through
  // this queue (the inline fire path is gone - see ProcessNoteOn), so a
  // 16-voice chord plus flam/echo stragglers needs the headroom, or the
  // queue's drop-oldest policy would eat a note-on instead of a note-off.
  FxEvent eventQueue[EVENT_QUEUE_CAPACITY] = {};
  byte queueCount = 0;

  ProbState prob;
  HumiState humi;
  EchoState echo;
  DivideState divide;
  VelRampState velramp;
  FlamState flam;
  ScatterState scatter;
  StutterState stutter;
  RollState roll;

  // Sorted-insert queue push with drop-oldest at capacity.
  void PushEvent(byte inst, byte velocity, byte midiNote, unsigned long at);
};

// The FX engine: note/clock DSP entry points (ProcessNoteOn, ClockTick, the
// event queue) and the unified per-effect state accessors — the seam every
// panel consumer uses. The Effect trait at the bottom of this file owns the
// per-effect behaviour and receives m_fx as its state slice. The kFxDefs
// registry in types.h provides bounds and metadata. MidiFx derives from this
// class publicly and adds the panel UI layer.
class FxEngine {
public:
  FxEngine();


  void ResetEffect(byte mode);

  // Process an incoming NoteOn: apply all active note-driven effects
  // (probability, humanize, echo, divide, velramp, flam).
  // Returns TRUE if the note should be passed through (possibly transformed).
  boolean ProcessNoteOn(byte channel, byte pitch, byte velocity);

  // Advance all clock-driven effects by one MIDI clock tick.
  void ClockTick();

  // Free-running phase of the incoming MIDI clock (24 PPQN): one increment
  // per received clock pulse. Every clock-domain effect (roll, scatter,
  // stutter, clock->TRIG) derives its hit grid from this counter
  // (pulse % divider == 0), so all of them are locked to the MIDI clock and
  // to each other; arming or re-rating an effect never re-phases the grid.
  unsigned long GetClockPulses() const { return m_fx.clockPulses; }

  // Process the event queue (deferred note-offs for echo, stutter, roll).
  // Called from the main loop / ExpanderStep.
  void ProcessQueue();

  // Get pending events (note on/off) that are ready to fire.
  // Caller should process these and call back for each event.
  byte GetPendingEventCount() const { return m_fx.queueCount; }
  const FxEvent* GetPendingEvents() const { return m_fx.eventQueue; }
  void PopPendingEvent() { if (m_fx.queueCount) { for (byte i = 1; i < m_fx.queueCount; i++) m_fx.eventQueue[i-1] = m_fx.eventQueue[i]; m_fx.queueCount--; } }


  // Toggle one instrument's mask bit for the effect; returns the new state.
  boolean ToggleInstMask(byte fxId, byte inst);
  // Select the instrument whose parameters the encoder edits.

  // Clear the whole per-instrument mask for an effect: no instrument is
  // armed anymore. Used by SHIFT+encoder button so that pressing an
  // instrument afterwards starts from a clean mask instead of re-enabling
  // every previously armed instrument's LED.
  void ClearInstMask(byte fxId);
  // Cycle which parameter of a multi-parameter effect is bound.
  void CycleBoundParam(byte fxId);
  // Adjust the bound parameter of the selected instrument by delta, clamped
  // to the kFxDefs bound [min, max]; returns the new value.
  int AdjustBoundParam(byte fxId, int delta);
  // Global-scope twin for the hold gesture (scope "ALL"): reads the bound
  // parameter at instrument 0 (the value the parameter screen shows outside
  // per-inst mode), clamps to the same kFxDefs bounds, and writes the one
  // value to every instrument; scalar effects (stutter) write their single
  // field. Returns the new value.
  int AdjustGlobalBoundParam(byte fxId, int delta);
  // Value of the bound parameter for one instrument.
  byte BoundValue(byte fxId, byte inst) const;
  // Bound parameter index for an effect.
  byte BoundParam(byte fxId) const;
  // Instrument currently selected for per-instrument editing.
  byte SelectedInst(byte fxId) const;
  // Instrument mask for an effect.
  unsigned int InstMask(byte fxId) const;
  // The 300 ms hold-to-enable rule's effect side: enable the global flag
  // (with default seeding) when the effect is currently disabled.
  void EnableGlobalIfDisabled(byte fxId);

  // --- Unified per-effect state access ---
  boolean IsEffectActive(byte fxId) const;
  byte *GetInstValueArray(byte fxId, byte bound);
  const byte *GetInstValueArray(byte fxId, byte bound) const;
  boolean GetGlobal(byte fxId) const;
  void SetGlobal(byte fxId, boolean v);
  unsigned int GetInstMask(byte fxId) const;
  void SetInstMask(byte fxId, unsigned int m);
  byte GetPerInstSel(byte fxId) const;
  void SetPerInstSel(byte fxId, byte v);
  byte GetBoundParam(byte fxId) const;
  void SetBoundParam(byte fxId, byte v);

  byte GetBoundValue(byte fxId, byte inst) const;
  void SetBoundValue(byte fxId, byte inst, byte v);

  // Roll-specific (clock-domain, but special arming UI)
  boolean IsRollArmed() const { return m_fx.roll.armed; }
  unsigned int GetRollInstMask() const { return m_fx.roll.instMask; }
  boolean IsRollInstArmed(byte inst) const { return (m_fx.roll.instMask >> inst) & 1; }
  byte GetRollRate() const { return m_fx.roll.rate; }
  boolean IsRollHitFlag() const { return m_fx.roll.hitFlag; }
  void ClearRollHitFlag() { m_fx.roll.hitFlag = FALSE; }
  void ArmRoll(byte inst, byte rate, byte vel);
  void DisarmRoll();
  void DisarmRollInst(byte inst);
  void SetRollRate(byte rate);

  // Scatter-specific
  unsigned int GetScatterInstMask() const { return m_fx.scatter.instMask; }
  void SetScatterInstMask(unsigned int mask) { m_fx.scatter.instMask = mask; }
  boolean IsScatterActive() const { return m_fx.scatter.instMask != 0; }
  byte GetScatterDepth() const { return m_fx.scatter.depth; }
  void SetScatterDepth(byte depth);
  void ResetScatterFirstCycle() { m_fx.scatter.firstCycleSkipped = FALSE; m_fx.scatter.activationPulse = m_fx.clockPulses; }
  byte GetScatterType() const { return m_fx.scatter.type; }
  boolean IsScatterLatched() const { return m_fx.scatter.latched; }
  void SetScatterType(byte t) { m_fx.scatter.type = t; }
  void SetScatterLatched(boolean l) { m_fx.scatter.latched = l; }
  void SetScatterFillBars(byte b) { m_fx.scatter.fillBars = b; }
  byte GetScatterFillBars() const { return m_fx.scatter.fillBars; }
  static const char *GetScatterTypeName(byte type);

  // Stutter-specific
  boolean IsStutterActive() const { return m_fx.stutter.active; }
  byte GetStutterRate() const { return m_fx.stutter.rate; }
  byte GetStutterVelDrop() const { return m_fx.stutter.velDrop; }
  void SetStutterActive(boolean a) { m_fx.stutter.active = a; }
  void SetStutterRate(byte r) { m_fx.stutter.rate = r; }
  void SetStutterVelDrop(byte d) { m_fx.stutter.velDrop = d; }

  // Probability per-inst values (for seeding on enable)
  byte GetProbValueByInst(byte inst) const { return m_fx.prob.valueByInst[inst]; }
  void SetProbValueByInst(byte inst, byte value) { m_fx.prob.valueByInst[inst] = value; }
  boolean IsAnyProbActive() const;
  boolean IsProbActiveFor(byte inst) const {
    return FxActiveForInst(m_fx.prob.global, m_fx.prob.instMask, inst);
  }

  // Humanize per-inst values
  byte GetVelJitterByInst(byte inst) const { return m_fx.humi.velJitterByInst[inst]; }
  byte GetTimingJitterMsByInst(byte inst) const { return m_fx.humi.timingJitterMsByInst[inst]; }
  void SetVelJitterByInst(byte inst, byte amount) { m_fx.humi.velJitterByInst[inst] = amount; }
  void SetTimingJitterMsByInst(byte inst, byte ms) { m_fx.humi.timingJitterMsByInst[inst] = ms; }
  boolean IsAnyHumanizeActive() const;
  boolean IsHumanizeActiveFor(byte inst) const {
    return FxActiveForInst(m_fx.humi.global, m_fx.humi.instMask, inst);
  }

  // Echo per-inst values
  byte GetEchoRepeatsByInst(byte inst) const { return m_fx.echo.repeatsByInst[inst]; }
  byte GetEchoGapMsByInst(byte inst) const { return m_fx.echo.gapMsByInst[inst]; }
  byte GetEchoVelDropByInst(byte inst) const { return m_fx.echo.velDropByInst[inst]; }
  void SetEchoRepeatsByInst(byte inst, byte value) { m_fx.echo.repeatsByInst[inst] = value; }
  void SetEchoGapMsByInst(byte inst, byte value) { m_fx.echo.gapMsByInst[inst] = value; }
  void SetEchoVelDropByInst(byte inst, byte value) { m_fx.echo.velDropByInst[inst] = value; }
  boolean IsAnyEchoActive() const;
  boolean IsEchoActiveFor(byte inst) const {
    return FxActiveForInst(m_fx.echo.global, m_fx.echo.instMask, inst);
  }

  // Divide per-inst values
  byte GetDivideEveryByInst(byte inst) const { return m_fx.divide.everyByInst[inst]; }
  void SetDivideEveryByInst(byte inst, byte every) { m_fx.divide.everyByInst[inst] = every; }
  boolean IsAnyDivisionActive() const;
  boolean IsDivideActiveFor(byte inst) const {
    return FxActiveForInst(m_fx.divide.global, m_fx.divide.instMask, inst);
  }

  // Flam per-inst values
  byte GetFlamDelayMs(byte inst) const { return m_fx.flam.delayMs[inst]; }
  byte GetFlamVelDrop(byte inst) const { return m_fx.flam.velDrop[inst]; }
  void SetFlamDelayMs(byte inst, byte ms) { m_fx.flam.delayMs[inst] = ms; }
  void SetFlamVelDrop(byte inst, byte drop) { m_fx.flam.velDrop[inst] = drop; }
  boolean IsAnyFlamActive() const;
  boolean IsFlamActiveFor(byte inst) const {
    return FxActiveForInst(m_fx.flam.global, m_fx.flam.instMask, inst);
  }

  // VelRamp per-inst values
  byte GetVelRampAmountByInst(byte inst) const { return m_fx.velramp.amountByInst[inst]; }
  void SetVelRampAmountByInst(byte inst, byte amount) { m_fx.velramp.amountByInst[inst] = amount; }
  boolean IsAnyVelRampActive() const;
  boolean IsVelRampActiveFor(byte inst) const {
    return FxActiveForInst(m_fx.velramp.global, m_fx.velramp.instMask, inst);
  }

  // Global flag accessors (needed by Display/LedManager)
  boolean GetProbGlobal() const { return m_fx.prob.global; }
  void SetProbGlobal(boolean v) { m_fx.prob.global = v; }
  unsigned int GetProbInstMask() const { return m_fx.prob.instMask; }
  void SetProbInstMask(unsigned int m) { m_fx.prob.instMask = m; }
  byte GetProbPerInstSel() const { return m_fx.prob.perInstSel; }
  void SetProbPerInstSel(byte v) { m_fx.prob.perInstSel = v < NBR_INST ? v : 0; }

  boolean GetHumanizeGlobal() const { return m_fx.humi.global; }
  void SetHumanizeGlobal(boolean v) { m_fx.humi.global = v; }
  unsigned int GetHumanizeInstMask() const { return m_fx.humi.instMask; }
  void SetHumanizeInstMask(unsigned int m) { m_fx.humi.instMask = m; }
  byte GetHumanizePerInstSel() const { return m_fx.humi.perInstSel; }
  void SetHumanizePerInstSel(byte v) { m_fx.humi.perInstSel = v < NBR_INST ? v : 0; }

  boolean GetEchoGlobal() const { return m_fx.echo.global; }
  void SetEchoGlobal(boolean v) { m_fx.echo.global = v; }
  unsigned int GetEchoInstMask() const { return m_fx.echo.instMask; }
  void SetEchoInstMask(unsigned int m) { m_fx.echo.instMask = m; }
  byte GetEchoPerInstSel() const { return m_fx.echo.perInstSel; }
  void SetEchoPerInstSel(byte v) { m_fx.echo.perInstSel = v < NBR_INST ? v : 0; }

  boolean GetDivideGlobal() const { return m_fx.divide.global; }
  void SetDivideGlobal(boolean v) { m_fx.divide.global = v; }
  unsigned int GetDivideInstMask() const { return m_fx.divide.instMask; }
  void SetDivideInstMask(unsigned int m) { m_fx.divide.instMask = m; }
  byte GetDividePerInstSel() const { return m_fx.divide.perInstSel; }
  void SetDividePerInstSel(byte v) { m_fx.divide.perInstSel = v < NBR_INST ? v : 0; }

  boolean GetFlamGlobal() const { return m_fx.flam.global; }
  void SetFlamGlobal(boolean v) { m_fx.flam.global = v; }
  unsigned int GetFlamInstMask() const { return m_fx.flam.instMask; }
  void SetFlamInstMask(unsigned int m) { m_fx.flam.instMask = m; }
  byte GetFlamPerInstSel() const { return m_fx.flam.perInstSel; }
  void SetFlamPerInstSel(byte v) { m_fx.flam.perInstSel = v < NBR_INST ? v : 0; }

  boolean GetVelRampGlobal() const { return m_fx.velramp.global; }
  void SetVelRampGlobal(boolean v) { m_fx.velramp.global = v; }
  unsigned int GetVelRampInstMask() const { return m_fx.velramp.instMask; }
  void SetVelRampInstMask(unsigned int m) { m_fx.velramp.instMask = m; }
  byte GetVelRampPerInstSel() const { return m_fx.velramp.perInstSel; }
  void SetVelRampPerInstSel(byte v) { m_fx.velramp.perInstSel = v < NBR_INST ? v : 0; }

  // Bound parameter index per multi-parameter effect (humanize, echo, flam,
  // stutter, scatter) — kept here so Display can render it.
  byte GetHumiParam() const { return m_fx.humi.boundParam; }
  void SetHumiParam(byte v) { m_fx.humi.boundParam = v; }
  byte GetEchoParam() const { return m_fx.echo.boundParam; }
  void SetEchoParam(byte v) { m_fx.echo.boundParam = v; }
  byte GetFlamParam() const { return m_fx.flam.boundParam; }
  void SetFlamParam(byte v) { m_fx.flam.boundParam = v; }
  byte GetStutterParam() const { return m_fx.stutter.boundParam; }
  void SetStutterParam(byte v) { m_fx.stutter.boundParam = v; }
  byte GetScatterParam() const { return m_fx.scatter.boundParam; }
  void SetScatterParam(byte v) { m_fx.scatter.boundParam = v; }

protected:
  // All FX state in one aggregate. The Effect trait receives it as a parameter
  // (FxState&), so no friend declarations are needed; the MidiFx subclass
  // reaches it for ResetAll and patch save/load.
  FxState m_fx;

  // Per-instrument mode state (panel-layer state, served by MidiFx's UI)
  byte m_fxPerInstMode = 0;
  boolean m_fxPerInstSelectionActive = FALSE;

  // Default value initializers (one home per effect)
  void DefaultProbValues() { for (byte i = 0; i < 16; i++) m_fx.prob.valueByInst[i] = FX_PROB_DEFAULT; }
  void DefaultHumanizeValues() { for (byte i = 0; i < 16; i++) { m_fx.humi.velJitterByInst[i] = FX_HUMI_VEL_JITTER_DEFAULT; m_fx.humi.timingJitterMsByInst[i] = FX_HUMI_TIMING_JITTER_DEFAULT; } }
  void DefaultEchoValues() { for (byte i = 0; i < 16; i++) { m_fx.echo.repeatsByInst[i] = FX_ECHO_REPEATS_DEFAULT; m_fx.echo.gapMsByInst[i] = FX_ECHO_GAP_DEFAULT; m_fx.echo.velDropByInst[i] = FX_ECHO_VEL_DROP_DEFAULT; } }
  void DefaultDivideValues() { for (byte i = 0; i < 16; i++) m_fx.divide.everyByInst[i] = FX_DIVIDE_DEFAULT; }
  void DefaultVelRampValues() { for (byte i = 0; i < 16; i++) m_fx.velramp.amountByInst[i] = FX_VEL_RAMP_DEFAULT; }
  void DefaultFlamValues() { for (byte i = 0; i < 16; i++) { m_fx.flam.delayMs[i] = FX_FLAM_DELAY_DEFAULT; m_fx.flam.velDrop[i] = FX_FLAM_VEL_DROP_DEFAULT; } }

};


// ============================================================================
// Effect behaviour trait (internal seam, was Effect.h)
// ============================================================================
// Effect trait: each effect type implements this interface.
// gEffects[] holds one Effect* per fxId (from kFxDefs), which eliminates all
// per-effect switch statements in the DSP entry points.
//
// The trait owns behaviour only. All state lives in the FxState aggregate
// (above) and is handed to every trait method as its state slice — each
// effect reads only its own sub-struct (fx.prob, fx.scatter, ...), so no
// friend declarations are needed. A note-driven effect reports a dropped
// note through onNoteOn's return value (TRUE = dropped), not through shared
// engine state.
class Effect {
public:
  virtual ~Effect() {}

  // Effect-specific note behaviour. Returns TRUE when the note was dropped.
  virtual boolean onNoteOn(FxState& fx, byte inst, byte& velocity,
                        byte pitch) = 0;
  virtual void onClockTick(FxState& fx) = 0;
  virtual void onGlobalEnable(FxState& fx) = 0;
};

// Concrete effect implementations
class ProbabilityEffect : public Effect {
public:
  boolean onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) override;
  void onClockTick(FxState& fx) override {}
  void onGlobalEnable(FxState& fx) override;
};

class HumanizeEffect : public Effect {
public:
  boolean onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) override;
  void onClockTick(FxState& fx) override {}
  void onGlobalEnable(FxState& fx) override;
};

class EchoEffect : public Effect {
public:
  boolean onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) override;
  void onClockTick(FxState& fx) override {}
  void onGlobalEnable(FxState& fx) override;
};

class DivideEffect : public Effect {
public:
  boolean onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) override;
  void onClockTick(FxState& fx) override {}
  void onGlobalEnable(FxState& fx) override;
};

class VelRampEffect : public Effect {
public:
  boolean onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) override;
  void onClockTick(FxState& fx) override {}
  void onGlobalEnable(FxState& fx) override;
};

class FlamEffect : public Effect {
public:
  boolean onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) override;
  void onClockTick(FxState& fx) override {}
  void onGlobalEnable(FxState& fx) override;
};

// Clock-domain effects (Scatter, Stutter, Roll) - these fire on MIDI clock
// and ignore note-ons.
class ClockEffect : public Effect {
public:
  boolean onNoteOn(FxState& fx, byte inst, byte& velocity,
                   byte pitch) override { return FALSE; }
};

class ScatterEffect : public ClockEffect {
public:
  void onClockTick(FxState& fx) override;
  void onGlobalEnable(FxState& fx) override {}
};

class StutterEffect : public ClockEffect {
public:
  void onClockTick(FxState& fx) override;
  void onGlobalEnable(FxState& fx) override {}
};

class RollEffect : public ClockEffect {
public:
  void onClockTick(FxState& fx) override;
  void onGlobalEnable(FxState& fx) override {}
private:
  void Fire(FxState& fx);
};

// Effect registry - populated at startup
extern Effect* gEffects[FX_COUNT];

// Get effect by fxId
inline Effect* GetEffect(byte fxId) {
  if (fxId < FX_COUNT) return gEffects[fxId];
  return nullptr;
}

#endif
