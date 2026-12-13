#include "FxEngine.h"
#include "types.h"
#include <Arduino.h>
#include <MIDI.h>
#include "TriggerGate.h"
#include "SequencerConfig.h"

// ============================================================================
// FxEngine: per-effect state, DSP, event queue, Effect trait (was the engine
// half of MidiFx). State members are protected; MidiFx derives publicly and
// the Effect classes are friends, so all existing call sites keep working.
// ============================================================================

// ============================================================================
// Engine: state, DSP, event queue (was FxEngine.cpp)
// ============================================================================

// Single definition of the kFxDefs registry (declared extern in types.h).
// The `extern` on the definition gives it external linkage, so every TU
// shares this one copy instead of carrying its own ~504 B RAM copy on AVR
// (plain const data is not auto-PROGMEM).
extern const FxEffectDef kFxDefs[FX_COUNT] = {
    {"PROBABILITY",
     {{"PROB", 0, 100, FX_UNIT_PCT, 0, 0}}, 1, FX_SCOPE_INST,
     1, FX_TAP_TRK, 5 /* CFG_LED_TRK */},
    {"HUMANIZE",
     {{"VEL", 0, 40, 0, 0, 0}, {"TIM", 0, 50, FX_UNIT_MS, 0, 0}},
     2, FX_SCOPE_INST, 2, FX_TAP_BACK, 6 /* CFG_LED_BACK */},
    {"ECHO",
     {{"REPEAT", 0, 8, 0, 0, 0}, {"GAP", 0, 200, FX_UNIT_MS, 0, 0},
      {"VELDROP", 0, 40, 0, 0, 0}},
     3, FX_SCOPE_INST, 3, FX_TAP_NUM, 0 /* CFG_LED_ECHO */},
    {"DIVIDE", {{"EVERY", 1, 16, 0, 0, 0}}, 1, FX_SCOPE_INST,
     4, FX_TAP_FWD, 7 /* CFG_LED_FWD */},
    {"VELRAMP", {{"AMOUNT", 0, 127, 0, 0, 0}}, 1, FX_SCOPE_INST,
     5, FX_TAP_PTRN, 9 /* CFG_LED_PTRN */},
    {"FLAM",
     {{"DELAY", 5, 250, FX_UNIT_MS, 0, 0}, {"VELDROP", 0, 60, 0, 0, 0}}, 2,
     FX_SCOPE_INST, 6, FX_TAP_TAP, 10 /* CFG_LED_TAP */},
    {"SCATTER",
     {{"DEPTH", 1, 10, 0, 0, 0}, {"TYPE", 1, 10, 0, 1, 6}, {"FILL", 0, 64, 0, 0, 0}},
     3, FX_SCOPE_MASK, 0, 0, 0xFF},
    {"STUTTER",
     {{"RATE", 1, 8, 0, 0, 0}, {"VELDROP", 0, 40, 0, 0, 0}}, 2,
     FX_SCOPE_NONE, 0, 0, 0xFF},
    {"ROLL", {{"RATE", 0, ROLL_MAX, 0, 1, 3}}, 1, FX_SCOPE_MASK, 0, 0, 0xFF},
};

// Gate width of a queued note-off (echo/flam/stutter/note pairs), file-scope
// so both the engine and the effect classes in this TU share it.
static const unsigned long ECHO_GATE_MS = 20;

// Lookup tables. All eight scatter tables live here as file-scope statics
// next to the four that always were, because every one of them is indexed by
// the same "scatter type - 1" value inside ScatterEffect::onClockTick: a
// reader should not have to check two storage classes in one file to find the
// whole parameter set.
static const byte sRollClocks[10] = {0, 96, 72, 48, 24, 12, 8, 6, 4, 3};
static const byte sScatterPulses[10] = {6, 6, 3, 3, 3, 2, 2, 1, 1, 1};
static const unsigned int sScatterTypes[10] = {
    0x0DE, 0x0AA, 0x3FF, 0x081, 0x155, 0x063, 0x0C7, 0x111, 0x020, 0x000};

// Traversal order: 0=forward, 1=reverse, 2=ping-pong, 3=random
static const byte sScatterTraversal[10] = {0, 1, 0, 2, 0, 1, 0, 0, 1, 2};

// Base gate ratio (0-255, where 255=full gate)
static const byte sScatterGateBase[10] = {255, 255, 192, 255, 255,
                                             255, 255, 255, 255, 128};

// Gate modulation per step (added to base, signed -128..127)
static const int8_t sScatterGateMod[10][10] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},             // SLIC
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},             // REVS
    {-20, -10, 0, 10, 20, 20, 10, 0, -10, -20}, // PITF
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},             // FLTR
    {-40, -20, 0, 20, 40, 40, 20, 0, -20, -40}, // GATE
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},             // STUT
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},             // FLAM
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},             // ECHO
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},             // DIRE
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}              // RAND
};

// Velocity delta per step (signed, added to base velocity)
static const int8_t sScatterVelDelta[10][10] = {
    {5, 0, 5, 0, 5, 0, 5, 0, 5, 0},         // SLIC
    {0, 5, 0, 5, 0, 5, 0, 5, 0, 5},         // REVS
    {10, 5, 0, -5, -10, -10, -5, 0, 5, 10}, // PITF
    {5, 5, 5, 5, 5, 5, 5, 5, 5, 5},         // FLTR
    {15, 10, 5, 0, -5, -5, 0, 5, 10, 15},   // GATE
    {8, 8, 8, 8, 8, 8, 8, 8, 8, 8},         // STUT
    {12, 0, 12, 0, 12, 0, 12, 0, 12, 0},    // FLAM
    {10, 5, 0, -5, -10, -10, -5, 0, 5, 10}, // ECHO
    {5, 0, -5, 0, 5, 0, -5, 0, 5, 0},       // DIRE
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}          // RAND
};

const char *FxEngine::GetScatterTypeName(byte type) {
  return (const char *)pgm_read_word(&(nameScatter[type - 1]));
}

FxEngine::FxEngine() {
  DefaultProbValues();
  DefaultHumanizeValues();
  DefaultEchoValues();
  DefaultDivideValues();
  DefaultVelRampValues();
  DefaultFlamValues();
}

