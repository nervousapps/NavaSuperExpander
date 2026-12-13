//-------------------------------------------------
//                  NAVA v1.x
//                    types.h
//
// Constants, enums, POD structs, and pure inline helpers.
// NO mutable globals here - mutable state lives as class member variables
//-------------------------------------------------

#ifndef types_h
#define types_h

// Arduino type compatibility for host compilation
#ifndef ARDUINO
#include <stdint.h>
#include <string.h>
#include <stdio.h>
typedef uint8_t byte;
typedef uint8_t boolean;
typedef uint16_t word;
typedef uint16_t unsigned_int_avr;
#define PROGMEM
#define bitRead(x, n) (((x) >> (n)) & 1)
#define bitWrite(x, n, b) ((x) = ((x) & ~(1 << (n))) | ((b) << (n)))
#define bitSet(x, n) ((x) |= (1 << (n)))
#define bitClear(x, n) ((x) &= ~(1 << (n)))
#define millis() 0
#define cli()
#define SREG 0
// avr-libc itoa() for the host build. Written out by hand instead of via
// sprintf(): clang deprecates sprintf on the host, and the buffers here are
// fixed FX_NUM_BUF-sized stack arrays whose bound snprintf would need anyway.
// Base 10 only - every firmware call site passes 10. The minus sign goes
// through long so INT_MIN survives the 32-bit host int.
static inline char *itoa(int value, char *buf, int base) {
  if (base != 10) {
    buf[0] = 0;
    return buf;
  }
  char tmp[12];
  int n = 0;
  unsigned long v =
      (value < 0) ? (unsigned long)(-(long)value) : (unsigned long)value;
  do {
    tmp[n++] = (char)('0' + (v % 10));
    v /= 10;
  } while (v);
  char *p = buf;
  if (value < 0)
    *p++ = '-';
  while (n > 0)
    *p++ = tmp[--n];
  *p = 0;
  return buf;
}
// Arduino's binary-literal macros (hardware/arduino/avr/binary.h). Only the
// values this firmware writes into DDR/PORT registers are listed; the real
// header defines every length/value combination.
#define B0 0
#define B1 1
#define B10 2
#define B100 4
#define B1000 8
#define B10000 16
#define B100000 32
#define B1000000 64
#define B10000000 128
#define B11000000 192
#define B11011000 216
#define B11101100 236
#define B11110000 240
// pgmspace shims: the LCD string tables at the bottom of this file live in
// PROGMEM, so the host build needs the accessors too.
#define PGM_P const char *
#define PSTR(s) (s)
inline char pgm_read_byte(const char *p) { return *p; }
inline uintptr_t pgm_read_word(const char *const *p) {
  return (uintptr_t)*p;
}
inline void strcpy_P(char *dst, const char *src) {
  while ((*dst++ = *src++)) {
  }
}
#else
#include <Arduino.h>
#include <avr/pgmspace.h>
typedef unsigned int unsigned_int_avr;
#endif

#include <stdint.h>

// Firmware identity
#define FW_VERSION "1.1.0"
#ifndef FW_BUILD
#define FW_BUILD "nobuild"
#endif
#ifndef FW_DATE
#define FW_DATE "--------"
#endif

// DEBUG
#define DEBUG 0

// MIDI
#define MAX_MIDI_CHAN 16
#define MIDI_CHAN_OFF 17 // "notes off, SysEx on"

// Button
#define BTN_PLAY B10000000
#define BTN_STOP B1
#define BTN_LASTSTEP B1000000
#define BTN_SHUF B100000
#define BTN_TRK B1000
#define BTN_INST B10000
#define BTN_SHIFT B1000
#define BTN_CLEAR B100
#define BTN_BACK B100
#define BTN_FWD B10
#define BTN_NUM B1
#define BTN_PTRN B10000000
#define BTN_TAP B1000000
#define BTN_DIR B100000
#define BTN_GUIDE B10000
#define BTN_BANK B1
#define BTN_MUTE B10
#define BTN_TEMPO B100
#define BTN_ENTER B1000
#define BTN_ENCODER B100
#define ENC_SW_GET (PINB & BTN_ENCODER)
#define ENC_PINA 0
#define ENC_PINB 1
#define HOLD_TIME 1000
#define DOUBLE_TAP_TIME 400
#define NBR_STEP_BTN 16

