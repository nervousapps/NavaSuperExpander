#include "Encoder.h"
#include "Display.h"
#include "MidiFx.h"
#include "SequencerConfig.h"
#include <MIDI.h>

Encoder encoder;

// --- shared config-page helpers -------------------------------------------
//
// Every configuration page follows the same shape: read the field, apply the
// encoder step, clamp the result, and run the field's side effect only when
// the clamped value actually moved. The helpers below carry that shape, so a
// page reads as a list of fields instead of a wall of copied blocks.

// The one dirty/refresh/save seam behind every config-page edit: a changed
// field persists on the next setup save and forces an LCD redraw.
static void CommitConfigChange() {
  config.m_seq.setupNeedSaved = TRUE;
  display.m_needLcdUpdate = TRUE;
}

// Stores `value` in `field`; when the value moved, marks the setup dirty and
// asks the display for a redraw. Used by the fields that are not driven by a
// numeric encoder delta (the HAT page turns a direction into a boolean).
template <typename T> static void SetChanged(T &field, T value) {
  if (field == value)
    return;
  field = value;
  CommitConfigChange();
}

// Applies one encoder edit to a stored value.
//
// `field` holds the value, `lo`/`hi` the allowed range, and `prev` the value
// the encoder last produced for this field. `prev` is a function-local static
// in the calling page, so it survives between scans exactly like the
// hand-written `static byte prevX;` blocks it replaces.
//
// The field is stored and the setup marked dirty only when the clamped value
// moved: an idle encoder must never rewrite the setup page.
template <typename T, typename Apply>
static void EncField(Encoder &enc, T &field, T lo, T hi, T &prev, Apply apply) {
  T value = (T)enc.EncAdjust((int)field, 1);
  value = (T)constrain(value, lo, hi);
  if (value == prev)
    return;
  prev = value;
  field = value;
  apply(value);
  CommitConfigChange();
}

// Same, for a value that needs no side effect beyond being stored.
template <typename T>
static void EncField(Encoder &enc, T &field, T lo, T hi, T &prev) {
  EncField(enc, field, lo, hi, prev, [](T) {});
}

// --- pages ----------------------------------------------------------------

// The HAT page is not a numeric page: one encoder direction turns the
// selected field on, the other turns it off.
void Encoder::EncHatPage() {
  if (!m_encStep)
    return;

  const boolean v = (m_encStep > 0);
  if (display.m_curIndex == 0)
    SetChanged(config.m_seq.hhPriority, v);
  else if (display.m_curIndex == 1)
    SetChanged(config.m_seq.muteModeHH, v);
  else if (display.m_curIndex == 2)
    SetChanged(config.m_seq.ohSelect, (byte)v);
  else if (display.m_curIndex == 3)
    SetChanged(config.m_seq.idleScreenOn, v);
}

// The SYNC page's sync field is display-only in this expander-only build
// (setup() forces EXPANDER), so only the tempo and the two MIDI channels are
// editable here.
void Encoder::EncSyncPage() {
  static unsigned int prevDefaultBpm;
  static byte prevTX;
  static byte prevRX;

  switch (display.m_curIndex) {
  case 1:
    EncField<unsigned int>(*this, config.m_seq.defaultBpm, MIN_BPM, MAX_BPM,
                           prevDefaultBpm);
    break;
  case 2:
    EncField<byte>(*this, config.m_seq.TXchannel, 1, MIDI_CHAN_OFF, prevTX);
    break;
  case 3:
    // The MIDI library has to be told about a new input channel, otherwise it
    // keeps filtering on the old one.
    EncField<byte>(*this, config.m_seq.RXchannel, 1, MIDI_CHAN_OFF, prevRX,
                   [](byte v) {
                     MIDI.setInputChannel(MidiRxInputChannel(v));
                   });
    break;
  }
}

void Encoder::EncBehavPage() {
  static boolean prevSingleTrig;
  static boolean prevTapOverMute;
  static boolean prevCymAccent;

  // Three fields only: the 4th (clk) was the clock->TRIG-1 rate, retired
  // 2026-11-30 when TRIG-1 became a note-fired voice. Its setup-page slot is
  // left empty (Storage's SETUP_FIELDS), so index 3 does nothing here and a
  // saved page that held a rate simply has its byte ignored.
  switch (display.m_curIndex) {
  case 0:
    EncField<boolean>(*this, config.m_seq.singleTrig, 0, 1, prevSingleTrig);
    break;
  case 1:
    EncField<boolean>(*this, config.m_seq.tapOverMute, 0, 1, prevTapOverMute);
    break;
  case 2:
    EncField<boolean>(*this, config.m_seq.cymAccent, 0, 1, prevCymAccent);
    break;
  }
}

