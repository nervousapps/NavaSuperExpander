#include "ExpanderLoop.h"
#include "types.h"
#include <Arduino.h>
#include <MIDI.h>
#include "MidiFx.h"
#include "TriggerGate.h"
#include "InputManager.h"
#include "FxGestures.h"
#include "Encoder.h"
#include "Display.h"
#include "LedManager.h"
#include "SequencerConfig.h"
#include "VoiceSelection.h"
#include "HardwareIO.h"

ExpanderLoop expanderLoop;

// One iteration of the expander event loop, exposed as the testable seam:
// host tests pump ExpanderStep() directly instead of driving the whole while
// loop through a body-counting hack.
// DrainMidi() runs at four points - top of the loop, after the queue/tick
// stage, after the panel scan, and after the LCD stage - so a byte's wait is
// bounded by the stage it arrives in, not by a whole loop. The LCD stage (the
// idle galaxy repaints every 200 ms) and the DIN scan are the two stages that
// can run for milliseconds; the rest cost microseconds.
void ExpanderLoop::Step() {
#if DEBUG
  DIN_START_LOW;
  delayMicroseconds(1);
  DIN_START_HIGH;
#endif

  midiFx.DrainMidi();
  // The queue runs after EVERY drain, not only here: notes are queued by the
  // parse (ProcessNoteOn) so the drain itself stays byte-cheap, and their
  // hardware fire (DAC/strobe/DOUT/TX, ~40 us) happens once the ring is
  // empty - a clock byte is therefore never stuck behind a note's fire path.
  midiFx.ProcessQueue();
  triggerGate.Tick();
  midiFx.DrainMidi();
  midiFx.ProcessQueue();
  // Panel scan, split by layer: raw edges (InputManager::ScanPanel), then the
  // FX gesture policy consuming them (FxGestures::Poll), then the non-FX
  // panel modes (InputManager::PanelModes).
  inputs.ScanPanel();
  fxGestures.Poll();
  inputs.PanelModes();

  // Scan encoder in expander mode (updates encoder.m_encStep for EncGet calls
  // below). Stays after the panel stages so the gestures consume the
  // m_encStep of the previous loop — exactly one scan per loop.
  encoder.EncScan();
  midiFx.DrainMidi();
  midiFx.ProcessQueue();

    // Blink phases are owned exclusively by the millis() toggles below
  // ([B-05]). The counter-driven pair that used to sit here toggled
  // m_blinkVeryFast and m_blinkTempo a second time each loop, at a different
  // rate, so the two writers fought and the blink collapsed into a near-dead
  // average - mute and scatter-latch LEDs looked permanently lit. One owner,
  // one period, per flag.

  // Message line timeout handling (hold messages preserved while LAST_STEP or SHIFT+pad held)
  display.MsgLineTick(millis(), voiceSelection);

  // [B-05] blinkFast (100ms) and blinkTempo (250ms) step from millis() here.
  // blinkVeryFast does NOT step here: it is owned by the Timer1 COMPA ISR
  // (HardwareIO::StartBlinkTimer), which toggles it on a fixed 250 us tick
  // like upstream v1.0.1's CountPPQN did on every PPQN tick - a loop-driven
  // toggle inherited the loop's jitter (the galaxy animation made the mute
  // button blink instead of dim), and an ISR keeps the phase rate constant.
  static unsigned long blinkFastMs = 0, blinkTempoMs = 0;
  const unsigned long blinkNow = millis();
  if (blinkNow - blinkFastMs >= 100) {
    blinkFastMs = blinkNow;
    voiceSelection.SetBlinkFast(!voiceSelection.GetBlinkFast());
  }
  if (blinkNow - blinkTempoMs >= 250) {
    blinkTempoMs = blinkNow;
    voiceSelection.SetBlinkTempo(!voiceSelection.GetBlinkTempo());
  }

  leds.SetLedsExpander();

  config.SeqConfigurationExpander();
  display.LcdUpdate(); // expander screen + galaxy rendered each loop
  midiFx.DrainMidi();         // bytes that arrived during the LCD stage
  midiFx.ProcessQueue();
}
