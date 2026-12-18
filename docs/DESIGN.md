# Monsoon-LNX: design proposal (draft 1, 2026-12-18)

This is a rebuild of the Jak Plugg Monsoon firmware, a 12HP Clouds variant, as a **stereo synth voice** with
selectable voices. The voice has a two-point AD envelope with curves, filter, sub, noise and glide, mixes in the
two audio inputs, has a delay and a reverb on sends, and keeps presets the way MicroBraids-LNX does.

Status: proposal. Nothing here is built yet. The baseline (stock Monsoon Parasites) builds with our toolchain;
see the end of this document.

## 1. The hardware: verified facts

The sources are the Monsoon repo (jakplugg/Monsoon: panel key and schematics), the Monsoon firmware
(boourns/eurorack, branch `parasites`, `clouds/drivers/*`) and the Clouds drivers.

| Part | What it is |
|---|---|
| MCU | STM32F405RGT6: Cortex-M4F at 168 MHz, 1 MB flash, 128 KB SRAM + 64 KB CCM (the CCM is not reachable by DMA) |
| Codec | WM8731, stereo in and out. The firmware runs it at 32 kHz, 16 bit. The codec can do 48 kHz. |
| Buttons (3) | **DISP** (top left; Clouds' blend button, `SWITCH_MODE`), **top right** (Clouds' load/save, `SWITCH_WRITE`), **FREEZE** (the big lit button, `SWITCH_FREEZE`) |
| LEDs | 4 bicolour LEDs (red/green, so also yellow) in the top row, driven by a 595 with intensity control. The FREEZE LED is separate. The **fader LEDs are hardware only**: they show the CV at the fader's jack, and the firmware cannot drive them. |
| Large knobs | **TUNE** goes to the ADC (`ADC_PITCH_POTENTIOMETER`). **IN LEVEL is analog**: a dual pot (VR1) in the feedback of the input op-amps (TL072). The firmware **cannot read it**. |
| Faders (4) | POSITION, DENSITY, SIZE, TEXTURE |
| Small knobs (4) | WET, STER, FBK, RVB |
| CV jacks (8) | POSITION, DENSITY, SIZE, TEXTURE (under the faders), WET, STER, FBK, RVB (under the small knobs) |
| Other jacks | V/OCT, TRIG (gate), FREEZE (gate), IN L/R, OUT L/R |

**How knob and CV reach the ADC.** Some are summed in hardware into one ADC channel: POSITION, DENSITY, STER, FBK
and RVB (knob or fader + CV = one value). The others have their own ADC channel for the knob and for the CV:
SIZE, TEXTURE, WET, TUNE and V/OCT. In practice:
- the five summed controls behave as "knob is the offset, CV adds";
- the three with separate CV channels (SIZE, TEXTURE, WET) let the firmware give the CV a different job if a
  layout ever needs it.

### Consequence for the requested layout

The two large knobs are **cutoff (TUNE) and resonance (IN LEVEL)**: **decided 2026-12-18**. IN LEVEL is
analog on the stock board, so it needs a small hardware mod (the full steps are in [MOD_IN_LEVEL.md](MOD_IN_LEVEL.md)):

- **Input gain:** fixed resistors replace both gangs of VR1, the dual 9 mm pot in the input op-amp feedback.
  18 kΩ per channel gives unity gain (stock: 3.3 kΩ + pot, over 22 kΩ in).
- **IN LEVEL:** the pot is rewired as a voltage divider. Its wiper goes to the unused normalling lug (TN) of
  the **WET CV jack**: no CV jack's TN lug is connected on the PCB (schematic check).
- **The WET CV jack becomes RESONANCE CV:** with no cable, the knob sets resonance; a cable overrides the knob.
  SUB keeps the WET knob, without CV.

Why that route:
- The processor has no free ADC pin. PB0/ADC8 is tied to GND on the board, and PC4/PC5 drive the LEDs.
- WET CV is the only CV with its own ADC channel that is not one of the faders. The firmware already reads it
  separately from the WET knob.

Without the mod, the firmware still runs: a setting `RESO = WET CV / FREEZE+TUNE` puts resonance on the
FREEZE layer instead.

