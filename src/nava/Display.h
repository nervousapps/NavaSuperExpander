#ifndef Display_h
#define Display_h

#include "types.h"
#include <LiquidCrystal.h>

class InputManager;
class VoiceSelection;

// The diff-flush LCD framebuffer (merged from the old lcdbuf.h): writes land
// in a RAM framebuffer and Flush() pushes only the cells that changed since
// the last flush. LCD_COLS / LCD_ROWS live in types.h.
class LcdBuffered {
private:
  LiquidCrystal &m_lcdHw;
  uint8_t m_lcdFb[LCD_ROWS][LCD_COLS] = {};
  uint8_t m_lcdShadow[LCD_ROWS][LCD_COLS] = {};
  uint8_t m_col = 0;
  uint8_t m_row = 0;
  // Resume cursor for the budgeted Flush(): where the next call continues.
  uint8_t m_flushRow = 0;
  uint8_t m_flushCol = 0;

  void Put(uint8_t c) {
    if (m_row >= LCD_ROWS || m_col >= LCD_COLS)
      return;
    m_lcdFb[m_row][m_col++] = c;
  }

  void Num(long v) {
    if (v < 0) {
      Put('-');
      v = -v;
    }
    Num((unsigned long)v);
  }

  void Num(unsigned long v) {
    char tmp[10];
    uint8_t n = 0;
    do {
      tmp[n++] = (char)('0' + (v % 10));
      v /= 10;
    } while (v);
    while (n)
      Put((uint8_t)tmp[--n]);
  }

  void Fill(uint8_t c) {
    for (uint8_t r = 0; r < LCD_ROWS; r++)
      for (uint8_t i = 0; i < LCD_COLS; i++)
        m_lcdFb[r][i] = c;
  }

public:
  LcdBuffered(LiquidCrystal &hw) : m_lcdHw(hw) {}

  void begin(uint8_t cols, uint8_t rows) { m_lcdHw.begin(cols, rows); }
  void createChar(uint8_t n, uint8_t *d) { m_lcdHw.createChar(n, d); }
  void clear() {
    Fill(' ');
    m_col = 0;
    m_row = 0;
  }
  void setCursor(uint8_t c, uint8_t r) {
    m_col = c;
    m_row = r;
  }
  void write(uint8_t c) { Put(c); }
  void print(char c) { Put((uint8_t)c); }
  void print(const char *s) {
    while (*s)
      Put((uint8_t)*s++);
  }
  void print(const __FlashStringHelper *s) {
    const char *p = (const char *)s;
    char c;
    while ((c = pgm_read_byte(p++)) != 0)
      Put((uint8_t)c);
  }
  void print(unsigned char n) { Num((unsigned long)n); }
  void print(int n) { Num((long)n); }
  void print(unsigned int n) { Num((unsigned long)n); }
  void print(long n) { Num(n); }
  void print(unsigned long n) { Num(n); }

  void Init() {
    for (uint8_t r = 0; r < LCD_ROWS; r++)
      for (uint8_t c = 0; c < LCD_COLS; c++) {
        m_lcdFb[r][c] = ' ';
        m_lcdShadow[r][c] = ' ';
      }
  }

  // budgeted: trickle at most LCD_FLUSH_CELLS_PER_CALL cells (galaxy frames,
  // resuming from the stored cursor); false: push every dirty cell in this one
  // call, run-coalesced - what a page change or any one-shot screen needs.
  void Flush(bool budgeted = false) {
    if (!budgeted) {
      for (uint8_t r = 0; r < LCD_ROWS; r++) {
        uint8_t c = 0;
        while (c < LCD_COLS) {
          if (m_lcdFb[r][c] == m_lcdShadow[r][c]) {
            c++;
            continue;
          }
          const uint8_t start = c;
          while (c < LCD_COLS && m_lcdFb[r][c] != m_lcdShadow[r][c])
            c++;
          m_lcdHw.setCursor(start, r);
          for (uint8_t i = start; i < c; i++) {
            m_lcdHw.write(m_lcdFb[r][i]);
            m_lcdShadow[r][i] = m_lcdFb[r][i];
          }
        }
      }
      m_flushRow = 0; // full pass done: rewind the trickle cursor
      m_flushCol = 0;
      return;
    }
    // Galaxy frames: budgeted per call, with a resume cursor (see
    // LCD_FLUSH_CELLS_PER_CALL). An unbounded flush of a full galaxy frame is
    // the one loop stage that runs for milliseconds, and MIDI bytes wait in
    // the RX ring behind it - which is what made the TRIG-1 edge jitter late
    // under dense note play.
    uint8_t budget = LCD_FLUSH_CELLS_PER_CALL;
    for (uint8_t r = m_flushRow; r < LCD_ROWS && budget; r++) {
      uint8_t c = m_flushCol;
      for (; c < LCD_COLS && budget; c++) {
        if (m_lcdFb[r][c] == m_lcdShadow[r][c])
          continue;
        m_lcdHw.setCursor(c, r);
        m_lcdHw.write(m_lcdFb[r][c]);
        m_lcdShadow[r][c] = m_lcdFb[r][c];
        budget--;
      }
      if (c < LCD_COLS) {
        m_flushRow = r; // budget spent mid-row: resume here next call
        m_flushCol = c;
        return;
      }
    }
    m_flushRow = 0; // full pass done (or nothing left): rewind
    m_flushCol = 0;
  }
};

