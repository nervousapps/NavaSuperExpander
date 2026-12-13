//-------------------------------------------------
//                  NAVA v1.x
//                  main program
//-------------------------------------------------

/////////////////////Include////////////////////
#include "nava/types.h"
#include <Arduino.h>
#include <LiquidCrystal.h>
#include <MIDI.h>
#include <SPI.h>
#include <WireN.h>

#if DEBUG
#include <MemoryFree.h>
#endif

#include "nava/Display.h"
#include "nava/Encoder.h"
#include "nava/HardwareIO.h"
#include "nava/InputManager.h"
#include "nava/LedManager.h"
#include "nava/MidiFx.h"
#include "nava/ExpanderLoop.h"
#include "nava/MidiHandler.h"
#include "nava/HardwareIO.h"
#include "nava/VoiceSelection.h"
#include "nava/SequencerConfig.h"
#include "nava/Storage.h"
#include "nava/SysExHandler.h"
#include "nava/HardwareIO.h"
#include "nava/TriggerGate.h"

HardwareIO hardware;
InputManager inputs;
LedManager leds;
Display display;
SequencerConfig config;
Storage storage;
MidiHandler midi;
SysExHandler sysex;

////////////////////////Setup//////////////////////
void setup() {
  hardware.InitIO();
  inputs.InitButtonCounter();

  hardware.SetDoutTrig(0);
  hardware.SetDoutLed(0, 0, 0);

  // The trigger-gate clock. Started before anything can fire a gate, so no
  // voice is ever timed against a stopped counter.
  hardware.StartTriggerClock();
  // The blink clock: its Timer1 ISR owns the blinkVeryFast phase (upstream
  // CountPPQN parity), so the dim LED stays steady even when the expander loop
  // stalls on LCD writes.
  hardware.StartBlinkTimer();
  triggerGate.Init();

  display.LcdBufInit();
  display.m_lcd.begin(16, 2);
  display.m_lcd.createChar(LCD_BAR_LIGHT, display.m_fontBarLight);
  display.m_lcd.createChar(LCD_BAR_FULL, display.m_fontBarFull);
  display.m_lcd.createChar(LCD_GLYPH_NOTE, display.m_font5);

  hardware.ScanDinBoot();

  storage.LoadSeqSetup();

  config.m_seq.sync = EXPANDER;
  hardware.SetDoutTrig(0);
  hardware.SetMuxTrigMidi(RM, 0);

  MIDI.begin();
  midi.ApplyRxChannel();
  MIDI.turnThruOff();
  MIDI.setHandleSystemExclusive(SysExHandler::HandleSystemExclusive_cb);
  MIDI.setHandleNoteOn(MidiHandler::HandleNoteOn_cb);
  MIDI.setHandleNoteOff(MidiHandler::HandleNoteOff_cb);
  MIDI.setHandleClock(MidiHandler::HandleClock_cb);

  config.ApplyExpanderMode();

  // Initialize the FX module with its panel dependencies
  midiFx.Init(&display, &inputs, &leds, &voiceSelection,
              &encoder, &config);

#if DEBUG
  Serial.begin(115200);
  Serial.print("freeMemory()=");
  Serial.println(freeMemory());
#endif
  sei();

  //-----------------------------------------------

  // Boot animation: LCD frames only (no LED animation), then fall through
  // to the normal Expander screen drawn by LcdUpdate().
  display.BootAnimation();

  display.LcdUpdate();
}

////////////////////////Loop///////////////////////
// One iteration of the expander event loop (the host tests pump the same seam)
void loop() { expanderLoop.Step(); }
