#include "Display.h"
#include "InputManager.h"
#include "VoiceSelection.h"
#include "MidiFx.h"
#include "SequencerConfig.h"
#include "Storage.h"

void Display::MsgShow(byte kind) {
  m_msgKind = kind;
  m_msgSince = millis();
  m_needLcdUpdate = TRUE;
}

void Display::LcdBufInit() { m_lcd.Init(); }

void Display::LcdFlush() { m_lcd.Flush(); }

void Display::LcdWriteRow(byte row, const byte *buf, byte len) {
  m_lcd.setCursor(0, row);
  for (byte i = 0; i < len; i++)
    m_lcd.write(buf[i]);
}

// Instrument label for the FX line: the shared selectInstString name, "ALL"
// for gestures that apply to every instrument, or "" for effects with no
// per-instrument value (scatter / stutter / roll).
const char *Display::FxInstLabel(byte inst) {
  static char label[5];
  if (inst == FX_INST_ALL)
    return "ALL";
  // Bound the table itself, not just the 254/255 sentinels: a stale
  // per-instrument selection can hand up any byte, and index 16..253 read
  // past the 16-entry table.
  if (inst >= NBR_INST)
    return "";
  strcpy_P(label, (char *)pgm_read_word(&selectInstString[inst]));
  return label;
}

// Effect name stays centered; the selected parameter and value lead the
// second row, with instrument scope trailing when it applies.
static byte FxTextLength(const char *text) {
  byte length = 0;
  if (text)
    while (text[length])
      length++;
  return length;
}

static void FxShowRows(const char *fxName, const char *param, const char *inst,
                       const char *value, const char *unit,
                       boolean hasMore) {
  display.m_lcd.setCursor(0, 0);
  display.m_lcd.print(F("                "));
  byte nameLen = 0;
  while (fxName[nameLen] && nameLen < 16)
    nameLen++;
  display.m_lcd.setCursor((uint8_t)((16 - nameLen) / 2), 0);
  display.m_lcd.print(fxName);

  byte textLen = (byte)(FxTextLength(param) + 1 + FxTextLength(value) +
                        FxTextLength(unit));
  if (inst && *inst) {
    textLen = (byte)(textLen + FxTextLength(inst));
    if (inst[0] != ' ')
      textLen++;
  }
  const byte contentWidth = hasMore ? LCD_COLS - 1 : LCD_COLS;
  const byte start = textLen < contentWidth
                         ? (byte)((contentWidth - textLen) / 2)
                         : 0;

  display.m_lcd.setCursor(0, 1);
  display.m_lcd.print(F("                "));
  display.m_lcd.setCursor(start, 1);
  display.m_lcd.print(param);
  display.m_lcd.print(' ');
  display.m_lcd.print(value);
  if (unit && *unit)
    display.m_lcd.print(unit);
  if (inst && *inst) {
    if (inst[0] != ' ')
      display.m_lcd.print(' ');
    display.m_lcd.print(inst);
  }
  display.m_lcd.print(F("                "));
  if (hasMore) {
    display.m_lcd.setCursor(LCD_COLS - 1, 1);
    display.m_lcd.print('>');
  }
  display.LcdFlush();
}

// Widest decimal int plus its terminator. itoa() writes into a caller-owned
// buffer, and the buffers below used to be six bytes - enough for a 16-bit
// AVR int's largest positive value but not for a negative one, and not for a
// 32-bit host int at all ("-2147483648" plus a terminator is twelve bytes).
#define FX_NUM_BUF 12

void Display::FxShowScreen(const char *fxName, const char *param,
                           const char *inst, int value, const char *unit,
                           boolean hasMore) {
  char valueBuf[FX_NUM_BUF];
  itoa(value, valueBuf, 10);
  FxShowRows(fxName, param, inst, valueBuf, unit, hasMore);
}

void Display::FxShowScreenTxt(const char *fxName, const char *param,
                              const char *inst, const char *value) {
  FxShowRows(fxName, param, inst, value, "", FALSE);
}

