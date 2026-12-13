> **Implemented 2026-12-09** (branch `improve-codebase-architecture`) — note the gestures
> landed swapped relative to the original ask: a **plain tap** on an FX button enters the
> per-instrument ("instruments") mode, and **SHIFT+tap** toggles the effect globally for ALL
> instruments. In the instruments mode a plain pad press arms the effect on that instrument
> (its step LED shows it), SHIFT+pad selects it as the parameter target, and hold+encoder
> adjusts the value; hold past 300 ms enables a disabled effect first. An FX button whose
> effect is armed on some instruments but is neither global nor in-mode is dimmed, and solid
> while held / global / in-mode. See `docs/SHORTCUTS.md` and `src/nava/FxGestures.cpp`.

---

Original idea, kept for the record:

i want to change how effects configuration is made for non temporary effects (probability, echo, div, humanizer, velramp, flam, ...). I want it to be more like mute behaviour. To toggle effect global mode (all instruments) just press the corresponding button (parameters for global effect mode must have its own page in config). To enter per instrument effect shift+corresponding button. When in per instrument effect activate the effect on the corresponding instrument when button is pressed (led enabled when activated). To change parameter user must shift+instrument button, then effect parameters for this instrument are displayed and encoder has the same behaviour as now. shift+encoder press desactivate all probability on all instruments (even the global if activated). Do not forget to enabled button led when selected or activated and disable it when unslected or desactivated.