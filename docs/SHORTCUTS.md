# NavaSuperExpander — key chart (expander-only build, v1.1.0)

This build runs in **expander mode only**: it receives MIDI clock + notes and drives
its voices on them, re-sending the FX-processed notes on the MIDI TX channel. There
is no pattern/track sequencer, no internal transport, and the encoder is idle outside
the config menu, patch mode and FX gestures. [USER_MANUAL.md](USER_MANUAL.md) explains
the same things by task; this file is the quick lookup by key.

---

## Transport & clock

| Keys | Does |
|---|---|
| *(none)* | There is no internal transport. `PLAY`/`STOP` do not start/stop a clock |
| `PLAY` | **exit all** — leaves every panel mode (config menu, patch save/recall, per-instrument FX mode, MUTE/GATE mode, LAST STEP roll hold, latched SHIFT/INST) and lands straight on the idle screen. Modes only: armed effects, their values and latched mutes are kept |
| `STOP` | TRIG-1's instrument button (mute/gate/per-inst mask — see below); never exits the config menu |
| MIDI clock in | 24 PPQN drives the clock-domain FX (roll/scatter/stutter). Clock is **not** forwarded on MIDI Out |

---

## Panel modes

| Keys | Does |
|---|---|
| `MUTE` | toggle MUTE mode — line 1 shows `MUTE` |
| `BANK` | toggle GATE mode — line 1 shows `GATE` |
| `GUIDE` | toggle the trigger monitor: step LEDs light as voices fire |

### In MUTE mode
| Keys | Does |
|---|---|
| step pad | toggle that instrument's mute (`mte`, page 2, pairs CH/OH) |
| `SHIFT` + step pad | solo that instrument (solos it, mutes all others) — line 1 shows `SOLO: <inst>` |
| step pad (a solo is active) | on the soloed instrument: clear the solo (`SOLO CLEARED`) · on any other: toggle its mute |
| `STOP` | toggle TRIG-1's mute |
| encoder **release** | clear ALL mutes and solos (`ALL CLEARED`) |

### In GATE mode
| Keys | Does |
|---|---|
| step pad | **trigger** that instrument right away (vel 127 — the full note path of an incoming MIDI note: the FX chain applies, ~2 ms local trigger pulse, note-on/note-off echoed on MIDI TX; the pad LED lights while the pad is held and goes off on release) **and** toggle its gate (gated-off = silenced; the LED never latches) |
| `STOP` | **trigger** TRIG-1 (same note path; the STOP LED lights while held) **and** toggle its gate |

An **FX gesture owns the pads** while one is active (latched per-instrument mode,
`LAST STEP` held, `SHUF` held): the mute/gate pad paths stand aside — the effect is
prioritary. The mute/gate state itself is kept underneath.

The `MUTE` button LED **dims** (fast blink) while mutes are latched outside mute mode.

---

## The six per-instrument FX — TRK / BACK / NUM / FWD / PTRN / TAP

TRK = Probability · BACK = Humanize · NUM = Echo · FWD = Division · PTRN = VelRamp · TAP = Flam.
All six share the same gestures:

| Keys | Does |
|---|---|
| button **tap** | enter the effect's per-instrument mode (tap again while latched to exit; entering leaves any other latched mode first) |
| `SHIFT` + button **tap** | toggle the effect ON/OFF for **ALL** instruments (global flag; enabling seeds untouched instruments with a sensible value: prob 75 %, humi VEL 8, echo 4 reps, div 2, velramp 32) |
| button **hold ≥ 300 ms** | enable the effect for ALL if it is off, then own the encoder: turn = adjust the bound parameter for ALL, press = cycle the bound parameter |
| step pad (in per-inst mode) | toggle the effect on that instrument |
| `SHIFT` + step pad (in per-inst mode) | select that instrument — its name goes to the right end of line 0 and the encoder edits its value |
| `STOP` (in per-inst mode) | TRIG-1's "pad": toggles its mask bit · `SHIFT`+`STOP` selects it |
| encoder (instrument selected) | adjust that instrument's bound parameter (clamped to the effect's bounds) |
| `SHIFT` + encoder press (in per-inst mode) | reset the effect everywhere: off, mask cleared, all per-instrument values back to defaults |