void Display::BootAnimation() {
  const byte SEG = 14;
  const unsigned int FRAME_MS = 40;

  m_lcd.clear();
  // Line 1: empty bar outline
  m_lcd.setCursor(0, 1);
  m_lcd.print(F("["));
  for (byte s = 0; s < SEG; s++)
    m_lcd.write((uint8_t)LCD_BAR_LIGHT);
  m_lcd.print(F("]"));
  LcdFlush();
  delay(FRAME_MS * 2);

  // Animate line 0: text enters from both sides and slides to center
  const char *msg = "NAVA EXPANDER"; // 13 chars
  const byte msgLen = 13;
  const byte leftChars = 6;
  const byte rightChars = msgLen - leftChars;

  for (byte slide = 0; slide < 3; slide++) {
    m_lcd.setCursor(0, 0);
    m_lcd.print(F("                ")); // clear line
    byte leftEnd = (byte)(slide + leftChars - 1);
    byte rightStart = (byte)(16 - rightChars - slide);
    if (leftEnd < rightStart) {
      m_lcd.setCursor(slide, 0);
      for (byte i = 0; i < leftChars; i++)
        m_lcd.print(msg[i]);
      m_lcd.setCursor(rightStart, 0);
      for (byte i = 0; i < rightChars; i++)
        m_lcd.print(msg[leftChars + i]);
    } else {
      m_lcd.setCursor(1, 0);
      for (byte i = 0; i < msgLen; i++)
        m_lcd.print(msg[i]);
    }
    LcdFlush();
    delay(FRAME_MS);
  }

  // bar fills left to right on line 1
  for (byte n = 1; n <= SEG; n++) {
    m_lcd.setCursor(1, 1);
    for (byte s = 0; s < SEG; s++)
      m_lcd.write((uint8_t)(s < n ? LCD_BAR_FULL : LCD_BAR_LIGHT));
    LcdFlush();
    delay(FRAME_MS);
  }

  // Register pixel galaxy star-density custom glyphs (CGRAM slots 2,3,4,6,7;
  // 0=bar light, 1=bar full, 5=note are reserved)
  m_lcd.createChar(2, m_fontStarDim);
  m_lcd.createChar(3, m_fontStarSmall);
  m_lcd.createChar(4, m_fontStarMed);
  m_lcd.createChar(6, m_fontStarBright);
  m_lcd.createChar(7, m_fontStarFull);

  // Boot animation finished: prime the idle timer so the idle screen is
  // displayed immediately on the next LcdUpdate() instead of showing the
  // firmware version screen. MidiFx owns that timer on this build (the
  // expander screen moved there), so prime MidiFx's copy.
  midiFx.m_idleSince = millis() - MidiFx::IDLE_DELAY_MS - 1;
}

void Display::LcdClearLine() { m_lcd.print(F("                ")); }

void Display::LcdDrawMsg() {
  m_lcd.setCursor(0, 0);
  switch (m_msgKind) {
  case MSG_SAVE_FAILED:
    m_lcd.print(F("EEPROM  FAILED  "));
    m_lcd.setCursor(0, 1);
    m_lcd.print(F("setup not saved "));
    return;
  case MSG_SETUP_DUMPED:
    // A dump sent the page to the host; it did not save anything.
    m_lcd.print(F("SETUP DUMPED    "));
    m_lcd.setCursor(0, 1);
    m_lcd.print(F("                "));
    return;
  case MSG_SETUP_RESTORED:
    m_lcd.print(F("SETUP RESTORED  "));
    m_lcd.setCursor(0, 1);
    m_lcd.print(F("                "));
    return;
  case MSG_RESTORE_FAILED:
    m_lcd.print(F("RESTORE FAILED  "));
    m_lcd.setCursor(0, 1);
    m_lcd.print(F("setup unchanged "));
    return;
  }
  m_lcd.print(F("SETUP SAVED     "));
  m_lcd.setCursor(0, 1);
  m_lcd.print(F("                "));
}

