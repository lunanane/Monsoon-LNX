# Clouds / Parasites granular engine: analysis for a Monsoon-LNX send effect

Scope: how the original engine in `clouds/dsp/` works, why it sounds the way it does, and what to keep or change
for a 100 % wet stereo send at 48 kHz, 24-frame blocks, about 94 KB SRAM + 32 KB CCM and 25-35 % CPU.
All paths are relative to `e:\claude\Monsoon-LNX\clouds\dsp\` unless noted. Line numbers are from the files in
the repo. CPU numbers marked (est.) are my cycle estimates; the repo has no CPU measurements for Clouds itself
(grep for cpu/cycles in clouds/dsp finds nothing). `docs/DESIGN.md` only has host-bench numbers for the
Monsoon voice engine and the reverb.

Note: no "Kammerl" code exists in this tree. The Parasites additions present are Resonestor, Oliverb and the
looping-delay / WSOLA / spectral modes (see section 3).

---------------------------------------------------------------------------------------------------------

## 1. Grain engine (`granular_sample_player.h`, `grain.h`, `audio_buffer.h`)

### 1.1 Rates, blocks, formats

- Clouds runs at 32 kHz (`clouds/clouds.cc:111,115`: `meter.Init(32000)`, `codec.Init(master, 32000)`), with
  `kMaxBlockSize = 32` frames (`frame.h:37`). Internally everything is float (`FloatFrame in_[32]`, etc.).
- "Quality" is two independent bits (`granular_processor.h`, `set_quality`): bit0 = mono, bit1 = low fidelity.
  - Hi-fi: 16-bit PCM, 32 kHz (`resolution()`=16, `sample_rate()`=32000).
  - Low-fi: 8-bit **mu-law**, decimated by `kDownsamplingFactor = 2` => 16 kHz, through a 45-tap FIR
    (`SampleRateConverter<-2,45,src_filter_1x_2_45>` down and `<+2,...>` up, `granular_processor.h`,
    used in `Process` lines 336-343). Both blocks cost 45 MACs per channel per input sample (est. 2 ch: ~90 MAC).
- Buffers (`granular_processor.cc:543-614`): `block_mem` = 118784 B (SRAM), `block_ccm` = 65408 B
  (`clouds.cc:51-52`).
  - Stereo: two buffers of 65408 B each (the CCM block and the first 65408 B of block_mem), the remaining
    53376 B of block_mem is the FX workspace (diffuser 2048 floats = 8 KB, reverb 16384 x u16 = 32 KB, correlator).
  - Mono: one buffer of the whole 118784 B, CCM = workspace.
  - Resulting lengths: hi-fi stereo 32704 samples/ch = 1.02 s; hi-fi mono 59392 = 1.86 s; low-fi stereo
    65408 samples at 16 kHz = 4.1 s; low-fi mono 118784 = 7.4 s.
- `AudioBuffer<resolution>` (`audio_buffer.h`): circular, `kInterpolationTail = 8` guard samples copied after
  the end so interpolation never needs a wrap test inside a read (`Write`, lines ~92-100). Writing uses
  `WriteFade` with a 256-sample crossfade (`kCrossFadeSize`, line 36) from a saved tail when recording resumes
  after freeze (processor line 88/90: `WriteFade(..., 2, play)`, `play = !freeze`).
  16-bit fast path writes `Clip16(in * 32767)` directly.
- Mu-law: `Lin2MuLaw` / `MuLaw2Lin` (`mu_law.h`), decode is a 256-entry int16 LUT (`lut_ulaw`). Typical mu-law
  SNR is ~38 dB flat over a wide level range (about 12-bit equivalent, noise tracks signal level).
  The encoder drops 2 LSBs (`pcm_val >> 2`) and clips at 8159 (8159<<2 = 32636, i.e. effectively full scale).
  Input to the buffer is NOT limited: in stereo it is written as-is; in mono `Process` mixes L/R at 0.5 each
  (processor lines 302-313).

### 1.2 Grain count

- `GranularSamplePlayer::Init(num_channels, max_num_grains)`; `kMaxNumGrains = 40` (line 40).
- `Prepare` (`granular_processor.cc:609`): `num_grains = (mono ? 32 : 26) * (low_fi ? 20 : 16) >> 4`
  => 26 (stereo hi-fi), 32 (mono hi-fi), 32 (stereo lo-fi), 40 (mono lo-fi).
- Quality tiers per grain (`granular_sample_player.h:60,98-105`): `num_midfi_grains_ = 3/4 * max`. A grain
  is HIGH (Hermite) only if more than `num_midfi_grains_` slots were still free when it was scheduled, i.e. only
  the first `max/4` simultaneous grains (7 of 26 stereo) are Hermite; the rest are MEDIUM (linear). GRAIN_QUALITY_LOW
  (zero-order hold) exists in `OverlapAdd` but is never assigned. Enum value maps directly to `InterpolationMethod`
  (`grain.h:165`).

### 1.3 Density meta-parameter (`granular_processor.cc:96-105`)

```
use_deterministic_seed = density < 0.5
overlap = density >= 0.53 ? (density-0.53)*2.12 : density <= 0.47 ? (0.47-density)*2.12 : 0
```
- Dead zone 0.47-0.53 => overlap 0 => no grains (silence). Left of centre = deterministic (regular clock),
  right of centre = probabilistic (Poisson-like). Both sides ramp to overlap 1.0 at the extremes.
- `granular_sample_player.h:76-81`:
  ```
  overlap = (overlap^2)^2                       // overlap^4
  target_num_grains = max_num_grains * overlap
  p = target_num_grains / grain_size_hint       // per-sample seed probability
  space_between_grains = grain_size_hint / target_num_grains
  ```
  `overlap^4` means the useful range is pushed to the knob extremes: at overlap 0.5 only 1/16 of max grains
  (1.6 of 26), at 0.75 only 0.32 (8 grains).
- Seeding loop (lines 90-112), per sample t of the block:
  - probabilistic: `Random::GetFloat() < p && target_num_grains > num_grains_` (self-limiting on the smoothed
    active count),
  - deterministic: `grain_rate_phasor_ >= space_between_grains` (phasor reset to 0 on each grain),
  - or an external trigger (`seed_trigger`, only the first grain in the block).
  - At most one grain per sample; if no free slot, the seed is dropped. `pre_delay = t` lets a grain start at the
    exact sample inside the 32-block (`grain.h` `OverlapAdd`, while loop skipping `pre_delay_`).
- Deterministic mode with a fixed clock is the source of the "pitched buzz": a regular grain train at
  rate = 32000/space samples. Example: 26 grains at size 512 => 1 grain per ~20 samples = 1.6 kHz comb.

### 1.4 Per-grain parameters (`ScheduleGrain`, lines 181-240)

| Param | Formula | Notes |
|---|---|---|
| size | `Interpolate(lut_grain_size, size, 256)`, `resources.cc:2722` | 257-entry LUT, 512 .. 16384 samples (512 at 0, 1217 at 25 %, 2896 at 50 %, 6888 at 75 %, 16384 at 100 %), roughly exponential. At 32 kHz = 16 ms .. 512 ms. Truncated `& ~1`. No size jitter |
| position | `start = head - (position*available + eaten_by_play_head)`, `available = buffer_size - grain*pitch_ratio - grain` (lines 214-225) | exact, **no random scatter of position per grain**. Randomness comes only from timing (probabilistic mode) and pan. Guarantees the play head never crosses the record head |
| pitch | `pitch_ratio = SemitonesToRatio(pitch)`, phase increment `uint32(ratio*65536)` (16.16 fixed point) | Read pointer in 16.16, `sample_index = first + (phase>>16)`, frac = `phase & 65535`. For ratio > 1: `grain_size = min(size, buffer_size*0.25/ratio)` (line 211) |
| pan | `pan = 0.5 + spread*(rand-0.5)` (line 191) | mono: `lut_sin` equal-power. Stereo: simple linear balance `gain_l=1,gain_r=2*pan` or mirror; each output also bleeds the opposite input channel: `L += l*gain_l + r*(1-gain_r)`, `R += r*gain_r + l*(1-gain_l)` (`grain.h:173-175`) |
| reverse | `parameters.granular.reverse`: `phase_increment = -inc`, `phase = width*inc` | global toggle, not per-grain random |
| window | `window_shape` from TEXTURE (below) | |

Interpolation per read (`audio_buffer.h`): ZOH / linear / Hermite (Laurent de Soras, line 271-277), reading
`s16_[integral .. integral+3]` (so the signal is delayed by one sample, harmless).

### 1.5 Window (envelope) from TEXTURE

- `granular_processor.cc:114-115`: `window_shape = texture < 0.75 ? texture*1.333 : 1.0`. The top quarter of TEXTURE
  (>0.75) only drives the diffuser (see 2.1).
- `grain.h:42-43,97-101`: envelope phase runs 0..2 over the grain (`increment = 2/width`).
  `slope_response = {1.3, 1, 1, 1}`, `bias_response = {1, 2-1/500, 1/500, 1}`, interpolated over three segments with
  a plateau (`InterpolatePlateau`, 1.1 factor, lines 56-64), then `slope = s^27` (three cubings, lines 98-100).
  Gain: `phase <= bias ? phase*slope/bias : (2-phase)*slope/(2-bias)`, clamped to 1 (lines 116-118).
  So texture sweeps: 0 = near-rectangular (huge slope clipped at 1: fast edges, clicky), ~0.25 = ramp-up/hard-cut,
  ~0.5 = hard-attack/ramp-down (percussive, reversed-envelope feel at 0.25), 0.75 = symmetric triangle. The window is
  a triangle, never Hann/Gaussian: the corner at the peak and the 1 kHz-ish side lobes are part of the Clouds sound.
- The grain ends via sentinel `-1` in the envelope buffer (`RenderEnvelope`, lines 123-127), so a grain's last
  partial block is handled inside the loop.

### 1.6 Gain normalisation (lines 146-165)

```
SLOPE(num_grains_, active_grains, 0.9 up, 0.2 down)      // smoothed grain count
g = num_grains_ > 2 ? rsqrt(num_grains_ - 1) : 1            // 1/sqrt(N-1), power-sum compensation
window_gain = clamp(1 + 2*window_shape, 1, 2)
g *= Crossfade(1, window_gain, overlap)                     // up to +6 dB for steep windows at full overlap
per sample: ONE_POLE(gain_normalization_, g, 0.01)          // 100-sample smoothing
```
Then `post_gain = 1.2` in `Process` line 405 and the final `SoftConvert` (soft-limit at 0.5 input scaling).
The `1/sqrt(N-1)` law assumes uncorrelated grains. When position is fixed and the source is a tone, the grains are
correlated and the sum swells; the smoothing makes the level breathe slightly when N changes fast.

### 1.7 Freeze

`freeze` stops writes to the buffer (`WriteFade(... play=false)`), so the buffer is a static loop of
`size` samples; the 256-sample crossfade fixes the discontinuity when it resumes. Freeze also kills the feedback
gain (`fb_gain *= 1 - freeze_lp_`, one-pole 0.0005, line 321/327). Position then scans the frozen buffer.
Note the whole buffer is 1 s; at a 16 ms-512 ms grain it is a short "now" snapshot.

---------------------------------------------------------------------------------------------------------

## 2. Post chain and the Clouds sound

Order in `GranularProcessor::Process` (`granular_processor.cc:279-440`), granular mode:

1. int16 -> float. Mono mixdown if mono quality.
2. **Feedback injection** (315-334): `fb_` = previous block's wet output (copy at line 403: taken after diffuser,
   after filters, BEFORE dry/wet and BEFORE reverb: "Reverb is not fed back"). HP SVF
   `cutoff = (20 + 100*fb^2)/sr`, Q 0.75, in `fb_[]`; then
   `in += fb_gain*(SoftLimit(fb_gain*1.4*fb + in) - in)`, `fb_gain = fb*(2-fb)*(1-freeze_lp)`.
   Because the injection is before the buffer write, feedback = the grain cloud being re-recorded into its own
   buffer, so it builds repeats / smeared textures / pitch cascades (with pitch != 0), self-oscillating roar at max.
   There is no LP in the loop (only HP), so with pitch-up the loop brightens until the soft limiter saturates.
3. (low-fi only) 2x decimate -> granular at 16 kHz -> 2x interpolate.
4. `ProcessGranular` -> grain engine (section 1).
5. **Diffuser** (`fx/diffuser.h`): for granular mode `amount = texture > 0.75 ? (texture-0.75)*4 : 0` (line 351).
   8 allpass (4 per channel) lengths 126/180/269/444 (L) and 151/205/245/405 (R), `kap = 0.625`, float32
   storage (`FxEngine<2048, FORMAT_32_BIT>` = 8 KB). A crossfade `in += amount*(ap_out - in)`. It smears the
   grain edges and fills the gaps between grains; it is also what hides the buzz when set high.
6. (stretch/looping only: pitch shifter + LP/HP.) Not used in Granular mode.
7. `fb_` copy.
8. **Dry/wet** (407-418): equal-power LUT (`lut_xfade_in/out`, `dry_wet` smoothed over the block),
   `out = dry*fade_out + wet*1.2*fade_in`.
9. **Reverb** (`fx/reverb.h`, 421-432), Griesinger/Dattorro: 4 input APs (113/162/241/399), then two cross-coupled
   loops each with 2 APs + 1 long delay (1653, 2038, 3411 / 1913, 1663, 4782), 12-bit companded storage in
   `FxEngine<16384, FORMAT_12_BIT>` (16384 x uint16 = 32 KB), 2 LFOs (0.5 / 0.3 Hz at 32 kHz) modulating
   the first AP and the long delays. Settings: `amount*0.54`, `time = 0.35 + 0.63*reverb`, input gain 0.2,
   `lp = 0.6 + 0.37*feedback` (the FEEDBACK knob also brightens the reverb!), diffusion 0.7. Reverb is last, so it
   also processes the dry signal.
10. `SoftConvert` to int16.

### 2.1 Why Clouds sounds like Clouds

Loved:
- Single-knob "density" that crossfades between deterministic rhythmic grains and stochastic cloud, with a
  dead zone for silence.
- Triangle/asymmetric windows with steep edges give an *edgy, textured* cloud rather than smooth pad.
- Feedback into the record buffer with soft-limiting makes cumulative, evolving textures (the real "Clouds" cloud);
  the HP in the loop prevents mud.
- Diffuser + reverb on TEXTURE/REVERB give instant wash. Freeze + position scanning gives pad/drone sources.
- Sloppy gain normalisation breathing and grain count smoothing add life.

Flaws (all visible in code):
- **Buzz / comb at high density with small grains:** deterministic clock (`grain_rate_phasor_`, line 95) yields a
  periodic train at fs/spacing; also the triangle window sums to 1 only at exact 50 % overlap, other overlaps
  amplitude-modulate at the grain rate. Probabilistic mode randomises but grains are identical in size/pitch (no
  jitter), so partial periodicity remains at small size.
- **No position jitter:** all grains read the same point, correlated sum (1/sqrt(N) under-compensates), so
  tonal content phases with itself (comb filtering when pitch ~ 0).
- **Aliasing from pitch-up:** no anti-alias filter; Hermite/linear read at ratio > 1 straight from the buffer.
  Linear (the majority of grains, 19 of 26) alias worse and attenuate HF (linear sinc^2 droop) at ratio ~ 1 fractional.
- **Clicks:** rectangular-ish window at TEXTURE ~ 0 and the hard `end of grain` with the `-1` sentinel (no tail fade);
  trigger-forced grains; the 100-sample gain smoothing cannot hide step changes on grain count; position jumps
  with random start do not click (grains fade in) but a changed `size` mid-grain has no effect (fixed at start).
- **Low-fi (16 kHz, 8-bit mu-law, 45-tap FIR in/out):** audible 8 kHz bandwidth, noise floor that follows
  the signal, pitched-down grains become dull. The 2x decimation FIR is also a tiny CPU hog. This is the
  "low-fi" character that people also like, but it is the opposite of what a 48 kHz send needs.
- **32 kHz:** reverb/diffuser delays are in samples, so at 48 kHz they get 1.5x shorter and the reverb sounds smaller
  and a little metallic unless scaled. The LFO rates (`0.5/32000`) need rescaling too. Grain size LUT (512..16384
  samples) also covers only 10.7..341 ms at 48 kHz.
- Reverb applied to the dry signal and fed from a 12-bit store: slight grit on tails (loved by some).
- Mono mixdown clips nothing but makes stereo buffers cost 2x memory for little musical gain (most users run mono hi-fi).

---------------------------------------------------------------------------------------------------------

## 3. Parasites additions

All selectable in `ProcessGranular` (`granular_processor.cc:95-276`):

| Mode | File | What it is | Reuse for an FX send? |
|---|---|---|---|
| Stretch (WSOLA) | `wsola_sample_player.h`, `correlator.*` | Time-stretch with correlation search for the best splice. 3 uint32 correlator blocks of `kMaxWSOLASize/32+2` | Poor fit: needs correlator CPU every block and a continuous record head; no. |
| Looping delay | `looping_sample_player.h` + `fx/pitch_shifter.h` | Tempo-synced looper, `PitchShifter` = 2-tap crossfaded delay (window 128..2047 samples, size^3 law), `FxEngine<4096,16 bit>` = 8 KB | Pitch shifter alone is a cheap, good "shimmer" generator for a send; reusable. |
| Spectral | `pvoc/` (STFT 4096 max, `frame_transformation`) | Phase-vocoder with quantise/warp/phase randomisation | Too RAM/CPU heavy (FFT 4096 floats, ~64 KB); no. |
| Oliverb | `fx/oliverb.h` | Reverb with 9 random LFOs (`random_oscillator.h`), Hermite-interpolated allpasses, in-loop HP + LP + SoftLimit, and pitch-shifted feedback (two taps with `lut_window` crossfade; `ps_size = 128..3410`). Pre-delay via WSOLA player | Beautiful shimmering tail. Cost: Monsoon's own bench shows **5.6 us/block vs 1.3 us** for the Clouds reverb (`docs/DESIGN.md`, RAM and CPU section), already rejected there. The ideas are cheap to steal separately: in-loop HP/LP/SoftLimit and size-smoothing (`ONE_POLE(smooth_size_,...,0.01)`). |
| Resonestor | `resonestor.h` | Karplus/comb + bandpass resonator bank, 4 parts x 2 voices (`MAX_COMB = 1000`, 3 chord tables `chords[3][18]`), burst exciter, `FxEngine<float>` in the large buffer | A resonator send is a different effect, not granular. Possibly interesting as an optional "TUNED" mode but costs 8 SVF pairs + 8 combs per sample; no for the first version. |

Parasites also adds `granular.reverse`, the density dead-zone logic (already in line 96-105), and `CLOUDS_QUANTIZE_SEMITONES`
(`granular_processor.cc:107-111`). The firmware version (processor lines 114-115) caps `window_shape` at texture 0.75, which is how
the diffuser got the top 25 % of the knob; that is Parasites' change too.

---------------------------------------------------------------------------------------------------------

## 4. CPU cost

No measurements exist in the repo. Estimates (Cortex-M4F, single-precision FPU, no loop unrolling, GCC -O2,
data in SRAM; 1 flop = ~1 cycle, a mixed load+convert ~3 cycles):

Per grain per output sample (est.):

| Case | Cycles/sample |
|---|---|
| 16-bit mono buffer, Hermite, pan to 2 outputs | ~35-45 |
| 16-bit stereo, Hermite (2 reads + cross mix) | ~65-80 |
| 16-bit mono, linear | ~20-25 |
| 16-bit stereo, linear | ~35-45 |
| mu-law stereo, Hermite | ~85-100 (8 LUT lookups of int16) |
| Envelope render (per grain per sample) | ~8-10 (branch, mult, compare, sentinel) |

Overhead per block: seeding loop 32 x (float random + compares) ~ 15 cycles/sample, grain list refill (26 slots), envelope
buffer, gain normalisation 2 x ONE_POLE/sample (~5), fill/zero (2), and post chain.

Post chain per output sample (est.): diffuser 8 APs on `FxEngine` float ~90-120, Clouds reverb 10 delay lines +
2 LFO ~250-350 (the repo bench says 1.3 us/block of 24 frames on the *host*: ~54 ns/frame), fb SVF HP x2 ~30, soft limit
loops ~20, dry/wet ~15, int<->float ~10. Together about 450-550 cycles/sample.

What Clouds does at 32 kHz / 32 frames: budget = 168e6/32000 = **5250 cycles/sample**. Stereo hi-fi with 26 grains
(7 Hermite stereo ~72 each + 19 linear ~40) => ~1270 + envelope 26*9 = 230 + post ~500 => ~2000 cycles/sample = ~38 %
worst case (est.). This is an unverified estimate; mono is clearly cheaper.

Scaling to 48 kHz / 24-frame block: budget = 168e6/48000 = **3500 cycles/sample**; 25-35 % = **875-1225 cycles/sample**
(~21-29 k cycles per 24-frame block, ~125-175 us of a 500 us block).
- Per-sample costs do not change with block size; block-size overhead (list fill, parameter work, function calls) is
  amortised over 24 instead of 32 frames => ~30 % more per-sample overhead (a few cycles per sample).
- Post chain at 500 cycles/sample is already ~45 % of the entire send budget. So at 48 kHz you must cut the post chain
  (drop the reverb; keep a short diffuser) before cutting grains.

Estimated grain budget with a trimmed post chain (diffuser only + HP fb filter ~ 160 cycles/sample; seeding + normalisation ~40):
available ~ 875-1225 - 200 = 675-1025 for grains.
- mono 16-bit buffer: HIGH ~45 + env 9 = ~54, MEDIUM ~25 + 9 = ~34. 8 Hermite + 12 linear = 432+408 = ~840: **~20 grains**.
- stereo 16-bit: HIGH ~85, MEDIUM ~45: 6 + 8 = ~860: **~14 grains**.
- A grain of 512 samples at 48 kHz recorded every 512 samples needs >= 1 grain; typical musical clouds need 8-16.

---------------------------------------------------------------------------------------------------------

## 5. Recommendation for the Monsoon send

### 5.1 Buffer format and length (the main trade-off)

Budget: 94 KB SRAM + 32 KB CCM = 126 KB. Reads must stay random-access but CCM is fine for CPU reads (not for DMA) and
it is single-cycle without SRAM contention, so **put the grain buffer in the CCM+SRAM that is contiguous in sizes you
choose**: grain buffer in SRAM (94 KB), post chain (diffuser/short shimmer) in CCM, or the opposite split if the
linker puts the buffer more naturally. A single circular buffer must be contiguous, so stereo with L in SRAM and R in CCM
is natural (that is the Clouds stereo layout).

| Format | Bytes/sample-frame | Length in 94 KB | in 126 KB | Remarks |
|---|---|---|---|---|
| 16-bit stereo 48 kHz | 4 | 0.51 s | 0.68 s | best sound, shortest, 2 reads per grain |
| **16-bit mono 48 kHz** | 2 | **1.0 s** | **1.31 s** | recommended: stereo width comes from the grain pan |
| mu-law stereo 48 kHz | 2 | 1.0 s | 1.3 s | same memory as mono 16-bit, 2 reads+8 LUT lookups |
| mu-law mono 48 kHz | 1 | 2.0 s | 2.6 s | longest; ~38 dB SNR grit, cheap reads (1 LUT/tap) |
| 16-bit mono 24 kHz | 2 (at half rate) | 2.0 s | 2.6 s | needs a FIR in+out (~90 MAC/sample), not worth it |

Recommended: **mono 16-bit @ 48 kHz, ~1.0 s in the 94 KB SRAM buffer**, with an optional **mu-law mono** variant (2 s) as
a "long/lo-fi" switch if the user wants it (the mu-law decode is a 256-entry LUT, cheap). The send is fed by a
synth voice, which is mostly already mono-ish; sum L+R at 0.5 (as Clouds mono does, `granular_processor.cc:302-313`), then
spread each grain with the existing equal-power pan (`granular_sample_player.h:195-197`). This gives a wide stereo cloud from a
single buffer and halves the interpolation cost. Keep a second buffer only if the voice is truly stereo (e.g. chorus voices).

Why not stereo hi-fi: 0.5 s is shorter than the typical grain-scan range (the original size LUT tops at 0.34 s at 48 kHz scaled),
and stereo reads double the cost for the same net musical result.

### 5.2 What to keep (copy nearly verbatim)

- `Grain` + `GranularSamplePlayer` structure: pre-delayed start inside a block, envelope pre-render, 16.16 phase accumulator,
  Hermite/linear tier by free-slot count, available-slot list, `eaten_by_*` logic that keeps grains off the record head.
- Density meta-parameter (dead zone + deterministic/probabilistic split + `overlap^4` curve) and `1/sqrt(N-1)` normalisation.
- The asymmetric window family from TEXTURE (rectangular -> ramp -> percussive -> triangle). It is the signature.
- Record-buffer feedback with the in-loop HP SVF and `SoftLimit` (lines 315-334). This is the thing that makes it Clouds.
  For a send that is only fed by the voice, feedback is what turns it into a texture.
- Freeze with the 256-sample crossfade (`WriteFade`), and its feedback-off behaviour.
- The Hermite read and 16.16 pointer math. They are already compatible with the block-24 interface.

### 5.3 What to change

1. **Sample rate scaling.** Scale the size LUT by 1.5 (512..16384 => 768..24576 samples keeps 16 ms-512 ms), but then clamp the
   max size to ~0.4 x buffer length (`buffer*0.25/pitch_ratio` clamp already in `ScheduleGrain`, line 211) => with a 1 s buffer
   the longest useful grain is ~250-350 ms. Reduce the LUT upper end rather than the lower end.
2. **Cut the reverb tank** (`fx/reverb.h`, 32 KB, ~300 cycles/sample). A send effect that must be "one really good
   granular effect" should use the **Diffuser only**, driven by TEXTURE top quarter (as in Clouds). Use the diffuser
   in 16-bit float-free form or just keep float (8 KB, in CCM, plenty). Rescale the allpass lengths x1.5 (189/270/403/666 etc.) to keep
   the same diffusion time at 48 kHz.
3. **Add per-grain position jitter** (+/- a fraction of the buffer, scaled by e.g. a SPREAD/"SCATTER" knob) and a small size jitter.
   This is the biggest fix for the buzz/comb flaw and costs ~2 randoms per grain. The 7 Hermite grains could also go to full Hermite
   for all grains if the budget allows (see 5.4).
4. **Fix the deterministic buzz:** randomise `space_between_grains` by +/-10-20 % in deterministic mode (a "humanised clock"), or
   swap the clock for a jittered quasi-regular scheduler (stratified random). Keep the pure deterministic option for rhythmic stutter.
5. **Windows:** replace the corner at the peak of the triangle with a smoother (raised-cosine / Hann-like) family at the symmetric end
   (use the existing `lut_window` or compute `0.5-0.5*cos`). Keep the clicky/rect and ramps at the other end.
   Add a ~16-sample minimum fade in/out on grains in the rectangular region (prevents clicks, costs nothing).
6. **Anti-aliasing for pitch-up:** cheapest options: (a) cap pitch to +/-12 st (or +12 only with Hermite), (b) a 1-pole/2-pole LP on the wet bus
   scaled with `pitch_ratio` (~15 cycles/sample), (c) read-ahead linear 2-tap averaging for ratio > 1.5. Avoid the 45-tap FIR.
7. **Feedback path:** add a one-pole LP (or tilt) inside the loop (Clouds only has HP) so pitched-up feedback does not run away
   brightening. Keep `SoftLimit` there. Fix the soft limit to run in the loop only (as in the original) and keep the dry
   synth out of the loop.
8. **100 % wet send:** remove the `dry_wet` crossfade (or leave `dry_wet = 1`), remove `post_gain 1.2`, and take the master level
   from the send fader. Keep a short smoothing (ONE_POLE 0.0005) on freeze and grain gain; add a one-pole smoothing on the
   send fader to avoid zipper noise.
9. **Block size.** 24 frames is fine (`kMaxBlockSize` for the envelope buffer should become 24 or 32, it is only a scratch size). Make
   sure the seed loop uses the real block size (`size`) not the max.
10. **Mono/mu-law variants:** only add the mu-law resolution if memory is the limit; the LUT decode adds ~10 cycles per tap.

### 5.4 CPU plan (est., 48 kHz, send share 25-35 %)

| Item | Cycles/sample |
|---|---|
| ~16 grains: 6 Hermite mono (54) + 10 linear (34) | ~660 |
| Seeding, normalisation, feedback HP + LP, soft limit | ~100 |
| Diffuser | ~100 |
| Smoothing, write, pan mix, input mono | ~40 |
| **Total** | **~900 (= 26 % of 3500)** |

A user-selectable "GRAINS" budget (8 / 16 / 24) is the best CPU safety valve: the player loops `for i < max_num_grains_` so
`max_num_grains_` can drop dynamically when the existing Monsoon overload guard/profile build says so. At the
profile-build LED, a typical limit is 12-16 grains.

### 5.5 Musically important controls (what to expose)

Priority order (matching Clouds' physical knobs):
1. **POSITION**: where in the last ~1 s to read (0 = most recent).
2. **SIZE**: grain length (exponential LUT).
3. **DENSITY**: with the dead-zone meta-parameter (deterministic <-> probabilistic).
4. **PITCH**: +/- 24 st (the original range; maybe +/-12 for aliasing).
5. **TEXTURE**: window shape (+ diffusion at the top quarter).
6. **FEEDBACK**: re-recording amount (the cloud-building control).
7. **STEREO SPREAD**: pan randomisation.
8. **FREEZE** + **REVERSE** (buttons / gates).
9. Send level (the existing fader). Optional: SCATTER (position jitter) as a hidden/secondary control (new).

For a 2-send layout: SEND 1 = GRAIN level; SEND 2 could be a combined TEXTURE/DIFFUSE or the grain DENSITY macro
(since reverb is removed). Keep the Clouds names/orders so existing docs apply.

### 5.6 Things to watch

- Clouds is optimised for external audio; with the synth voice as input and the send 100 % wet the buffer is always
  recording, so a held note creates a stationary buffer: with density high/position fixed you get comb filtering.
  That is why position jitter and window smoothing matter more here.
- Silent buffer after reset: `Init` fills with 0 (mu-law fills 127): keep that if mu-law is adopted.
- Gate the grain engine off when the send fader is 0 (cost goes to ~0) but keep the buffer recording only if freeze/
  position tail is wanted.
- DC: the HP in the feedback loop is what prevents build-up. Never remove it.