void FxEngine::ResetEffect(byte mode) {
  switch (FxIdForMode(mode)) {
  case FX_PROB:
    m_fx.prob.global = FALSE;
    m_fx.prob.instMask = 0;
    DefaultProbValues();
    break;
  case FX_HUMI:
    m_fx.humi.global = FALSE;
    m_fx.humi.instMask = 0;
    DefaultHumanizeValues();
    break;
  case FX_ECHO:
    m_fx.echo.global = FALSE;
    m_fx.echo.instMask = 0;
    DefaultEchoValues();
    break;
  case FX_DIV:
    m_fx.divide.global = FALSE;
    m_fx.divide.instMask = 0;
    DefaultDivideValues();
    break;
  case FX_VELR:
    m_fx.velramp.global = FALSE;
    m_fx.velramp.instMask = 0;
    DefaultVelRampValues();
    break;
  case FX_FLAM:
    m_fx.flam.global = FALSE;
    m_fx.flam.instMask = 0;
    DefaultFlamValues();
    break;
  default:
    break;
  }
}

void FxState::PushEvent(byte inst, byte velocity, byte midiNote,
                         unsigned long at) {
  if (queueCount >= EVENT_QUEUE_CAPACITY) {
    for (byte i = 1; i < EVENT_QUEUE_CAPACITY; i++)
      eventQueue[i - 1] = eventQueue[i];
    queueCount--;
  }
  byte i = queueCount;
  while (i > 0 && eventQueue[i - 1].at > at)
    i--;
  for (byte j = queueCount; j > i; j--)
    eventQueue[j] = eventQueue[j - 1];
  eventQueue[i].at = at;
  eventQueue[i].inst = inst;
  eventQueue[i].velocity = velocity;
  eventQueue[i].midiNote = midiNote;
  queueCount++;
}

void FxEngine::ProcessQueue() {
  unsigned long now = millis();
  while (m_fx.queueCount > 0 && m_fx.eventQueue[0].at <= now) {
    FxEvent ev = m_fx.eventQueue[0];
    for (byte i = 1; i < m_fx.queueCount; i++)
      m_fx.eventQueue[i - 1] = m_fx.eventQueue[i];
    m_fx.queueCount--;
    if (ev.velocity == 0) {
      triggerGate.Release(ev.inst);
      if (MidiTxActive(config.TxChannel())) {
        MIDI.sendNoteOff(ev.midiNote, 0, config.TxChannel());
      }
    } else {
      triggerGate.Fire(ev.inst, ev.velocity);
      if (MidiTxActive(config.TxChannel())) {
        MIDI.sendNoteOn(ev.midiNote, ev.velocity, config.TxChannel());
      }
    }
  }
}

boolean FxEngine::ProcessNoteOn(byte channel, byte pitch, byte velocity) {
  if (channel != config.RxChannel())
    return FALSE;

  // TRIG-1 notes reach here now: note 60 maps to the TRIG_OUT voice, so the
  // per-instrument effects reach the sync out exactly the way they reach a
  // drum - but ONLY the per-instrument ones. FxActiveForInst() is what keeps
  // the global flag ("ALL") away from it: a global PROBABILITY never drops a
  // TRIG-1 note, and masking TRIG-1 in per-inst mode (plain FX tap, then the
  // STOP/CONT button) gives it the probability, humanize, echo, divide,
  // velramp or flam it was given - never anything else.
  const byte inst = InstForNote(pitch);

  if (inst == 255)
    return FALSE;

  // An instrument under roll is driven by the roll's own grid: while it is
  // armed, RollEffect::onClockTick() fires note-off/note-on pairs for it on
  // every divider-th MIDI clock pulse. An incoming note for that instrument
  // is therefore skipped instead of queued - it would fire a second hit that
  // is neither on the roll's grid nor followed by the roll's compensating
  // note-off, so a burst from the master reads as flams/double triggers on
  // top of the roll. Skipped means dropped: not fired, not forwarded to TX,
  // and no effect below sees it (the roll is the source now).
  if (IsRollArmed() && IsRollInstArmed(inst))
    return FALSE;

  // Clock-domain effects (roll, scatter, stutter) are prioritary over the
  // note-driven ones, the same way an FX gesture is prioritary over the mute
  // pad path in mute mode: while any of them is active, an incoming note
  // still fires raw and still feeds their memory (last-note state, scatter
  // ring), but no note-driven effect below sees it.
  const boolean clockFxActive = IsEffectActive(FX_ROLL) || IsEffectActive(FX_SCAT) ||
                                IsEffectActive(FX_STUT);

  // Delegate to note-driven effects (probability, humanize, echo, divide, velramp, flam)
  // Order matters: prob -> velRamp -> humanize -> divide -> scatter ring -> flam -> echo
  // Each effect gets the state slice; a TRUE return from onNoteOn means dropped.

  // Probability (may drop note)
  Effect* prob = GetEffect(FX_PROB);
  if (!clockFxActive && prob && IsProbActiveFor(inst)) {
    if (prob->onNoteOn(m_fx, inst, velocity, pitch)) return FALSE;
  }

  // Velocity Ramp
  Effect* velRamp = GetEffect(FX_VELR);
  if (!clockFxActive && velRamp && IsVelRampActiveFor(inst)) {
    velRamp->onNoteOn(m_fx, inst, velocity, pitch);
  }

  // TRIG-1 keeps out of the "last note" state that the clock-domain effects
  // retrigger: stutter replays m_fx.lastInst and scatter replays the ring, and
  // both are hold/latched (global) effects - TRIG-1 is wired to the
  // per-instrument ones only, so a held SHUF must never tick the sync out.
  // m_fx.lastVel/m_fx.lastMidiNote still follow it: flam (a per-inst effect) reads
  // m_fx.lastVel for its own instrument a few lines below.
  m_fx.lastVel = velocity;
  m_fx.lastMidiNote = pitch;
  if (inst != TRIG_OUT)
    m_fx.lastInst = inst;

  // Division
  Effect* divide = GetEffect(FX_DIV);
  if (!clockFxActive && divide && IsDivideActiveFor(inst)) {
    if (divide->onNoteOn(m_fx, inst, velocity, pitch)) return FALSE;
  }

  // Scatter ring buffer: remember last N notes for multi-instrument retrigger.
  // TRIG-1 is absent from it (see the note above): scatter is a global hold /
  // latch effect, and the sync out is wired to per-instrument effects only. The
  // whole entry is skipped, not just its inst - a half-written slot would pair
  // TRIG-1's velocity with a stale instrument and fire that one on the beat.
  if (inst != TRIG_OUT) {
    m_fx.scatter.ringBuffer[m_fx.scatter.ringHead].inst = inst;
    m_fx.scatter.ringBuffer[m_fx.scatter.ringHead].velocity =
        velocity; // final (humanize-adjusted) velocity
    m_fx.scatter.ringBuffer[m_fx.scatter.ringHead].midiNote = pitch;
    m_fx.scatter.ringHead =
        (byte)((m_fx.scatter.ringHead + 1) % SCATTER_RING_SIZE);
    if (m_fx.scatter.ringCount < 8)
      m_fx.scatter.ringCount++;
  }

  // Humanize
  Effect* humanize = GetEffect(FX_HUMI);
  if (!clockFxActive && humanize && IsHumanizeActiveFor(inst)) {
    humanize->onNoteOn(m_fx, inst, velocity, pitch);
  }

  // Fire the note through the event queue - never inline inside MIDI.read().
  // The inline fire path (DAC write, 20 us mux strobe, trigger DOUT, three
  // MIDI TX bytes) costs ~40 us per note, and running it in the drain made a
  // clock byte queued behind an N-note burst wait N x 40 us before its
  // TRIG-1 arm: the burst term behind the TRIG-1 jitter. Queueing costs ~5 us
  // per note, and ProcessQueue() runs at every DrainMidi() point of the loop,
  // so the note still fires within one loop stage while clock parsing keeps
  // moving.
  // Timing jitter uses signed arithmetic to avoid unsigned underflow; a
  // negative jitter is clamped to "now" (a note can only fire late).
  // A compensating note-off is queued so jittered notes never stick.
  unsigned long target = millis();
  if (!clockFxActive && IsHumanizeActiveFor(inst) && m_fx.humi.timingJitterMsByInst[inst] > 0) {
    int jitter = (int)random(-(int)m_fx.humi.timingJitterMsByInst[inst],
                             (int)m_fx.humi.timingJitterMsByInst[inst] + 1);
    if (jitter > 0)
      target += (unsigned long)jitter;
  }
  m_fx.PushEvent(inst, velocity, pitch, target);
  m_fx.PushEvent(inst, 0, pitch, target + ECHO_GATE_MS);

  // Flam
  Effect* flam = GetEffect(FX_FLAM);
  if (!clockFxActive && flam && IsFlamActiveFor(inst)) {
    flam->onNoteOn(m_fx, inst, velocity, pitch);
  }

  // Echo
  Effect* echo = GetEffect(FX_ECHO);
  if (!clockFxActive && echo && IsEchoActiveFor(inst)) {
    echo->onNoteOn(m_fx, inst, velocity, pitch);
  }

  return TRUE;
}