## 2. Signal path

```
            V/OCT + transpose + glide
                     |
   VOICE (stereo, selectable) --+
   SUB (sine/square -1 oct) ----+--> DRIVE --> FILTER (L/R) --> VCA (L/R) --+--> OUT L/R
   NOISE (white/pink) ----------+      ^ cutoff + env*depth   ^ amp env     |
   IN L / IN R (fixed gain) ----+                                           +--> DELAY send (SIZE)  --+
                                                                            +--> REVERB send (TEX) ---+--> OUT L/R
```

- The voice is stereo. Plinky renders true L/R pairs. Mono voices get width from detune or from a short
  Haas/spread stage (one knob in a shift layer).
- **Audio inputs:** IN L goes into the left channel and IN R into the right, **into the filter, pre-VCA**, like a
  synth's external input. The voice then gates, filters and envelopes the inputs. A preset switch can route
  them **post-VCA** (always heard, for example a drum bus through the delay and reverb). With the input gain
  fixed, the level is a preset value (INPUT, in the DISP layer).
- **Sends:** delay and reverb are classic sends. Dry always passes and the returns are added, the same model as
  FX-AID-LNX's send mode. Order: delay → reverb, so the reverb can also take the delay return (a preset switch).
- **End of the chain:** a soft limiter (Model:Samples / Tracker CE style), because voice + inputs + two
  returns can exceed full scale.

### RAM and CPU budget (first estimate)

| Item | Size |
|---|---|
| Stock Monsoon (granular buffers) | 195 KB `bss`, i.e. all of SRAM + CCM, almost all of it granular; we drop it |
| Delay, stereo, 16 bit, 0.6 s at 48 kHz | 57.6 KB (at 32 kHz the same RAM gives 0.9 s) |
| Reverb, Clouds FxEngine type (16K x 16 bit), runs on this hardware already | 32 KB |
| Voice state, tables in flash | a few KB (Plinky wavetables are 35 KB of **flash**, not RAM) |
| Total | about 95 KB of the 128 KB SRAM; the state goes in CCM |

- **Sample rate:** I propose **48 kHz** for the voice (cleaner highs, less aliasing). At a 32-sample block that
  leaves about 3,500 cycles per sample. If the profile says no, we fall back to 32 kHz.
- **Profile build:** a build that shows the CPU load on the 4 LEDs (as the MicroBraids-LNX `-profile` builds do
  on the display).
- **Reverb choice:** the Plinky reverb (Tracker CE) runs from SDRAM there. Here it must fit about 32 KB, so the
  first reverb is **Oliverb**, the Parasites reverb already in this tree (`clouds/dsp/fx/oliverb.h`: FxEngine, 16K x 16 bit = 32 KB, proven on this hardware, with pitch-shifted feedback and modulated decay). The stock Clouds reverb (12 bit) is the fallback. A Plinky-style tank goes in once the
  budget is known.

## 3. Controls

### 3.1 Default layer (PLAY), as you described

| Control | Function | CV |
|---|---|---|
| TUNE (large) | **filter cutoff** | (V/OCT keeps the pitch) |
| IN LEVEL (large, modded) | **resonance** | WET jack = RESONANCE CV (a cable overrides the knob) |
| Fader POSITION | **ATTACK**: point 1 of the envelope (time) | POSITION jack, summed |
| Fader DENSITY | **DECAY**: point 2 of the envelope (time) | DENSITY jack, summed |
| Fader SIZE | **DELAY send** | SIZE jack |
| Fader TEXTURE | **REVERB send** | TEXTURE jack |
| WET (small) | **SUB** level | – (its jack carries resonance) |
| STER (small) | **NOISE** level | STER jack, summed |
| FBK (small) | **GLIDE** time | FBK jack, summed |
| RVB (small) | **ENV DEPTH**, bipolar: centre = 0, right = opens, left = closes (inverted, the "anti" filter envelope from MicroBraids-LNX) | RVB jack, summed |
| TRIG jack | gate/trigger: starts the envelope | – |
| FREEZE jack | **HOLD**: while high, the envelope holds at its peak (AD becomes AHD, so a gate controls the length). Alternative: next preset (3.4). | – |
| V/OCT | pitch, semitone-snapped, with the transpose from the preset | – |

