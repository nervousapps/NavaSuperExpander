#ifndef fxformat_h
#define fxformat_h

// Pure FX LCD formatters (FxHeader/FxStrip/FxOverview/...) — was a section of types.h; types.h includes this file
// at the cut point, after the base types it needs.

// Line 0 shows the full effect name on the left, with the scope anchored at
// the right end of the line (same spot SHIFT+instrument uses for the
// instrument name). In per-instrument mode no ON/OF state is shown.
static inline void FxHeader(char *buf, const FxEffectDef *e, byte state,
                            const char *scope) {
  byte i = 0;
  byte c = 0;
  // Copy the full name, padded so a short name cannot leave a NUL mid-line
  // and truncate the row.
  while (c < FX_NAME_LEN) {
    const char ch = e->name[c];
    buf[i++] = ch ? ch : ' ';
    c++;
  }
  // Scope is right-justified in the final three columns.
  for (byte k = 0; k < 3; k++) {
    const char ch = scope[k] ? scope[k] : ' ';
    buf[FX_LINE_COLS - 3 + k] = ch;
  }
  while (i < FX_LINE_COLS - 3)
    buf[i++] = ' ';
  buf[FX_LINE_COLS] = 0;
}

// Line 1: "<boundParam> <boundValue>", space padded to FX_LINE_COLS. vals[i]
// is caller-rendered text (a number or a resolved enum name).
// Returns the written length.
static inline byte FxStrip(char *buf, const FxEffectDef *e, byte bound,
                           const char *const *vals) {
  const byte contentWidth =
      e->nParams > 1 ? (byte)(FX_LINE_COLS - 1) : FX_LINE_COLS;
  byte valueLen = 0;
  const byte labelLen = (byte)strlen(e->params[bound].code);
  while (vals[bound][valueLen] &&
         labelLen + 1 + valueLen < contentWidth)
    valueLen++;
  const byte textLen = (byte)(labelLen + 1 + valueLen);
  byte column = (byte)((contentWidth - textLen) / 2);
  for (byte pad = 0; pad < column; pad++)
    buf[pad] = ' ';
  for (byte k = 0; k < labelLen; k++)
    buf[column++] = e->params[bound].code[k];
  buf[column++] = ' ';
  for (byte valueIndex = 0; valueIndex < valueLen; valueIndex++)
    buf[column++] = vals[bound][valueIndex];
  while (column < FX_LINE_COLS)
    buf[column++] = ' ';
  if (e->nParams > 1)
    buf[FX_LINE_COLS - 1] = '>';
  buf[FX_LINE_COLS] = 0;
  return FX_LINE_COLS;
}

// Overview line 0: the active effect names, shortened to a fixed per-entry
// budget so any subset still fits the 16 columns. The focused one is marked
// with '>' (the marker eats into that entry's budget, like the separator).
// activeMask holds one bit per kFxDefs index. Returns the written length.
// No screen renders it any more (2026-12-01: the multi-active overview is gone
// - that state shows the idle screen instead); the formatter stays because the
// layout/fx-registry guards prove the per-entry budget still fits 16 columns.
static inline byte FxOverview(char *buf, unsigned int activeMask, byte focus) {
  byte n = 0;
  for (byte i = 0; i < FX_COUNT; i++)
    if ((activeMask >> i) & 1)
      n++;
  // Columns available for names after reserving one space per entry as a
  // separator and one more for the focus marker on the focused entry:
  // 16 - (n-1 separators) - (1 marker when focused) = 16 - n.
  const byte nameBudget = n > 0 ? (byte)((FX_LINE_COLS - n) / n) : 0;
  byte i = 0;
  byte shown = 0;
  for (byte k = 0; k < FX_COUNT && shown < n; k++) {
    if (!((activeMask >> k) & 1))
      continue;
    if (shown)
      buf[i++] = ' ';
    if (k == focus && i < FX_LINE_COLS)
      buf[i++] = '>';
    const byte nameLen = (byte)strlen(kFxDefs[k].name);
    const byte take = nameLen < nameBudget ? nameLen : nameBudget;
    for (byte c = 0; c < take && i < FX_LINE_COLS; c++)
      buf[i++] = kFxDefs[k].name[c];
    shown++;
  }
  while (i < FX_LINE_COLS)
    buf[i++] = ' ';
  buf[FX_LINE_COLS] = 0;
  return i;
}

// Selected instrument of a per-instrument FX mode, clamped to a real slot.
// 254/255 (FX_INST_NONE / FX_INST_ALL) mean "no single selection yet", which
// renders as instrument 0 (TRG) until the user picks one with SHIFT+pad.
static inline byte FxSelInst(byte sel) { return sel > 15 ? 0 : sel; }

// Value text of one parameter. Only the bound value carries its unit suffix
// ("60m", "100%"); chips stay bare so the strip fits.
static inline const char *FxValText(char *buf, const FxParamDef *p, int value,
                                    boolean isBound) {
  itoa(value, buf, 10);
  byte len = 0;
  while (buf[len] && len < 5)
    len++;
  if (isBound && p->unit && len < 5)
    buf[len++] = p->unit;
  buf[len] = 0;
  return buf;
}


#endif // fxformat_h
