# Monsoon-LNX: design (as built, 2026-12-18)

This is a rebuild of the Jak Plugg Monsoon firmware, a 12HP Clouds variant, as a **stereo synth voice** with
selectable voices. The voice has a two-point AD envelope with curves, filter, sub, noise and glide, mixes in the
two audio inputs, has a delay and a reverb on sends, and keeps presets the way MicroBraids-LNX does.

Status: **built, not yet tried on hardware.** The firmware links (112 KB) and every voice renders through the
whole engine in the host test. Building and installing are in section 5.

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

Without the mod, the firmware still runs: calibration (3.6) sees that IN LEVEL does not move the WET CV
channel and puts resonance on FREEZE + TUNE instead.

## 2. Signal path

```
            V/OCT + transpose + glide
                     |
   VOICE (stereo, selectable) --+
   SUB (sine -1 oct) ----+--> DRIVE --> FILTER (L/R) --> VCA (L/R) --+--> OUT L/R
   NOISE (white) ----------+      ^ cutoff + env*depth   ^ amp env     |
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

### RAM and CPU (as built)

| Item | Size |
|---|---|
| Firmware (flash) | 112 KB of the 992 KB application area; the Plinky wavetables are 35 KB of it |
| Delay, stereo ping-pong, 16 bit, 0.5 s at 48 kHz | 94 KB SRAM |
| Reverb, Clouds FxEngine, 16K x 16 bit | 32 KB in CCM |
| Everything else (voices, filter, envelopes, UI) | about 10 KB SRAM |

- **Sample rate:** 48 kHz. Codec blocks of 24 frames, cut into two sub-blocks of 12, so the envelope code from
  MicroBraids-LNX runs at exactly 4 kHz as it was written for.
- **Reverb:** the **Clouds reverb** (FxEngine, 4 allpass diffusers + 2 delay loops). Oliverb (Parasites) was
  tried first: on the host bench it costs 5.6 µs per block against 1.3 µs for the Clouds reverb, which is too
  much at 48 kHz on top of a voice. A one-pole low cut on the reverb input (REVERB TONE, the Plinky / Tracker
  idea) keeps the tank from booming.
- **CPU:** the whole engine costs 3.3–4.2 µs per block on the host (Supersaw and Strings are the heaviest).
  The real number comes from the **profile build** (below); the estimate is 30–45 % of the M4.

## 3. Controls (as built)

Conventions:
- **PLAY values use pickup.** After a layer, a preset load or a voice change, a PLAY control only takes over
  again once it crosses its stored value (or sits within 2 % of it). Nothing jumps.
- **Shift layers edit relatively.** Hold DISP or FREEZE and move a control: the parameter moves by as much as
  the control moves, from where it was. Only controls moved by more than 3 % edit, so ADC noise on the others
  changes nothing.
- While DISP or FREEZE is held, the PLAY parameters are paused.

### 3.1 PLAY layer

| Control | Function | CV |
|---|---|---|
| TUNE (large) | **filter cutoff**, 20 Hz–16 kHz, key-tracked 50 % | (V/OCT keeps the pitch) |
| IN LEVEL (large, modded) | **resonance** | WET jack = RESONANCE CV (normalled to the knob) |
| Fader POSITION | **ATTACK**: point 1 of the envelope | POSITION jack, summed |
| Fader DENSITY | **DECAY**: point 2 of the envelope (the time scale T for the shapes) | DENSITY jack, summed |
| Fader SIZE | **DELAY send** | SIZE jack, added to the fader |
| Fader TEXTURE | **REVERB send** | TEXTURE jack, added to the fader |
| WET (small) | **SUB** level, sine one octave down | – (its jack carries resonance) |
| STER (small) | **NOISE** level | STER jack, summed |
| FBK (small) | **GLIDE** time | FBK jack, summed |
| RVB (small) | **ENV DEPTH**, bipolar: centre = 0, right opens (+6 oct), left closes (the "anti" filter envelope) | RVB jack, summed |
| TRIG jack | trigger: starts the envelope | – |
| FREEZE jack | **HOLD**: while high the envelope holds in its decay (AD becomes AHD, the gate sets the length); a shape freezes where it is | – |
| V/OCT | pitch, semitone-snapped, 0 V = C3, plus transpose and glide | – |

On a unit **without** the IN LEVEL mod, resonance is FREEZE + TUNE (calibration detects the mod, 3.6).

### 3.2 Hold DISP: envelope character and voice

| Control | Function |
|---|---|
| TUNE | **AMOD mode** of the envelope: LAG, SPLT, WOBL, SLOW, FLUT, FOLD, STEP, INVR, BALL (MicroBraids-LNX `asym.h`) |
| Fader POSITION | **attack curve**: log ↔ linear ↔ exponential |
| Fader DENSITY | **decay curve** |
| Fader SIZE | **punch**: the transient boost of the MicroBraids-LNX AD |
| Fader TEXTURE | **ASYM amount** of the AMOD mode (0 = plain envelope) |
| WET | voice **TIMBRE** |
| STER | voice **COLOR** |
| FBK | stereo **width** (M/S, 0–200 %) |
| RVB | **drive** into the filter |

### 3.3 Hold FREEZE: filter, FX and inputs

| Control | Function |
|---|---|
| TUNE | **transpose**, ±24 semitones (resonance instead on an unmodded unit) |
| Fader POSITION | **delay time**, 20 ms–0.5 s |
| Fader DENSITY | **delay feedback** (ping-pong) |
| Fader SIZE | **reverb size / decay** |
| Fader TEXTURE | **reverb tone**: low cut on the input ↔ damping |
| WET | **filter type**: LP24 (ladder) / LP12 / BP / HP (SVF) / LPG (Plinky low-pass gate) |
| STER | **envelope → VCA depth** (0 = drone) |
| FBK | **input level** (IN L / IN R) |
| RVB | **input routing**: pre-filter (enveloped) ↔ post-VCA (always heard) |

### 3.4 Buttons: voice, presets, envelope

| Action | Result |
|---|---|
| **Tap DISP / SAVE** | **voice select**: previous / next voice. The LEDs show the candidate; the sound does not change yet. **FREEZE = OK.** Leaves after 8 s without a tap. |
| **Hold DISP 1 s** | **LOAD**: DISP / SAVE taps step through the 16 slots (used slots blink slowly, empty ones flicker). **FREEZE = OK** loads the slot. Hold DISP again to leave. |
| **Hold SAVE 1 s** | **SAVE**: the same navigation, the LEDs blink fast. **FREEZE = OK** writes the slot (red flash). Hold SAVE again to leave. |
| **Hold FREEZE + tap DISP / SAVE**, or **hold FREEZE 0.6 s** | **envelope select**: DISP / SAVE step through AD + the 15 MicroBraids-LNX shapes (PUNCH, STACK, CLAP, BOUNCE, GHOST, BLOOM, GATE, BELL, HUMP, SWELL, STAIRS, VIBE, LOOP, RANDOM, GLITCH). **Releasing FREEZE selects.** |
| **Tap FREEZE** (nothing open) | manual trigger |
| **Hold DISP + SAVE 2 s** | calibration (3.6) |

A preset holds every parameter of the three layers, the voice and the envelope. 16 slots plus the current
patch live in the settings flash sector; the current patch is saved about a second after a change. After a
load, the PLAY controls are parked and pick up (3 above).

### 3.5 LEDs

| Situation | Display |
|---|---|
| PLAY | LED 1 = amp envelope, LED 2 = filter envelope, LED 3 = delay return, LED 4 = output (red = limiter working) |
| A layer value being edited | a bar over the 4 LEDs: green for DISP, yellow for FREEZE (FREEZE LED on) |
| Voice / slot / envelope select | the index: LED = index mod 4, colour = bank: green 1–4, yellow 5–8, red 9–12, red/green alternating 13–16 |
| Confirmation | all LEDs flash green (load, voice, envelope) or red (save) |
| FREEZE LED | follows the amp envelope; steady in envelope select, blinking in SAVE |

### 3.6 Calibration (hold DISP + SAVE 2 s)

1. On entry, the SIZE / TEXTURE CV zero is taken: **nothing patched** into those jacks.
2. Turn **IN LEVEL** from end to end; LED 4 turns green once a usable range is seen.
3. Patch **1 V** into V/OCT, tap **FREEZE**.
4. Patch **3 V**, tap **FREEZE**. The scale and offset are stored. If IN LEVEL moved, it becomes the resonance
   knob; otherwise resonance goes to FREEZE + TUNE.

## 4. Voices

All voices are clean-room or MIT; nothing from Elektron firmware. Each passes a host test
(`test/voices/`) and the full-engine render (`test/engine/render_engine.cc`).

| # | Voice | Source | TIMBRE / COLOR |
|---|---|---|---|
| 1 | **PLINKY** | tracker-ce-lnx-style `PlinkyVoice` (MIT, after mmalex): saw pairs, pulse, 17 wavetables | shape / detune–interval |
| 2 | **MOOG** | Model:Samples `synth_va` | osc mix–PWM / osc 2 detune |
| 3 | **ACID** | synth_va | saw ↔ square / accent |
| 4 | **UNISON** | synth_va, 7 saws | spread / sub |
| 5 | **TRIO** | synth_pack1 | wave morph / interval |
| 6 | **PHASE** | synth_pack1, CZ-style phase distortion | PD wave / PD amount |
| 7 | **SUPERSAW** | synth_pack1 | detune / mix |
| 8 | **STRINGS** | synth_pack2 | registers / brightness |
| 9 | **GIVE** | synth_pack2 | tri ↔ saw–PWM / TZFM |
| 10 | **LOFI** | synth_pack1 (chip) | wave / sweep |

The voices drop their own filter and envelope; Monsoon's shared filter, envelope and VCA follow all of them.
Select LP24 for the MOOG / ACID ladder character, LPG for the Plinky one.

## 5. Building and installing

```
make -f monsoon/makefile TOOLCHAIN_PATH=<gcc-arm-none-eabi-10.3>/ PROJECT_CONFIGURATION="-Wno-error -Wno-narrowing" bin
python tools/qpsk_encode.py build/monsoon/monsoon.bin        # -> build/monsoon/monsoon.wav
```

- **Profile build:** add `-DPROFILE_LOAD` to `PROJECT_CONFIGURATION` (and `BUILD_ROOT=build_profile/`). LED 4
  then shows the audio interrupt's peak load over the last second: green < 50 %, yellow < 75 %, red above.
  LED 3 blinks red if a block ever overran.
- **Install:** hold FREEZE while powering up (the Clouds bootloader), play the WAV into IN L at a moderate
  level, wait for the LEDs to stop. `tools/qpsk_encode.py` is a Python 3 port of the bootloader's encoder;
  its output was decoded back to the exact .bin.
- **Host tests:** `g++ -O2 -ffast-math -std=gnu++14 -I. -DTEST test/engine/render_engine.cc
  monsoon/dsp/engine.cc monsoon/dsp/voices/bank.cc stmlib/dsp/units.cc stmlib/utils/random.cc`, writes one WAV
  per voice to `build/test/`.

## 6. Decisions

1. Resonance: **IN LEVEL modded** to resonance, input gain fixed ([MOD_IN_LEVEL.md](MOD_IN_LEVEL.md));
   FREEZE + TUNE on unmodded units.
2. FREEZE jack: **HOLD** (gate length).
3. WET jack: **RESONANCE CV**.
4. Inputs: pre-filter by default, crossfade to post-VCA in the FREEZE layer.
5. Sample rate: **48 kHz**.
6. Voice select, LOAD, SAVE and envelope select: top buttons navigate, **FREEZE is OK** (envelope: on release).
7. Reverb: Clouds reverb + input low cut (Oliverb too heavy at 48 kHz).

Still open: confirming the CPU load and the control polarities on a real unit.