// LCD
#define MAX_CUR_POS 4
#define CONF_PAGE_BEHAV 1
#define CONF_PAGE_HAT 2
#define CONF_PAGE_SYNC 3
#define CONF_PAGE_PROB 4
#define CONF_PAGE_HUMI 5
#define CONF_PAGE_ECHO 6
#define CONF_PAGE_DIV 7
#define CONF_PAGE_VELR 8
#define CONF_PAGE_FLAM 9
#define CONF_PAGE_SYSEX 10
#define CONF_PAGE_FW 11
#define MAX_CONF_PAGE 11

// Utility
#define TRUE 1
#define FALSE 0
#define ON 1
#define OFF 0

// Sequencer
#define NBR_INST 16
#define MAX_VEL 127
#define MIN_BPM 30
#define MAX_BPM 250
#define DEFAULT_BPM 120
#define MASTER 0
#define SLAVE 1
#define EXPANDER 2

// --- External EEPROM geometry (24LC1025, 128 KB) ----------------------------
// Single source of truth for the page layout. Storage.cpp and SysExHandler.cpp
// both include these instead of keeping private copies: the copies had already
// drifted apart, and SysEx dump/restore was addressing page 0 instead of the
// setup page. Never change OFFSET_SETUP - saved user setups live there.
// MAX_PTRN / MAX_TRACK are retained from the legacy pattern/track bank only to
// keep OFFSET_SETUP where it has always been; no pattern data is read or
// written on this build.
//
// The offsets are absolute byte addresses, so the chain is computed in 32
// bits. On AVR an int is 16 bits: 896 * 128 does not fit, and the product
// wrapped to 49152. The I2C transaction still came out right - the bank select
// plus the wrapped 16-bit address happen to add back up to 122944 - but the
// constant then meant something different on AVR than it did on the host, and
// the compiler said so on every build. Cast to unsigned long instead.
#define EEP_PAGE_SIZE 64
#define EEP_MAX_PTRN 128
#define EEP_MAX_TRACK 16
#define EEP_PTRN_SIZE 896
#define EEP_TRACK_SIZE 512
#define EEP_PTRN_OFFSET 0
#define EEP_TRACK_OFFSET ((unsigned long)EEP_PTRN_SIZE * EEP_MAX_PTRN)
#define EEP_BANK_OFFSET                                                        \
  (EEP_TRACK_OFFSET + ((unsigned long)EEP_TRACK_SIZE * EEP_MAX_TRACK))
#define OFFSET_SETUP (EEP_BANK_OFFSET + EEP_PAGE_SIZE) // 122944 - do not change

// Patch save/recall slots: 4 x 64-byte EEPROM pages per slot (256 bytes),
// starting right after the setup page. Never change OFFSET_PATCH_BASE - saved
// patches live there. 8 slots occupy 123008 .. 125055, inside the 128 KB
// device. Page 0 of each slot holds metadata (magic, flags, masks, scalars,
// param indices, mode); pages 1-3 hold per-instrument parameter values.
#define OFFSET_PATCH_BASE (OFFSET_SETUP + EEP_PAGE_SIZE) // 123008 - do not change
#define PATCH_PAGES_PER_SLOT 4
#define NBR_PATCH_SLOTS 8
#define PATCH_MAGIC 0x5A // byte 0 of a patch page: written when non-empty

// The setup page must sit at the same absolute address on every target: the
// host tool derives the same number from this header, and a saved setup that
// moved would be left behind in the old place. The assertion is what stops a
// future edit from reintroducing an overflow that only shows up on AVR.
static_assert(OFFSET_SETUP == 122944UL,
              "OFFSET_SETUP must stay at 122944: every saved setup lives there");

// Trig out and dinsynchro
#define TRIG_HIGH (PORTA |= (uint8_t)(1 << 2))
#define TRIG_LOW (PORTA &= (uint8_t)~(1 << 2))
#define TRIG1_PIN 26
#define TRIG2_PIN 27
#define DIN_START_PIN 24
#define DIN_CLK_PIN 25

// Dincsync out (debug scaffolding, see #if DEBUG blocks)
#define DIN_START_HIGH (PORTA |= (uint8_t)1)
#define DIN_START_LOW (PORTA &= (uint8_t)~1)