void Display::LcdUpdate() {
  {
    static byte prevLatch = 0xFE;
    const byte lat =
        (byte)(((inputs.m_shiftLatchBtn.pressed ||
                 inputs.m_shiftLatchBtn.latched)
                    ? 1
                    : 0) |
               ((inputs.m_instLatchBtn.pressed || inputs.m_instLatchBtn.latched)
                    ? 2
                    : 0) |
               ((inputs.m_clearBtn.pressed || inputs.m_clearBtn.latched) ? 4
                                                                         : 0) |
               ((inputs.m_shufBtn.pressed || inputs.m_shufBtn.latched) ? 8
                                                                       : 0) |
               ((inputs.m_lastStepBtn.pressed || inputs.m_lastStepBtn.latched)
                    ? 16
                    : 0) |
               ((inputs.m_guideBtn.pressed || inputs.m_guideBtn.latched) ? 32
                                                                         : 0));

    if (lat != prevLatch) {
      prevLatch = lat;
      m_needLcdUpdate = TRUE;
    }
  }

  if (m_msgKind) {
    const unsigned int life = MSG_TIME;
    if ((millis() - m_msgSince) > life) {
      m_msgKind = MSG_NONE;
    }
    m_needLcdUpdate = TRUE;
  }

  // Galaxy drift timer — one per-loop advance, owned by MidiFx since the
  // expander screen moved there. It runs outside the render gate so the
  // 200 ms interval is respected even when the gate is closed, and MidiFx
  // re-arms the gate itself when a drift lands.
  midiFx.GalaxyTick();

  if (m_needLcdUpdate) {
    m_needLcdUpdate = FALSE;

    if (m_msgKind) {
      LcdDrawMsg();
    } else if (config.m_seq.configMode) {
      m_lcd.setCursor(0, 0);
      switch (config.m_seq.configPage) {
      case CONF_PAGE_SYNC:
        m_lcd.print(F("syn bpm mTX mRX "));
        m_lcd.setCursor(m_cursorPos[m_curIndex], 0);
        m_lcd.print(m_letterUpConfPage1[m_curIndex]);
        m_lcd.setCursor(0, 1);
        LcdClearLine();
        m_lcd.setCursor(0, 1);
        char sync[4];
        strcpy_P(sync, (char *)pgm_read_word(&(nameSync[config.m_seq.sync])));
        m_lcd.print(sync);
        m_lcd.setCursor(4, 1);
        m_lcd.print(config.m_seq.defaultBpm);
        m_lcd.setCursor(9, 1);
        if (!MidiTxActive(config.m_seq.TXchannel))
          m_lcd.print(F("OFF"));
        else {
          m_lcd.print(config.m_seq.TXchannel);
          m_lcd.print(F("  "));
        }
        m_lcd.setCursor(13, 1);
        if (!MidiRxChannelEnabled(config.m_seq.RXchannel))
          m_lcd.print(F("OFF"));
        else {
          m_lcd.print(config.m_seq.RXchannel);
          m_lcd.print(F("  "));
        }
        break;
      case CONF_PAGE_BEHAV:
        // Three fields (sTr mut cym). The fourth column was the clock->TRIG-1
        // rate, retired 2026-11-30 when TRIG-1 became a note-fired voice;
        // the column stays blank so the encoder's index 3 lands nowhere.
        m_lcd.print(F("sTr mut cym    "));
        m_lcd.setCursor(m_cursorPos[m_curIndex], 0);
        m_lcd.print(m_letterUpConfPage2[m_curIndex]);
        m_lcd.setCursor(0, 1);
        LcdClearLine();
        m_lcd.setCursor(0, 1);
        m_lcd.print(config.m_seq.singleTrig ? F("ON ") : F("OFF"));
        m_lcd.setCursor(4, 1);
        m_lcd.print(config.m_seq.tapOverMute ? F("ON ") : F("OFF"));
        m_lcd.setCursor(8, 1);
        m_lcd.print(config.m_seq.cymAccent ? F("ON ") : F("OFF"));
        break;
      case CONF_PAGE_HAT:
        // idl sits at column 12 (one space more than oh's 3-char slot) so the
        // label lines up with its value and the selection marker below it.
        m_lcd.print(F("hhP mte oh  idl "));
        m_lcd.setCursor(m_cursorPos[m_curIndex], 0);
        m_lcd.print(m_letterUpHat[m_curIndex]);
        m_lcd.setCursor(0, 1);
        LcdClearLine();
        m_lcd.setCursor(0, 1);
        char hhPrio[4];
        strcpy_P(hhPrio,
                 (char *)pgm_read_word(&(nameHHprio[config.m_seq.hhPriority])));
        m_lcd.print(hhPrio);
        m_lcd.setCursor(4, 1);
        char mute[4];
        strcpy_P(mute,
                 (char *)pgm_read_word(&(nameMute[config.m_seq.muteModeHH])));
        m_lcd.print(mute);
        m_lcd.setCursor(8, 1);
        m_lcd.print(config.m_seq.ohSelect == OH_SEL_2ND ? F("2nd") : F("BTH"));
        m_lcd.setCursor(12, 1);
        char idleScr[4];
        strcpy_P(idleScr,
                 (char *)pgm_read_word(
                     &(nameIdle[config.m_seq.idleScreenOn ? 1 : 0])));
        m_lcd.print(idleScr);
        break;
      case CONF_PAGE_FW:
        m_lcd.print(F(FW_VERSION));
        m_lcd.print(F("        "));
        m_lcd.setCursor(8, 0);
        m_lcd.print(F(FW_DATE));
        m_lcd.print(F("        "));
        // Line 1 carries the build id and where the running setup came from.
        // A dead or absent 24LC1025 used to be invisible here: it read back as
        // an all-0xFF page that clamped into "valid" values, so the unit looked
        // perfectly healthy while holding nothing.
        m_lcd.setCursor(0, 1);
        m_lcd.print(F("build "));
        m_lcd.print(F(FW_BUILD));
        m_lcd.print(F(" "));
        switch (storage.GetSetupStatus()) {
        case SETUP_OK:
          m_lcd.print(F("EE")); // setup restored from EEPROM
          break;
        case SETUP_BLANK:
          m_lcd.print(F("ERASED")); // chip never written
          break;
        default:
          m_lcd.print(F("EE-FAIL")); // I2C transaction failed
          break;
        }
        break;
      case CONF_PAGE_SYSEX:
        m_lcd.print(F("SysEx dump      "));
        m_lcd.setCursor(0, 1);
        LcdClearLine();
        m_lcd.setCursor(0, 1);
        m_lcd.print(F("setup only  "));
        m_lcd.setCursor(12, 1);
        m_lcd.print(F("HOLD"));
        break;

      case CONF_PAGE_PROB:
        FxShowScreen("PROBABILITY", "PROB", "", midiFx.GetBoundValue(FX_PROB, 0),
                     "%");
        break;
      case CONF_PAGE_HUMI:
        if (m_curIndex == 0) {
          FxShowScreen("HUMANIZE", "VEL", "", midiFx.GetBoundValue(FX_HUMI, 0),
                       "", TRUE);
        } else {
          FxShowScreen("HUMANIZE", "TIM", "", midiFx.GetBoundValue(FX_HUMI, 0),
                       "ms", TRUE);
        }
        break;
      case CONF_PAGE_ECHO:
        if (m_curIndex == 0) {
          FxShowScreen("ECHO", "REPEAT", "", midiFx.GetBoundValue(FX_ECHO, 0), "",
                       TRUE);
        } else if (m_curIndex == 1) {
          FxShowScreen("ECHO", "GAP", "", midiFx.GetBoundValue(FX_ECHO, 0), "ms",
                       TRUE);
        } else {
          FxShowScreen("ECHO", "VELDROP", "", midiFx.GetBoundValue(FX_ECHO, 0), "",
                       TRUE);
        }
        break;
      case CONF_PAGE_DIV:
        FxShowScreen("DIVIDE", "EVERY", "", midiFx.GetBoundValue(FX_DIV, 0), "");
        break;
      case CONF_PAGE_VELR:
        FxShowScreen("VELRAMP", "AMOUNT", "", midiFx.GetBoundValue(FX_VELR, 0), "");
        break;
      case CONF_PAGE_FLAM:
        if (m_curIndex == 0) {
          FxShowScreen("FLAM", "DELAY", "", midiFx.GetBoundValue(FX_FLAM, 0), "ms",
                       TRUE);
        } else {
          FxShowScreen("FLAM", "VELDROP", "", midiFx.GetBoundValue(FX_FLAM, 0), "",
                       TRUE);
        }
        break;
      }
    } else if (config.m_seq.sync == EXPANDER) {
      // Delegate to MidiFx for expander screen (FX parameter screens or idle galaxy)
      midiFx.RenderExpanderScreen();
    }
    // Config pages, FX screens and one-shot renders flush in full - a page
    // change must land whole in one update. Only the galaxy animation
    // trickles, so its frames never stall the loop (TRIG-1/jitter).
    m_lcd.Flush(midiFx.m_idleActive);
  }
}
// ============================================================================
// Message line (transient LCD strip; merged from the MessageLine module)
// ============================================================================

