#ifndef TriggerGate_h
#define TriggerGate_h

#include "types.h"

// The trigger gate module: owns firing, gate timing, and voice expansion.
// Replaces scattered logic in MidiHandler, LedManager, and MidiFx.
// The host test harness observes PORTA/TCNT2/SPI via the existing register stubs.
// Header needs only types.h; the .cpp pulls in HardwareIO/LedManager/MidiFx.

class TriggerGate {
public:
  TriggerGate();

  // Initialize the gate state (called once at boot).
  void Init();

  // Called once per Expander loop iteration to expire gates.
  void Tick();

  // Fire a voice's trigger gate (called from MidiHandler on NoteOn).
  // Returns FALSE if the voice is muted/gated.
  boolean Fire(byte inst, byte velocity);

  // Release a voice's trigger gate (called from MidiHandler on NoteOff).
  void Release(byte inst);

  // TRIG-1 is not a special case: it is the voice TRIG_OUT (instrument 0),
  // fired by its own MIDI note (TRIG1_NOTE) through Fire()/SetGate() below,
  // and expired by Tick() like every other gate. Its pulse width is the
  // standard ~2 ms gate deadline; there is no second driver and no ISR
  // expiry, which is what the clock->TRIG one-shot had (a non-atomic PORTA
  // arm racing the ISR release, losing falling edges under note load).


  // Instrument -> LED step index mapping (for trigger LEDs).
  // 16 = no LED for this instrument.
  static const byte kInstToStepIdx[16];

  // Hi-hat voice expansion: CH and OH are decay variants of the one HH voice.
  static unsigned int ExpandHatVoices(unsigned int mask);

  // Check if a voice is currently gated on.
  boolean IsGated(byte inst) const { return m_gateMask & (1U << inst); }

  // Get the current gate mask for external consumers (e.g., TRIG-1).
  unsigned int GetGateMask() const { return m_gateMask; }

  // --- Test accessors ---
  unsigned int *GateMaskPtr() { return &m_gateMask; }
  byte *GateDeadlinePtr(byte inst) { return &m_gateDeadline[inst]; }

private:
  // Set a voice's gate on/off, updating hardware registers and LED map.
  void SetGate(byte inst, boolean on, byte velocity);

  // Per-voice gate deadline (TCNT2 value when gate should expire).
  byte m_gateDeadline[16] = {0};

  // Which voices currently have an active gate. Bit 0 is TRIG-1 (TRIG_OUT):
  // it has no shift-register bit, but it is gated exactly like the rest.
  unsigned int m_gateMask = 0;
};

extern TriggerGate triggerGate;

#endif