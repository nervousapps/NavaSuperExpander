```
ooooo      ooo       .o.       oooooo     oooo       .o.       
`888b.     `8'      .888.       `888.     .8'       .888.      
 8 `88b.    8      .8"888.       `888.   .8'       .8"888.     
 8   `88b.  8     .8' `888.       `888. .8'       .8' `888.    
 8     `88b.8    .88ooo8888.       `888.8'       .88ooo8888.   
 8       `888   .8'     `888.       `888'       .8'     `888.  
o8o        `8  o88o     o8888o       `8'       o88o     o8888o 
```

# NavaSuperExpander — User Manual

**NavaSuperExpander v1.1.0** — unofficial community firmware for the **e-licktronic NAVA 909** (a hand-assembled, 100% analog Roland TR-909 replica), running on its ATmega1284. Not the official e-licktronic firmware.

This manual explains everything the firmware does, organized by task rather than by key combination. For a quick lookup by key, see [SHORTCUTS.md](SHORTCUTS.md).

---

## Table of Contents

1. [Quick Start](#1-quick-start)
2. [Hardware Overview](#2-hardware-overview)
3. [Core Concepts](#3-core-concepts)
4. [Expander Mode](#4-expander-mode)
5. [MIDI FX Effects](#5-midi-fx-effects)
6. [Pattern & Track Operations](#6-pattern--track-operations)
7. [Configuration & Settings](#7-configuration--settings)
8. [SysEx Backup & Restore](#8-sysex-backup--restore)
9. [MIDI Implementation](#9-midi-implementation)
10. [Boot Functions](#10-boot-functions)
11. [Troubleshooting & FAQ](#11-troubleshooting--faq)

---

## 1. Quick Start

### Power On
1. Connect power (9V DC, center positive)
2. Connect MIDI In to your master (keyboard/sequencer/DAW) and MIDI Out to your sound module
3. The display plays the boot animation (`NAVA EXPANDER` + progress bar), then goes straight to the **idle screen** (pixel galaxy, or the `NERVOUS RECORDED` placard when `idl` = OFF on page 2)

### Play from MIDI (Expander Mode)
The firmware runs in **Expander mode only** — it receives MIDI clock + notes and drives its voices on them:
- `syn` is forced to `EXP` in this build (page 3 shows it, display-only)
- Send MIDI notes on the RX channel (page 3 → `mRX`, default 1)
- Notes map to voices per the note map (see [§9](#9-midi-implementation))
- FX-processed notes are re-sent on the TX channel (page 3 → `mTX`) and fire the internal trigger/CV voices at the same time
- FX buttons add real-time effects to incoming notes (see [§5](#5-midi-fx-effects))

---

## 2. Hardware Overview

### The instrument

The **NAVA 909** (e-licktronic) is a hand-assembled, **100% analog replica of the
Roland TR-909** drum machine. The eight drum voices (BD, SD, LT, MT, HT, RS,
HC, CH) come from circuits identical to the original TR-909 — over 1000
hand-soldered components — and the ride, crash and hi-hats are the original ROM
samples. The stock unit sequences 128 rhythm patterns over 16 tracks, with
per-voice multi-outs, individual accents, MIDI In/Out/Thru, 24 PPQN DIN Sync out
and a TRIG out, behind a 16×2 LCD with upgradable firmware on an ATmega1284.

> ⚠️ **NavaSuperExpander is not the official e-licktronic firmware.** It is an
> unofficial community build for this hardware; e-licktronic does not support it.
> This manual covers only the expander-only build in this repository — the stock
> pattern/track sequencer firmware is not included here.

### Front Panel
| Control | Function |
|---------|----------|
| **16 Step Pads** | Instrument selection, FX parameter values, mute/solo/gate |
| **Rotary Encoder + Push** | Edit FX parameters, navigate config fields |
| **16×2 Character LCD** | All menus, parameters, feedback messages |
| **Transport** | PLAY (clock start), STOP (clock stop) |
| **Mode Keys** | MUTE, GUIDE, SHUF, LAST STEP (FX controls) |
| **Modifiers** | SHIFT, INST, CLEAR, BANK, NUM (FX + config) |
| **Config Keys** | TEMPO, ENTER, BACK, FWD (FX + config) |

### Rear Panel
| Port | Function |
|------|----------|
| **MIDI In** | Receive clock, notes, SysEx (program change is ignored) |
| **MIDI Out** | Send FX-processed notes + SysEx. MIDI clock is **not** forwarded — the clock-domain FX (roll/scatter/stutter) follow the incoming 24 PPQN clock |
| **TRIG-1 Out** | ~2 ms pulse on PORTA bit 2, fired by MIDI note 60 (`TRIG1_NOTE`); mute bit 0 silences it |
| **Trigger/CV outs** | Per-voice trigger pulse (~2 ms) + velocity CV, fired by the same incoming notes |
| **Power** | 9V DC, center positive, ~200mA |

### Internal
- **MCU**: ATmega1284P @ 16 MHz
- **EEPROM**: 24LC1025 (128 KB) — stores the 64-byte global **setup page** (address 122944) and **8 FX patch slots** (4 pages each, from 123008). No patterns or tracks are stored on this build.
- **Display**: HD44780-compatible 16×2 character LCD
- **Analog**: 8-channel DAC for velocity CV, analog mux for hi-hat decay select

---

## 3. Core Concepts

### Modes
The firmware operates in **Expander mode** exclusively. The classic sequencer modes (Pattern Step/Play, Track Write/Play, Tap Record) are not available in this build. The panel controls a slave unit via MIDI clock while applying real-time MIDI FX to incoming notes.

### Saving (Config Only)
- **Config changes are live immediately** as you turn the encoder
- `ENTER` on a config page writes the setup page to EEPROM right away (this build has no internal transport, so there is nothing to wait for); the display shows `SETUP SAVED` or `SAVE FAILED`
- **No patterns or tracks are stored on this build** — only the setup page and the 8 FX patch slots

### The Two Rules
1. **SHIFT + key = the orange legend** printed under the key
2. **INST + key = open the page for that thing** (instrument, condition, utility, etc.)

### Latching Modifiers
`INST`, `SHIFT`, `CLEAR` latch on **double-tap** (LED blinks when latched). Press once to release.
`LAST STEP`, `SHUF`, `GUIDE` **do not latch** — they are momentary only.

> **Note**: In expander mode, `CLEAR` latch is not used (no destructive operations). `INST` and `SHIFT` latching affects transport key behavior (`SHIFT`+`PLAY`/`STOP`).

---

## 4. Expander Mode

This is the **only operating mode** in this firmware build.

### Expander Screen
When no effect is active, the display shows a **pixel galaxy** animation. When an
effect is active, both lines describe it — the effect code and its state on the
left of the top line, the scope at the right end of the top line, and the selected
instrument's parameters below:

```
┌────────────────┐
│HUMANIZE     BD │   ← full effect name (left) · scope at the right end
│    12 TJT8 >   │   ← bound parameter + value, then the other parameters
└────────────────┘
```

In a **per-instrument effect mode** (effect-button **tap**), line 0 shows the
full effect name (`PROBABILITY`, `HUMANIZE`, `ECHO`, `DIVIDE`, `VELRAMP`,
`FLAM`) **without** the `ON`/`OF` state slot. Outside those modes, line 0 shows
the short 4-char code plus state instead:

```
┌────────────────┐
│HUMI ON      BD │   ← code · state (left) · scope at the right end
└────────────────┘
```

| Line 0 zone | Meaning |
|---|---|
| `NAME`/`CODE` (left) | full effect name in per-instrument mode, else 4-char code: `ECHO`, `HUMI`, `PROB`, `DIV`, `VELR`, `FLAM`, `SCAT`, `STUT`, `ROLL` |
| `STATE` (left, outside per-inst mode only) | `ON` active · `OF` inactive · `HD` momentary (held) · `LT` latched |
| `SCOPE` (right end of line 0) | `ALL` (every instrument) · instrument name (`BD`, `SD`…) · `+N` (N instruments) · `--` (effect has no per-instrument scope). Selecting an instrument in a per-instrument effect mode puts its name here, exactly like SHIFT+instrument |

Line 1 always carries the selected instrument's parameters for the active
effect: it starts with the value the encoder moves, so the number you turn
never jumps. The remaining parameters follow as `<code><value>` chips (`RPS4`,
`VDP16`), and a `>` next-marker sits at the end when the effect has more than
one parameter.

When **several effects run at once** and nothing is held or selected, there is
deliberately no screen listing them — the LCD falls back to the neutral state
(mute/bank marker, then the idle galaxy), exactly as when nothing is active.
A held effect button, a latched per-instrument mode, or a **single** running
effect gets the full parameter screen described above.

### MIDI Flow
```
MIDI In → [MIDI FX chain] → Internal voices (trigger + CV) + MIDI Out (TX channel)
   │
   └── 24 PPQN clock → clock-domain FX grid (roll / scatter / stutter)
