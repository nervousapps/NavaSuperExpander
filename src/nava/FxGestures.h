#ifndef FxGestures_h
#define FxGestures_h

#include "types.h"

// The FX gesture policy layer (C4): InputManager only publishes raw panel
// edges (ScanPanel); this class consumes them and drives the MidiFx gesture
// API. ExpanderLoop::Step() orchestrates the two layers plus the non-FX
// panel modes:
//   inputs.ScanPanel();  fxGestures.Poll();  inputs.PanelModes();
class FxGestures {
public:
  // One frame of FX gesture policy: LAST_STEP/roll edges, patch save/recall,
  // the six FX-button tap/hold gestures, per-instrument mode pads + encoder,
  // scatter latch/hold, roll arm/rate. Publishes the two flags below for
  // InputManager::PanelModes().
  void Poll();

  // TRUE while an FX gesture owns the pads this frame (latched per-inst mode,
  // LAST_STEP roll arm, SHUF scatter mask): the mute/bank pad paths yield.
  boolean PadsOwnedByFx() const { return m_padsOwnedByFx; }

  // TRUE while patch save/recall owns the whole panel: all non-FX panel
  // modes are suppressed, exactly like the config menu.
  boolean FxOwnsPanel() const { return m_fxOwnsPanel; }

  // The encoder-owner id computed this frame (ENC_OWN_*; 0 = free). The
  // mute-mode encoder-release path consults it via PanelModes().
  byte EncOwner() const { return m_encOwner; }

private:
  void ScatterInstSelect();
  void ScatterParamControl(boolean encFree);
  void HoldGesture(byte fxId, byte ownId, byte encOwner);

  boolean m_padsOwnedByFx = FALSE;
  boolean m_fxOwnsPanel = FALSE;
  byte m_encOwner = 0;
  // [GAP-13] instruments whose mute was lifted for roll, restored on disarm
  // and on LAST_STEP release
  unsigned int m_rollUnmutedInstMask = 0;
};

extern FxGestures fxGestures;

#endif
