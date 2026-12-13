#ifndef fxdefs_h
#define fxdefs_h

// FX registry declarations (ids, defaults, kFxDefs, FxIdForMode) — was a section of types.h; types.h includes this file
// at the cut point, after the base types it needs.

// --- MIDI FX per-instrument defaults ----------------------------------------
// The value a per-instrument FX parameter holds until it is touched.
//
// These are not cosmetic numbers. The global-enable gesture seeds a
// parameter (probability 75, humanize 8, ...) only for the instruments that
// are still sitting at their default, so a tuned instrument keeps its value
// while an untouched one gets a sensible one. That test needs the default
// itself, not a copy of it, so the default lives here once and the engine,
// the gesture and the host tests all read the same number.
//
// MidiFx's constructor and MidiFx::ResetEffect() both go through these
// values, so a default cannot be changed in one place and forgotten in the
// other.
#define FX_PROB_DEFAULT 100
#define FX_HUMI_VEL_JITTER_DEFAULT 0
#define FX_HUMI_TIMING_JITTER_DEFAULT 0
#define FX_ECHO_REPEATS_DEFAULT 0
#define FX_ECHO_GAP_DEFAULT 60
#define FX_ECHO_VEL_DROP_DEFAULT 16
#define FX_DIVIDE_DEFAULT 1
#define FX_VEL_RAMP_DEFAULT 0
#define FX_FLAM_DELAY_DEFAULT 20
#define FX_FLAM_VEL_DROP_DEFAULT 16

// The value the global-enable gesture seeds an untouched instrument with.
// A seed only replaces a parameter that still holds its default.
//
// Echo's gap and velocity drop, and flam's delay, have no seed: their default
// is already the value the global effect wants, so there is nothing to
// replace.
#define FX_PROB_SEED 75
#define FX_HUMI_VEL_JITTER_SEED 8
#define FX_ECHO_REPEATS_SEED 4
#define FX_DIVIDE_SEED 2
#define FX_VEL_RAMP_SEED 32

// --- MIDI FX screen descriptor table ---------------------------------------
// Display::FxRender() builds both LCD lines from this one table:
//   line 0 = "<CODE> <STATE>" left, "<SCOPE>" at the right end of the line
//   line 1 = "<PARAM> <boundValue>"
// The scope (ALL / selected instrument / +N / --) anchors the right end of
// line 0 so selecting an instrument reads exactly like SHIFT+instrument;
// line 1 carries only the selected instrument's parameters for that effect.
// The selected parameter label stays beside its value; secondary parameters
// and meters are omitted to keep the edited value easy to scan.
//
// Everything in this section is pure and host-compilable, which is what lets
// tests/layout_test.cpp prove that every rendering fits the LCD's 16 columns.
// Silent truncation used to be the failure mode here: a value needing one
// digit more than the layout budgeted simply vanished.


// Effect ids - index into kFxDefs, in the display-priority order used when
// several effects are running at once (the first active one owns the screen).
#define FX_PROB 0
#define FX_HUMI 1
#define FX_ECHO 2
#define FX_DIV 3
#define FX_VELR 4
#define FX_FLAM 5
#define FX_SCAT 6
#define FX_STUT 7
#define FX_ROLL 8
#define FX_COUNT 9

// Line-0 state slot
#define FX_ST_ON 0     // active
#define FX_ST_OFF 1    // inactive (still shown while the user arms/adjusts it)
#define FX_ST_HOLD 2   // momentary: active only while the button is held
#define FX_ST_LATCH 3  // latched on (scatter latch)

// Line-0 scope slot: which instruments the selected value belongs to
#define FX_SCOPE_INST 0 // ALL / the selected instrument
#define FX_SCOPE_MASK 1 // ALL / +N / -- derived from an instrument mask
#define FX_SCOPE_NONE 2 // always --

// Parameter unit suffixes appended to the selected value
#define FX_UNIT_MS 'm'
#define FX_UNIT_PCT '%'

#define FX_NPARAMS 3
#define FX_CODE_LEN 7 // widest parameter name ("VELDROP")
#define FX_OV_MAX 2 // most effect names the overview line can list

struct FxParamDef {
  char code[FX_CODE_LEN + 1]; // parameter name, up to FX_CODE_LEN chars
  byte min;                   // lower bound for numeric parameters
  byte max;                   // upper bound for numeric parameters
  char unit;                  // FX_UNIT_MS / FX_UNIT_PCT / 0
  boolean isEnum;             // value is a name (scatter type, roll rate)
  byte enumLen;               // widest name of an enum value
};

#define FX_NAME_LEN 11 // widest full effect name ("PROBABILITY")

struct FxEffectDef {
  char name[FX_NAME_LEN + 1]; // full effect name, shown on line 0
  FxParamDef params[FX_NPARAMS]; // canonical parameter order
  byte nParams;
  byte scopeKind;
  byte mode;    // latched per-instrument mode id (1..6), 0 = none
  byte button;  // FX button bit that owns this effect's gesture (0 = none)
  byte ledBit;  // config-register LED bit for the same button (0xFF = none)
};

// Declared extern; the one definition lives in FxEngine.cpp. On AVR a
// namespace-scope `static const` array in a header is copied into RAM once
// per including translation unit (~504 B each); the extern declaration keeps
// a single shared copy. Reads stay plain `kFxDefs[i].field` everywhere.
extern const FxEffectDef kFxDefs[FX_COUNT];

// Reverse lookup: latched per-instrument mode id -> effect id, else FX_COUNT.
// The single mapping between mode numbers and effects; Display, LedManager
// and InputManager all read it instead of keeping their own switches.
// Mode 0 means "no per-instrument mode latched" and maps to FX_COUNT.
static inline byte FxIdForMode(byte mode) {
  if (mode == 0)
    return FX_COUNT;
  for (byte i = 0; i < FX_COUNT; i++)
    if (kFxDefs[i].mode == mode)
      return i;
  return FX_COUNT;
}


#endif // fxdefs_h