// Dio
#define SW_CS_LOW (PORTD &= (uint8_t)~(1 << 4))
#define SW_CS_HIGH (PORTD |= (uint8_t)(1 << 4))
#define LED_CS_LOW (PORTB &= (uint8_t)~(1 << 4))
#define LED_CS_HIGH (PORTB |= (uint8_t)(1 << 4))
#define TRIG_CS_LOW (PORTB &= (uint8_t)~(1 << 3))
#define TRIG_CS_HIGH (PORTB |= (uint8_t)(1 << 3))
#define DAC_CS_HIGH (PORTD |= (uint8_t)(1 << 5))
#define DAC_CS_LOW (PORTD &= (uint8_t)~(1 << 5))

#define DEBOUNCE_TIME 5

// Mux (adressing pins + inhibit strobes)
#define MUX_INH1_HIGH (PORTD |= (uint8_t)(1 << 6))
#define MUX_INH1_LOW (PORTD &= (uint8_t)~(1 << 6))
#define MUX_INH2_HIGH (PORTD |= (uint8_t)(1 << 7))
#define MUX_INH2_LOW (PORTD &= (uint8_t)~(1 << 7))

// Inst Match with bit shift register out
#define BD 8
#define SD 9
#define LT 10
#define MT 11
#define HT 2
#define RM 3
#define HC 4
#define HH 5
#define CRASH 7
#define RIDE 6
#define HH_SLCT 1
#define OH 15
#define CH 14

// TRIG-1 out is a voice for every purpose except its hardware: index 0, the
// legacy TRIG_OUT lane (mute bit 0 is what silences it, exactly as upstream's
// (~ActiveMute()) & 1 test did). It has no trigger shift-register bit, no
// analog-mux lane and no step LED (kInstToStepIdx[0] is the 16 sentinel); the
// pulse is PORTA bit 2, and it is fired by its own MIDI note - TRIG1_NOTE,
// the note upstream v1.0.1 used - through the same gate as the drums.
#define TRIG_OUT 0
#define TRIG1_NOTE 60

// Velocity of the trigger a GATE-mode (BANK) pad press or STOP press sends to
// its voice: the same triggerGate.Fire() an incoming MIDI note ends in, at
// full velocity.
#define GATE_TRIG_VELOCITY 127

// Roll
#define ROLL_OFF 0
#define ROLL_MAX 9
#define EXPANDER_LCD_MSG_TIMEOUT 2000
#define EXPANDER_ROLL_LED_HOLD 50
#define EXPANDER_PROB_MSG_TIMEOUT 1500
// nameRoll (the "OFF" / "/4" / ... labels for ROLL_OFF..ROLL_MAX) lives in
// this file in PROGMEM, alongside every other LCD string.

// Button struct
struct Button {
  boolean curState;
  boolean prevState;
  boolean pressed;
  boolean justPressed;
  boolean justRelease;
  boolean hold;
  boolean latched;
  boolean canLatch;
  unsigned long curTime;
  unsigned long tapTime;
};

// Inline helpers - pure, no side effects on global state
static inline boolean BtnHeld(const Button *b) {
  return b->pressed || b->latched;
}

#define MOMENTARY_TIME 300
static inline boolean BtnHeldFor(const Button *b, unsigned int ms) {
  return b->pressed && (millis() - b->curTime) > ms;
}

// --- MIDI channel helpers ------------------------------------------------
// TXChannel is "OFF" past MAX_MIDI_CHAN (MIDI_CHAN_OFF = 17 means "notes off,
// SysEx on"), so every send site needs the same guard; MIDI_CHANNEL_OFF does
// NOT disable SysEx, which is why this is an explicit channel test rather than
// a library-level switch. RXChannel uses the same sentinel and falls back to
// channel 1 when set to OFF, because MIDI.setInputChannel() rejects 17.
static inline boolean MidiTxActive(byte channel) {
  return channel <= MAX_MIDI_CHAN;
}

static inline byte MidiRxInputChannel(byte rxChannel) {
  return rxChannel > MAX_MIDI_CHAN ? 1 : rxChannel;
}

// The RX sentinel means "notes off, SysEx only", so the UI's OFF/OFF-else
// decision and the channel gate are the same predicate. The display path wants
// the boolean, the setInputChannel() path wants the number.
static inline boolean MidiRxChannelEnabled(byte rxChannel) {
  return rxChannel <= MAX_MIDI_CHAN;
}