void Encoder::EncProbPage() {
  if (!m_encStep) return;
  // Sync engine from config at page entry
  midiFx.SetBoundValue(FX_PROB, 0, config.m_seq.probValue);
  static byte prevProbValue;
  byte cur = midiFx.GetBoundValue(FX_PROB, 0);
  byte val = (byte)EncAdjust(cur, 1);
  val = (byte)constrain(val, 0, 100);
  if (val != prevProbValue) {
    prevProbValue = val;
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_PROB, i, val);
    config.m_seq.probValue = val;
    CommitConfigChange();
  }
}

void Encoder::EncHumiPage() {
  if (!m_encStep) return;
  // Sync engine from config at page entry
  midiFx.SetBoundValue(FX_HUMI, 0, config.m_seq.humanizeVjit);
  midiFx.SetBoundValue(FX_HUMI, 0, config.m_seq.humanizeTjit); // will be overwritten below for correct bound
  static byte prevHumanizeVjit;
  static byte prevHumanizeTjit;
  if (display.m_curIndex == 0) {
    midiFx.SetBoundParam(FX_HUMI, 0);
    byte cur = midiFx.GetBoundValue(FX_HUMI, 0);
    byte val = (byte)EncAdjust(cur, 1);
    val = (byte)constrain(val, 0, 40);
    if (val != prevHumanizeVjit) {
      prevHumanizeVjit = val;
      for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_HUMI, i, val);
      config.m_seq.humanizeVjit = val;
      CommitConfigChange();
    }
  } else if (display.m_curIndex == 1) {
    midiFx.SetBoundParam(FX_HUMI, 1);
    byte cur = midiFx.GetBoundValue(FX_HUMI, 0);
    byte val = (byte)EncAdjust(cur, 1);
    val = (byte)constrain(val, 0, 50);
    if (val != prevHumanizeTjit) {
      prevHumanizeTjit = val;
      for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_HUMI, i, val);
      config.m_seq.humanizeTjit = val;
      CommitConfigChange();
    }
  }
}

void Encoder::EncEchoPage() {
  if (!m_encStep) return;
  // Sync engine from config at page entry
  midiFx.SetBoundValue(FX_ECHO, 0, config.m_seq.echoReps);
  midiFx.SetEchoGapMsByInst(0, (byte)config.m_seq.echoGap);
  midiFx.SetBoundValue(FX_ECHO, 0, config.m_seq.echoVdrp); // will be overwritten below
  static byte prevEchoReps;
  static unsigned int prevEchoGap;
  static byte prevEchoVdrp;
  if (display.m_curIndex == 0) {
    midiFx.SetBoundParam(FX_ECHO, 0);
    byte cur = midiFx.GetBoundValue(FX_ECHO, 0);
    byte val = (byte)EncAdjust(cur, 1);
    val = (byte)constrain(val, 0, 8);
    if (val != prevEchoReps) {
      prevEchoReps = val;
      for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_ECHO, i, val);
      config.m_seq.echoReps = val;
      CommitConfigChange();
    }
  } else if (display.m_curIndex == 1) {
    unsigned int cur = midiFx.GetBoundValue(FX_ECHO, 0);
    unsigned int val = (unsigned int)EncAdjust((int)cur, 1);
    // Unsigned bounds: with int literals the framework's constrain template
    // instantiates as (unsigned, int, int) and its x<l / x>h comparisons warn
    // -Wsign-compare from inside Arduino.h.
    val = (byte)constrain(val, 0U, 200U);
    if (val != prevEchoGap) {
      prevEchoGap = val;
      for (byte i = 0; i < 16; i++) midiFx.SetEchoGapMsByInst(i, (byte)val);
      config.m_seq.echoGap = val;
      CommitConfigChange();
    }
  } else if (display.m_curIndex == 2) {
    midiFx.SetBoundParam(FX_ECHO, 2);
    byte cur = midiFx.GetBoundValue(FX_ECHO, 0);
    byte val = (byte)EncAdjust(cur, 1);
    val = (byte)constrain(val, 0, 40);
    if (val != prevEchoVdrp) {
      prevEchoVdrp = val;
      for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_ECHO, i, val);
      config.m_seq.echoVdrp = val;
      CommitConfigChange();
    }
  }
}

void Encoder::EncDivPage() {
  if (!m_encStep) return;
  // Sync engine from config at page entry
  midiFx.SetBoundValue(FX_DIV, 0, config.m_seq.divideEvery);
  static byte prevDivideEvery;
  byte cur = midiFx.GetBoundValue(FX_DIV, 0);
  byte val = (byte)EncAdjust(cur, 1);
  val = (byte)constrain(val, 1, 16);
  if (val != prevDivideEvery) {
    prevDivideEvery = val;
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_DIV, i, val);
    config.m_seq.divideEvery = val;
    CommitConfigChange();
  }
}

