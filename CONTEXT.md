# CONTEXT — NavaSuperExpander firmware

Domain vocabulary for the expander-only build. AGENTS.md holds the engineering
rules and the file map; this file holds the *names*. When a module is deepened
and needs a name that isn't here, the term is added here first.

## The domain

| Term | Meaning |
|------|---------|
| **instrument** | One drum voice (BD, SD, LT, MT, HT, RM, HC, HH, CH, OH, CRASH, RIDE). Identified by an instrument id 0..15; `types.h` fixes the ids and the pitch↔instrument tables. |
| **pad** | One of the 16 step buttons on the panel. Pads address drums, so two pads collapse onto one instrument (`hardware.m_padToInst`). |
| **voice selection** | Which instruments sound: the mute set, the solo set and the gate set, plus the hi-hat rule that muting any of HH/CH/OH carries all three. This state lives in the `VoiceSelection` module; the LED writer (`LedManager`) only reads masks from it. |
| **FX effect** | One entry of the `kFxDefs` registry: full name, parameters with bounds and units, scope kind, per-instrument mode id, FX button bit, config-LED bit. Nine effects: probability, humanize, echo, divide, velocity ramp, flam, scatter, stutter, roll. Live state + DSP live in `FxEngine`; the panel UI (gestures, screens) lives in `MidiFx`. |
| **per-instrument mode** | The latched edit mode an FX button enters with a **plain tap** (a SHIFT+tap toggles the effect globally for ALL instruments instead). The mode id (1..6) selects the effect; `MidiFx` owns the latched mode, the selection and the instrument mask. |
| **parameter screen** | The two LCD lines showing one effect: line 0 = full effect name with the scope (ALL / selected instrument / +N / --) at its right end, line 1 = the selected instrument's bound parameter and value. `MidiFx::Render` / `MidiFx::RenderExpanderScreen` are its only writers. |
| **message line** | LCD line 1 used for a transient one-shot ("GATE", "MUTE", "SOLO: BD", "SCATTER LATCH"), shown for a timeout and cleared unless LAST_STEP or SHIFT+pad is held. Owned by `Display` (`MsgLine*` methods). |
| **FX value** | One parameter of one effect, held per instrument. Sits in two places: the live per-instrument arrays in `FxEngine` (reached through `MidiFx`), and the serialized global copy in the setup page (`SeqConfig`). |
| **setup page** | The 64-byte EEPROM page at absolute address 122944 (`OFFSET_SETUP`, `types.h`). Field-serialized from `SeqConfig` by one X-macro table; saved setups live there and the slots must stay byte-identical. |
| **patch** | One saved snapshot of the FX state (global flags, per-instrument masks and values, per-effect parameters) in one of 8 EEPROM slots at `OFFSET_PATCH_BASE` 123008 (4 pages per slot, `PATCH_MAGIC` 0x5A). Panel-only: DIR = recall, SHIFT+DIR = save, the encoder picks the slot, an encoder press loads/saves, DIR exits (`FxGestures::Poll` / `MidiFx::EnterPatchMode`). Not part of the SysEx setup dump. |
| **trigger gate** | Fire a voice, then end its ~2 ms gate by polling Timer2 (`TriggerGate::Tick` expires at `(TCNT2 - fire) > 31`, /1024 prescaler) — TRIG-1's PORTA bit 2 rides this very mechanism. The trigger-gate clock is Timer2, a plain counter owned by `HardwareIO`; the one ISR (`TIMER1_COMPA_vect`, Timer1 250 µs) only blinks. |
| **TRIG-1** | The TRIG output on PORTA bit 2, and an instrument like any other: voice id `TRIG_OUT` (0 — the legacy TRIG_OUT lane, mute bit 0 silences it), addressed by its own MIDI note (`TRIG1_NOTE` = 60). No shift-register bit, no mux lane, no step LED — its pulses are PORTA bit 2, released by the same ~2 ms gate deadline as the drums, and its **instrument button is STOP/CONT** (there is no pad): the button toggles TRIG-1's mask/selection in a per-instance FX mode, its mute in mute mode, its gate in gate mode — exactly the gestures a pad gets, with the STOP LED standing in for the pad LED. Its effects are the per-instrument ones only (`FxActiveForInst`): the global ("ALL") flag never reaches it, so a global probability leaves the sync out clean while a masked-in one reaches it. The old clock-driven rate one-shot and `clockToTrigRate` are retired (setup-page slot 11 is a reserved empty slot). |
| **FX engine** | `FxEngine` (`FxEngine.h/.cpp`): all per-effect state, the event queue, the note/clock DSP (`ProcessNoteOn`, `ClockTick`, roll/scatter/stutter), and the `Effect` trait seam (`gEffects[]`, one class per effect at the bottom of the file). A standalone class — `MidiFx` derives from it publicly, so every panel call site (`midiFx.X()`) works unchanged while the engine stays unit-testable on its own. The `kFxDefs` registry is declared `extern` in `fxdefs.h` (included by `types.h`) and defined once here, so every translation unit shares one 504-byte copy instead of a per-TU RAM copy. |
| **expander event loop** | `ExpanderLoop::Step()` (`ExpanderLoop.h/.cpp`), pumped by `loop()` in `main.cpp`: one loop iteration — MIDI drain at four points, event queue, trigger-gate tick, panel scan, encoder, blink phases, message line, LEDs, config, LCD. Was `MidiFx::ExpanderStep()`. |
| **FX gesture** | One panel interaction with an effect: button press/release, pad press, encoder turn/press, hold past 300 ms. `InputManager::ScanPanel()` publishes the raw edges; `FxGestures::Poll()` is the policy layer that maps them to gestures and calls `MidiFx::OnButtonPress/OnButtonRelease/OnPadPress/OnEncoderTurn/OnEncoderPress/OnHold`. `ExpanderLoop::Step()` orchestrates: scan → `fxGestures.Poll()` → `inputs.PanelModes()` (the non-FX panel modes). |

## Modules the review deepened (landed)

The architecture review's four candidates all landed during the src/nava
consolidation (C1–C9):

| Working name | Where it lives now |
|--------------|---------------------|
| **FX registry** | `kFxDefs` declared `extern` in `fxdefs.h`, defined once in `FxEngine.cpp`; live state + DSP + the `Effect` trait in `FxEngine`, panel UI in `MidiFx`, the event loop in `ExpanderLoop` (2026-12-12 re-split of the consolidated one-module `MidiFx`, then the `types.h` umbrella split into `pitch.h`/`seqconfig.h`/`fxdefs.h`/`fxformat.h`). |
| **message line** | `Display`'s `MsgLine*` methods (the `MessageLine` module is folded in). |
| **voice selection** | The `VoiceSelection` module; `LedManager` no longer forwards its accessors. |
| **trigger gate** | The `TriggerGate` module over `HardwareIO` (which also owns the mux tables and the Timer2 clock; `Mux`/`TimerManager` are gone). |