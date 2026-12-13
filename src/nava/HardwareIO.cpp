#include "HardwareIO.h"
#include "Encoder.h"
#include "LedManager.h"
#include "TriggerGate.h"
#include "VoiceSelection.h"
#include <SPI.h>
#include <WireN.h>

#define SPI_ATOMIC_BEGIN                                                       \
  {                                                                            \
    uint8_t _sreg_spi = SREG;                                                  \
    cli()
#define SPI_ATOMIC_END                                                         \
  SREG = _sreg_spi;                                                            \
  }

void HardwareIO::InitIO() {
  DDRB = DDRB | B11011000;
  DDRD = DDRD | B11110000;
  DDRA = DDRA | B11101100;
  TRIG_HIGH;
  pinMode(DIN_START_PIN, OUTPUT);
  pinMode(DIN_CLK_PIN, OUTPUT);
  pinMode(TRIG1_PIN, OUTPUT);
  pinMode(TRIG2_PIN, OUTPUT);
  pinMode(ENC_PINA, INPUT);
  pinMode(ENC_PINB, INPUT);
  SPI.begin();
  Wire.begin();
}

void HardwareIO::ScanDin() {
  if ((millis() - m_debounceTimer) > DEBOUNCE_TIME) {
    m_debounceTimer = millis();
    SPI_ATOMIC_BEGIN;
    SPI.beginTransaction(m_SPIset_f);
    SW_CS_HIGH;
    m_tempDin[0][0] = SPI.transfer(0);
    m_tempDin[1][0] = SPI.transfer(0);
    m_tempDin[2][0] = SPI.transfer(0);
    m_tempDin[3][0] = SPI.transfer(0);
    m_tempDin[4][0] = SPI.transfer(0);
    SW_CS_LOW;
    SPI.endTransaction();
    SPI_ATOMIC_END;

    encoder.m_encSwValue[0] = ENC_SW_GET;

    for (int a = 0; a < 5; a++) {
      if (m_tempDin[a][0] == m_tempDin[a][1])
        m_dinSr[a] = m_tempDin[a][0];
    }
    if (encoder.m_encSwValue[0] == encoder.m_encSwValue[1])
      encoder.m_encSwState = encoder.m_encSwValue[0];
  }

  SPI_ATOMIC_BEGIN;
  SPI.beginTransaction(m_SPIset_f);
  SW_CS_HIGH;
  m_tempDin[0][1] = SPI.transfer(0);
  m_tempDin[1][1] = SPI.transfer(0);
  m_tempDin[2][1] = SPI.transfer(0);
  m_tempDin[3][1] = SPI.transfer(0);
  m_tempDin[4][1] = SPI.transfer(0);
  SW_CS_LOW;
  SPI.endTransaction();
  SPI_ATOMIC_END;

  encoder.m_encSwValue[1] = ENC_SW_GET;
}

void HardwareIO::SetDoutLed(unsigned int stepLed, unsigned int configLed,
                            byte menuLed) {
  SPI_ATOMIC_BEGIN;
  SPI.beginTransaction(m_SPIset_f);
  LED_CS_LOW;
  SPI.transfer(byte(stepLed >> 8));
  SPI.transfer(byte(stepLed));
  SPI.transfer(byte(configLed >> 8));
  SPI.transfer(byte(configLed));
  SPI.transfer(byte(menuLed));
  LED_CS_HIGH;
  SPI.endTransaction();
  SPI_ATOMIC_END;
}

void HardwareIO::SetDoutTrig(unsigned int value) {
  SPI_ATOMIC_BEGIN;
  SPI.beginTransaction(m_SPIset_f);
  TRIG_CS_LOW;
  SPI.transfer(byte(value >> 8));
  SPI.transfer(byte(value));
  TRIG_CS_HIGH;
  SPI.endTransaction();
  m_lastDoutTrig = value;
  SPI_ATOMIC_END;
}

void HardwareIO::SetDacA(int velocity) {
  if (velocity < 0)
    velocity = 0;
  if (velocity > MAX_VEL)
    velocity = MAX_VEL;
  unsigned int milliVolt = (unsigned int)velocity << 5;
  unsigned int command = 0;
  command |= 0x1000U;
  command |= (milliVolt & 0x0FFF);
  SPI_ATOMIC_BEGIN;
  SPI.beginTransaction(m_SPIset_f);
  DAC_CS_LOW;
  SPI.transfer((byte)(command >> 8));
  SPI.transfer((byte)(command & 0xFF));
  DAC_CS_HIGH;
  SPI.endTransaction();
  SPI_ATOMIC_END;
}

void HardwareIO::ScanDinBoot() {
  SPI_ATOMIC_BEGIN;
  SPI.beginTransaction(m_SPIset);
  SW_CS_HIGH;
  SPI.transfer(0);
  SPI.transfer(0);
  SPI.transfer(0);
  SPI.transfer(0);
  SPI.transfer(0);
  SW_CS_LOW;
  SPI.endTransaction();
  SPI_ATOMIC_END;
}

// ============================================================================
// Mux routing (merged from the Mux module)
// ============================================================================

// Routing table lives in Mux.h (kMuxRoutes / MUX_ROUTE_COUNT) so the
// host-compiled tests exercise the same data the firmware fires with.