void Encoder::EncVelRampPage() {
  if (!m_encStep) return;
  // Sync engine from config at page entry
  midiFx.SetBoundValue(FX_VELR, 0, config.m_seq.velRampAmt);
  static byte prevVelRampAmt;
  byte cur = midiFx.GetBoundValue(FX_VELR, 0);
  byte val = (byte)EncAdjust(cur, 1);
  val = (byte)constrain(val, 0, 127);
  if (val != prevVelRampAmt) {
    prevVelRampAmt = val;
    for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_VELR, i, val);
    config.m_seq.velRampAmt = val;
    CommitConfigChange();
  }
}

void Encoder::EncFlamPage() {
  if (!m_encStep) return;
  // Sync engine from config at page entry
  midiFx.SetBoundValue(FX_FLAM, 0, config.m_seq.flamDly);
  midiFx.SetBoundValue(FX_FLAM, 0, config.m_seq.flamVdrp); // will be overwritten
  static byte prevFlamDly;
  static byte prevFlamVdrp;
  if (display.m_curIndex == 0) {
    midiFx.SetBoundParam(FX_FLAM, 0);
    byte cur = midiFx.GetBoundValue(FX_FLAM, 0);
    byte val = (byte)EncAdjust(cur, 1);
    val = (byte)constrain(val, 5, 250);
    if (val != prevFlamDly) {
      prevFlamDly = val;
      for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_FLAM, i, val);
      config.m_seq.flamDly = val;
      CommitConfigChange();
    }
  } else if (display.m_curIndex == 1) {
    midiFx.SetBoundParam(FX_FLAM, 1);
    byte cur = midiFx.GetBoundValue(FX_FLAM, 0);
    byte val = (byte)EncAdjust(cur, 1);
    val = (byte)constrain(val, 0, 60);
    if (val != prevFlamVdrp) {
      prevFlamVdrp = val;
      for (byte i = 0; i < 16; i++) midiFx.SetBoundValue(FX_FLAM, i, val);
      config.m_seq.flamVdrp = val;
      CommitConfigChange();
    }
  }
}

// --- encoder ---------------------------------------------------------------

// Deliberately no EncScan() here: the expander loop's InputAdapter scans once
// per iteration and that step is what every consumer reads. A second scan
// inside this call re-reads pins with no new edge, zeroes m_encStep, and made
// every config-page parameter unadjustable.
//
// Only the configuration pages are handled. Every other gesture (name edit,
// browser, utilities, conditions, BANK walk, TRACK walk, LAST STEP, SHUF,
// total accent, TRACK WRITE, keyboard mode, roll rate, tempo) belongs to the
// panel sequencer: in the expander-only build those are delegated to the
// external sequencer and only the configuration pages need the encoder.
void Encoder::EncGet() {
  if (!config.m_seq.configMode)
    return;
  if (config.m_seq.configPage == CONF_PAGE_FW)
    return;

  switch (config.m_seq.configPage) {
  case CONF_PAGE_HAT:
    EncHatPage();
    break;
  case CONF_PAGE_SYNC:
    EncSyncPage();
    break;
  case CONF_PAGE_BEHAV:
    EncBehavPage();
    break;
  case CONF_PAGE_PROB:
    EncProbPage();
    break;
  case CONF_PAGE_HUMI:
    EncHumiPage();
    break;
  case CONF_PAGE_ECHO:
    EncEchoPage();
    break;
  case CONF_PAGE_DIV:
    EncDivPage();
    break;
  case CONF_PAGE_VELR:
    EncVelRampPage();
    break;
  case CONF_PAGE_FLAM:
    EncFlamPage();
    break;
  }
}

void Encoder::EncScan() {
  m_encoder_A = PINB & B1;
  m_encoder_B = PINB & B10;
  m_encStep = 0;
  if ((!m_encoder_A) && (m_encoder_A_prev))
    m_encStep = m_encoder_B ? 1 : -1;
  m_encoder_A_prev = m_encoder_A;
}

// Adjust a numeric value by the encoder, with the two-tick debounce.
//
// This used to be an overload of EncGet(). Two functions in one file sharing
// a name means one of them shadows the other for every reader - and for every
// tool that indexes the file's functions by name. The two do different
// things: EncGet() dispatches to the configuration pages, this one turns
// encoder ticks into a number.
int Encoder::EncAdjust(int value, int dif) {
  // Encoder debounce: two physical ticks are required for a single increment
  // or decrement (previously one tick was enough). Ticks accumulate across
  // calls so a single tick is not lost.
  m_encAccum += m_encStep;
  if (m_encAccum >= 2) {
    m_encAccum -= 2;
    value += dif;
  } else if (m_encAccum <= -2) {
    m_encAccum += 2;
    value -= dif;
    if (value < 0)
      value = 0;
  }
  return value;
}