// --- Instrument-mask helpers ---------------------------------------------
// Instrument masks are plain bit sets over the NBR_INST instrument ids. These
// four keep the shift arithmetic in one place instead of twenty inline copies.
// (SCATTER_RING_SIZE is defined further down, next to the ring buffer itself.)

inline boolean InstIn(unsigned int mask, byte inst) {
  return ((mask >> inst) & 1U) != 0;
}

// Reference-taking helpers must be plain `inline`, not `static inline`: a
// `static inline` function with internal linkage still emits a copy in every
// translation unit that uses it, and the compiler is free to keep the unused
// ones, which fails the -Wunused-function gate this project builds with.
//
// Each mutator has a plain and a volatile overload: the shared instrument
// masks (leds.m_muteInst, m_gateInst, m_soloInst, fxGestures.m_rollUnmutedInstMask) are
// volatile because the ISR reads them, and a non-volatile reference cannot
// bind to a volatile object.
inline void InstAdd(unsigned int &mask, byte inst) {
  mask |= (1U << inst);
}

inline void InstRemove(unsigned int &mask, byte inst) {
  mask &= ~(1U << inst);
}

inline void InstToggle(unsigned int &mask, byte inst) {
  mask ^= (1U << inst);
}

inline void InstAdd(volatile unsigned int &mask, byte inst) {
  mask |= (1U << inst);
}

inline void InstRemove(volatile unsigned int &mask, byte inst) {
  mask &= ~(1U << inst);
}

inline void InstToggle(volatile unsigned int &mask, byte inst) {
  mask ^= (1U << inst);
}

// --- FX gesture wiring -----------------------------------------------------
// Encoder ownership ids. m_encStep / m_encAccum are single shared values that
// the encoder gestures consume, so two effects reading them in one loop
// iteration give the step to whichever runs last. These ids say which gesture
// owns the encoder this frame; every encoder-consuming site checks its own id,
// so switching effects hands the encoder to the newly selected one.
// ENC_OWN_MODE is an *offset*, not a count: it is added to a 1..6 mode id to
// give 11..16, which is why it is larger than the highest hold id.
#define ENC_OWN_HOLD_PROB 1
#define ENC_OWN_HOLD_HUMI 2
#define ENC_OWN_HOLD_ECHO 3
#define ENC_OWN_HOLD_DIV 4
#define ENC_OWN_HOLD_SCAT 5
#define ENC_OWN_HOLD_VELR 6
#define ENC_OWN_HOLD_FLAM 7
#define ENC_OWN_HOLD_STUT 8
#define ENC_OWN_ROLL 9
#define ENC_OWN_MODE 10

// FX tap-pending bits: a press is deferred to release so that a press held
// past MOMENTARY_TIME (the hold gesture) cannot be mistaken for a tap. A
// SHIFT+button press arms the bit for the global ALL-instruments toggle
// (MidiFx::m_fxTapPending); a plain press arms the matching
// MidiFx::m_fxModeTapPending bit for the per-instrument mode toggle.
#define FX_TAP_TRK 1
#define FX_TAP_BACK 2
#define FX_TAP_NUM 4
#define FX_TAP_FWD 8
#define FX_TAP_PTRN 16
#define FX_TAP_TAP 32

// Flam applies to every voice (BD/SD/LT/MT/HT/RM/HC/HH/CRASH/RIDE/CH/OH and
// TRIG-1/TRIG_OUT). Kept as a single predicate so the FX engine and the
// per-instrument gesture guard stay in sync if the set ever changes again.
static inline boolean InstFlamCapable(byte inst) {
  (void)inst;
  return TRUE;
}

// Is an effect active for THIS instrument?
//
// TRIG-1 (the TRIG_OUT voice) is the exception, deliberately: it is wired to
// the per-instrument machinery only. The global flag - an effect armed in
// ALL/global mode - never reaches the sync out; only its own per-instrument
// mask bit does. So a global PROBABILITY leaves TRIG-1 clean, and TRIG-1 gets
// a humanized echo the moment it is masked into that effect (per-inst mode,
// plain FX tap, then the STOP/CONT button).
static inline boolean FxActiveForInst(boolean globalFlag, unsigned int instMask,
                                     byte inst) {
  const boolean masked = ((instMask >> inst) & 1U) != 0;
  if (inst == TRIG_OUT)
    return masked;
  return globalFlag || masked;
}

