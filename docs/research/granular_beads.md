# Granular send for Monsoon-LNX: what to take from Mutable Instruments Beads

Source studied: github.com/pichenettes/eurorack (shallow clone, read only, nothing built), folder `beads/`,
plus `clouds/dsp/` for comparison. Clone: `C:\Users\leavi\AppData\Local\Temp\claude\s\312201113818\scratchpad\eurorack_src`.
All `file:line` refs are relative to `beads/dsp/` unless a folder is given. Beads firmware is MIT (Emilie Gillet).
The `stmlib` submodule was not in the clone, so SmoothStep / SoftClip / SLOPE / ONE_POLE / ParameterInterpolator / Svf
bodies are not quoted (the repo already has its own `stmlib/`). Items marked (est.) are my estimates, not measurements.

Key finding: **Beads has no separate "sample" grain engine. Every grain (except the wavetable synth mode) reads from
the live delay line, positioned relative to the write head.** It is a granular *delay* by construction, which is exactly
the shape of a send effect. "Freeze" is the same delay line with writing suspended.

---------------------------------------------------------------------------------------------------

## 1. Grain algorithm (Beads vs Clouds)

### 1.1 Scheduling (trigger_generator.cc:232-313)
DENSITY (0..1) has three zones:
- `density < 0.48`: **deterministic pulse train**, `max_pulse_frequency_ * SemitonesToRatio(-density*192) * fm` (:268), `kMaxGrainFrequency = 130.81 Hz` (:42). 130 Hz (audio-rate, pitched grains) down to ~0.6 Hz. `regularity = 1`.
- `0.48..0.52`: dead zone (silence, or manual-tap tempo with the seed button, :280-310).
- `density > 0.52`: **randomised pulse train**, base `0.5 * max * SemitonesToRatio(-(1-density)*192)` (:275). Each period is scaled by `ratio_ = -1 / LogOneMinusX(0.1 + 0.9*rand)` (:110; LogOneMinusX is a 4-term log series, :73): exponential-like intervals, Poisson-ish. `regularity = 0` (:117).
- Sub-sample timing: on wrap `t = phase/f` (:104) becomes `fractional_sample`; the grain start shifts its read position (delay_grain.h:82 `delay -= fractional_sample * consumption_speed`) and envelope phase (grain_envelope.h:92-96). This kills the grain-rate jitter that buzzes at 100-200 Hz.
- Rate FM: linear + exponential `SemitonesToRatio(expo*60)` (:252), crossfaded by `expo_fm_amount = 20*(|density-0.5| - 0.225)` (processor.cc:121).
- Clouds for contrast (clouds/dsp/granular_sample_player.h:75-117): `overlap^3 * max_num_grains` target count; spawn either probabilistically (`p = target/size_hint`) or deterministically every `size_hint/target` samples, so rate is coupled to grain size. In Beads rate is independent of size.
- External gate path `RenderDivider` (:127-230, divisions `{1,2,3,4,6,8,12,16}` :123, probability gating :135-138, audio-rate tracking :160-166). Not needed; our synth voice triggers.

### 1.2 Grain envelope = SHAPE (grain_envelope.h)
3 stages (attack, sustain, release) plus a "smoothness" crossfade, all computed at grain start:
```
:60  sustain = max(1 - 3*shape, 0)
:61-66  shape = (shape - 1/3)*1.5 ; <0 -> 0 ; if <0.5 -> shape^3 * 4
:67-68  attack = shape ; release = (1-attack)*(1-sustain)
:80-84  attack_dur  = max(dur*attack, min_attack*(1+3*sustain))
        sustain_dur = max(dur*sustain, 2)
        release_dur = max(dur*release, min_release)
:52-53  min_attack = 0.5 ms*sr ; min_release = 10 ms*sr
:89     smoothness = attack<0.5 ? 2*attack : 2 - 2*attack
:119-122 t = attack ? phase : 1-phase ; base = attack ? t : t^4 ; value = base + (SmoothStep(t)-base)*smoothness
```
Comment table (:70-78): shape 0 = square, ~0.33 = decay, 0.5-0.75 = bell (SmoothStep, Hann-like), 1.0 = reverse ramp.
Even the "square" has 0.5-2 ms attack and 10 ms release floor: no setting clicks. Clouds trapezoid slope is `0.5/(shape+0.01)` with no time floor (clouds/dsp/grain.h:75-81, 100-107): a short grain gets a ~20 us edge = click.

