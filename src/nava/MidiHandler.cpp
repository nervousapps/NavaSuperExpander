#include "MidiHandler.h"
#include "HardwareIO.h"
#include "LedManager.h"
#include "MidiFx.h"
#include "HardwareIO.h"
#include "SequencerConfig.h"
#include "TriggerGate.h"
#include "VoiceSelection.h"
#include <MIDI.h>

void MidiHandler::HandleClock() {
  if (config.IsExpanderMode()) {
    // ClockTick advances the shared MIDI clock phase first, so every
    // clock-domain effect (roll, scatter, stutter) fires on the same grid:
    // pulse % divider == 0.
    //
    // TRIG-1 has no clock driver any more. The clock->TRIG one-shot was
    // removed 2026-11-30: its arm was a non-atomic
    // PORTA read-modify-write that raced the Timer1 ISR release, and under
    // note load it lost falling edges - the pulse stretched to a whole
    // divider period and the next one found the line already low. TRIG-1 is
    // an instrument now (voice TRIG_OUT), fired by its own note (TRIG1_NOTE)
    // through the same gate as the drums, so a master that wants TRIG-1 to
    // follow its clock simply plays the note on that clock.
    midiFx.ClockTick();
    return;
  }
}

void MidiHandler::ConnectMidiHandleNote() {
  MIDI.setHandleNoteOn(HandleNoteOn_cb);
  MIDI.setHandleNoteOff(HandleNoteOff_cb);
}

void MidiHandler::ApplyRxChannel() {
  MIDI.setInputChannel(MidiRxInputChannel(config.RxChannel()));
}

void MidiHandler::HandleNoteOn(byte channel, byte pitch, byte velocity) {
  if (channel != config.RxChannel())
    return;

  // No special case for TRIG-1 here: note 60 maps to the TRIG_OUT voice in
  // InstForNote(), so it takes the same path as a drum - the FX chain in
  // expander mode, the gate elsewhere. Which effects may reach it is decided
  // inside MidiFx by FxActiveForInst() (per-instrument masks only, never the
  // global flag), and the gate/mute path in TriggerGate already silences bit 0.
  // A NoteOn with velocity 0 is a NoteOff by MIDI convention.
  if (velocity == 0) {
    const byte inst = InstForNote(pitch);
    if (inst != 255 && !(midiFx.IsRollArmed() && midiFx.IsRollInstArmed(inst)))
      triggerGate.Release(inst);
    return;
  }

  if (config.IsExpanderMode()) {
    midiFx.ProcessNoteOn(channel, pitch, velocity);
    return;
  }

  const byte inst = InstForNote(pitch);
  if (inst != 255)
    triggerGate.Fire(inst, velocity);
}

void MidiHandler::HandleNoteOff(byte channel, byte pitch, byte velocity) {
  (void)velocity; // note-off velocity is not used
  if (channel != config.RxChannel())
    return;
  // TRIG-1 is an ordinary voice here too (InstForNote maps its note to
  // TRIG_OUT): the note-off only ends the pulse early when GATE mode owns bit 0
  // (upstream's gate behaviour); otherwise the 2 ms gate deadline ends it,
  // exactly like every other voice.
  // While an instrument rolls, its gate belongs to the roll grid
  // (ExpanderRollClockTick owns the note-off/note-on pairs), so an incoming
  // note-off is skipped past here: releasing mid-grid would chop the roll's
  // current hit and leave the lane low until the next tick.
  const byte inst = InstForNote(pitch);
  if (inst != 255 && !(midiFx.IsRollArmed() && midiFx.IsRollInstArmed(inst)))
    triggerGate.Release(inst);
}

void MidiHandler::HandleNoteOn_cb(byte channel, byte note, byte velocity) {
  midi.HandleNoteOn(channel, note, velocity);
}

void MidiHandler::HandleNoteOff_cb(byte channel, byte note, byte velocity) {
  midi.HandleNoteOff(channel, note, velocity);
}

void MidiHandler::HandleClock_cb() { midi.HandleClock(); }