void FxEngine::ClockTick() {
  // One free-running phase increment per incoming MIDI clock pulse. Every
  // clock-domain effect below derives its hit grid from this counter, so
  // they are all locked to the MIDI clock (and to each other). MIDI Start
  // resets the phase (ResetClockPhase) so the grid anchors to the downbeat.
  m_fx.clockPulses++;

  // Delegate to clock-driven effects. The activity test reads the engine's
  // own state (the trait's default isAnyActive would reach through nullptr
  // pointers - state lives here, not in the trait).
  Effect* roll = GetEffect(FX_ROLL);
  if (roll && IsEffectActive(FX_ROLL)) roll->onClockTick(m_fx);

  Effect* scatter = GetEffect(FX_SCAT);
  if (scatter && IsEffectActive(FX_SCAT)) scatter->onClockTick(m_fx);

  Effect* stutter = GetEffect(FX_STUT);
  if (stutter && IsEffectActive(FX_STUT)) stutter->onClockTick(m_fx);
}

void StutterEffect::onClockTick(FxState& fx) {
  if (!fx.stutter.active || fx.lastInst == 255)
    return;

  byte rate = (byte)constrain(fx.stutter.rate, 1, 8);
  byte interval =
      sRollClocks[rate]; // rate 1..8 -> {96,72,48,24,12,8,6,4} clock ticks
  if (interval == 0)
    interval = 1;

  // Synced to the MIDI clock grid: fire on every interval-th pulse of the
  // free-running clock phase, never on a private counter restarted at
  // activation (that re-phased the stutter away from the beat).
  if (interval > 1 && (fx.clockPulses % interval) != 0)
    return;

  // Hit number for velocity decay (each grid boundary = one hit)
  byte hitNum = fx.stutter.hit++;
  byte vel = (byte)constrain((int)fx.lastVel - (int)hitNum * (int)fx.stutter.velDrop,
                             0, 127);
  if (vel == 0) {
    // Decayed to silence: deactivate stutter
    fx.stutter.active = FALSE;
    fx.stutter.hit = 0;
    return;
  }

  triggerGate.Fire(fx.lastInst, vel);
  if (MidiTxActive(config.TxChannel())) {
    MIDI.sendNoteOn(fx.lastMidiNote, vel, config.TxChannel());
  }
  fx.PushEvent(fx.lastInst, 0, fx.lastMidiNote, millis() + ECHO_GATE_MS);
}