### 1.3 Size and reverse (granular_player.h:97-104; delay_granular_player.h:52,63)
```
reverse = size_knob < 1/3
shortness = reverse ? d*3*(2-d*3) : 1 - 1.5*(d-1/3) ; shortness = min(1, 1.025*shortness)
duration = SemitonesToRatio(shortness * -108) * (4 s * sr)     // 4 s down to 4s/512 = 7.8 ms
speed = (reverse ? -1 : 1) * pitch_ratio
```
Knob 0 = 4 s reversed, 1/3 = 7.8 ms (shortest), 1.0 = 4 s forward. Reverse is a knob half, not a probability.

### 1.4 Position / TIME (delay_granular_player.h:57-62)
`delay = time * max_delay + safety`, `safety = 256+1`, `max_delay = delay_line->duration() - 2*safety`. `duration()` (delay_line.h:370) is the audio actually written, so a fresh/trimmed buffer never reads stale memory.

### 1.5 Pitch (randomized_parameter.h:148-150)
`pitch_value() = SemitonesToRatio(value(NULL,0,24,false))`: +-24 st. **No pitch quantiser exists in Beads** (grep: only divider/bank quantisers).
In delay mode `consumption_speed = speed - (frozen ? 0 : 1)` (delay_grain.h:81). Start delay is trimmed so a grain never passes the head (:85-98): `duration = min(duration, MAX_DELAY/|cs|)`, `cs>0: delay = max(delay, duration*cs)`, `cs<0: delay = min(delay, MAX_DELAY + duration*cs)`.

### 1.6 Randomisation / spray (randomized_parameter.h)
Each of time/size/shape/pitch is `RandomizedParameter {base, attenuverter, cv, has_cv}`:
- no CV (:111-126): attenuverter > 0 -> `blend = att`; < 0 -> `blend = min(1, att*rand*-3)` (random depth). `result += random * blend`, with `CenteredUniform()*range` (unclamped, pitch +-24 st) or `rand*range - base` (clamped: full spray covers the whole 0..1 axis uniformly, :124).
- with CV (:127-135): positive = attenuate; negative = CV scales random: `max(cv,0) * -att * PseudoGaussian()` (:45-48).
- `value()` is evaluated **at grain start** (delay_granular_player.h:62-66): random values are latched per grain.
- `RandomWalkModulation` (:57-88): random target each period, SmoothStep interpolated, 0.2 Hz base (processor.h Init granular_processor.h:75), 0.25x / 4x by attenuverter sign; used for the continuous `speed` (multitap path :274-275).

### 1.7 Pan and overlap gain (granular_player.h:116-127)
```
num_active = CountActiveGrains() + 1 ; amplitude = 1/sqrt(num_active)
total_spread = min(1, time.rand + size.rand + shape.rand + pitch.rand + (1 - regularity))
pan_spread = 0.5 * num_active * total_spread
pan = BoundedRandomFloat(pan_spread)   // 0.5 + (u-0.5)*min(spread*v, 1), u,v uniform (randomized_parameter.h:50-54)
```
Width is tied to scatter and overlap: a regular train stays centred; a dense random cloud goes full width. Because of the extra `v` factor most grains sit near the centre; for a deliberately wide wash drop `v` or bias towards the edges.
Pan law (delay_grain.h:103-125) uses the first-order sqrt approximation `pan*(2-pan)`, `(1-pan)*(1+pan)`; for stereo input it is a 2x2 matrix `gain_[dest][src]` (near channel unity, far channel leaks in).
Gain is `1/sqrt(N+1)` **latched at grain start**. Clouds uses a running `rsqrt(N-1)` normaliser smoothed by a one-pole 0.01 plus a window-gain term (clouds granular_sample_player.h:157-171) so the mix pumps as grains die.