class Display {
public:
  Display() : m_lcdHw(18, 19, 20, 21, 22, 23), m_lcd(m_lcdHw) {}

  void LcdBufInit();
  void LcdUpdate();
  void LcdFlush();
  void LcdWriteRow(byte row, const byte *buf, byte len);
  // Two-line FX status: centered effect name, then selected parameter/value
  // with instrument scope trailing when it applies.
  void FxShowScreen(const char *fxName, const char *param, const char *inst,
                    int value, const char *unit, boolean hasMore = FALSE);
  void FxShowScreenTxt(const char *fxName, const char *param, const char *inst,
                       const char *value);
  // Instrument label for the FX line: shared selectInstString name, "ALL"
  // (FX_INST_ALL), or "" (FX_INST_NONE) when the effect has no per-inst value.
  const char *FxInstLabel(byte inst);
  void LcdClearLine();
  void LcdDrawMsg();
  void BootAnimation();
  void MsgShow(byte kind);

  void SetNeedLcdUpdate(boolean v) { m_needLcdUpdate = v; }
  boolean GetNeedLcdUpdate() const { return m_needLcdUpdate; }

  LiquidCrystal m_lcdHw;
  LcdBuffered m_lcd;

  boolean m_needLcdUpdate = TRUE;
  byte m_msgKind = MSG_NONE;
  unsigned long m_msgSince = 0;

  // --- Message line (transient LCD strip; merged from the MessageLine module) ---
  // ML_FULL shows lines 0+1, ML_PROB line 1 only; hold=true persists while
  // LAST_STEP or SHIFT+pad is held.
  enum MsgLineKind { ML_NONE, ML_FULL, ML_PROB };
  void MsgLineTick(unsigned long now, const VoiceSelection &vs);
  void MsgLineArmFull(boolean hold);
  void MsgLineArmProb(boolean hold);
  void MsgLineClear();
  boolean MsgLineIsActive() const { return m_mlKind != ML_NONE; }
  MsgLineKind m_mlKind = ML_NONE;
  unsigned long m_mlExpireAt = 0;
  boolean m_mlHold = FALSE;
  char m_mlLine0[17];
  char m_mlLine1[17];
  byte m_curIndex = 0;
  byte m_cursorPos[MAX_CUR_POS] = {0, 4, 8, 12};
  const char *m_letterUpConfPage1[MAX_CUR_POS] = {"S", "B", "M", "M"};
  const char *m_letterUpHat[MAX_CUR_POS] = {"H", "M", "O", "I"};
  // BEHAV-page highlight letters. The 4th column held the clock->TRIG-1 rate,
  // retired 2026-11-30 (TRIG-1 is a note-fired voice now); MAX_CUR_POS stays 4
  // because the other pages still have four fields, so the dead column keeps a
  // blank highlight rather than a letter.
  const char *m_letterUpConfPage2[MAX_CUR_POS] = {"S", "M", "C", " "};
  uint8_t m_fontBarLight[8] = {0x15, 0x00, 0x0A, 0x00, 0x15, 0x00, 0x0A, 0x00};
  uint8_t m_fontBarFull[8] = {0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F};
  uint8_t m_font5[8] = {0x01, 0x01, 0x01, 0x01, 0x01, 0x0F, 0x1F, 0x0E};

  // Pixel galaxy idle screen custom star-density glyphs (CGRAM slots 2,3,4,6,7;
  // 0=bar light, 1=bar full, 5=note are reserved)
  uint8_t m_fontStarDim[8] = {0x00, 0x00, 0x04, 0x04, 0x04, 0x00, 0x00, 0x00};
  uint8_t m_fontStarSmall[8] = {0x00, 0x04, 0x0E, 0x04, 0x00, 0x00, 0x00, 0x00};
  uint8_t m_fontStarMed[8] = {0x04, 0x0E, 0x1F, 0x0E, 0x04, 0x00, 0x00, 0x00};
  uint8_t m_fontStarBright[8] = {0x0E, 0x1F, 0x1F, 0x1F,
                                 0x1F, 0x0E, 0x00, 0x00};
  uint8_t m_fontStarFull[8] = {0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F};

  // Pixel galaxy idle animation state lives in MidiFx now (the expander screen
  // moved there: screens and the idle galaxy, one owner).

private:
  boolean MsgLineShouldPreserve(const InputManager &in,
                                const VoiceSelection &vs) const;
};

extern Display display;

#endif