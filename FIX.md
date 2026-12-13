# FIX — issues reported against the v1.0.1 upstream build

> **Status (2026-12-13, branch `improve-codebase-architecture`):** the expander rework
> addressed most of these — FX button/LED mapping matches the shift-register bits
> (`LedManager::SetLedsExpander`), per-instrument effects were reworked (plain tap = instruments
> mode, SHIFT+tap = ALL instruments; see `docs/SHORTCUTS.md`), roll renders its parameter
> screen like scatter, and flam now applies to every voice (`7c5a4b9`). Kept for the record —
> verify each item on hardware against this build.

- the led for pattern right/dir button is not the right one and instrument select button press enable it (see v1.0.1 for button led pin)
- echo must be only by instruments
- flam 1 and 2 have no effect
- roll effects display messages is not handled like other effect, when enabled it must be <effect name>: value (like for scatter), message must no dispear if button is held
- move stutter to instrument select button ((see v1.0.1 for button and led pin)) and add a totally nex effect on the pattern play/step button
- boot animation must take entire screen
- lower the brightness of mute button
- probability must be only by instrument when holding the button (display x%), when an instrument is selected then the probability is set for this instrument. When an instrument is selected its led must be enabled, one instrument at a time, pressing another instrument unselect the selected one (if any). Releasing the probability button disable all step buttons led relative to probability


- led for selected instrument in effects mode (flam, probability, ...) are not the right one
- for effect by instrument (flam, probability, ...) there must not be a global effect (only per instrument) and when selecting an instrument others must keep the effect on with configured parameters
- on the second line there must be only the parameter name and the value the line must be "<  parametername   value  >" with arrows as the first and last characters

all effects (flam, velramp, ...) on pattern buton (play/step, <</tap, >>/dir) are not enabled when pressing the button. Effects parameter are not configurable with encoder in config menu, they must be and by encoder when holding the effect button. 

All effect messages must be like for probability but on the second line instead of PROB it must be the parameter name.

when I enter in prob inst with shift+track play i can select an instrument and configure it for probability, but if I enter another effect inst with shift+track back for example, and then select an instrument it displays PROB BD ON for example, while it must have quit the previous effect and instrument led must show the actual effect state (like when swithing to mute). (worktree instruction removed — that worktree no longer exists; the fix landed on `improve-codebase-architecture`)