### 1.8 Grain count and voice stealing (granular_player.h)
- `DelayGranularPlayer : GranularPlayer<DelayGrain, 32>` = **32 grains** (delay_granular_player.h:39). Clouds 40 mono / 32 stereo (clouds granular_processor.cc:443; x23/16 at low fidelity).
- Stealing: grains sorted by remaining samples; the four at the head get a pre-emptive `FadeOut` (VoiceStealingEnvelope, voice_stealing_envelope.h:53-61). Constants `kInstantCrossfadeTime=5 ms`, `kSimpleSchedulerThreshold=25 ms`, `kPreemptiveCrossfadeTime=100 ms` (:43-45). Arrivals < 25 ms apart use `std::rotate` (cheap); slower use `std::partial_sort` of 4 (:154-193). No grain is cut abruptly; Clouds instead just skips the spawn when none is free (granular_sample_player.h:98), leaving holes.

---------------------------------------------------------------------------------------------------

## 2. Buffer, quality modes, freeze, feedback

### 2.1 Format (delay_line.h:52-154,162-167)
`DelayLine<Resolution, max_delay, channels, bank_size=262144, num_banks=3>`; item formats:
| resolution | stereo | mono |
|---|---|---|
| 16 bit | 2x int16 = 4 B | 1x int16 (L+R summed, `*16384`) = 2 B |
| 12 bit | 2x12 packed = 3 B | two samples bundled in 3 B (bundle_size 2) |
| 8 bit | 2x uint8 mu-law = 2 B | 1 B (Lin2MuLaw / MuLaw2Lin, mu_law.cc) |
Hardware RAM: `delay_buffer_1[512 KB]` + `delay_buffer_2[256 KB]` (beads.cc:54-55) = 768 KB (`kDelayBufferSizeBits = 768*1000*8`, processor.h:51); reverb `uint16_t reverb_buffer[32768]` = 64 KB (beads.cc:56).
Frames = bits / (resolution*2): 16-bit stereo 192 000 frames = **4.0 s @ 48 kHz**; 12-bit stereo 256 000 frames @ 32 kHz = 8 s; 8-bit mu-law stereo 384 000 frames @ 24 kHz = 16 s. Mono line holds `max_delay*2` (granular_processor.h:381-382).
Four extra samples are duplicated past the end (`Store(write_ptr_+max_delay)` :273-275), `Read` still does `% max_delay` (:337). Write pointer runs downwards (:278).

### 2.2 The four "quality" (media) settings (processor.h:58-94; processor.cc:43-49)
| media | bits | rate | feedback LP coef / soft-limit gain | extras |
|---|---|---|---|---|
| DIRTY_TAPE | 8 mu-law | 24 kHz (codec at 24k) | 0.75 / 1.75 | wow&flutter, reverb lp 0.4 |
| CLEAN_TAPE | 12 | 24 kHz (codec 48k, ratio 2 w/ FIR SRC) | 0.9 / 1.3 | reverb lp 0.4 |
| VINTAGE_DIGITAL | 12 | 32 kHz | 0.9 / 1.3 | dry quantised to 12 bit (processor.cc:178-179), reverb lp 0.75 |
| DIGITAL | 16 | 48 kHz | 0.999 / 0 (none) | reverb lp 0.6 |
(`lp_coefficients = {0.75,0.9,0.999}`, `soft_limit_gains = {1.75,1.3,0}` granular_processor.h:289-293.) Darker and more saturating with lower resolution, so feedback degrades like tape.
`WowAndFlutter` (fx/wow_and_flutter.h:73-100): 128-sample modulated delay, `delay = 1 + (105*wow + 17*flutter)*amount` (:92), wow 0.23 Hz, flutter 1.99 Hz, random depth, LP 0.95; dirty tape only.
Rate ratio 2: `SampleRateConverter<SRC_DOWN/UP, ratio, 48>` 48-tap Remez FIR (granular_processor.h:384-385; sample_rate_conversion_filters.h); triggers are re-timed (`DownsampleTriggers` :238-262, fractional sample `(fs+j)/ratio`).

### 2.3 Writing and freeze (delay_line.h:296-323)
- While frozen the loop is not written; input is captured in a 256-frame `freeze_tail_` (:180, :301-306). On un-freeze it is cross-faded back with `SmoothStep(tail_write_ptr/xfade)` (:308-319): no seam click.
- `remaining()` (:372) / `overwrite_reserve()` (processor.h:116-120, 0.15 s fade) tell the UI how much loop is left before overwriting.
- Grain reader policy used: `HEAD_CROSSING_POLICY_STOP` (delay_granular_player.h:72): leaving [0, tail] stops the envelope (delay_grain.h:152-157); near the head the output is multiplied by `SmoothStep(fade_ramp)`, `fade_ramp = |d|/256` (:189-190, 210-212). WRAP / PING_PONG / STUTTER / CROSSFADE exist (:42-48,159-186) but are not used.