### 3.2 Shift layers: hold a button and move a control

Rules:
- **Pickup:** after a shift layer, the panel value only takes over again when the control passes its stored
  value, so nothing jumps. The LED shows "not caught yet".
- **Tap versus hold:** a tap has its own function. A hold of ≥ 250 ms, or moving a control while held, is shift.

**Hold DISP: VOICE and ENVELOPE layer**

| Control | Function |
|---|---|
| TUNE | **voice select** (LEDs show the voice, see 3.3) |
| Fader POSITION | **attack curve**, −64 … +64: log ↔ linear ↔ exponential (the curves of `braids/envelope.h`) |
| Fader DENSITY | **decay curve**, −64 … +64 |
| Fader SIZE | **envelope shape**: the MicroBraids-LNX slots (PNCH, STAK, BNCE, GATE, BELL, LOOP, …). At the bottom: plain AD. |
| Fader TEXTURE | **ASYM / filter-envelope character**: lag, split, inverted ("anti" curve), and so on, the AMOD modes, amount = position |
| WET | voice parameter **TIMBRE** (per voice: shape, detune, PD wave, …) |
| STER | voice parameter **COLOR** |
| FBK | stereo **width / spread** |
| RVB | **drive** (into the filter) |

**Hold FREEZE: FILTER and FX layer.**

| Control | Function |
|---|---|
| TUNE | **transpose**, in semitones, ±24 (resonance here instead on an unmodded unit, setting `RESO`) |
| Fader POSITION | **delay time** (with a clock on TRIG learned: division, as FX-AID-LNX) |
| Fader DENSITY | **delay feedback** |
| Fader SIZE | **reverb size/decay** |
| Fader TEXTURE | **reverb tone**: low cut (Plinky/Tracker style high-pass on the input) ↔ damping |
| WET | **filter type**: LP24 / LP12 / BP / HP (the MicroBraids-LNX SVF + ladder) |
| STER | **env → VCA depth** (0 = drone; the inputs pass ungated) |
| FBK | **input level** (the input gain is fixed in hardware now) |
| RVB | **input routing**: pre-filter … post-VCA (crossfade) |

**FREEZE tap:** a manual trigger, for playing without a gate (the FREEZE LED flashes with the envelope).

### 3.3 LED language (4 bicolour LEDs + the FREEZE LED)

| Situation | Display |
|---|---|
| PLAY | LED 1 = amp envelope, LED 2 = filter envelope (green opening, red closing), LED 3 = delay return, LED 4 = output (red = limiter working) |
| Voice select (DISP + TUNE) | the voice index: LED 1–4 green = voices 1–4, red = 5–8, yellow = 9–12 |
| A shift value | a bar over the 4 LEDs; bipolar values grow from the middle (green +, red −) |
| Pickup pending | the LED of that control blinks slowly |
| FREEZE LED | follows the amp envelope; steady while the FREEZE layer is held |

### 3.4 Presets (adopted from MicroBraids-LNX)

A preset holds the voice, all shift-layer values, transpose, routing, filter type, envelope shape and curves,
and also a snapshot of the panel (cutoff, A/D, sends, sub, noise, glide, depth). There are 16 slots in the
Clouds settings flash sector, kept through firmware updates.