void HardwareIO::SetMuxTrigMidi(byte inst, byte velocity) {
  for (byte i = 0; i < MUX_ROUTE_COUNT; i++) {
    if (kMuxRoutes[i].inst != inst)
      continue;
    SetDacA(velocity);
    // Lane value loaded first so the atomic window covers only the PORTA
    // read-modify-write itself.
    const byte lane = m_muxAddr[kMuxRoutes[i].lane];
    // [B-06] This read-modify-write shares PORTA with TRIG-1's bit 2, so it
    // stays atomic. History: the Timer1 ISR used to raise TRIG-1's release with
    // an atomic sbi while the clock path armed it with a NON-atomic PORTA
    // read-modify-write. A write whose PORTA read landed before the ISR's sbi
    // but whose write landed after committed a stale bit 2 - the release edge
    // was lost, the pulse stretched to a whole clock-divider period, and the
    // next TRIG_LOW found the line already low, so the slave unit missed a clock
    // advance ("slowing down / losing sync", note-correlated and therefore
    // invisible to the host suite). No ISR touches PORTA any more (TRIG-1 is the
    // TRIG_OUT voice, fired and expired by TriggerGate on one deadline), so the
    // guard is now belt-and-braces; it costs ~1 us inside a window the DAC
    // transaction above already holds, and it is what stops a future ISR from
    // reintroducing the same race.
    SPI_ATOMIC_BEGIN;
    PORTA = (PORTA & 0b00011111) | lane;
    SPI_ATOMIC_END;
    if (kMuxRoutes[i].second)
      SelectSecondMux();
    else
      SelectFirstMux();
    return;
  }
}

void HardwareIO::SelectFirstMux() {
  delayMicroseconds(15);
  MUX_INH1_LOW;
  delayMicroseconds(5);
  MUX_INH1_HIGH;
}

void HardwareIO::SelectSecondMux() {
  delayMicroseconds(15);
  MUX_INH2_LOW;
  delayMicroseconds(5);
  MUX_INH2_HIGH;
}
// ============================================================================
// Timer2 trigger-gate clock (merged from the TimerManager module)
// ============================================================================

// Timer 2 is the trigger-gate clock.
//
// Every voice the panel can fire is a gate: the output shift register holds
// the trigger bit high for a fixed length, then it is cleared. The length is
// measured against this timer, so the timer has to be free-running.
//
// It runs in normal mode with a /1024 prescaler: one tick is 64 us at 16 MHz,
// and LedManager::TriggerOffTimer() polls it to turn each voice off after 31
// ticks - about 2 ms, the gate the panel has always used.
//
// This timer used to have two jobs. The master-clock build ran it in CTC mode
// with the compare-match interrupt enabled, so the sequencer's tick was an
// ISR. Expander mode needs no such tick - the clock arrives over MIDI - so
// this build runs the timer as a plain counter and deliberately leaves the
// interrupt off.
//
// The boot sequence configured BOTH: InitTrigTimer() set the CTC mode and
// enabled the interrupt, and SetSeqSync() - called a few lines later - overwrote
// it with this configuration and disabled the interrupt again. The first
// configuration could never take effect, and the ISR it enabled could never
// fire. There is one configuration now, and it is this one.
void HardwareIO::StartTriggerClock() {
  TCCR2A = 0;                                   // normal mode
  TCCR2B = _BV(CS22) | _BV(CS21) | _BV(CS20);  // /1024: one tick is 64 us
  TIMSK2 = 0;                                   // no interrupt: this is a
                                                // counter, not a tick source
}

void HardwareIO::StartBlinkTimer() {
  uint8_t _sreg_blink = SREG;
  cli();
  TCCR1A = 0;                       // CTC mode (WGM12 in TCCR1B)
  TCCR1B = _BV(WGM12) | _BV(CS11); // prescaler 8: 2 counts per us at 16 MHz
  OCR1A = 499;                     // compare every 500 counts: 250 us tick
  TCNT1 = 0;
  TIMSK1 = _BV(OCIE1A);
  SREG = _sreg_blink;
}

// [B-05] The blinkVeryFast phase - the one the dim LEDs read as a half-lit
// light - is toggled here, not in the expander loop: upstream v1.0.1 did the
// same in CountPPQN (Timer1 ISR), and only an ISR keeps the phase rate
// constant when the loop stalls for milliseconds on LCD writes (idle galaxy),
// which is exactly what turned the dim into a visible blink. While any bit in
// leds.m_dimLedMask dims (the mute button outside mute mode with mutes
// latched, an FX button left armed on instruments) the ISR also refreshes
// the LED register itself, so a stalled loop cannot alias the fast phase
// into a slow one.
// SPI is safe from here: the loop wraps every transfer in cli()/SREG-restore,
// so this ISR only ever runs between transactions, never inside one.
// Nothing in here touches PORTA: TRIG-1 is the TRIG_OUT voice, fired and
// expired by the loop-side gate (TriggerGate), and every other PORTA writer
// is either loop-only or inside its own critical section. The old ISR-driven
// TRIG-1 expiry raced a loop-side non-atomic arm and lost falling edges under
// note load; with no ISR PORTA access at all, that class of bug is gone.
ISR(TIMER1_COMPA_vect) {
  voiceSelection.SetBlinkVeryFast(!voiceSelection.GetBlinkVeryFast());
  const unsigned int dimMask = leds.m_dimLedMask;
  if (!dimMask)
    return; // nothing dims: the loop's SetLedsExpander() owns the register
  const unsigned int want = voiceSelection.GetBlinkVeryFast() ? dimMask : 0U;
  if ((leds.m_configLed & dimMask) == want)
    return; // register already shows this phase
  leds.m_configLed = (leds.m_configLed & ~dimMask) | want;
  hardware.SetDoutLed(leds.m_displayStepLeds, leds.m_configLed, leds.m_menuLed);
}
