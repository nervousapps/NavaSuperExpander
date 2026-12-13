#include "TriggerGate.h"
#include "HardwareIO.h"
#include "MidiFx.h"
#include "LedManager.h"
#include "VoiceSelection.h"

TriggerGate triggerGate;

// Instrument -> LED step index mapping (for trigger LEDs).
// 16 = no LED for this instrument. [5b34cbe] de-duplicated this with
// MidiFx's roll table and used 15 as the sentinel - but 15 is RIDE's real
// pad, so any hat/ACC/EXT fire would have lit the ride pad. 16 matches the
// pre-existing LedManager::m_ledMap and both consumers' guards (< 16 /
// >= NBR_STEP_BTN) reject it.
const byte TriggerGate::kInstToStepIdx[16] = {16, 16, 8, 10, 11, 16, 15, 14,
                                              0,  2,  4, 6,  16, 16, 12, 13};

TriggerGate::TriggerGate() {
  // Member initializers already zero-initialized.
}

void TriggerGate::Init() {
  // Ensure hardware is in a known state.
  hardware.SetDoutTrig(0);
  TRIG_HIGH; // TRIG-1 idles high: its pulses are the falling edges
  m_gateMask = 0;
}

void TriggerGate::Tick() {
  unsigned long now = TCNT2; // free-running timer2 counter

  // Expire gates based on TCNT2 deadlines. Inst 0 is TRIG-1: it is gated
  // through this very loop, on the same ~2 ms deadline as the voices, so
  // there is exactly one expiry owner for every output the panel has.
  // HH_SLCT (1) is skipped: it selects the hat decay, it is never a gate.
  for (byte inst = 0; inst < 12; inst++) {
    if (inst == HH_SLCT)
      continue;
    if (m_gateMask & (1U << inst)) {
      // Check if deadline passed (8-bit wraparound-safe comparison).
      if ((byte)(now - m_gateDeadline[inst]) > 31) {
        SetGate(inst, FALSE, 0);
      }
    }
  }
}

boolean TriggerGate::Fire(byte inst, byte velocity) {
  // Mute/gate check.
  unsigned int mute = voiceSelection.GetActiveMuteMask();
  if (mute & (1U << inst))
    return FALSE;

  SetGate(inst, TRUE, velocity);
  return TRUE;
}

void TriggerGate::Release(byte inst) {
  // The gate bit says the voice is routed through the gate path; the live
  // gate mask is what says a pulse is actually open. Once Tick() has expired
  // the ~2 ms pulse, a late note-off must NOT touch the hardware: the extra
  // SetMuxTrigMidi(inst, 0) (DAC zero + a second-mux inhibit strobe on the
  // hat/CV lanes) lands ~18 ms after the pulse and disturbs the CV latch of
  // the next fire - which read as every-other-tap sounding wrong. A note-off
  // that arrives during the open pulse still chops it, exactly as before.
  const byte trigInst = (inst == CH || inst == OH) ? HH : inst;
  if ((voiceSelection.GetGateMask() & (1U << inst)) &&
      (m_gateMask & (1U << trigInst))) {
    // Gated-off voices also get their velocity CV zeroed (as MidiTrigOff did).
    hardware.SetMuxTrigMidi(inst, 0);
    SetGate(inst, FALSE, 0);
  }
}

void TriggerGate::SetGate(byte inst, boolean on, byte velocity) {
  // CH/OH are decay variants of the single HH voice: they fire the HH
  // trigger bit, so the gate Tick() must expire is HH's. [5b34cbe] tracked
  // the gate under CH/OH themselves (bits 14/15, outside the Tick scan), so
  // after a hat note the HH trigger bit stayed set forever.
  const byte trigInst = (inst == CH || inst == OH) ? HH : inst;

  if (on) {
    m_gateMask |= (1U << trigInst);
    // Store the fire time, not fire+31: Tick() expires the gate once
    // (TCNT2 - fire) > 31, i.e. a ~32-tick pulse (~2 ms at /1024) exactly like
    // v1.0's TriggerOffTimer. [5b34cbe] stored TCNT2+31 here, so the >31 check
    // made every trigger pulse ~63 ticks (~4 ms) - twice as long as the
    // known-good build, which holds the voice's trigger input open too long
    // and swallows the attack transient (most audible on BD).
    m_gateDeadline[trigInst] = TCNT2;

    if (trigInst == TRIG_OUT) {
      // TRIG-1: no velocity CV, no analog-mux lane, no trigger shift-register
      // bit and no step LED (kInstToStepIdx[TRIG_OUT] is the 16 sentinel).
      // The output is PORTA bit 2, and it rides exactly the gate every other
      // output rides - one deadline, one expiry owner (Tick), no second
      // driver to race it.
      TRIG_LOW;
    } else {
      // Velocity CV + analog-mux lane for this voice: the DAC write and PORTA
      // lane/strobe that make the voice sound at the played velocity. This was
      // MidiTrigOn's mux.SetMuxTrigMidi(inst, velocity) call, dropped when this
      // module absorbed MidiTrigOn [5b34cbe] - without it no note reaches the
      // DAC and only the boot-time lane (RM, 0V) ever gets a CV.
      hardware.SetMuxTrigMidi(inst, velocity);
    }

    if (inst == OH) {
      hardware.SetDoutTrig((1U << HH) |
                           (hardware.m_lastDoutTrig & (~(1U << HH_SLCT))));
    } else if (inst == CH) {
      hardware.SetDoutTrig((1U << HH) |
                           (hardware.m_lastDoutTrig | (1U << HH_SLCT)));
    } else if (trigInst != TRIG_OUT) {
      hardware.SetDoutTrig((1 << inst) | hardware.m_lastDoutTrig);
    }
    voiceSelection.SetTriggerTime(trigInst, TCNT2);

    // Trigger LED for showTrigLeds.
    if (voiceSelection.GetShowTrigLeds()) {
      byte stepIdx = kInstToStepIdx[inst];
      if (stepIdx < 16) {
        leds.m_stepLeds |= (1U << stepIdx);
      }
    }
  } else {
    m_gateMask &= ~(1U << trigInst);
    if (trigInst == TRIG_OUT) {
      TRIG_HIGH;
      return;
    }
    hardware.SetDoutTrig((~(1U << trigInst)) & hardware.m_lastDoutTrig);
    // Clear step LEDs if no gates remain (except HH_SLCT).
    if ((hardware.m_lastDoutTrig & (~(1U << HH_SLCT))) == 0) {
      leds.m_stepLeds = 0;
    }
  }
}

// TRIG-1 has no expiry of its own: it is the TRIG_OUT voice, so Tick() expires
// it on the same ~2 ms deadline as every drum. One gate mechanism, one expiry
// owner, one driver (its own note, TRIG1_NOTE) - which is what the old
// clock->TRIG-1 one-shot never had.

unsigned int TriggerGate::ExpandHatVoices(unsigned int mask) {
  if (mask & ((1U << CH) | (1U << OH)))
    mask |= (1U << HH);
  if (mask & (1U << HH))
    mask |= (1U << CH) | (1U << OH);
  return mask;
}