```
(Incoming clock drives the clock-domain effects; it is not re-sent on MIDI Out.)

### Active Controls in Expander Mode
| Control | Function |
|---------|----------|
| **TRK** (tap) | Enter Probability per-instrument mode (tap again to exit) |
| **SHIFT** + **TRK** (tap) | Toggle Probability ON/OFF for ALL instruments |
| **TRK** (hold ≥300 ms) | Enable if off, then adjust Probability for ALL instruments (encoder) |
| step pad (in per-inst mode) | Toggle that effect on that instrument |
| **SHIFT** + step pad (in per-inst mode) | Select instrument for parameter editing |
| **STOP** (in per-inst mode) | TRIG-1's instrument button — does what a pad does (note 60's voice) |
| **Encoder** (instrument selected) | Adjust that instrument's bound parameter |
| **Encoder press** (effect held / lone active effect) | Cycle the bound parameter |
| **SHIFT** + encoder press (in per-inst mode) | Reset ALL: effect off everywhere, every per-instrument value back to its default |
| **BACK** / **NUM** / **FWD** / **PTRN** / **TAP** | Same tap/SHIFT-tap/hold gestures for Humanize / Echo / Division / VelRamp / Flam |
| **SHUF** (hold) | Momentary Scatter · **SHIFT**+**SHUF** toggles the latch · hold + pads = instrument mask, hold + encoder press = cycle Depth/Type/Fill, hold + encoder = adjust |
| **INST** (hold) | Momentary Stutter · hold + encoder press = cycle Rate/VelDrop, hold + encoder = adjust |
| **LAST STEP** (hold) + step pad | Arm/disarm Roll for that instrument (lifts its mute, restored on release) |
| **LAST STEP** (hold) + encoder | Adjust Roll Rate |
| step pad click (roll armed, LAST STEP not held) | Disarm that instrument's roll |
| **DIR** | Patch **recall** mode: encoder picks slot 0–7, encoder press loads, `DIR` again exits |
| **SHIFT** + **DIR** | Patch **save** mode (same gestures, saves to the slot) |
| **BANK** (press) | Toggle GATE mode (line 1 shows `GATE`; pads toggle the gate mask, STOP gates TRIG-1) |
| **MUTE** (press) | Toggle MUTE mode (line 1 shows `MUTE`; pads toggle mutes, SHIFT+pad solos, encoder release clears all mutes+solos, STOP mutes TRIG-1) |
| **GUIDE** (press) | Toggle trigger-monitor LEDs (pads light as voices fire) |
| **SHIFT** + **TEMPO** | Cycle config pages 1→…→11→out |
| **PLAY** | **Exit all** — leaves every panel mode (config menu, patch save/recall, per-instrument FX mode, MUTE/GATE mode, LAST STEP roll hold, latched SHIFT/INST) straight to the idle screen. Modes only: armed effects, their values and latched mutes are kept (STOP never exits — it belongs to TRIG-1) |

> Transport note: in expander mode there is no internal transport — `PLAY`/`STOP`
> do not start/stop a clock (`PLAY` is the exit-all gesture in the table above; STOP
> is TRIG-1's instrument button in mute/gate/per-instrument modes). The encoder does
> nothing outside the config menu, patch mode, or an FX gesture — it is owned by
> whichever of those is active.

> 💡 An effect button whose effect is armed on **some instruments only** (after you
> leave its per-instrument mode with instrument bits still set) glows **dim** — the
> same half-lit blink the `MUTE` button shows outside mute mode when instruments are
> muted. **Solid** means held, enabled for ALL instruments, or its per-instrument mode
> is latched. See §5.10.

---

## 5. MIDI FX Effects

All effects process the incoming MIDI stream in real-time and apply to the internal
voices (trigger + CV) **and** MIDI Out (TX channel). Effects can be combined, with one
rule: while a **clock-domain** effect is active (roll, scatter, stutter), the note-driven
effects (probability, humanize, echo, divide, velramp, flam) leave incoming notes alone —
the note still fires raw and feeds the clock effects' memory.

### 5.1 Roll
**Clock-synced repeated triggers** for armed instruments (clock-domain effect: it takes
priority over the note-driven effects while active — incoming notes on a rolling
instrument are dropped in favour of the roll).

| Control | Action |
|---------|--------|
| **LAST STEP** + step pad | Arm/disarm roll for that instrument (lifts its mute while armed, restored on release) |
| **LAST STEP** + encoder | Set roll rate: `OFF`, `/4`, `/3`, `/2`, `x1`, `x2`, `x3`, `x4`, `x6`, `x8` |
| Step pad click (roll armed, LAST STEP not held) | Disarm that instrument's roll |

- Rates are subdivisions of the MIDI clock grid (24 PPQN): `x4` = 4 hits per quarter note, `/2` = one hit every 2 quarters, etc.
- Multiple instruments can roll simultaneously at the same rate

### 5.2 Probability
**Randomly drops notes** per instrument.

| Control | Action |
|---------|--------|
| **TRK** (tap) | Enter per-instrument Probability mode (tap again to exit); lit step LEDs show active instruments |
| **SHIFT** + **TRK** (tap) | Toggle Probability ON/OFF for ALL instruments |
| step pad (in per-inst mode) | Toggle Probability on that instrument |
| **SHIFT** + step pad (in per-inst mode) | Select instrument for parameter editing |
| **Encoder** (instrument selected) | Adjust that instrument's probability (0–100%) |
| **SHIFT** + encoder press (in per-inst mode) | Reset ALL Probability (off everywhere, all values back to default 100%) |

- Per-instrument values default to **100 %**; enabling Probability for ALL seeds every
  still-untouched instrument at **75 %** (a tuned instrument keeps its value)
- Step LEDs show which instruments carry Probability while per-inst mode is active

### 5.3 Humanize
**Adds natural variation** to velocity and/or timing.

| Control | Action |
|---------|--------|
| **BACK** (tap) | Enter per-instrument Humanize mode (tap again to exit) |
| **SHIFT** + **BACK** (tap) | Toggle Humanize ON/OFF for ALL instruments |
| step pad (in per-inst mode) | Toggle Humanize on that instrument |
| **SHIFT** + step pad (in per-inst mode) | Select instrument for parameter editing |
| **Encoder** (instrument selected) | Cycle Velocity Jitter (0–40) / Timing Jitter (0–50) |

- Velocity Jitter (`VEL` 0–40): ±random value applied to each note's velocity
- Timing Jitter (`TIM` 0–50 ms): note fired early/late by ±random ms; compensating note-off queued so notes never stick
- Both can be active simultaneously; defaults 0/0 (enabling for ALL seeds VEL to 8)

### 5.4 Echo
**Repeats notes with velocity decay**.

| Control | Action |
|---------|--------|
| **NUM** (tap) | Enter per-instrument Echo mode (tap again to exit) |
| **SHIFT** + **NUM** (tap) | Toggle Echo ON/OFF for ALL instruments |
| step pad (in per-inst mode) | Toggle Echo on that instrument |
| **SHIFT** + step pad (in per-inst mode) | Select instrument for parameter editing |
| **Encoder** (instrument selected) | Cycle Repeats (0–8) → Gap (0–200 ms) → Vel Drop (0–40) |

- Each repeat gets its own note-off after 20 ms (gate time)
- Defaults: 0 repeats / 60 ms gap / 16 vel-drop (enabling for ALL seeds repeats to 4)

### 5.5 Division
**Plays only every Nth note** (thinning).

| Control | Action |
|---------|--------|
| **FWD** (tap) | Enter per-instrument Division mode (tap again to exit) |
| **SHIFT** + **FWD** (tap) | Toggle Division ON/OFF for ALL instruments |
| step pad (in per-inst mode) | Toggle Division on that instrument |
| **SHIFT** + step pad (in per-inst mode) | Select instrument for parameter editing |
| **Encoder** (instrument selected) | Set Divide Every (1–16) |

- Default `every = 1` (every note); enabling for ALL seeds it to 2
- `every = 2` plays every other note, `every = 4` plays every fourth, etc.

### 5.6 Scatter
**TR-8-style clock-synced retrigger** — retriggers recent notes in rhythmic patterns.

| Control | Action |
|---------|--------|
| **SHUF** (hold) | Momentary Scatter (active while held) |
| **SHUF** + **SHIFT** (press) | Toggle Scatter Latch (stays active) |
| **SHUF** (hold) + step pad | Toggle instrument in scatter mask |
| **SHUF** (hold) + encoder press | Cycle: Depth → Type → Fill Bars |
| Encoder (Depth) | Set depth 1–10 (intensity/number of voices) |
| Encoder (Type) | Select scatter type (10 types) |
| Encoder (Fill) | Set auto-stop after N bars (0 = off) |

#### Scatter Types (1–10)
| # | Name | Behavior |
|---|------|----------|
| 1 | `SLICE` | Forward |
| 2 | `REVERSE` | Reverse |
| 3 | `PITCHF` | Ping-pong |
| 4 | `FILTER` | Sparse filter |
| 5 | `GATE` | Gate modulation |
| 6 | `STUTTER` | Constant velocity delta |
| 7 | `FLAM` | Flam-style alternating |
| 8 | `ECHO` | Echo decay pattern |
| 9 | `DIRECT` | Directional |
| 10 | `RANDOM` | Random (ring-buffer order) |

- **Depth** (1–10): scales velocity accents and gate modulation
- **Fill** (0–64 bars): auto-deactivate after N bars (0 = off)
- The first bar after activation is skipped (first-cycle exclusion)
- Retriggers come from an 8-note ring buffer of recent incoming notes — play some notes first

### 5.7 Stutter
**Repeats the last note at a clock-synced rate** with velocity decay.

| Control | Action |
|---------|--------|
| **INST** (hold) | Activate Stutter (momentary) |
| **INST** (hold) + encoder press | Cycle: Rate → Vel Drop |
| Encoder (Rate) | Set rate 1–8 (uses roll clock table) |
| Encoder (VDRP) | Set velocity drop per hit (0–40) |

- Rate maps to clock ticks: 1=96, 2=72, 3=48, 4=24, 5=12, 6=8, 7=6, 8=4
- Decays to silence then auto-deactivates

### 5.8 Flam
**Adds a second damped hit** after the main hit. Flam applies to **every** voice,
TRIG-1 included.

| Control | Action |
|---------|--------|
| **TAP** (tap) | Enter per-instrument Flam mode (tap again to exit) |
| **SHIFT** + **TAP** (tap) | Toggle Flam ON/OFF for ALL instruments |
| step pad (in per-inst mode) | Toggle Flam on that instrument |
| **SHIFT** + step pad (in per-inst mode) | Select instrument for parameter editing |
| **Encoder** (instrument selected) | Cycle Delay (5–250 ms) → Vel Drop (0–60) |

- Defaults: 20 ms delay / 16 vel-drop
- Step LED stays lit for the selected instrument while the per-instrument mode is latched

### 5.9 Velocity Ramp
**Adds a fixed offset to incoming note velocities** (note-driven effect).

| Control | Action |
|---------|--------|
| **PTRN** (tap) | Enter per-instrument Velocity Ramp mode (tap again to exit) |
| **SHIFT** + **PTRN** (tap) | Toggle Velocity Ramp ON/OFF for ALL instruments |
| step pad (in per-inst mode) | Toggle Velocity Ramp on that instrument |
| **SHIFT** + step pad (in per-inst mode) | Select instrument for parameter editing |
| **Encoder** (instrument selected) | Set Ramp Amount (0–127) |

- Default 0 (enabling for ALL seeds it to 32); result is clamped to 0–127

### 5.10 Effect LED Mapping
FX buttons show status on the config/menu LED shift registers. The six
per-instrument effects (config register) use three states; the clock effects
(menu register) are unchanged:

| Button | Effect | LED | Behavior |
|--------|--------|-----|----------|
| NUM | Echo | config bit 0 | **solid** while held / enabled for ALL / per-inst mode latched · **dim** while armed on some instruments only (after exiting per-inst mode) · off otherwise |
| TRK | Probability | config bit 5 | same |
| BACK | Humanize | config bit 6 | same |
| FWD | Division | config bit 7 | same |
| PTRN | VelRamp | config bit 9 | same |
| TAP | Flam | config bit 10 | same |
| INST | Stutter | menu bit 2 | solid while active/held |
| SHUF | Scatter | menu bit 4 | solid while active/held, blinking while latched |
| LAST STEP | Roll | menu bit 5 | solid while held |

The **dim** state (fast blink, reads as half-lit) is the same one the `MUTE`
button shows outside mute mode while any instrument is muted: the effect is
still armed on those instruments after you left its per-instrument mode.

---

## 6. Pattern & Track Operations in Expander Mode

> **Not available.** This **expander-only firmware build** does not include pattern or track editing. There is no panel UI for browsing, copying, pasting, naming, or saving patterns/tracks. The EEPROM holds only the global **setup page** and the **8 FX patch slots** (`DIR` / `SHIFT`+`DIR`, see §4). Pattern and track data live only on the external device that sends MIDI notes/clock to the NAVA.

> The MIDI FX section (§5) covers all real-time effects available on the panel.

---

## 7. Configuration & Settings

### Config Pages (`SHIFT` + `TEMPO` to cycle)
Eleven pages, in order. Encoder edits the field under the cursor (upper-case label on
line 0); **encoder press** moves to the next field. `SHIFT`+`TEMPO` again advances to
the next page; past page 11 the menu closes. `PLAY` exits the menu (and every other
panel mode) straight to the idle screen (`STOP` never exits — it is TRIG-1's
instrument button).

#### Page 1 — Behaviour (`sTr mut cym`)
| Field | Values | Description |
|-------|--------|-------------|
| `sTr` | `ON` / `OFF` | Single-trigger step edit (no weak/strong) |
| `mut` | `ON` / `OFF` | Tap plays through mute |
| `cym` | `ON` / `OFF` | Weak/strong on Crash & Ride (default OFF) |

(The 4th column is intentionally blank — it held the retired clock→TRIG-1 rate.)

#### Page 2 — Hi-Hats (`hhP mte oh idl`)
| Field | Values | Description |
|-------|--------|-------------|
| `hhP` | `OH` / `CH` | Which hat wins a shared step (open/closed) |
| `mte` | `C/O` / `C\|O` | Mute pairing: together / separate |
| `oh ` | `2nd` / `BTH` | Open hat pad: 2nd pad alone / both together |
| `idl` | `ON` / `OFF` | Idle screen content after 1.5 s idle: `ON` = pixel galaxy, `OFF` = the `NERVOUS RECORDED` / `VOLTAGE` placard (same takeover timing) |

#### Page 3 — Sync & MIDI (`syn bpm mTX mRX`)
| Field | Values | Description |
|-------|--------|-------------|
| `syn` | `EXP` | Display-only — this build is always expander |
| `bpm` | 30–250 | Stored default tempo (default 120). The expander follows the incoming MIDI clock; there is no internal tempo |
| `mTX` | 1–16 / `OFF` | MIDI transmit channel for FX-processed notes |
| `mRX` | 1–16 / `OFF` | MIDI receive channel (`OFF` = notes off, SysEx still on) |

> **`OFF` (17) means notes off, SysEx on** — it does not disable SysEx, which bypasses the channel filter.

#### Pages 4–9 — Per-Effect Global Parameters
Each page edits one effect's global parameter and writes the same value to **all 16
per-instrument entries** of that effect; the change is live immediately.

| Page | Effect | Fields |
|------|--------|--------|
| 4 | Probability | `prob` 0–100 % |
| 5 | Humanize | `vjit` 0–40 / `tjit` 0–50 ms |
| 6 | Echo | `reps` 0–8 / `gap` 0–200 ms / `vdrp` 0–40 |
| 7 | Division | `every` 1–16 |
| 8 | Velocity Ramp | `amt` 0–127 |
| 9 | Flam | `dly` 5–250 ms / `vdrp` 0–60 |

#### Page 10 — SysEx Dump
`ENTER` **held** sends the 64-byte setup page as a SysEx dump (see §8).

#### Page 11 — Firmware (read-only)
Line 0: `FW_VERSION` + commit date · line 1: `build <FW_BUILD>` plus where the
running setup came from (EEPROM OK / blank / I/O error). The encoder does nothing.

### Saving Settings
- Settings change **live immediately** on every page
- `ENTER` on any config page writes the setup page to EEPROM immediately (this
  build has no internal transport to wait for); the display confirms
  `SETUP SAVED` / `SAVE FAILED`

---

## 8. SysEx Backup & Restore

Wire format: `F0 7D 4E <cmd> [payload] F7` — `0x7D` is the MIDI non-commercial
manufacturer ID, `0x4E` ('N') the device. Pages are 8-bit→7-bit packed: 64 raw
bytes → 74 payload bytes.

| Command | Direction | Meaning |
|---------|-----------|---------|
| `0x01` | in | dump request — device answers with the setup page + end marker |
| `0x03` | in | identity request — device answers `0x13` + firmware version string |
| `0x11` `00 00` + 74 bytes | both | the 64-byte setup page (two zero address words + packed page) |
| `0x13` | out | identity reply |
| `0x7F` | out | end-of-dump marker |

### Dump
From the panel: config **page 10**, hold `ENTER`.
From a host:
```bash
python3 tools/sysex_librarian.py request req.syx   # F0 7D 4E 01 F7
amidi -p hw:1,0,0 -s req.syx
amidi -p hw:1,0,0 -d -t 60 > setup_backup.syx       # capture the reply
```

### Restore
- **No panel action needed** — incoming SysEx is handled in any mode; SysEx bypasses the RX channel filter
- Applied **immediately** as it arrives: the page is written to EEPROM (address 122944), the running unit is reconfigured (including the RX channel), and the display shows `SETUP RESTORED`

```bash
python3 tools/sysex_librarian.py send setup_backup.syx --port 1
# or on Linux:
amidi -p hw:1,0,0 -s setup_backup.syx
```

### Python Librarian
```bash
python3 tools/sysex_librarian.py --help   # verbs: hex2syx syx2bin request v1tov2 ports send
```
The librarian parses the EEPROM/SysEx constants out of `src/nava/types.h` and
`SysExHandler.h` at startup and hard-fails if they move.

---

## 9. MIDI Implementation

### MIDI Note Map (RX Channel)
| Note | Note Name | Voice |
|------|-----------|-------|
| 34 | — | RM (rim shot) |
| 35, 36 | C1, C2 | BD (bass drum) |
| 38, 40 | D2, E2 | SD (snare) |
| 39 | D#2 | HC (hand clap) |
| 41 | F2 | LT (low tom) |
| 42 | F#2 | CH (closed hat) |
| 45, 47, 48 | A2, B2, C3 | MT (mid tom) |
| 46 | A#2 | OH (open hat) |
| 49 | C#3 | CRASH |
| 50 | D3 | HT (high tom) |
| 51 | D#3 | RIDE |
| 60 | C4 | **TRIG-1** (`TRIG1_NOTE` → the `TRIG_OUT` voice: ~2 ms pulse on the TRIG-1 output) |

> Mostly General MIDI drum map. Exceptions: GM side stick=37 (NAVA uses 34 for rim), GM bongo=60 (NAVA uses 60 for TRIG-1).

- Note-on velocity 0 = note-off (per spec)
- Notes are only processed in expander mode — the only mode this build has
- The single shared `InstForNote` table (`src/nava/pitch.h`) drives note handlers and the FX chain

### MIDI Out (TX Channel)
- Every incoming note (after the FX chain) is re-sent on the TX channel with its FX-transformed velocity/timing, plus the effect-generated repeats (echo, flam, roll, scatter, stutter)
- `mTX = OFF` (17) suppresses notes but not SysEx
- **Clock is not forwarded** — the clock-domain FX follow the incoming 24 PPQN clock directly

### Program Change
> Not supported — no patterns are stored on this build. Incoming program change messages are ignored.

### Clock Behavior
- The incoming MIDI clock (24 PPQN) advances a free-running phase counter; roll, scatter and stutter all derive their hit grid from it (`pulse % divider == 0`), so they stay locked to the clock and to each other

---

## 10. Boot Sequence

There are **no boot-time key combinations** on this build. Power-on:

1. I/O, timers and trigger gate initialised (Timer2 gate clock + Timer1 blink ISR started first)
2. Setup page loaded from EEPROM (address 122944); a blank/corrupt page falls back to built-in defaults (the FW page, 11, shows the setup source)
3. Expander mode forced (`sync = EXPANDER`)
4. MIDI library started on the RX channel; SysEx + note + clock callbacks wired
5. Boot animation (`NAVA EXPANDER` + progress bar), then the idle screen immediately (galaxy, or the placard when `idl` = OFF)

---

## 11. Troubleshooting & FAQ

### No Sound from MIDI Keyboard
- **Cause**: wrong RX channel or no notes arriving
- **Fix**: Page 3 → `mRX` must match your keyboard's channel (default 1); `syn` is always `EXP` on this build
- Note-on velocity 0 is treated as note-off

### Notes Don't Play / Wrong Voices
- Check RX channel (Page 3 → `mRX`)
- Verify note numbers match table in [§9](#9-midi-implementation)
- Note-on velocity 0 is treated as note-off

### FX Not Working
- Per-instrument effects (TRK/BACK/NUM/FWD/PTRN/TAP): `SHIFT`+button tap toggles the effect ON/OFF for ALL instruments; plain tap enters its per-instrument mode (arm instruments with step pads, tap again to exit — the button LED dims while instruments stay armed)
- Check MIDI channel routing (TX channel for output, Page 3 → `mTX`)
- Scatter (`SHUF` hold) and Stutter (`INST` hold) are momentary — must hold the button; `SHIFT`+`SHUF` latches Scatter

### Scatter Not Retriggering
- Scatter uses ring buffer of **recent incoming notes** — play some notes first
- Check scatter mask (SHUF hold + step pads to include instruments)
- Depth must be ≥1, Fill Bars = 0 for continuous

### Roll Not Firing
- Arm with `LAST STEP` + step pad — any instrument can roll, including TRIG-1 via `STOP`
- Check the roll rate is not `OFF`
- Roll is clock-domain: it needs an incoming MIDI clock (24 PPQN) running

### Pattern Changes Not Saving
> N/A — no patterns stored on this build.

### SysEx Restore Fails / Bank Corrupt
- Send Identity Request (`F0 7D 4E 03 F7`) first to verify format match
- Ensure no other MIDI traffic during transfer
- Power cycle after restore

### Display Shows `BAD RECORD FOUND` at Boot
> N/A — no patterns stored on this build.

### Encoder Does Nothing
- Outside the config menu, patch mode and an FX gesture the encoder is intentionally idle — it belongs to whichever of those is active
- Page 11 (FW) is read-only by design
- With **two or more** effects active and no gesture, the encoder is idle too (the display falls to the neutral/idle state in that situation)

### Mute/Solo Behavior (`MUTE` toggles mute mode)
- Pad = toggle that instrument's mute (`mte` on page 2 pairs CH/OH)
- `SHIFT` + pad = solo that instrument (solos it, mutes all others); with a solo active, pressing the soloed instrument's pad clears the solo, any other pad toggles its mute
- Encoder **release** = clear ALL mutes AND all solos (`ALL CLEARED`)
- `STOP` = TRIG-1's button: toggles its mute in mute mode, triggers it and toggles its gate in gate mode, its mask in a per-instrument FX mode
- The MUTE button LED **dims** (fast blink) while mutes are latched outside mute mode

### Gate Mode (`BANK` toggles it)
- Line 1 shows `GATE`; a pad press **triggers** that instrument immediately (velocity 127 — the full note path of an incoming MIDI note: the FX chain applies, ~2 ms local trigger pulse, and note-on + note-off are echoed on MIDI TX so the slave unit fires too) **and** toggles its gate (a gated-off voice is silenced until released; the gate LEDs never latch — a pad LED lights only while the pad is held, off on release). `STOP` triggers TRIG-1 the same way (LED lit while held) and toggles its gate

### Hi-Hat Open/Closed
- CH and OH are one physical voice (HH) with a decay select; `hhP` (page 2) decides which sounds when both are hit on the same note
- `mte` (page 2) decides whether the two mute together; `oh ` decides which pad names OH

---

## Appendix: Key Reference

See [SHORTCUTS.md](SHORTCUTS.md) for complete key combination reference organized by key.

---

*NavaSuperExpander v1.1.0 — unofficial community firmware for the e-licktronic NAVA 909, derived from the official v1.028beta codebase (not affiliated with e-licktronic). If something in this manual disagrees with the machine, it's a bug — please report it.*