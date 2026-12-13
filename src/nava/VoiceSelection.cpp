#include "VoiceSelection.h"
#include "TriggerGate.h"
#include "HardwareIO.h"

VoiceSelection voiceSelection;

// MuteLedsOrder mapping (pad -> LED bit).
const unsigned int VoiceSelection::kMuteLedsOrder[16] = {
    0x03,  0x03,  0x0C,  0x0C,  0x30,   0x30,   0xC0,   0xC0,
    0x300, 0x300, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000};

VoiceSelection::VoiceSelection() {
  // Member initializers already zero-initialized.
}

void VoiceSelection::Init() {
  // Already zero-initialized.
}

void VoiceSelection::ToggleMute(byte inst) {
  m_muteInst ^= (1U << inst);
}

void VoiceSelection::SetMute(byte inst, boolean on) {
  if (on)
    m_muteInst |= (1U << inst);
  else
    m_muteInst &= ~(1U << inst);
}

void VoiceSelection::ClearAllMutes() {
  m_muteInst = 0;
  m_mutePending = 0;
}

void VoiceSelection::SetTempMute(byte inst, boolean on) {
  if (on)
    m_tempMuteInst |= (1U << inst);
  else
    m_tempMuteInst &= ~(1U << inst);
}

void VoiceSelection::SetSolo(byte inst) {
  // Solo is exclusive: only one instrument can be soloed.
  m_soloInst = (1U << inst);
}

void VoiceSelection::ClearSolo() {
  m_soloInst = 0;
}

void VoiceSelection::ToggleGate(byte inst) {
  m_gateInst ^= (1U << inst);
}

void VoiceSelection::SetGate(byte inst, boolean on) {
  if (on)
    m_gateInst |= (1U << inst);
  else
    m_gateInst &= ~(1U << inst);
}

unsigned int VoiceSelection::GetActiveMuteMask() const {
  unsigned int mute = m_muteInst | m_tempMuteInst;
  if (m_soloInst)
    mute &= ~TriggerGate::ExpandHatVoices(m_soloInst);
  return mute;
}