void ScatterEffect::onClockTick(FxState& fx) {
  if (fx.scatter.instMask == 0 || fx.lastInst == 255)
    return;

  // All scatter timing reads the free-running MIDI clock phase, so scatter
  // hits share the one grid with roll/stutter/clock->TRIG (96 pulses = 1 bar
  // at 24 PPQN).
  const unsigned long pulses = fx.clockPulses;

  byte interval = sScatterPulses[fx.scatter.depth - 1];
  // A depth of 10 means "a step on every clock pulse" - interval 1. The last
  // table entry used to be 0, which made pulses / interval below a
  // division by zero; on AVR that traps the CPU and resets the panel. The
  // clamp below makes the invariant local, so a future table edit that
  // reintroduces a 0 cannot take the whole machine down.
  if (interval < 1)
    interval = 1;

  // First-cycle exclusion: skip the first bar after scatter activates
  if (!fx.scatter.firstCycleSkipped) {
    if (pulses - fx.scatter.activationPulse >= 96)
      fx.scatter.firstCycleSkipped = TRUE;
    else
      return; // still in first bar, skip scatter
  }

  // Auto-timed fill: stop after fx.scatter.fillBars bars (96 MIDI clocks/bar at 24
  // PPQN)
  if (!fx.scatter.wasActive) {
    fx.scatter.fillStartBar = pulses;
  }
  fx.scatter.wasActive = fx.scatter.instMask != 0;
  if (fx.scatter.fillBars > 0 && fx.scatter.fillStartBar != 0) {
    if ((pulses - fx.scatter.fillStartBar) / 96 >= fx.scatter.fillBars) {
      fx.scatter.instMask = 0;
      fx.scatter.fillStartBar = 0;
      fx.scatter.fillBars = 0;
      fx.scatter.wasActive = FALSE;
      return; // auto-stopped
    }
  }

  // Synced to the MIDI clock grid: fire on every interval-th pulse of the
  // free-running clock phase.
  if (interval > 1 && (pulses % interval) != 0)
    return;

  // Step within pattern cycle (0-9) - unsigned long, no &0xFF truncation
  unsigned long step = pulses / interval;
  byte stepInCycle = (byte)(step % 10);

  // Get the pattern mask for current scatter type
  unsigned int patternMask = sScatterTypes[fx.scatter.type - 1];

  // Check if this step should play (bit set in pattern mask)
  boolean playStep = (patternMask >> stepInCycle) & 1;

  if (!playStep)
    return;

  // Count set bits in pattern mask for intensity scaling
  byte totalBits = 0;
  for (byte i = 0; i < 10; i++) {
    totalBits = (byte)(totalBits + ((patternMask >> i) & 1));
  }

  // Compute max active steps based on depth (1-10 scale)
  byte maxActive = (byte)max(1, (int)(totalBits * fx.scatter.depth + 5) / 10);

  // Reset fired counter when step wraps to 0 (new cycle, but not on initial
  // step 0)
  if (stepInCycle == 0 && step > 0) {
    fx.scatter.firedCount = 0;
  }

  // Traversal order per type: 0=forward, 1=reverse, 2=ping-pong
  byte traversal = sScatterTraversal[fx.scatter.type - 1];

  // Fire a subset of recent ring-buffer instruments, capped by maxActive
  byte firedThisPulse = 0;
  for (byte r = 0; r < fx.scatter.ringCount && firedThisPulse < maxActive; r++) {
    byte idx;
    if (traversal == 0) { // forward (most recent first)
      idx = (byte)((fx.scatter.ringHead - 1 - r + SCATTER_RING_SIZE) %
                    SCATTER_RING_SIZE);
    } else if (traversal == 1) { // reverse (oldest first)
      idx = (byte)((fx.scatter.ringHead + r) % SCATTER_RING_SIZE);
    } else { // ping-pong
      idx = (byte)((fx.scatter.ringHead - 1 -
                      (r % 2 ? r : -(int)r) + SCATTER_RING_SIZE) %
                    SCATTER_RING_SIZE);
    }

    if (fx.scatter.ringBuffer[idx].inst == 255)
      continue;
    if (!(fx.scatter.instMask & (1U << fx.scatter.ringBuffer[idx].inst)))
      continue;

    // Per-type velocity with depth-scaled accent
    byte baseVel = fx.scatter.ringBuffer[idx].velocity;
    int8_t velDelta = sScatterVelDelta[fx.scatter.type - 1][stepInCycle];
    int accent =
        (velDelta * fx.scatter.depth + 5) / 10; // depth scales ±20 at depth 10
    byte vel = (byte)constrain((int)baseVel + accent, 0, 127);
    if (vel == 0)
      continue;

    byte scatterNote = fx.scatter.ringBuffer[idx].midiNote;
    triggerGate.Fire(fx.scatter.ringBuffer[idx].inst, vel);
    if (MidiTxActive(config.TxChannel())) {
      MIDI.sendNoteOn(scatterNote, vel, config.TxChannel());
    }

    // Per-type gate with depth-scaled ratio
    unsigned long bpm = config.m_seq.bpm;
    if (bpm == 0)
      bpm = 120;
    unsigned long msPerTick = 60000UL / (bpm * 24UL);
    byte gateBase = sScatterGateBase[fx.scatter.type - 1];
    int8_t gateMod = sScatterGateMod[fx.scatter.type - 1][stepInCycle];
    int gateRatio = gateBase + (gateMod * fx.scatter.depth) / 10;
    gateRatio = constrain(gateRatio, 0, 255);
    unsigned long gateMs =
        (msPerTick * (unsigned long)interval * (unsigned long)gateRatio) / 255;

    fx.PushEvent(fx.scatter.ringBuffer[idx].inst, 0, scatterNote,
              (unsigned long)millis() + gateMs);
    firedThisPulse++;
  }
  fx.scatter.firedCount = (byte)(fx.scatter.firedCount + firedThisPulse);

  return;
}

void RollEffect::Fire(FxState& fx) {
  if (!fx.roll.armed || fx.roll.instMask == 0)
    return;

  for (byte inst = 0; inst < 16; inst++) {
    if (!((fx.roll.instMask >> inst) & 1))
      continue;
    // Skip instruments that already have their note on (fire on off->on cycle)
    if ((fx.roll.noteOnMask >> inst) & 1)
      continue;

    const byte note = NoteForInst(inst);
    if (note == 0)
      continue;

    triggerGate.Fire(inst, fx.roll.vel);

    if (MidiTxActive(config.TxChannel())) {
      MIDI.sendNoteOn(note, fx.roll.vel, config.TxChannel());
    }

    fx.roll.noteOnMask |= (1U << inst);
    fx.roll.note[inst] = note;
  }
}

void RollEffect::onClockTick(FxState& fx) {
  if (!fx.roll.armed || fx.roll.instMask == 0)
    return;

  byte divider = sRollClocks[fx.roll.rate];
  if (divider == 0)
    return;

  // Synced to the MIDI clock grid: fire on every divider-th pulse of the
  // free-running clock phase. Arming or re-rating the roll only changes the
  // mask/rate - it must never reset the phase, or an already-armed
  // instrument's pending tick would be skipped (the "missed tick" bug).
  if (divider > 1 && (fx.clockPulses % divider) != 0)
    return;

  // Note-off each armed instrument that currently has its note on
  for (byte inst = 0; inst < 16; inst++) {
    if (!((fx.roll.instMask >> inst) & 1))
      continue;
    if ((fx.roll.noteOnMask >> inst) & 1) {
      triggerGate.Release(inst);
      if (fx.roll.note[inst] != 0 && MidiTxActive(config.TxChannel())) {
        MIDI.sendNoteOff(fx.roll.note[inst], 0, config.TxChannel());
      }
      fx.roll.noteOnMask &= ~(1U << inst);
    }
  }

  Fire(fx);
  fx.roll.hitFlag = TRUE;
}