### 2.4 Feedback (granular_processor.h:264-375)
```
:287 max_feedback_gain = taps ? 1.5 : 3.0
:301-304 8/12-bit: s = in + prev*fb*(max_fb/soft_gain) ; 16-bit: s = in + prev*fb*fb*max_fb
:306 input_limiter_ (0.95) ; :308-313 (8/12-bit) s*=soft_gain; SoftClip; s = in + fb*(s-in)
:353-362 prev = ONE_POLE(prev, HP40Hz(out), lp_coef)    // taps granular OUTPUT, per channel
```
The loop recirculates the grain output (HP 40 Hz via Svf `set_f_q(40/sr,0.5)` :68-69, then one-pole LP), up to 3x gain, kept stable by the limiter and soft clip placed before the buffer write. Grains reading grains is what produces the evolving swarm.
`Limiter` (limiter.h:52-64): `peak = min(max(|L|,|R|), 40)`, two cascaded SLOPE followers (attack 0.1/0.5, release `decay_`), `gain = peak_lp<=max ? 1 : max/peak_lp`. Soft, slow, not brickwall.

---------------------------------------------------------------------------------------------------

## 3. Why Beads sounds smoother than Clouds

1. Envelope time floor (0.5-2 ms attack, 10 ms release, grain_envelope.h:52-53,80-84); Clouds has none.
2. Envelope crossfades continuously between rectangle / decay / bell / reverse via `smoothness` and `t^4`/SmoothStep blend (:119-122); Clouds switches path at `window_shape >= 0.5` and uses a 4096-pt LUT only at HIGH quality (clouds grain.h:96-109).
3. Hermite interpolation always (`INTERPOLATION_HERMITE`, delay_grain.h:194; delay_line.h:348-357) with a 22.10 fixed-point read head (delay_grain.h:192-193). Clouds drops 3/4 of grains to medium quality (granular_sample_player.h:60, 99-103).
4. Sub-sample grain start (section 1.1).
5. Per-grain latched gain `1/sqrt(N+1)` instead of a pumping global normaliser.
6. Pre-emptive voice stealing (never cuts a grain), no holes in dense settings.
7. Head-crossing protection: duration/delay trimming at start (delay_grain.h:84-98) and the 256-sample SmoothStep fade (:189-213).
8. Continuous parameters block-interpolated (`ParameterInterpolator`: granular_processor.h:281-285; processor.cc:217-218; reverb.h:103-108).
9. Freeze tail cross-fade, feedback inside limiter+soft clip, two slow limiters around the reverb (processor.cc:95-96,230,246: ceiling 0.9, releases 4 s and 6 s).
10. Randomness is bounded and structured (BoundedRandomFloat, PseudoGaussian) rather than white.

---------------------------------------------------------------------------------------------------

## 4. Reverb and how much of the sound it is

- `fx/reverb.h:39-195`: Griesinger/Dattorro: send = L+R (:123) -> 4 input allpasses (kap 0.625, :126-133) -> two cross-coupled loops, each `delay + LP + 2 allpasses` (:136-159). Lengths @48 kHz: ap 150, 214, 319, 527; dap1a 2182, dap1b 2690, del1 4501; dap2a 2525, dap2b 2197, del2 6312 (:66-75) = 21 617 samples used of `FxEngine<32768, FORMAT_16_BIT>` (:181, 64 KB). Modulation: LFO_1 0.5 Hz, LFO_2 0.3 Hz (:50-51); `ap1` swung +-80 samples (:120), `del2` 6261+-50 (:138), `del1` 4460+-40 (:150).
- Controls (processor.cc:233-243): `mix = amount^2*0.9`, `time = amount^3`, `reverb_time = 0.3 + 0.6*rt` (digital) or `0.45 + 0.5*rt` (lo-fi), `lp` 0.6 / 0.75 / 0.4. One knob raises mix and time together. Level compensation: `input_gain = 0.2*(1-0.333*time)`, `output_gain = 0.4/input_gain` (:92-93); send law `s = mix*(2-mix); send = s*(2-s)` (:98-99).
- Placement: after the granular dry/wet mix, after `pre_reverb_limiter_`, the tail is NOT fed back into the grain buffer.
- How much of the sound? My read of the structure: the reverb turns grain bursts into sustained pads and hides grain-rate modulation at low density; the engine alone with feedback already gives long evolving tails. It is the second most important block (the same reverb is used in the wavetable mode, synth.cc:124-131). It cannot be dropped, but can be shrunk.

