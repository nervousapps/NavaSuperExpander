#ifndef VoiceSelection_h
#define VoiceSelection_h

#include "types.h"

// Voice selection module: owns mute/solo/gate state and rules.
// The LED writer (LedManager) consumes masks from this module.

class VoiceSelection {
public:
  VoiceSelection();

  // Initialize state (called once at boot).
  void Init();

  // Mute state: instruments that are muted.
  void ToggleMute(byte inst);
  void SetMute(byte inst, boolean on);
  boolean IsMuted(byte inst) const { return m_muteInst & (1U << inst); }
  unsigned int GetMuteMask() const { return m_muteInst; }
  // Clear every instrument mute and the pending-mute blink mask (encoder
  // release in mute mode clears mutes and solo together).
  void ClearAllMutes();

  // Temporary mute state (e.g., for roll).
  void SetTempMute(byte inst, boolean on);
  unsigned int GetTempMuteMask() const { return m_tempMuteInst; }

  // Solo state: exactly one instrument can be soloed.
  void SetSolo(byte inst);
  void ClearSolo();
  unsigned int GetSoloMask() const { return m_soloInst; }
  boolean HasSolo() const { return m_soloInst != 0; }

  // Gate state (bank mode).
  void ToggleGate(byte inst);
  void SetGate(byte inst, boolean on);
  unsigned int GetGateMask() const { return m_gateInst; }

  // LAST_STEP hold state (for roll).
  void SetLastStepHeld(boolean held) { m_lastStepHeld = held; }
  boolean IsLastStepHeld() const { return m_lastStepHeld; }

  // Pending mute (for blink feedback in mute mode).
  void SetMutePending(unsigned int mask) { m_mutePending = mask; }
  unsigned int GetMutePending() const { return m_mutePending; }

  // Bank/mute mode flags.
  void SetBankLed(boolean on) { m_bankLed = on; }
  void SetMuteLed(boolean on) { m_muteLed = on; }
  boolean IsBankLed() const { return m_bankLed; }
  boolean IsMuteLed() const { return m_muteLed; }

  // Show trig LEDs flag.
  void SetShowTrigLeds(boolean on) { m_showTrigLeds = on; }
  boolean GetShowTrigLeds() const { return m_showTrigLeds; }

  // The effective mute mask: mutes + temp mutes, minus solo expansion.
  unsigned int GetActiveMuteMask() const;

  // Last step LEDs (for trigger LED timeout).
  void UpdateLastStepLeds(unsigned int stepLeds) { m_lastStepLeds = stepLeds; }
  unsigned int GetLastStepLeds() const { return m_lastStepLeds; }

  // Trigger time tracking (for gate timeout).
  void SetTriggerTime(byte inst, byte time) { m_triggerTime[inst] = time; }
  byte GetTriggerTime(byte inst) const { return m_triggerTime[inst]; }
  byte GetCurTriggerTime() const { return m_cur_triggerTime; }
  void SetCurTriggerTime(byte t) { m_cur_triggerTime = t; }

  // Blink phases (driven by Expander loop).
  void SetBlinkTempo(boolean v) { m_blinkTempo = v; }
  void SetBlinkFast(boolean v) { m_blinkFast = v; }
  void SetBlinkVeryFast(boolean v) { m_blinkVeryFast = v; }
  boolean GetBlinkTempo() const { return m_blinkTempo; }
  boolean GetBlinkFast() const { return m_blinkFast; }
  boolean GetBlinkVeryFast() const { return m_blinkVeryFast; }

  // MuteLedsOrder mapping (pad -> LED bit).
  static const unsigned int kMuteLedsOrder[16];

private:
  unsigned int m_muteInst = 0;
  unsigned int m_tempMuteInst = 0;
  unsigned int m_soloInst = 0;
  unsigned int m_gateInst = 0;
  unsigned int m_mutePending = 0;
  unsigned int m_lastStepLeds = 0;
  boolean m_bankLed = FALSE;
  boolean m_muteLed = FALSE;
  boolean m_lastStepHeld = FALSE;
  byte m_showTrigLeds = 0;
  byte m_triggerTime[16] = {0};
  byte m_cur_triggerTime = 0;
  volatile boolean m_blinkTempo = TRUE;
  volatile boolean m_blinkFast = TRUE;
  volatile boolean m_blinkVeryFast = FALSE;
};

extern VoiceSelection voiceSelection;

#endif