void FxEngine::ArmRoll(byte inst, byte rate, byte vel) {
  m_fx.roll.instMask |= (1U << inst);
  m_fx.roll.rate = rate;
  m_fx.roll.vel = vel;
  m_fx.roll.armed = TRUE;
  // No clock-phase reset here: the roll grid stays locked to the MIDI clock.
}

void FxEngine::DisarmRoll() {
  m_fx.roll.armed = FALSE;
  m_fx.roll.instMask = 0;
  m_fx.roll.noteOnMask = 0;
  for (byte i = 0; i < 16; i++)
    m_fx.roll.note[i] = 0;
}

void FxEngine::DisarmRollInst(byte inst) {
  m_fx.roll.instMask &= ~(1U << inst);
  m_fx.roll.noteOnMask &= ~(1U << inst);
  m_fx.roll.note[inst] = 0;
  if (m_fx.roll.instMask == 0)
    m_fx.roll.armed = FALSE;
}

void FxEngine::SetRollRate(byte rate) {
  m_fx.roll.rate = rate;
  // No clock-phase reset: a rate change takes effect on the next grid
  // boundary instead of re-phasing the roll.
}

// Scatter state mutators
void FxEngine::SetScatterDepth(byte depth) { m_fx.scatter.depth = depth; }

boolean FxEngine::IsAnyProbActive() const {
  return m_fx.prob.global || m_fx.prob.instMask != 0;
}

boolean FxEngine::IsAnyHumanizeActive() const {
  return m_fx.humi.global || m_fx.humi.instMask != 0;
}

boolean FxEngine::IsAnyEchoActive() const {
  return m_fx.echo.global || m_fx.echo.instMask != 0;
}

boolean FxEngine::IsAnyDivisionActive() const {
  return m_fx.divide.global || m_fx.divide.instMask != 0;
}

boolean FxEngine::IsAnyFlamActive() const {
  return m_fx.flam.global || m_fx.flam.instMask != 0;
}

boolean FxEngine::IsAnyVelRampActive() const {
  return m_fx.velramp.global || m_fx.velramp.instMask != 0;
}

boolean FxEngine::ToggleInstMask(byte fxId, byte inst) {
  unsigned int mask;
  switch (fxId) {
  case FX_PROB:
    mask = m_fx.prob.instMask ^ (1U << inst);
    m_fx.prob.instMask = mask;
    return (mask >> inst) & 1;
  case FX_HUMI:
    mask = m_fx.humi.instMask ^ (1U << inst);
    m_fx.humi.instMask = mask;
    return (mask >> inst) & 1;
  case FX_ECHO:
    mask = m_fx.echo.instMask ^ (1U << inst);
    m_fx.echo.instMask = mask;
    return (mask >> inst) & 1;
  case FX_DIV:
    mask = m_fx.divide.instMask ^ (1U << inst);
    m_fx.divide.instMask = mask;
    return (mask >> inst) & 1;
  case FX_VELR:
    mask = m_fx.velramp.instMask ^ (1U << inst);
    m_fx.velramp.instMask = mask;
    return (mask >> inst) & 1;
  case FX_FLAM:
    mask = m_fx.flam.instMask ^ (1U << inst);
    m_fx.flam.instMask = mask;
    return (mask >> inst) & 1;
  default:
    return FALSE;
  }
}

void FxEngine::ClearInstMask(byte fxId) {
  switch (fxId) {
  case FX_PROB:
    m_fx.prob.instMask = 0;
    break;
  case FX_HUMI:
    m_fx.humi.instMask = 0;
    break;
  case FX_ECHO:
    m_fx.echo.instMask = 0;
    break;
  case FX_DIV:
    m_fx.divide.instMask = 0;
    break;
  case FX_VELR:
    m_fx.velramp.instMask = 0;
    break;
  case FX_FLAM:
    m_fx.flam.instMask = 0;
    break;
  default:
    break;
  }
}

byte FxEngine::BoundParam(byte fxId) const {
  switch (fxId) {
  case FX_HUMI:
    return m_fx.humi.boundParam;
  case FX_ECHO:
    return m_fx.echo.boundParam;
  case FX_FLAM:
    return m_fx.flam.boundParam;
  case FX_STUT:
    return m_fx.stutter.boundParam;
  case FX_SCAT:
    return m_fx.scatter.boundParam;
  default:
    return 0;
  }
}

void FxEngine::CycleBoundParam(byte fxId) {
  const byte n = (fxId < FX_COUNT) ? kFxDefs[fxId].nParams : 1;
  if (n < 2)
    return;
  switch (fxId) {
  case FX_HUMI:
    m_fx.humi.boundParam = (byte)((m_fx.humi.boundParam + 1) % n);
    break;
  case FX_ECHO:
    m_fx.echo.boundParam = (byte)((m_fx.echo.boundParam + 1) % n);
    break;
  case FX_FLAM:
    m_fx.flam.boundParam = (byte)((m_fx.flam.boundParam + 1) % n);
    break;
  case FX_STUT:
    m_fx.stutter.boundParam = (byte)((m_fx.stutter.boundParam + 1) % n);
    break;
  case FX_SCAT:
    m_fx.scatter.boundParam = (byte)((m_fx.scatter.boundParam + 1) % n);
    break;
  default:
    break;
  }
}

byte FxEngine::SelectedInst(byte fxId) const {
  switch (fxId) {
  case FX_PROB:
    return m_fx.prob.perInstSel;
  case FX_HUMI:
    return m_fx.humi.perInstSel;
  case FX_ECHO:
    return m_fx.echo.perInstSel;
  case FX_DIV:
    return m_fx.divide.perInstSel;
  case FX_VELR:
    return m_fx.velramp.perInstSel;
  case FX_FLAM:
    return m_fx.flam.perInstSel;
  default:
    return 0;
  }
}

unsigned int FxEngine::InstMask(byte fxId) const {
  switch (fxId) {
  case FX_PROB:
    return m_fx.prob.instMask;
  case FX_HUMI:
    return m_fx.humi.instMask;
  case FX_ECHO:
    return m_fx.echo.instMask;
  case FX_DIV:
    return m_fx.divide.instMask;
  case FX_VELR:
    return m_fx.velramp.instMask;
  case FX_FLAM:
    return m_fx.flam.instMask;
  case FX_SCAT:
    return m_fx.scatter.instMask;
  default:
    return 0;
  }
}