void Display::MsgLineTick(unsigned long now, const VoiceSelection &vs) {
  if (m_mlKind == ML_NONE) return;

  if (m_mlHold) {
    // Hold messages only expire when the hold condition is no longer met
    if (!MsgLineShouldPreserve(inputs, vs)) {
      MsgLineClear();
    }
    return;
  }

  if (now >= m_mlExpireAt) {
    MsgLineClear();
  }
}

void Display::MsgLineArmFull(boolean hold) {
  m_mlKind = ML_FULL;
  m_mlHold = hold;
  m_mlExpireAt = hold ? 0 : (millis() + EXPANDER_LCD_MSG_TIMEOUT);
  m_needLcdUpdate = TRUE;
}

void Display::MsgLineArmProb(boolean hold) {
  m_mlKind = ML_PROB;
  m_mlHold = hold;
  m_mlExpireAt = hold ? 0 : (millis() + EXPANDER_PROB_MSG_TIMEOUT);
  m_needLcdUpdate = TRUE;
}

void Display::MsgLineClear() {
  m_mlKind = ML_NONE;
  m_mlHold = FALSE;
  m_mlExpireAt = 0;
  m_mlLine0[0] = 0;
  m_mlLine1[0] = 0;
}

boolean Display::MsgLineShouldPreserve(const InputManager &in,
                                       const VoiceSelection &vs) const {
  if (!m_mlHold) return FALSE;
  return vs.IsLastStepHeld() || (in.m_shiftBtn && in.m_inStepPressed);
}