---------------------------------------------------------------------------------------------------

## 5. RAM / CPU and what must shrink for the F405

| Item | Beads | Our budget | Action |
|---|---|---|---|
| Delay buffer | 768 KB (4 s 16-bit stereo @48k; 16 s 8-bit @24k) | 94 KB SRAM | ~8x smaller |
| Reverb | 64 KB (43 KB used) | 32 KB CCM | delays x0.72 |
| Grains | 32 objects, about 100 B each | trivial | 12-16 grains |
| mono + stereo line + 4 media instances | all instantiated | no | one instance only |
| wavetable mode, multitap delay, UI, calibration | present | no | drop |

CPU: Beads publishes no figure (216 MHz class part). Per grain per sample: fixed-point head update, 2x Hermite read (4 stereo taps, possible 12-bit unpack or mu-law decode), envelope with SmoothStep and `t^4`, 4 MAC for gain matrix. (est.) 70-90 cycles per grain-sample on the M4F, i.e. ~2-2.6 % of 168 MHz per grain at 48 kHz. Reverb (est.) ~7 %, feedback/limiters ~3 %. For ~30 % total that leaves ~18-20 % = **8-10 grains at 48 kHz, or 16-20 grains if the grain engine runs at 24 kHz**. Measure with the DWT cycle counter before fixing a count.