byte FxEngine::BoundValue(byte fxId, byte inst) const {
  switch (fxId) {
  case FX_PROB:
    return m_fx.prob.valueByInst[inst];
  case FX_HUMI:
    return BoundParam(fxId) == 0 ? m_fx.humi.velJitterByInst[inst]
                                  : m_fx.humi.timingJitterMsByInst[inst];
  case FX_ECHO:
    switch (BoundParam(fxId)) {
    case 0:
      return m_fx.echo.repeatsByInst[inst];
    case 1:
      return m_fx.echo.gapMsByInst[inst];
    default:
      return m_fx.echo.velDropByInst[inst];
    }
  case FX_DIV:
    return m_fx.divide.everyByInst[inst];
  case FX_VELR:
    return m_fx.velramp.amountByInst[inst];
  case FX_FLAM:
    return BoundParam(fxId) == 0 ? m_fx.flam.delayMs[inst]
                                  : m_fx.flam.velDrop[inst];
  case FX_SCAT:
    switch (BoundParam(fxId)) {
    case 0:
      return m_fx.scatter.depth;
    case 1:
      return m_fx.scatter.type;
    default:
      return m_fx.scatter.fillBars;
    }
  case FX_STUT:
    return BoundParam(fxId) == 0 ? m_fx.stutter.rate : m_fx.stutter.velDrop;
  default:
    return 0;
  }
}

int FxEngine::AdjustBoundParam(byte fxId, int delta) {
  if (fxId >= FX_COUNT)
    return 0;
  const byte bound = BoundParam(fxId);
  const int minV = kFxDefs[fxId].params[bound].min;
  const int maxV = kFxDefs[fxId].params[bound].max;
  const byte inst = SelectedInst(fxId);
  int v = (int)BoundValue(fxId, inst) + delta;
  if (v < minV)
    v = minV;
  if (v > maxV)
    v = maxV;
  // Write the clamped value back through the effect's own setter path.
  switch (fxId) {
  case FX_PROB:
    m_fx.prob.valueByInst[inst] = (byte)v;
    break;
  case FX_HUMI:
    if (bound == 0)
      m_fx.humi.velJitterByInst[inst] = (byte)v;
    else
      m_fx.humi.timingJitterMsByInst[inst] = (byte)v;
    break;
  case FX_ECHO:
    if (bound == 0)
      m_fx.echo.repeatsByInst[inst] = (byte)v;
    else if (bound == 1)
      m_fx.echo.gapMsByInst[inst] = (byte)v;
    else
      m_fx.echo.velDropByInst[inst] = (byte)v;
    break;
  case FX_DIV:
    m_fx.divide.everyByInst[inst] = (byte)v;
    break;
  case FX_VELR:
    m_fx.velramp.amountByInst[inst] = (byte)v;
    break;
  case FX_FLAM:
    if (bound == 0)
      m_fx.flam.delayMs[inst] = (byte)v;
    else
      m_fx.flam.velDrop[inst] = (byte)v;
    break;
  case FX_SCAT:
    if (bound == 0)
      m_fx.scatter.depth = (byte)v;
    else if (bound == 1)
      m_fx.scatter.type = (byte)v;
    else
      m_fx.scatter.fillBars = (byte)v;
    break;
  case FX_STUT:
    if (bound == 0)
      m_fx.stutter.rate = (byte)v;
    else
      m_fx.stutter.velDrop = (byte)v;
    break;
  default:
    break;
  }
  return v;
}

// Global-scope twin of AdjustBoundParam, used by the hold gesture (scope
// "ALL"): one clamped value written to every instrument, so the turn is
// audible on all voices at once - the same uniform write the config pages
// do. Effects without a per-inst array (stutter) hold a scalar, so the
// write collapses to the one field via SetBoundValue.
int FxEngine::AdjustGlobalBoundParam(byte fxId, int delta) {
  if (fxId >= FX_COUNT)
    return 0;
  const byte bound = BoundParam(fxId);
  const int minV = kFxDefs[fxId].params[bound].min;
  const int maxV = kFxDefs[fxId].params[bound].max;
  // Read at instrument 0: outside per-inst mode the parameter screen shows
  // inst 0's value with scope ALL (RenderParamScreen), so the adjusted value
  // matches what is displayed.
  int v = (int)BoundValue(fxId, 0) + delta;
  if (v < minV)
    v = minV;
  if (v > maxV)
    v = maxV;
  byte *arr = GetInstValueArray(fxId, bound);
  if (arr) {
    for (byte inst = 0; inst < NBR_INST; inst++)
      arr[inst] = (byte)v;
  } else {
    SetBoundValue(fxId, 0, (byte)v);
  }
  return v;
}

// The 300 ms hold-to-enable rule's effect side: when the effect is disabled
// everywhere, a hold enables it globally, seeding the parameters that still
// sit at their default so a fresh enable sounds like the effect, not silence.
void FxEngine::EnableGlobalIfDisabled(byte fxId) {
  Effect* effect = GetEffect(fxId);
  if (effect && !IsEffectActive(fxId)) {
    // The flag flip every effect gets (no-op for the clock effects, which
    // have no global flag), then the per-effect default seeding. A trait
    // that only seeded left the effect enabled-but-inactive.
    SetGlobal(fxId, TRUE);
    effect->onGlobalEnable(m_fx);
  }
}


// --- Unified per-effect state access implementations -----------------------
// These replace the 93 hand-written case FX_ arms across consumers.
// Each delegates to the existing per-effect members, so the engine code
// (ProcessNoteOn, ClockTick, etc.) continues to use direct member access.

boolean FxEngine::IsEffectActive(byte fxId) const {
  switch (fxId) {
  case FX_PROB:   return m_fx.prob.global || m_fx.prob.instMask != 0;
  case FX_HUMI:   return m_fx.humi.global || m_fx.humi.instMask != 0;
  case FX_ECHO:   return m_fx.echo.global || m_fx.echo.instMask != 0;
  case FX_DIV:    return m_fx.divide.global || m_fx.divide.instMask != 0;
  case FX_VELR:   return m_fx.velramp.global || m_fx.velramp.instMask != 0;
  case FX_FLAM:   return m_fx.flam.global || m_fx.flam.instMask != 0;
  case FX_SCAT:   return m_fx.scatter.instMask != 0;
  case FX_STUT:   return m_fx.stutter.active;
  case FX_ROLL:   return m_fx.roll.instMask != 0;
  default:        return FALSE;
  }
}