Per-instrument defaults: prob 100 %, humi 0/0, echo 0 reps/60 ms/16, div 1, velramp 0, flam 20 ms/16.

### Effect parameters
| Effect | Button | Params (bounds) |
|---|---|---|
| Probability | `TRK` | `PROB` 0–100 % |
| Humanize | `BACK` | `VEL` 0–40 · `TIM` 0–50 ms |
| Echo | `NUM` | `REPEAT` 0–8 · `GAP` 0–200 ms · `VELDROP` 0–40 (each repeat gets a 20 ms gate) |
| Division | `FWD` | `EVERY` 1–16 |
| VelRamp | `PTRN` | `AMOUNT` 0–127 |
| Flam | `TAP` | `DELAY` 5–250 ms · `VELDROP` 0–60 — applies to **every** voice, TRIG-1 included |

---

## The clock-domain FX — SHUF / INST / LAST STEP

These run on the incoming MIDI clock grid and are **prioritary**: while any of them is
active, the note-driven effects above leave incoming notes alone (the note still fires
raw and feeds their memory).

| Keys | Does |
|---|---|
| `SHUF` **hold** | momentary Scatter |
| `SHIFT` + `SHUF` | toggle the Scatter latch |
| `SHUF` hold + step pad | toggle instrument in the scatter mask |
| `SHUF` hold + encoder press | cycle `DEPTH` (1–10) → `TYPE` (1–10) → `FILL` (0–64 bars) |
| `SHUF` hold + encoder | adjust the bound parameter |
| `INST` **hold** | momentary Stutter — repeats the last note on the clock grid, rate `RATE` 1–8 (→ 96/72/48/24/12/8/6/4 clock ticks) with velocity drop `VELDROP` 0–40; decays to silence and auto-deactivates |
| `INST` hold + encoder press / encoder | cycle / adjust Rate, VelDrop |
| `LAST STEP` **hold** | roll screen; + step pad arms that instrument for roll (lifts its mute, restored on release) |
| `LAST STEP` hold + encoder | roll rate: `OFF` `/4` `/3` `/2` `x1` `x2` `x3` `x4` `x6` `x8` |
| step pad click (roll armed, LAST STEP not held) | disarm that instrument's roll |

Scatter types: `SLICE` `REVERSE` `PITCHF` `FILTER` `GATE` `STUTTER` `FLAM` `ECHO` `DIRECT` `RANDOM`.
Scatter retriggers come from an 8-note ring of recent incoming notes; the first bar after
activation is skipped; `FILL` > 0 auto-deactivates after N bars.

---

## Patches — save/recall the whole FX state

| Keys | Does |
|---|---|
| `DIR` | enter patch **recall** mode |
| `SHIFT` + `DIR` | enter patch **save** mode |
| encoder (in patch mode) | pick slot 0–7 |
| encoder press | load (recall mode) / save (save mode) — `SAVED` / `LOADED` / `FAILED` on line 1 for ~1 s |
| `DIR` again | exit patch mode |

A patch captures every effect's global flag, instrument masks, all per-instrument values,
the latched per-instrument mode + selection, and the scatter/stutter/roll settings.
Stored as 8 slots × 4 EEPROM pages at `OFFSET_PATCH_BASE` (123008); a slot with no valid
magic byte loads as `FAILED`.

---

## Config menu — `SHIFT` + `TEMPO`

| Keys | Does |
|---|---|
| `SHIFT` + `TEMPO` | next page (1 → … → 11 → out) |
| encoder | edit the field under the cursor (upper-case on line 0) |
| encoder press | move to the next field |
| `ENTER` | save the setup page to EEPROM immediately (`SETUP SAVED` / `SAVE FAILED`) |
| `PLAY` | exit the menu and every other panel mode, straight to the idle screen |