Cuts:
1. **Grain engine at 24 kHz** (Beads' own clean/dirty-tape path, ratio 2, processor.h:87-94): halves buffer and grain CPU. Replace the 48-tap FIR with a short half-band (~16 taps/channel). Loses >12 kHz air, which suits a "lo-fi wash"; the reverb can stay at 48 kHz.
2. **Buffer options inside ~90 KB** (4-sample tail + 256-frame freeze tail extra):
   - 12-bit packed mono @ 24 kHz: 36 KB/s -> **~2.4 s** (recommended default)
   - 12-bit packed stereo @ 24 kHz: 72 KB/s -> ~1.2 s
   - 8-bit mu-law stereo @ 32 kHz: 64 KB/s -> ~1.4 s
   - 16-bit mono @ 24 kHz: 48 KB/s -> ~1.9 s
   Mono buffer with per-grain pan already gives a wide field (Beads' mono path sums `(l+r)*16384`). CCM is CPU-only (no DMA), so the reverb buffer fits there; codec DMA buffers must stay in SRAM.
3. **Reverb**: scale all delays by ~0.72 (sum 21 617 -> ~15 560 samples = 31 KB in CCM) or run the reverb at 24 kHz with Beads' original lengths (half CPU); keep `kap` 0.625 and `lp` 0.4-0.6.
4. Replace `std::partial_sort`/`std::rotate` with a 16-element linear min-scan; replace the `% max_delay` in `Read` (delay_line.h:337) with a power-of-two mask.
5. Keep Hermite. Linear at a 24 kHz base rate produces audible images; cubic is worth its extra taps.
6. Single-precision FPU is enough; Beads uses float throughout.

---------------------------------------------------------------------------------------------------

## 6. Recommendation: parts to port for a 100 % wet stereo granular SEND

Port (keeping constants and structure):
1. `grain_envelope.h` as is (the single most important anti-click piece).
2. `voice_stealing_envelope.h` plus the stealing logic of `granular_player.h:135-202` (16 grains, 4 safety grains).
3. `delay_grain.h`: `Start()` trimming (:84-98), 22.10 fixed-point head, STOP policy with the 256-sample SmoothStep fade (use 128 at 24 kHz), the pan matrix (:103-125), Hermite read.
4. `delay_line.h`: one instance, 12-bit mono (or stereo) format, Hermite `Read`, optional freeze tail.
5. `trigger_generator.cc` `RenderPulseTrain` only (deterministic + Poisson, fractional sample). Let the synth note-on optionally reset phase (:99-101). Skip `RenderDivider`.
6. `randomized_parameter.h` helpers (`BoundedRandomFloat`, `CenteredUniform`, `PseudoGaussian`, clamp / unclamped variants). Replace attenuverter pots with a `{base, spread}` pair driven by the macro.
7. Feedback block (granular_processor.h:287-313, 353-362: HP 40 Hz, LP, soft clip, input `Limiter(0.95)`).
8. `reverb.h` shrunk (5.3) plus two `limiter.h` instances (pre 0.9 / 4 s, post 0.9 / 6 s).
9. `ComputeGrainAmplitudeAndPan` as is.

Leave out: wavetable mode and its tables, multitap delay + DelayController/clock, divider/seed logic, three of four media, wow&flutter (optional dirty add-on, ~128-sample delay), GainControl AGC (our level is known), normalisation detector, UI/calibration, backup.

Signal flow: `out = reverb(limiter(grains(feedback_loop(send_in))))`, no dry path (additive on the mixer). Keep the reverb's internal `dry = (1-mix)(1+mix)` only as the in-effect "tail amount".

Licence: Beads/Clouds/stmlib firmware are MIT. Requirements: retain the full copyright notice and permission text in every derived or copied file (header "Copyright ... Emilie Gillet"; see top 28 lines of `beads/dsp/grain_envelope.h` in the clone), credit it in README / credits. MIT does not cover the "Mutable Instruments" / "Beads" names or artwork: do not use them for the product. Hardware designs have a separate licence (CC BY-SA); irrelevant for a firmware port.

---------------------------------------------------------------------------------------------------

## 7. "Scatter, wide open" Blade-Runner wash and one macro morph knob

Goal: very wide stereo, grains scattered in time and pan, long shimmering tail; one MORPH knob through dark -> warm -> airy -> shimmering -> glitchy.

**Best-suited mechanisms**
- **Per-grain pan**: `pan = BoundedRandomFloat(0.5*N*total_spread)` (granular_player.h:124-126). For "wide open" keep `total_spread` at a floor of ~0.7 independent of the macro, and drop the `v` factor (or bias to the edges) so the extremes are common. Pan is the one thing the macro should not change.
- **Position scatter** (clamped spray `rand*range - base`, randomized_parameter.h:122-124): uniform over the buffer = smear; < 80 ms = chorus-like thickening. Latched at start (delay_grain.h:100), so each grain stays coherent.
- **Pitch scatter**: +-24 st continuous (:149-150). Beads has no scale quantiser; for shimmer add a per-grain choice table (e.g. {0, +12, +7, +19, +24, -12}) with a weight for 0. Slower-than-live grains (`speed < 1`) fall behind the head, their start delay is auto-trimmed (delay_grain.h:94-98).
- **Reverse**: Beads makes it a knob half (size < 1/3). Add a per-grain reverse probability (flip `speed` sign; trimming for negative `consumption_speed` already exists :94-98). With shape near 1 (reverse ramp, `t^4` release) reversed grains give the swell-into-note pre-echo.
- **Feedback + reverb**: feedback gain up to 3 is stable thanks to limiter and soft clip (granular_processor.h:287,306); the 16-bit law `fb^2*max` (:304) is slow-start and blooms late, good for a macro. Reverb `mix = amount^2`, `time = amount^3` (processor.cc:235-236) also exponential. Feedback LP coefficient 0.75 = dark, 0.999 = airy.
- **Shape/size**: shape 0.5-0.7 = pad; shape 1 = swell; shape 0 = rectangular (glitch, still click-free thanks to the floor). Size ~4 s = wash, ~40 ms = cloud, < 15 ms = buzz; density < 0.48 = audio-rate pitched grains (glitch/robot).

**Click-free sweeping (what to copy)**
1. All grain parameters are latched at `Start()` (delay_grain.h:72-131; grain_envelope.h:56-90): a macro sweep only changes the distribution of NEW grains; old ones finish. This is the main reason Beads can be swept without clicks.
2. Continuous values (feedback, speed, wet/dry, reverb send/wet/dry) go through `ParameterInterpolator` linear ramps per block (granular_processor.h:281-285; processor.cc:217-218; reverb.h:103-108).
3. One-pole smoothing for slow trims (`manual_gain_` ONE_POLE 0.01, gain_control.cc; clouds `gain_normalization_` 0.01).
4. Min attack/release floors and pre-emptive voice stealing make sudden grain-count changes inaudible.
5. Hysteresis quantisers (`HysteresisQuantizer2`, width 0.05-0.075; trigger_generator.cc:57, synth.cc:51) for stepped choices: use for macro theme steps so a hovering pot does not flicker.
6. Mode switch crossfade: `delay_mode_transition_` ramps over 1.5 s with wet faded by `SmoothStep(min(1,|t|/0.75))` (processor.cc:112-119,207-215). Use the same pattern if a theme changes discrete things (grain-engine rate, interpolation, grain cap).
7. Add a one-pole (50-100 ms) on the macro itself before mapping.

**Macro mapping starting points** (all values are new-grain latched; interpolate numerically, use M^2 / M^3 curves for thresholded params; these are untested starting points, not measurements)
| M | theme | grain rate | size | shape | pos scatter | pitch set (st) | reverse p | feedback | reverb | fb LP |
|---|---|---|---|---|---|---|---|---|---|---|
| 0.00 | dark | Poisson ~6/s | 600 ms | 0.6 | 0.5 | {0,-12} | 0.1 | 0.35 | 0.6, long | 0.75 |
| 0.25 | warm | ~12/s | 300 ms | 0.55 | 0.35 | {0,0,+7} | 0.2 | 0.45 | 0.55 | 0.9 |
| 0.50 | airy | ~20/s | 150 ms | 0.5 | 0.6 | {0,+12,+7} | 0.15 | 0.3 | 0.7 | 0.999 |
| 0.75 | shimmering | ~30/s | 80 ms | 0.5 | 0.8 | {+12,+19,+24,0} | 0.3 | 0.65 | 0.85 | 0.999 |
| 1.00 | glitchy | deterministic 25-130 Hz mixed with bursts | 8-40 ms | 0-0.2 | 1.0 | {0,+7,-5,+12} | 0.5 | 0.55 | 0.4 | 0.9 |
Pan spread: fixed at maximum in all themes.

**Input-reactive behaviour**
- Beads has **no envelope follower driving grain parameters**. What reacts to input:
  - `GainControl` AGC (gain_control.cc:70-96, 120-135): 1 s ignore, 5 s learn, then slow adaptation; `gain = 0.9/agc_peak` up to 40x. Irrelevant for us (known synth level); skip.
  - `Limiter` (limiter.h:52-64) peak followers `peak_`/`peak_lp_` track `max(|L|,|R|)` of input plus feedback: exposing `peak_lp_` is a free envelope follower.
  - The **feedback loop**: buffer content depends on its own history, so a sustained pad accumulates, a percussive input leaves rhythmic gaps, and reverse grains pick up decays; identical settings evolve differently.
  - `amplitude = 1/sqrt(N+1)` and pan spread both use `CountActiveGrains()`, so density interacts with width.
  - `duration()` (delay_line.h:370) limits scatter right after start/Trim: natural build-up.
- Cheap additions for input-reactivity: (a) envelope follower of the send input modulating grain probability (louder = denser; quiet = fading cloud) and reverse probability (`p_rev += k*(1-env)`: reverse swells after a note ends); (b) one-pole brightness estimate (difference vs sum) shifting the pitch set (bright input = fewer +12/+19 grains); (c) note-on resets grain phase / fires a burst in the glitch theme (trigger_generator.cc:99-101); (d) bias grain position towards recent loud input using a coarse envelope history stored beside the buffer.

---------------------------------------------------------------------------------------------------

## 8. Caveats
- stmlib bodies (SmoothStep, SoftClip, SLOPE, ONE_POLE, ParameterInterpolator, Svf, Random) and `fx/fx_engine.h` internals were not read (not in the clone / not needed); our repo's `stmlib/` should have them. Verify they match before relying on the quoted behaviour.
- All CPU and macro numbers are estimates; profile on the device with 8/12/16 grains at 24 and 48 kHz.
- `delay_controller.cc` (multitap mode) was only skimmed; it is not part of the proposed port.
- I did not verify the MCU model in the Beads makefile; the "more RAM" comparison is from the buffer declarations (beads.cc:54-56).