byte *FxEngine::GetInstValueArray(byte fxId, byte bound) {
  switch (fxId) {
  case FX_PROB:
    return m_fx.prob.valueByInst;
  case FX_HUMI:
    return bound == 0 ? m_fx.humi.velJitterByInst : m_fx.humi.timingJitterMsByInst;
  case FX_ECHO:
    switch (bound) {
    case 0: return m_fx.echo.repeatsByInst;
    case 1: return m_fx.echo.gapMsByInst;
    default: return m_fx.echo.velDropByInst;
    }
  case FX_DIV:
    return m_fx.divide.everyByInst;
  case FX_VELR:
    return m_fx.velramp.amountByInst;
  case FX_FLAM:
    return bound == 0 ? m_fx.flam.delayMs : m_fx.flam.velDrop;
  default:
    return nullptr; // scatter/stutter/roll have dedicated accessors
  }
}

const byte *FxEngine::GetInstValueArray(byte fxId, byte bound) const {
  return const_cast<FxEngine *>(this)->GetInstValueArray(fxId, bound);
}

boolean FxEngine::GetGlobal(byte fxId) const {
  switch (fxId) {
  case FX_PROB:   return m_fx.prob.global;
  case FX_HUMI:   return m_fx.humi.global;
  case FX_ECHO:   return m_fx.echo.global;
  case FX_DIV:    return m_fx.divide.global;
  case FX_VELR:   return m_fx.velramp.global;
  case FX_FLAM:   return m_fx.flam.global;
  default:        return FALSE;
  }
}

void FxEngine::SetGlobal(byte fxId, boolean v) {
  switch (fxId) {
  case FX_PROB:   m_fx.prob.global = v; break;
  case FX_HUMI:   m_fx.humi.global = v; break;
  case FX_ECHO:   m_fx.echo.global = v; break;
  case FX_DIV:    m_fx.divide.global = v; break;
  case FX_VELR:   m_fx.velramp.global = v; break;
  case FX_FLAM:   m_fx.flam.global = v; break;
  default:        break;
  }
}

unsigned int FxEngine::GetInstMask(byte fxId) const {
  switch (fxId) {
  case FX_PROB:   return m_fx.prob.instMask;
  case FX_HUMI:   return m_fx.humi.instMask;
  case FX_ECHO:   return m_fx.echo.instMask;
  case FX_DIV:    return m_fx.divide.instMask;
  case FX_VELR:   return m_fx.velramp.instMask;
  case FX_FLAM:   return m_fx.flam.instMask;
  case FX_SCAT:   return m_fx.scatter.instMask;
  default:        return 0;
  }
}

void FxEngine::SetInstMask(byte fxId, unsigned int m) {
  switch (fxId) {
  case FX_PROB:   m_fx.prob.instMask = m; break;
  case FX_HUMI:   m_fx.humi.instMask = m; break;
  case FX_ECHO:   m_fx.echo.instMask = m; break;
  case FX_DIV:    m_fx.divide.instMask = m; break;
  case FX_VELR:   m_fx.velramp.instMask = m; break;
  case FX_FLAM:   m_fx.flam.instMask = m; break;
  case FX_SCAT:   m_fx.scatter.instMask = m; break;
  default:        break;
  }
}

byte FxEngine::GetPerInstSel(byte fxId) const {
  switch (fxId) {
  case FX_PROB:   return m_fx.prob.perInstSel;
  case FX_HUMI:   return m_fx.humi.perInstSel;
  case FX_ECHO:   return m_fx.echo.perInstSel;
  case FX_DIV:    return m_fx.divide.perInstSel;
  case FX_VELR:   return m_fx.velramp.perInstSel;
  case FX_FLAM:   return m_fx.flam.perInstSel;
  default:        return 0;
  }
}

void FxEngine::SetPerInstSel(byte fxId, byte v) {
  if (v >= NBR_INST) v = 0;
  switch (fxId) {
  case FX_PROB:   m_fx.prob.perInstSel = v; break;
  case FX_HUMI:   m_fx.humi.perInstSel = v; break;
  case FX_ECHO:   m_fx.echo.perInstSel = v; break;
  case FX_DIV:    m_fx.divide.perInstSel = v; break;
  case FX_VELR:   m_fx.velramp.perInstSel = v; break;
  case FX_FLAM:   m_fx.flam.perInstSel = v; break;
  default:        break;
  }
}

byte FxEngine::GetBoundParam(byte fxId) const {
  switch (fxId) {
  case FX_HUMI:   return m_fx.humi.boundParam;
  case FX_ECHO:   return m_fx.echo.boundParam;
  case FX_FLAM:   return m_fx.flam.boundParam;
  case FX_STUT:   return m_fx.stutter.boundParam;
  case FX_SCAT:   return m_fx.scatter.boundParam;
  default:        return 0;
  }
}

void FxEngine::SetBoundParam(byte fxId, byte v) {
  const byte n = (fxId < FX_COUNT) ? kFxDefs[fxId].nParams : 1;
  if (v >= n) v = 0;
  switch (fxId) {
  case FX_HUMI:   m_fx.humi.boundParam = v; break;
  case FX_ECHO:   m_fx.echo.boundParam = v; break;
  case FX_FLAM:   m_fx.flam.boundParam = v; break;
  case FX_STUT:   m_fx.stutter.boundParam = v; break;
  case FX_SCAT:   m_fx.scatter.boundParam = v; break;
  default:        break;
  }
}

byte FxEngine::GetBoundValue(byte fxId, byte inst) const {
  const byte bound = GetBoundParam(fxId);
  const byte *arr = GetInstValueArray(fxId, bound);
  if (arr) return arr[inst];
  return BoundValue(fxId, inst); // delegates to existing per-effect method
}

void FxEngine::SetBoundValue(byte fxId, byte inst, byte v) {
  const byte bound = GetBoundParam(fxId);
  byte *arr = GetInstValueArray(fxId, bound);
  if (arr) { arr[inst] = v; return; }
  // Scatter/stutter/roll
  switch (fxId) {
  case FX_SCAT:
    if (bound == 0) m_fx.scatter.depth = v;
    else if (bound == 1) m_fx.scatter.type = v;
    else m_fx.scatter.fillBars = v;
    break;
  case FX_STUT:
    if (bound == 0) m_fx.stutter.rate = v;
    else m_fx.stutter.velDrop = v;
    break;
  case FX_ROLL:
    if (bound == 0) m_fx.roll.rate = v;
    break;
  default: break;
  }
}