| # | Page | Fields |
|---|------|--------|
| 1 | BEHAV | `sTr` `mut` `cym` (4th column intentionally blank) |
| 2 | HAT | `hhP` `mte` `oh` `idl` — `idl` OFF swaps the idle galaxy for the `NERVOUS RECORDED`/`VOLTAGE` placard |
| 3 | SYNC | `syn` (display-only, always `EXP`) `bpm` 30–250 `mTX` `mRX` 1–16 or `OFF` (17 = notes off, SysEx on) |
| 4 | PROB | 0–100 % |
| 5 | HUMI | `vjit` 0–40 · `tjit` 0–50 ms |
| 6 | ECHO | `reps` 0–8 · `gap` 0–200 ms · `vdrp` 0–40 |
| 7 | DIV | `every` 1–16 |
| 8 | VELR | `amt` 0–127 |
| 9 | FLAM | `dly` 5–250 ms · `vdrp` 0–60 |
| 10 | SYSEX | hold `ENTER` to send the setup dump |
| 11 | FW | version · commit date · `build <hash>` · setup source — read-only |

Pages 4–9 write the value to **all 16** per-instrument entries of that effect. All edits
are live; only `ENTER` persists to EEPROM.

---

## The display

FX parameter screen, two lines:

```
┌────────────────┐
│PROBABILITY   BD│  line 0: full effect name (left) · scope at the right end
│75% PROB        │  line 1: bound param + value, then the other params as chips
└────────────────┘
```

- Line 0 **scope** (right end): `ALL` · instrument name (selected in per-inst mode) ·
  `+N` (N instruments in a mask) · `--` (no per-instrument scope)
- Outside per-inst modes line 0 shows the 4-char code + state: `ON` active · `OF` off ·
  `HD` held (momentary) · `LT` latched
- **Screen priority:** held FX button > latched per-instrument mode > a *single* active
  effect. With **several** effects active and no gesture there is deliberately no list —
  the neutral state owns the LCD (latched mute/gate marker, then the idle screen)
- **Idle screen:** after 1.5 s with no relevant press — the pixel galaxy, or the
  `NERVOUS RECORDED` / `VOLTAGE` placard when `idl` = OFF (page 2). Boot, `PLAY`
  (exit all) and leaving the config menu all land on it immediately
- Transient one-shots (`GATE`, `MUTE`, `SOLO: BD`, `ALL CLEARED`, `SAVED`, …) take over
  the line for ~1–2 s

## FX button LEDs

| Button | Effect | Register bit |
|---|---|---|
| `NUM` | Echo | config b0 |
| `TRK` | Probability | config b5 |
| `BACK` | Humanize | config b6 |
| `FWD` | Division | config b7 |
| `PTRN` | VelRamp | config b9 |
| `TAP` | Flam | config b10 |
| `INST` | Stutter | menu b2 |
| `SHUF` | Scatter | menu b4 |
| `LAST STEP` | Roll | menu b5 |

States for the six per-instrument buttons: **solid** = held / global (ALL) / per-inst
mode latched · **dim** (fast blink) = armed on some instruments only, after leaving its
per-inst mode · off otherwise. Stutter/scatter/roll are menu-register LEDs: solid while
active/held, scatter blinks while latched.

---

## MIDI

| | |
|---|---|
| RX channel | page 3 `mRX` (default 1; `OFF` = notes off, SysEx on) |
| TX channel | page 3 `mTX` — every FX-processed note is re-sent here, plus effect-generated repeats |
| Clock | incoming 24 PPQN drives roll/scatter/stutter; **not** forwarded |
| Program change | ignored |
| SysEx | `F0 7D 4E …` — setup dump/restore, always handled (see [USER_MANUAL.md §8](USER_MANUAL.md#8-sysex-backup--restore)) |

Note map (shared `InstForNote` table): 34 RM · 35/36 BD · 38/40 SD · 39 HC · 41 LT ·
42 CH · 45/47/48 MT · 46 OH · 49 CRASH · 50 HT · 51 RIDE · **60 = TRIG-1** (the
`TRIG_OUT` voice: ~2 ms pulse on the TRIG-1 output, silenced by mute bit 0, reachable
by per-instrument effects only — never by the global ALL flag).

## Boot

No boot key combinations on this build. Power-on loads the setup page from EEPROM
(address 122944), forces expander mode, plays the `NAVA EXPANDER` boot animation and
lands on the idle screen. Version/build hash: config page 11.