- **Top-right button, tap: LOAD.**
  - TUNE scrolls the slots 1–16: LED position = slot within a bank of 4, colour = bank (green 1–4,
    red 5–8, yellow 9–12, green blinking 13–16).
  - FREEZE loads the slot; another tap of the top-right button leaves.
  - While LOAD is open you hear the current sound, as in MicroBraids-LNX ("turning does not change the
    sound").
- **Top-right button, hold 1 s: SAVE.** The LEDs blink fast, TUNE picks the slot, FREEZE writes it. A used slot
  shows as a steady LED, a free one as a dim one.
- **After a load:** the panel controls are **parked**. The preset's value plays until you move a control, which
  then picks up (3.2). That is the key rule: a preset only means something if the panel does not override it at
  once.
- **Recall from the patch, optional:**
  - **FREEZE jack = NEXT PRESET** in a chain of 4 slots.
  - CV recall as on the MicroBraids FM jack would need a CV with its own ADC channel. The WET jack now carries
    resonance; the remaining candidates are the SIZE or TEXTURE fader CVs (the send CVs would be lost), so
    this is not planned.
  - Recall can use **MORF**, the preset morph glide (the amounts glide, the switches change at once).
- **DISP + top-right held at power-on:** V/OCT calibration, the existing Clouds procedure (kept).

## 4. Voices

The first voices come from code we already have. All are clean-room or MIT; nothing from Elektron firmware
(the Syntakt and Cycles extractions are out).

| # | Voice | Source | Stereo | TIMBRE / COLOR |
|---|---|---|---|---|
| 1 | **PLINKY** | `tracker-ce-lnx-style/core/libs/Audio/PlinkyVoice` (C++, MIT, after mmalex). Saw pairs, pulse, 17 wavetables, sub. | native L/R | shape (saws → pulse → WT) / detune–interval |
| 2 | **MOOG** | `custom-modelsamples/port/synth_va` (ref.py → C++) | spread | osc mix–PWM / osc2 detune–sync |
| 3 | **ACID** | synth_va | spread | saw ↔ square / accent |
| 4 | **UNISON** | synth_va (7 saws) | native | spread / sub |
| 5 | **TRIO** | synth_pack1 | spread | wave morph / interval–sync |
| 6 | **PHASE** | synth_pack1 (CZ-style PD) | spread | PD wave / PD amount |
| 7 | **SUPERSAW** | synth_pack1 (JP-8000 style) | native | detune / mix |
| 8 | **STRINGS** | synth_pack2 | native | registers / brightness |
| 9 | **GIVE** | synth_pack2 | spread | tri ↔ saw–PWM / TZFM |
| 10 | **LOFI** | synth_pack1 (chip) | spread | wave / sweep |

The Model:Samples voices exist as bit-exact Python references (`ref.py`) next to the ColdFire assembly. The port
works from `ref.py` to float C++. The same ref.py serves as the test oracle on the host, as with the
MicroBraids-LNX `test_host/`.

These voices drop their own filter and envelope where they had one: Monsoon's shared filter, envelope and VCA
follow all voices, as the stock filter and amp did in Model:Samples. MOOG and ACID keep their ladder character
by selecting LP24 in the preset.

## 5. Build plan

1. **Hardware probe firmware.**
   - Every ADC channel, the buttons, gates and LEDs, plus a test tone.
   - Confirms the control map on your unit (fader order, pot polarity) and the 48 kHz codec setting.
2. **Core voice.** PLINKY + SUB + NOISE + filter + AD envelope with curves + VCA + glide, at 48 kHz, with a
   profile build.
3. **Sends.** Delay + reverb + limiter, and the audio-input mix.
4. **Presets.** LOAD/SAVE, pickup, MORF, CV recall.
5. **Voices 2–10**, one at a time, each with a host test against its ref.py.

The build uses the existing Clouds makefile with `-Wno-error -Wno-narrowing`. GCC 10.3 rejects two old
constructs. Baseline: text 148,688, data 640, bss 195,280 bytes. Installation is the Clouds audio bootloader
(QPSK WAV); the encoder is `stm_audio_bootloader`, in this repo.

## 6. Open decisions for you

1. ~~Resonance~~: **decided**: IN LEVEL modded to resonance, input gain fixed ([MOD_IN_LEVEL.md](MOD_IN_LEVEL.md)).
2. **FREEZE jack:** HOLD (gate length) or NEXT PRESET?
3. ~~WET jack~~: **decided**: RESONANCE CV, normalled to the IN LEVEL knob.
4. **Inputs default:** pre-filter (enveloped, through the filter) or post-VCA (always heard, sends only)?
5. **Sample rate:** 48 kHz (proposed) or keep 32 kHz?
6. **Voice order:** confirm or reorder the list in section 4.