// ============================================================================
// Effect behaviour trait implementations (internal seam, was Effect.cpp)
// ============================================================================

// Effect instances
ProbabilityEffect gProbEffect;
HumanizeEffect gHumanizeEffect;
EchoEffect gEchoEffect;
DivideEffect gDivideEffect;
VelRampEffect gVelRampEffect;
FlamEffect gFlamEffect;
ScatterEffect gScatterEffect;
StutterEffect gStutterEffect;
RollEffect gRollEffect;

Effect* gEffects[FX_COUNT] = {
  &gProbEffect,    // FX_PROB
  &gHumanizeEffect, // FX_HUMI
  &gEchoEffect,    // FX_ECHO
  &gDivideEffect,  // FX_DIV
  &gVelRampEffect, // FX_VELR
  &gFlamEffect,    // FX_FLAM
  &gScatterEffect, // FX_SCAT
  &gStutterEffect, // FX_STUT
  &gRollEffect,    // FX_ROLL
};

// --- ProbabilityEffect ---
boolean ProbabilityEffect::onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) {
  // Probability effect - randomly drop notes (per-instrument value).
  // The value is the keep chance in percent: 0 drops every note, 100 drops
  // none. No "value > 0" guard - a zero keep chance is the drop-everything
  // setting, not the off switch (being off is the global flag / inst mask).
  if (random(100) >= fx.prob.valueByInst[inst])
    return TRUE; // note dropped
  return FALSE;
}

void ProbabilityEffect::onGlobalEnable(FxState& fx) {
  // Seed default-valued instruments
  for (byte i = 0; i < NBR_INST; i++)
    if (fx.prob.valueByInst[i] == FX_PROB_DEFAULT)
      fx.prob.valueByInst[i] = FX_PROB_SEED;
}

// --- HumanizeEffect ---
boolean HumanizeEffect::onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) {
  // Humanize: randomize velocity (per-instrument)
  if (fx.humi.velJitterByInst[inst] > 0) {
    velocity = (byte)constrain(
        velocity + random(-fx.humi.velJitterByInst[inst],
                          fx.humi.velJitterByInst[inst] + 1),
        0, 127);
  }
  // Timing jitter handled by the engine (queues delayed event)
  return FALSE;
}

void HumanizeEffect::onGlobalEnable(FxState& fx) {
  for (byte i = 0; i < NBR_INST; i++)
    if (fx.humi.velJitterByInst[i] == FX_HUMI_VEL_JITTER_DEFAULT)
      fx.humi.velJitterByInst[i] = FX_HUMI_VEL_JITTER_SEED;
}

// --- EchoEffect ---
boolean EchoEffect::onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) {
  // Echo: schedule repeats with velocity decay
  byte repeats = fx.echo.repeatsByInst[inst];
  if (repeats > 0) {
    byte gapMs = fx.echo.gapMsByInst[inst];
    byte velDrop = fx.echo.velDropByInst[inst];
    byte echoVel = velocity;
    unsigned long echoTime = millis();
    for (byte r = 0; r < repeats; r++) {
      echoVel = (byte)constrain(echoVel - velDrop, 0, 127);
      unsigned long noteOnTime = echoTime + (unsigned long)(r + 1) * gapMs;
      fx.PushEvent(inst, echoVel, pitch, noteOnTime);
      fx.PushEvent(inst, 0, pitch, noteOnTime + ECHO_GATE_MS);
    }
  }
  return FALSE;
}

void EchoEffect::onGlobalEnable(FxState& fx) {
  for (byte i = 0; i < NBR_INST; i++)
    if (fx.echo.repeatsByInst[i] == FX_ECHO_REPEATS_DEFAULT)
      fx.echo.repeatsByInst[i] = FX_ECHO_REPEATS_SEED;
}

// --- DivideEffect ---
boolean DivideEffect::onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) {
  // Division check - play only every Nth note (per-instrument)
  if (fx.divide.everyByInst[inst] > 1) {
    fx.divide.counterByInst[inst]++;
    if (fx.divide.counterByInst[inst] % fx.divide.everyByInst[inst] != 0)
      return TRUE; // note dropped
  }
  return FALSE;
}

void DivideEffect::onGlobalEnable(FxState& fx) {
  for (byte i = 0; i < NBR_INST; i++)
    if (fx.divide.everyByInst[i] == FX_DIVIDE_DEFAULT)
      fx.divide.everyByInst[i] = FX_DIVIDE_SEED;
}

// --- VelRampEffect ---
boolean VelRampEffect::onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) {
  // Velocity Ramp: apply per-note velocity offset
  if (fx.velramp.amountByInst[inst] > 0) {
    velocity = (byte)constrain((int)velocity + (int)fx.velramp.amountByInst[inst],
                               0, 127);
  }
  return FALSE;
}

void VelRampEffect::onGlobalEnable(FxState& fx) {
  for (byte i = 0; i < NBR_INST; i++)
    if (fx.velramp.amountByInst[i] == FX_VEL_RAMP_DEFAULT)
      fx.velramp.amountByInst[i] = FX_VEL_RAMP_SEED;
}

// --- FlamEffect ---
boolean FlamEffect::onNoteOn(FxState& fx, byte inst, byte& velocity, byte pitch) {
  // Flam: secondary damped hit for flam-capable instruments
  if (fx.flam.delayMs[inst] > 0 && InstFlamCapable(inst)) {
    byte flamVel =
        (byte)constrain((int)fx.lastVel - (int)fx.flam.velDrop[inst], 1, 127);
    unsigned long now = millis();
    fx.PushEvent(inst, flamVel, pitch, now + fx.flam.delayMs[inst]);
    fx.PushEvent(inst, 0, pitch, now + fx.flam.delayMs[inst] + ECHO_GATE_MS);
  }
  return FALSE;
}

void FlamEffect::onGlobalEnable(FxState& fx) {
  // Flam doesn't seed - just enables global
  // (no per-inst defaults to override)
}

// Clock-domain effects (Scatter/Stutter/Roll): their onClockTick bodies live
// further up in this file, next to the lookup tables they index.
