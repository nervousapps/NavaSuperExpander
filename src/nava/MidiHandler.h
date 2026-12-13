#ifndef MidiHandler_h
#define MidiHandler_h

#include "types.h"

class MidiHandler {
public:
  void HandleNoteOn(byte channel, byte pitch, byte velocity);
  void HandleNoteOff(byte channel, byte note, byte velocity);
  void HandleClock();
  // TRIG-1 (voice TRIG_OUT) is fired and released from here, by its own note
  // (TRIG1_NOTE); its expiry is the standard gate deadline in TriggerGate.
  void ConnectMidiHandleNote();
  // Point the MIDI library at the unit's configured input channel. The library
  // filters incoming note messages on one channel, so a setup that changes the
  // RX channel only takes effect once the library is told about it.
  void ApplyRxChannel();
  // MidiTrigOn/Off moved to TriggerGate.
  static void HandleNoteOn_cb(byte channel, byte note, byte velocity);
  static void HandleNoteOff_cb(byte channel, byte note, byte velocity);
  static void HandleClock_cb();

  // Note: the old per-instrument retrigger latch (m_instWasMidiTrigged) was
  // dropped with MidiTrigOn [5b34cbe] - a retrigger of a held note now re-fires
  // the voice (gate extends, new velocity is written), which is what the
  // compensating queue note-offs are for.
};

extern MidiHandler midi;

#endif