// SCATTER ring capacity: recent notes are kept for the scatter retrigger. The
// modulus 8 appeared at four different call sites.
#define SCATTER_RING_SIZE 8

// Instrument label sentinels for the FX line ("  <PARAM> <INST> <VALUE>"):
// line 2 carries the instrument the encoder is bound to, ALL for gestures
// that apply to every instrument, or no label for global-only effects.
#define FX_INST_ALL 255
#define FX_INST_NONE 254

#include "pitch.h"

#include "seqconfig.h"

// Hat priority
#define HH_PRIO_CH 1

// OH select modes
#define OH_SEL_BOTH 0
#define OH_SEL_2ND 1

// Message kinds
#define MSG_NONE 0
#define MSG_SETUP 1
#define MSG_SAVE_FAILED 2 // EEPROM refused the save - never report success
#define MSG_SETUP_DUMPED 3   // the setup page was sent to the host
#define MSG_SETUP_RESTORED 4 // a restored setup page is now running
#define MSG_RESTORE_FAILED 5 // the restored page never reached the EEPROM
#define MSG_TIME 1000

// Patch save/recall status messages (shown on line 1 of the patch screen)
#define MSG_PATCH_SAVED 6   // "SAVED"  - patch written to the slot
#define MSG_PATCH_LOADED 7  // "LOADED" - patch recalled from the slot
#define MSG_PATCH_EMPTY 8   // "EMPTY"  - slot holds no patch
#define MSG_PATCH_FAILED 9  // "FAILED" - EEPROM write/read refused

#include "fxdefs.h"

// LCD geometry (the diff-flush framebuffer in Display.h renders this size)
#define LCD_COLS 16
#define LCD_ROWS 2

// Cells the diff-flush pushes per call WHILE THE GALAXY ANIMATES. One galaxy
// frame can dirty up to ~20 cells; flushing them all in one go turns a single
// loop iteration into a 1-2 ms stall, and a MIDI clock byte arriving during
// that stall sits in the RX ring behind it - the TRIG-1 edge then lands late
// (variable jitter under dense note play). The galaxy therefore trickles at
// this many cells per LcdUpdate (a frame completes over ~5 loops, invisible on
// a 200 ms animation). Every other screen - config pages, FX screens, one-shot
// renders - flushes in FULL in one call: a page change must land whole.
#define LCD_FLUSH_CELLS_PER_CALL 4

#define FX_LINE_COLS LCD_COLS

#include "fxformat.h"

// ============================================================================
// LCD strings (merged from the old lcdstrings.h)
// Strings to be stored as Program (not in RAM, but in Flash)
// [Phase 0] prog_char was removed from avr-libc 1.8. Converted to the modern
// 'const char X[] PROGMEM' form, and the pointer tables to
// 'const char * const X[] PROGMEM'. pgm_read_word() call sites are unaffected.
// ============================================================================

const char txt_INST0[] PROGMEM = "TRG";
const char txt_INST1[] PROGMEM = "   ";
const char txt_INST2[] PROGMEM = " HT";
const char txt_INST3[] PROGMEM = "RIM";
const char txt_INST4[] PROGMEM = "HCL";
const char txt_INST5[] PROGMEM = "   ";
const char txt_INST6[] PROGMEM = "RID";
const char txt_INST7[] PROGMEM = "CRH";
const char txt_INST8[] PROGMEM = " BD";
const char txt_INST9[] PROGMEM = " SD";
const char txt_INST10[] PROGMEM = " LT";
const char txt_INST11[] PROGMEM = " MT";
const char txt_INST12[] PROGMEM = "ACC";
const char txt_INST13[] PROGMEM = "EXT";
const char txt_INST14[] PROGMEM = " CH";
const char txt_INST15[] PROGMEM = " OH";

const char txt_SYNC0[] PROGMEM = "MST";
const char txt_SYNC1[] PROGMEM = "SLV";
const char txt_SYNC2[] PROGMEM = "EXP"; // [zabox] [1.028]

const char txt_MUTE0[] PROGMEM = "C/O";  // [zabox] HH mute mode
const char txt_MUTE1[] PROGMEM = "HH";   //
const char txt_HHPRIO0[] PROGMEM = "OH"; // [3B] open hat wins a shared step
const char txt_HHPRIO1[] PROGMEM = "CH"; //     closed hat wins

