#ifndef HardwareIO_h
#define HardwareIO_h

#include "types.h"
#include <SPI.h>

// Instrument -> (chip, address lane, inhibit strobe) routing table.
// This used to be an eleven-case switch inside SetMuxTrigMidi() whose every
// branch repeated the DAC write and the PORTA lane write; the only differences
// were which lane and which inhibit strobe, which is exactly what these three
// fields hold. Keeping the table here (rather than in the .cpp) lets the
// host-compiled tests exercise the same routing data the firmware uses.
struct MuxRoute {
  byte inst;
  byte lane;      // index into HardwareIO::m_muxAddr
  boolean second; // FALSE = first mux (MUX_INH1), TRUE = second (MUX_INH2)
};

static const MuxRoute kMuxRoutes[] = {
    {BD, 2, FALSE}, {SD, 1, FALSE}, {LT, 0, FALSE},  {MT, 3, FALSE},
    {HT, 4, FALSE}, {RM, 1, TRUE},  {HC, 0, TRUE},   {OH, 2, TRUE},
    {CH, 2, TRUE},  {RIDE, 4, TRUE}, {CRASH, 3, TRUE},
};

static const byte MUX_ROUTE_COUNT =
    (byte)(sizeof(kMuxRoutes) / sizeof(MuxRoute));

// Number of pads that map to each instrument: the panel addresses drums by
// pad, not by voice, so a two-pad instrument collapses onto one trigger lane.
static const byte MUX_INST_PAD_COUNT[NBR_INST] = {
    0, 0, 2, 0, 0, 0, 0, 0, 2, 2, 2, 2, 0, 0, 2, 2};

// The ports module: every pin, shift register, DAC, mux strobe and timer of
// the ATmega1284 in one place (DIN scan, DOUT trig/LED, SPI, PORTA lanes).
class HardwareIO {
public:
  void InitIO();
  void ScanDin();
  void ScanDinBoot();
  void SetDoutLed(unsigned int stepLed, unsigned int configLed, byte menuLed);
  void SetDoutTrig(unsigned int trig);
  void SetDacA(int value);

  // Mux routing (merged from the Mux module)
  void SetMuxTrigMidi(byte inst, byte velocity);
  void SelectFirstMux();
  void SelectSecondMux();
  // True when inst is one of the trigger voices that owns a mux lane.
  boolean HasRoute(byte inst) const {
    for (byte i = 0; i < MUX_ROUTE_COUNT; i++)
      if (kMuxRoutes[i].inst == inst)
        return TRUE;
    return FALSE;
  }

  // Start the free-running trigger-gate clock (Timer2; merged from the
  // TimerManager module). See HardwareIO.cpp for why this is the only timer
  // configuration on this build.
  void StartTriggerClock();
  // Timer1 CTC 250 us tick; its COMPA ISR toggles the blinkVeryFast phase
  // (upstream CountPPQN parity) and refreshes the dim LED register. It touches
  // no GPIO: TRIG-1 is the TRIG_OUT voice, gated by TriggerGate.
  void StartBlinkTimer();

  byte m_dinSr[5] = {0};
  byte m_tempDin[5][2] = {{0}};
  unsigned long m_debounceTimer = 0;
  SPISettings m_SPIset{4000000, MSBFIRST, SPI_MODE0};
  SPISettings m_SPIset_f{4000000, MSBFIRST, SPI_MODE0};
  volatile unsigned int m_lastDoutTrig = 0;

  byte m_muxAddr[5] = {B0, B10000000, B1000000, B11000000, B100000};

  // Pad -> instrument. The panel addresses drums by pad, not by voice, so a
  // two-pad instrument (the crash cymbal, the ride, the closed and open
  // hi-hats) collapses onto one trigger lane and one voice id. This is the
  // single mapping (TriggerGate's old kPadToInst copy is gone).
  byte m_padToInst[NBR_STEP_BTN] = {BD, BD, SD, SD, LT, LT, MT,    MT,
                                    HT, HT, RM, HC, CH, OH, CRASH, RIDE};
};

extern HardwareIO hardware;

#endif
