# Monsoon-LNX: design (as built, 2026-12-19)

This is a rebuild of the Jak Plugg Monsoon firmware, a 12HP Clouds variant, as a **stereo synth voice** with
32 selectable voices (10 Monsoon voices and the 22 Plaits engines), each with its full parameter set in a
VOICE layer. The voice has a two-point AD envelope with curves, filter, a three-octave sub, five-colour
stereo noise and glide, mixes in the
two audio inputs, sends into one granular effect (the CLOUD, true to the module's Clouds heritage), and keeps
presets the way MicroBraids-LNX does.

Status: the 2026-12-18 build was tried on hardware (the CLOUD and the shift layers confirmed working). The
2026-12-19 build adds the VOICE layer, the Plaits voices, the new SUB and NOISE: it links (356 KB) and
every voice passes the host tests; not yet tried on hardware. The user manual is
[Monsoon-LNX_manual.pdf](Monsoon-LNX_manual.pdf) (source: `docs/manual/`, `python tools/make_manual.py`).
Building and installing are in section 5.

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
   VOICE (stereo, 32) -> DC block -+
   SUB (sines -1/-2/-3) ---+--> DRIVE --> FILTER (L/R) --> VCA (L/R) --+--> OUT L/R
   NOISE (stereo, 5 col.) -+      ^ cutoff + env*depth   ^ amp env     |
   IN L / IN R (fixed gain) ----+                                           +--> CLOUD send (SIZE) ---+--> OUT L/R
                                                                                 MOOD (TEXTURE)
```

- The voice is stereo. Plinky renders true L/R pairs. Mono voices get width from detune or from a short
  Haas/spread stage (one knob in a shift layer).
- **Audio inputs:** IN L goes into the left channel and IN R into the right, **into the filter, pre-VCA**, like a
  synth's external input. The voice then gates, filters and envelopes the inputs. A preset switch can route
  them **post-VCA** (always heard, for example a drum bus through the cloud). With the input gain
  fixed, the level is a preset value (INPUT, in the DISP layer).
- **Send:** one granular send, the CLOUD (section 2.1). Dry always passes and the return is added, the same model
  as FX-AID-LNX's send mode.
- **End of the chain:** a soft limiter (Model:Samples / Tracker CE style), because voice + inputs + two
  returns can exceed full scale.

### 2.1 The CLOUD (granular send)

The delay and reverb sends were replaced by one granular effect, designed from three research reports in
`docs/research/` (the Clouds/Parasites engine, Beads, and a survey of granular products). Code:
`monsoon/dsp/cloud.h`, `monsoon/dsp/cloud_reverb.h`.

- **Buffer:** 1 s mono, 16 bit, 48 kHz (96 KB). It records the send plus the feedback. Mono buffer, stereo
  grains: every grain gets its own equal-power pan, which is where the width comes from.
- **Grains:** up to 16. Each is born with its own position, length, pitch, direction, pan and window, and
  keeps them (sweeping a control only shapes new grains, so nothing zips or jumps).
  - Read with 4-point Hermite interpolation; grains pitched up get a one-pole anti-alias filter.
  - Window: smoothstep attack and release with a minimum of 1 ms in and 8 ms out (from Beads), so no setting
    clicks. The attack share goes from pluck-like through a bell to a reversed swell.
  - Onsets are jittered (from a clock to nearly random) and positions scattered around a slowly drifting
    centre: no Clouds buzz.
  - Pitch: an interval picked per grain from -24, -12, -5, 0, +3, +4, +7, +12, +19, +24 semitones with odds
    set by MOOD, plus a few cents of detune. The grains replay the voice, so the intervals follow the notes.
  - Gain normalised by 1/sqrt(overlap). Grains never cross the write head: the start position is trimmed so
    a grain's whole life stays behind the head, and a once-per-block look-ahead fades it out if a freeze
    changes the head's motion under it.
- **Feedback:** the grains back into the buffer through a 150 Hz high-pass, a low-pass and a soft clip.
  Octave grains fed back stack into shimmer. The feedback opens a little while sound is sustained (pads bloom).
- **Freeze:** feedback fader at the top. The writing fades out over 20 ms, then the head stops; the frozen
  second keeps playing as grains. Tested toggling every 0.45 s with no discontinuities.
- **Tail:** the Clouds reverb rebuilt for this (`cloud_reverb.h`): all delays 1.85x longer (a bigger hall than
  Clouds had at 32 kHz), 16-bit lines with 6 dB of headroom and rounding (Clouds: 12 bit, truncated, which
  makes quiet tails gritty), 64 KB, all of the CCM.
- **Level:** every mood has a loudness trim; a peak limiter (fast down, slow up) and a soft clip on the return
  let feedback and shimmer bloom without jumping out.
- **Reacting to the playing:** a note-on fires a burst of 1–6 short grains from the newest sound (the echo of
  the attack, more at the brighter moods). Sustained sound raises the grain density (it falls to 35 % in
  silence, so the tail thins instead of stopping). Plucky playing nudges MOOD slightly toward the bright end,
  sustained playing slightly toward the dark end, so one setting answers a pluck and a pad differently.

**MOOD** (TEXTURE fader, with the TEXTURE CV added) walks through eight characters. Every parameter blends
between neighbouring anchors (smoothstep, logarithmic for times, rates and tone), so the whole range is
continuous.

| MOOD | Character | Grains | Pitch odds | Feedback / tail |
|---|---|---|---|---|
| 0 | **Dark**: ominous, the octave below | 420 ms, 6/s | 0 and -12, some -24 | 0.70 / long, 1.8 kHz |
| 1/7 | **Melancholic**: a minor third creeps in | 260 ms, 10/s | 0, -12, +3, +7 | 0.62 / 3 kHz |
| 2/7 | **Warm**: tape-like wow, close to the note | 170 ms, 14/s | 0, -12, +7, +12 | 0.52 / 4 kHz |
| 3/7 | **Wash**: the wide-open scatter (default) | 360 ms, 18/s, spread over the whole second | 0, +7, +12, -12 | 0.68 / big hall |
| 4/7 | **Airy**: lighter, major third and octaves | 130 ms, 24/s | 0, +12, +7, +4, +19 | 0.58 / 7 kHz |
| 5/7 | **Euphoric**: shimmer | 95 ms, 30/s | +12, 0, +7, +19 | 0.72 / 9 kHz |
| 6/7 | **Sparkling**: short, bright, restless | 42 ms, 50/s, 30 % reversed | +12, +7, 0, -5, +24 | 0.45 / 10 kHz |
| 1 | **Chaotic**: tiny grains anywhere, half reversed | 14 ms, 80/s | anything | 0.40 / 12 kHz |

The FREEZE layer moves the four most useful dimensions around what MOOD sets (3.3): SIZE and DENSITY (x/÷ 4),
FEEDBACK (the top freezes) and SCATTER (spray, width and onset randomness together).

**Measured** (`test/cloud/render_cloud.cc`, 32 scenarios with real voices; the renders are in `build/cloud/`):
wet levels within about 3 dB across the moods on a pad; brightness rising with MOOD (spectral centroid
549 Hz → 1 kHz on a pad); stereo correlation 0.1–0.35 (wide); no discontinuities in any loud passage except the
sparkling and chaotic moods, whose sharp edges are the grains' content.

### RAM and CPU (as built)

| Item | Size |
|---|---|
| Firmware (flash) | 356 KB of the 992 KB application area (Plaits ~229 KB, Plinky wavetables 35 KB) |
| Cloud buffer, 1 s mono, 16 bit | 96 KB SRAM |
| Cloud reverb, 32K x 16 bit | 64 KB, all of the CCM |
| Voice arena (one voice at a time, Plaits buffer included) | 16.9 KB SRAM |
| Everything else (engine, settings, UI) | about 7 KB SRAM; 11.4 KB left; worst-case stack 3.1 KB |

- **Sample rate:** 48 kHz. Codec blocks of 24 frames, cut into two sub-blocks of 12, so the envelope code from
  MicroBraids-LNX runs at exactly 4 kHz as it was written for.
- **CPU:** the grain loop is about 50 instructions per grain and sample (estimated 60 cycles on the M4 with
  `-ffp-contract=off`, which the makefile sets: a fused multiply-add costs 3 cycles there, a multiply and an
  add 2). 16 grains would be about 27 % of the CPU; the moods average 2–10 grains.
- **CPU guard (always on):** the audio interrupt is timed every block. Above 85 % of the time budget the cloud
  loses a grain every 25 ms (down to 4); below 65 % it gets one back every 0.5 s. A dense wash under a heavy
  voice thins slightly instead of breaking up.
- **Profile build** (5): shows the real load on LED 4.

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
| Fader SIZE | **CLOUD send**: how much of the voice goes into the granular cloud | SIZE jack, added to the fader |
| Fader TEXTURE | **MOOD**: the cloud's whole character, dark → chaotic (2.1) | TEXTURE jack, added to the fader |
| WET (small) | **SUB**: sines 1, 2, 3 octaves down, phase locked from one phase. 0–¼ fades in −1, ¼–½ crossfades −1→−2, ½–¾ −2→−3 (equal power), ¾–⅞ adds −2 back, ⅞–1 adds −1 back (stack trimmed to ~one sine's loudness) | – (its jack carries resonance) |
| STER (small) | **NOISE** (`monsoon/dsp/noise.h`): 0–½ fades white in (squared); ½–1 crossfades WHITE → PINK → BROWN → DUST → TONAL (band-pass at the note, Q 10) at even loudness; L/R independent generators | STER jack, summed |
| FBK (small) | **GLIDE** time | FBK jack, summed |
| RVB (small) | **ENV DEPTH**, bipolar: centre = 0, right opens (+6 oct), left closes (the "anti" filter envelope) | RVB jack, summed |
| TRIG jack | trigger: starts the envelope | – |
| FREEZE jack | **HOLD**: while high the envelope holds in its decay (AD becomes AHD, the gate sets the length); a shape freezes where it is | – |
| V/OCT | pitch, semitone-snapped, 0 V = C3, plus transpose and glide | – |

On a unit **without** the IN LEVEL mod, resonance is FREEZE + TUNE (calibration detects the mod, 3.6).

### 3.2 Hold DISP: envelope character and voice

| Control | Function |
|---|---|
| TUNE | cloud **JITTER**: grain-onset randomness around MOOD's (after SCATTER): 0 = a clock, 0.5 = as MOOD says, 1 = fully random (`P_CLOUD_JITTER`) |
| Fader POSITION | **attack curve**: log ↔ linear ↔ exponential |
| Fader DENSITY | **decay curve** |
| Fader SIZE | **punch**: the transient boost of the MicroBraids-LNX AD |
| Fader TEXTURE | **ASYM amount** of the AMOD mode (0 = plain envelope). The mode (LAG, SPLT, WOBL, SLOW, FLUT, FOLD, STEP, INVR, BALL, MicroBraids-LNX `asym.h`) is picked with FREEZE + tap SAVE (3.5) |
| WET | voice **TIMBRE** |
| STER | voice **COLOR** |
| FBK | stereo **width** (M/S, 0–200 %) |
| RVB | **drive** into the filter |

### 3.3 Hold FREEZE: filter, cloud and inputs

| Control | Function |
|---|---|
| TUNE | **transpose**, ±24 semitones (resonance instead on an unmodded unit) |
| Fader POSITION | cloud **grain SIZE**, x/÷ 4 around MOOD's (centre = as MOOD says) |
| Fader DENSITY | cloud **DENSITY**, x/÷ 4 around MOOD's |
| Fader SIZE | cloud **FEEDBACK** around MOOD's; **at the top: FREEZE** (LED 3 turns red) |
| Fader TEXTURE | cloud **SCATTER**: spray, width and randomness, from tight (bottom) to everywhere (top) |
| WET | **filter type**: LP24 (ladder) / LP12 / BP / HP (SVF) / LPG (Plinky low-pass gate) |
| STER | **envelope → VCA depth** (0 = drone) |
| FBK | **input level** (IN L / IN R) |
| RVB | **input routing**: pre-filter (enveloped) ↔ post-VCA (always heard) |

### 3.3b Hold SAVE: the VOICE layer

| Control | Function |
|---|---|
| WET / STER | voice TIMBRE / COLOR (the same as DISP + WET / STER) |
| TUNE, POSITION, DENSITY, SIZE, TEXTURE, FBK, RVB | the voice's extra parameters x0..x6 (`P_VOICE_X0..6`); per-voice meaning in section 4 and in each voice header |

The layer engages when a control moves while SAVE is held (before the 1 s SAVE long press). Selecting a
different voice loads that voice's defaults (`GetVoiceDefaults`); the LED bar is red.

### 3.4 Buttons: voice, presets, envelope

| Action | Result |
|---|---|
| **Tap DISP / SAVE** | **voice select**: previous / next voice. The LEDs show the candidate; the sound does not change yet. **FREEZE = OK.** Leaves after 8 s without a tap. |
| **Hold DISP 1 s** | **LOAD**: DISP / SAVE taps step through the 16 slots (used slots blink slowly, empty ones flicker). **FREEZE = OK** loads the slot. Hold DISP again to leave. |
| **Hold SAVE 1 s** | **SAVE**: the same navigation, the LEDs blink fast. **FREEZE = OK** writes the slot (red flash). Hold SAVE again to leave. |
| **Hold FREEZE + tap DISP** | **next envelope**: AD + the 15 MicroBraids-LNX shapes (PUNCH, STACK, CLAP, BOUNCE, GHOST, BLOOM, GATE, BELL, HUMP, SWELL, STAIRS, VIBE, LOOP, RANDOM, GLITCH), wrapping. Applied at once; FREEZE's release saves. |
| **Hold FREEZE + tap SAVE** | **next AMOD mode** (9, wrapping; `P_AMOD` set to the zone centre). Applied at once; FREEZE LED blinks fast. |
| **Hold FREEZE 0.6 s** | shows the current envelope |
| **Tap FREEZE** (nothing open) | manual trigger |
| **Hold DISP + SAVE 2 s** | calibration (3.6) |

A preset holds every parameter of the three layers, the voice and the envelope. 16 slots plus the current
patch live in the settings flash sector; the current patch is saved about a second after a change. After a
load, the PLAY controls are parked and pick up (3 above).

### 3.5 LEDs

| Situation | Display |
|---|---|
| PLAY | LED 1 = amp envelope, LED 2 = filter envelope, LED 3 = cloud return (red while frozen), LED 4 = output (red = limiter working) |
| A layer value being edited | a bar over the 4 LEDs: green for DISP, yellow for FREEZE (FREEZE LED on) |
| Voice / slot / envelope / AMOD select | the index: LED = index mod 4, colour = bank: green 1–4, yellow 5–8, red 9–12, red/green alternating 13–16; voices 17–32 the same, blinking |
| Confirmation | all LEDs flash green (load, voice, envelope) or red (save) |
| FREEZE LED | follows the amp envelope; steady in envelope select, blinking fast in AMOD select and SAVE |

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

Each voice also takes seven extras x0..x6 in the VOICE layer (3.3b): reinstated parameters of the originals
(ring mod, line 2, sweeps, arpeggio, square subs, BOW, vibrato, FM envelope ...) plus DRIFT / LFO / phase reset
where natural. With the defaults every voice renders as before (bit-identical or within 4e-7), except MOOG
hard sync, whose slave edges are now band-limited (a fix: aliasing -22..-33 dB -> -45..-60 dB). The full
tables are in the voice headers and the manual.

**Plaits (voices 11–32):** the 22 engines of Plaits 1.2 (`plaits/`, © Emilie Gillet, MIT; see NOTICE.md),
wrapped by `monsoon/dsp/voices/plaits_voice.*`: TIMBRE, COLOR = MORPH, x0 HARMONICS, x1/x2/x3 the internal
envelope's FM / TIMBRE / MORPH amounts (bipolar), x4 its decay, x5 OUT↔AUX (centre = stereo), x6 accent. No
Plaits LPG (Monsoon's filter and VCA follow). Six-op: HARMONICS walks all 96 built-in patches.

**RAM:** all voices share one arena (`bank.cc`, 16.9 KB): selecting a voice constructs it there, so only one
voice exists. Plaits' 16 KB engine buffer lives in it.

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
  monsoon/dsp/engine.cc monsoon/dsp/voices/bank.cc monsoon/dsp/voices/plaits_voice.cc plaits/plaits_resources.cc
  plaits/dsp/*/*.cc stmlib/dsp/units.cc stmlib/utils/random.cc`, writes one WAV per voice and the SUB / NOISE
  sweeps to `build/test/`. Per-voice tests: `test/voices/test_{va,pack1,pack2,plinky,plaits}.cc` (build lines in
  their headers).
- **CPU (estimates):** the Plaits engines cost 7–22 % of the 168 MHz budget at stock settings, 9–29 % worst,
  ADDITIVE up to ~41 % (low note, TIMBRE and HARMONICS at 0); the cloud's CPU guard trims grains under load.
  Selecting SPEECH runs its LPC init in the audio interrupt (may click once). Check with the profile build.

## 6. Decisions

1. Resonance: **IN LEVEL modded** to resonance, input gain fixed ([MOD_IN_LEVEL.md](MOD_IN_LEVEL.md));
   FREEZE + TUNE on unmodded units.
2. FREEZE jack: **HOLD** (gate length).
3. WET jack: **RESONANCE CV**.
4. Inputs: pre-filter by default, crossfade to post-VCA in the FREEZE layer.
5. Sample rate: **48 kHz**.
6. Voice select, LOAD, SAVE: top buttons navigate, **FREEZE is OK**. Envelope and AMOD: hold FREEZE, tap DISP / SAVE (each steps forward, applied at once).
7. Effects: one granular send, the CLOUD, with MOOD as the one-knob character control (replaced the delay and
   reverb sends, 2026-12-18). Its tail is a cleaner, bigger version of the Clouds reverb.

Still open: confirming the CPU load and the control polarities on a real unit.