// synchro name----------------------------------------------------
const char *const nameSync[] PROGMEM = {txt_SYNC0, txt_SYNC1,
                                         txt_SYNC2}; // [zabox] [1.028]

// Mute Mode------------------------------------------------------- // [zabox]
// HH mute mode
const char *const nameMute[] PROGMEM = {txt_MUTE0, txt_MUTE1};

// HAT page 4th field: the idle (galaxy) screen
const char txt_IDLE0[] PROGMEM = "OFF";
const char txt_IDLE1[] PROGMEM = "ON ";
const char *const nameIdle[] PROGMEM = {txt_IDLE0, txt_IDLE1};

// Idle screen with idl = OFF: what the idle takeover shows instead of the
// galaxy animation (same IDLE_DELAY_MS schedule, see MidiFx::GalaxyTick()).
// Both lines are pre-centred in the LCD_COLS columns - line 0 fills them
// exactly, line 1 keeps the odd leftover column as trailing padding.
const char txt_IDLPL0[] PROGMEM = "NERVOUS RECORDED";
const char txt_IDLPL1[] PROGMEM = "    VOLTAGE     ";
const char *const nameIdlePlacard[] PROGMEM = {txt_IDLPL0, txt_IDLPL1};

// Hi-hat lane priority-------------------------------------------- // [3B]
const char *const nameHHprio[] PROGMEM = {txt_HHPRIO0, txt_HHPRIO1};

// instrument name-------------------------------------------------
const char *const selectInstString[] PROGMEM = {
    txt_INST0,  txt_INST1,  txt_INST2,  txt_INST3, txt_INST4,  txt_INST5,
    txt_INST6,  txt_INST7,  txt_INST8,  txt_INST9, txt_INST10, txt_INST11,
    txt_INST12, txt_INST13, txt_INST14, txt_INST15};

// Roll rate table (the "OFF" / "/4" / ... labels)--------------------
// Kept in flash like every other LCD string: as a plain const array in this
// file it cost 10 pointer words plus 10 literal bytes of RAM on a part with
// 16 KB, and it is only ever read through one render site.
const char txt_ROLL0[] PROGMEM = "OFF";
const char txt_ROLL1[] PROGMEM = "/4";
const char txt_ROLL2[] PROGMEM = "/3";
const char txt_ROLL3[] PROGMEM = "/2";
const char txt_ROLL4[] PROGMEM = "x1";
const char txt_ROLL5[] PROGMEM = "x2";
const char txt_ROLL6[] PROGMEM = "x3";
const char txt_ROLL7[] PROGMEM = "x4";
const char txt_ROLL8[] PROGMEM = "x6";
const char txt_ROLL9[] PROGMEM = "x8";
const char *const nameRoll[] PROGMEM = {
    txt_ROLL0, txt_ROLL1, txt_ROLL2, txt_ROLL3, txt_ROLL4,
    txt_ROLL5, txt_ROLL6, txt_ROLL7, txt_ROLL8, txt_ROLL9};

// Scatter type names------------------------------------------------
const char txt_SCAT01[] PROGMEM = "SLICE";
const char txt_SCAT02[] PROGMEM = "REVERSE";
const char txt_SCAT03[] PROGMEM = "PITCHF";
const char txt_SCAT04[] PROGMEM = "FILTER";
const char txt_SCAT05[] PROGMEM = "GATE";
const char txt_SCAT06[] PROGMEM = "STUTTER";
const char txt_SCAT07[] PROGMEM = "FLAM";
const char txt_SCAT08[] PROGMEM = "ECHO";
const char txt_SCAT09[] PROGMEM = "DIRECT";
const char txt_SCAT10[] PROGMEM = "RANDOM";
const char *const nameScatter[] PROGMEM = {
    txt_SCAT01, txt_SCAT02, txt_SCAT03, txt_SCAT04, txt_SCAT05,
    txt_SCAT06, txt_SCAT07, txt_SCAT08, txt_SCAT09, txt_SCAT10};

// Special character-----------------------------------------------
//  [3E] The five small scale glyphs that used to hold CGRAM 0-4 went with
//  LcdPrintScale(), which had no caller left once 3B moved the scale onto the
//  faceplate LEDs.
#define LCD_BAR_LIGHT 0
#define LCD_BAR_FULL 1
#define LCD_GLYPH_NOTE 5

#endif // types_h
