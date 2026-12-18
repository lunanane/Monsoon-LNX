# Granular effect survey for Monsoon-LNX (send effect, stereo, 100 % wet)

Method note: web search was limited (only 2 queries returned usable pages: Bencina chapter metadata, Microcosm reviews). Most product facts below are from prior knowledge of manuals/forum discussion; URLs are the canonical places to verify, not all were re-fetched. Items marked (verify) are least certain. Budget numbers are estimates, not measured.

## 1. Techniques that most improve quality

### Grain window
- Hann: the safe default. Overlap-add of Hann at 50 % or 75 % overlap sums to a constant, so no amplitude modulation at fixed rate. Cost: one table lookup (256-512 pt, linear interp) or a parabola approximation.
- Tukey / trapezoid (flat top, short fades): keeps transients and "body" at big sizes; less smear. Used for rhythmic/short-loop modes where grains should sound like slices. Fade of >= 2-5 ms is enough to kill clicks.
- Gaussian: smoothest spectrum (least sidebands), good for pitch-shifted clouds; needs a table, same cost as Hann.
- Asymmetric (fast attack, long decay; or reverse): gives "plucked" or "reversed-swell" grains. Cheap (two-segment table, skew parameter). Reverse grains with a rising window sound like reverse reverb.
- Rule of thumb from Bencina: window choice trades spectral response, shape flexibility and cost; precompute tables, step a phase increment per grain, never compute per sample transcendental functions.
- Clouds heritage: Hann-like table per grain with density-dependent gain compensation (covered by the other agents; not repeated).

### Overlap and normalisation
- Overlap ratio = grain length / inter-onset time. Gain should scale ~1/sqrt(overlap) for random (uncorrelated) grain sums, ~1/overlap for deterministic phase-aligned sums. Use 1/sqrt for stochastic clouds; compensate smoothly (slew the gain) so density changes do not pump.
- Add a soft limiter / tanh on the return rather than hard per-grain normalisation; peaks from coincident grains are the main source of harshness.
- Cap voices (e.g. 16-24 grains on M4); steal the oldest with a fast fade, never cut.

### Interpolation for pitch shifting
- Linear: cheapest; audible aliasing/HF dulling when shifting up, worst for pure tones. Clouds uses it for most paths (verify against the Clouds agents).
- Hermite (4-point cubic): ~2-3x linear cost, a clear step up; at 48 kHz on an M4F with 16-24 grains it is affordable (about 10-15 cycles/sample/grain with FPU; roughly 24 grains x 48k x 15 = 17 MHz = ~10 % CPU, estimate).
- Windowed sinc (8-16 taps): only for the pitch-up octave voices if CPU remains; polyphase table of 32-64 phases. Likely too expensive for all grains.
- Practical: Hermite for grains with |pitch| > ~3 semitones or when stereo, linear when pitch ratio == 1. Down-shifts are benign; up-shifts need anti-alias: either store the buffer slightly lowpassed or low-pass the write path (a 1-pole at ~0.4 fs is a cheap compromise).
- Store buffer as 16-bit (Clouds does) and convert on read; halves RAM so more seconds fit in ~126 KB (~1.3 s mono at 48 kHz in 16-bit stereo-pair... i.e. about 0.65 s stereo 16-bit; plan the buffer length accordingly, and consider 24 kHz internal storage for long freezes (verify with RAM budget)).

### Anti-buzz
- Periodic grains at audio-rate produce pitched buzz. Fixes: (a) jitter inter-onset time by 10-50 % (Poisson-ish "density" mode), (b) randomise grain size +-20-30 %, (c) randomise start position within a small spray window, (d) vary window shape per grain. 
- Keep a "deterministic" mode too: for rhythmic repeats you want regular onsets.
- Do not use a single global random seed per block; draw a fresh value per grain from a fast LCG/xorshift (negligible cost).

### Click-free freeze
- Freeze = stop write head. Clicks occur at the write-head discontinuity if grains read across it. Fix: crossfade the grain read positions so none cross the write pointer (clamp positions to [write - size, write - guard]), or fade the final N ms of recorded input to zero before stopping (write-side fade ~5-10 ms), or on freeze copy the last N ms into a loop with equal-power crossfade at the seam (Morphagene "splice" / Mood loop approach).
- Unfreeze: crossfade input back in over 10-50 ms rather than hard resuming write.
- Freeze-on-gate must latch the position quantised to a zero crossing or use the write-side fade.

### Stereo decorrelation
- Per-grain pan (random in +-width, equal-power) is the single cheapest large widening effect.
- Different read positions for L and R (offset by a few ms to tens of ms, set by spread) gives Haas-style width without comb filtering when grains are windowed.
- Tiny random pitch detune per channel (+-3-8 cents) widens strongly with Hermite interpolation.
- Always check mono compatibility: keep the sum of pans equal-power, limit L/R offset < ~25 ms for non-echo width.
- Cheap post-diffusion allpass chains with different delays per channel also decorrelate (see below).

### Feedback with filtering and ducking
- Feeding the return back to the buffer input gives evolving, self-regenerating textures (Clouds FEEDBACK, Microcosm, Mood). Make it safe: HP at ~100-200 Hz in the loop (prevents LF buildup), LP at 4-8 kHz (tape-style darkening, tames shimmer), soft clip (tanh) in the loop, and gain < 1 with a hard cap (~0.95-0.98).
- Ducking: lower the feedback gain (not the return) while new dry input is loud, via an envelope follower; keeps the cloud from smearing over new notes. Cheap (one follower, one multiply).
- Ducking the return itself against the dry signal (sidechain-style, 20-60 ms attack, 200-600 ms release) is a classic reverb/delay trick for clarity of the dry synth. See section 3.

### Diffusion after grains
- 2-4 series allpass filters (short delays 5-40 ms, g~0.5-0.7) smear grain edges into a "cloud", and hide window artifacts. Cost ~ 4 delay-line taps per channel: negligible vs. grains. Clouds-family reverb is already a diffusor chain; a mini version (1 allpass pair) on the grain output is far cheaper than a full reverb and is the main enabler of the "granular reverb" sound (Supermassive-style, see section 2).
- Optionally modulate delay times with a slow LFO (0.1-0.5 Hz, +-0.5 ms) to avoid metallic ringing.

### Shimmer
- Octave-up (or fifth/octave) grains read from buffer and fed back into the buffer input (through LP) yields the classic ever-rising shimmer. Needs a pitched-up grain voice with good interpolation (Hermite) and a feedback LP at ~5-6 kHz to prevent aliasing buildup. Limit feedback so the stack decays (~0.6-0.8 per pass).
- Cost is just "a few grains at ratio 2.0 + feedback"; no extra engine.
- Valhalla Shimmer-style quality comes largely from the feedback filtering and diffusion, not the pitch shifter (verify, Sean Costello blog).

### Pitch quantisation
- Quantise the per-grain random pitch to a small interval set (0, +7, +12, -12, -5; or scale-aware). Random pitch spray otherwise sounds detuned/out of tune; quantised it sounds like harmonised chords. Cheap (table lookup -> ratio, pow2 table). Clouds has a version via pitch + "quality"; Microcosm's Glide/Shimmer-ish modes and Arbhar's pitch quantiser (verify) do this.

### Reverse grains
- Read pointer decrements. Needs a symmetric or reverse-skewed window. Per-grain probability of reverse (e.g. 0-50 %). Trivial cost; very strong effect in clouds ("reverse swell"). Mind that reversed grains near the write head read newest samples first, so keep position offset > grain length.

### Granular delay (grains locked to a delayed write head)
- Position = write head minus delay time D; grains of size S replayed at D, with feedback. With size ~ D this is a conventional delay with pitch/texture mods; with S << D it is a "smeared" delay. Add D quantised to tempo/trigger intervals for rhythmic echo.
- Quantised, locked position avoids chorus-like artifacts of free-running position.

### Tempo/trigger-synced grains
- Trigger grains from external gate or clock (Clouds trig input; here the synth's own gate/clock) with swing-free subdivisions; derive size from clock period (size = period/n). Microcosm "subdivision" and Mood "tempo-synced" modes rely on this.
- Cost: a clock-period measurement (one counter) and a divider table.

## 2. Signature features of the best products (the "wow" list)

| # | Feature | Where | Why it wows | Cost for us |
|---|---------|-------|-------------|-------------|
| 1 | Subdivided/rhythmic grain patterns (grain size and trigger locked to tempo; patterns of repeats) | Microcosm (Pattern, Seq, Mosaic), Mood (tempo-sync) | Turns granular chaos into rhythm that sits with a track | Low-med: clock measure + divider + pattern table (16 steps, bitmask) |
| 2 | Micro-looper / freeze-and-loop of the last 0.1-2 s with crossfaded seam, with pitch/reverse on loop | Mood (Micro-loop), Microcosm (Hold), Morphagene (splice) | Instant playable "stutter/sustain" | Low: write-stop + seam crossfade, we already need freeze |
| 3 | Huge washes: grains + dense diffusion + long feedback + shimmer | Supermassive, Valhalla Shimmer, Eventide Blackhole/H90 granular (verify), Microcosm Haze/Shimmer | "Instant ambient" | Med: diffusion allpass chain + feedback filters; do not need a real reverb |
| 4 | Pitch-quantised grain clouds (octave/fifth stacks, shimmer, harmonisers) | Microcosm Glide/Shimmer, Particle, Clouds pitch | Musical chord from one note | Low-med: Hermite interp + interval table |
| 5 | Spray/position scanning with spatial spread (grain position sweeps through the buffer, per-grain pan) | Arbhar (scan/spread), Nebulae, Morphagene (gene-size/slide) | Alive, moving, wide texture | Low |
| 6 | Playable time-stretch/scrub of recorded material (decoupled position and pitch) | Morphagene, Nebulae, Output Portal (Portal "granular" macro), Granulator | Textural morph between "sound" and "texture" | Low-med; we mostly have live input so becomes freeze+scan |
| 7 | Gesture-triggered grains (grain bursts on trigger with envelope) | Arbhar (grain events per trigger), Data Bender (glitch/rewind/stutter events), Tasty Chips GR-1 (live scrubbing) | Percussive/granular hits, tied to playing | Low-med: trigger spawns N grains; see section 3 |
| 8 | Controlled glitch/corruption (stutter, bit/sample glitch, tape-stop/rewind) | Data Bender, Mood (Stretch/Dream), Chase Bliss Habit (loop capture) | Character, "broken" tone | Med; optional |

Notes: Mood and Habit are conceptually "always-listening micro-looper" with wet/dry ducked mixing; their sound comes mostly from loop-length-as-pitch-and-time tricks plus a lo-fi/filter on the loop (verify features on chasebliss.com). Microcosm ("11 effects in four categories", Micro Loop / Multidelay, tempo from time knob and MIDI clock, Hold function, per Sound On Sound) is the best model for "granular as playable fx".

## 3. Ideas specific to a synth voice feeding the effect

- Note-triggered grain bursts: on note-on, force a burst of N grains (pos = newest, short) with pitch picked from the interval set relative to the played note. Gives "echo of the attack" that fits each note. Cost: low.
- Pitch follows note intervals: since we know the note, quantise grain pitch to intervals relative to it (octave, fifth, third) and keep ratios musical regardless of the input. Even better: grains replay at ratios chosen from the current scale of the synth. No pitch tracking necessary (big win vs. the original module that must live with arbitrary audio).
- Gate-driven freeze: freeze while a key/gate is held beyond a threshold (or a dedicated latch); unfreeze on release with a crossfade. Alternative: freeze the previous note when a new note starts -> "pad-from-last-note" behaviour. Cost: low (flag + write fade).
- Envelope follower ducking: follower on the dry (post-voice) signal drives return gain (duck) and optionally feedback gain. With the voice's own ADSR available, a cheaper route: duck from the voice's envelope/gate directly, no follower at all. Cost: negligible.
- Gate-synced grain size: size = gate period / n if notes are rhythmic; else tempo from clock.
- Note-length-aware freeze: record only while the note sounds (write head gated by envelope) -> buffer contains clean notes, not silence; the cloud's texture matches the playing.
- Per-voice send accent: velocity scales send amount (opt.), so accents bloom into the cloud.
- Retune on note: when the pitch shift is note-relative the cloud follows a melody without detuned smear; tune spray detune to cents-level only.

## 4. Recommended feature set (impact / cost for ~25-35 % CPU, 126 KB RAM)

Ranked (best first):
1. Core stereo grain cloud with Hann/Tukey blend window, jittered onsets, size jitter, per-grain pan, Hermite for pitch != 1, 16-24 grains, 1/sqrt gain norm. (high impact, baseline cost)
2. Diffusion allpass (2 per channel) + feedback with HP/LP/tanh and duck from voice envelope. (high impact, low cost)
3. Pitch quantisation to intervals relative to the played note (0, +-12, +7, -5, +5), shimmer via fed-back octave grains. (high, low-med)
4. Freeze with crossfaded seam, latched on gate / dedicated toggle. (high, low)
5. Tempo/gate-synced rhythmic grains with subdivision pattern (size and trigger divisions). (high, med)
6. Reverse probability + asymmetric window skew. (med, very low)
7. Note-triggered burst. (med, low)
8. Stereo spread (L/R offset + detune). (med, very low)
Skip initially: sinc interpolation, glitch/Data-Bender style corruption, long sample stretching.

Budget sketch (estimate): grains 24 x Hermite ~ 10-12 % CPU; diffusion + feedback + filters ~ 2-3 %; total well within 25-35 % even with the synth voice. Keep a CPU guard that reduces max grain count dynamically (the project already has an overload guard).
RAM sketch: stereo 16-bit buffer ~ 100 KB = ~0.5 s stereo at 48 kHz (or ~1 s at 24 kHz storage); diffusion ~ 8 KB; leaves slack. Verify against actual RAM map.

### Control mapping proposal

Principle: no extra screens (project decision). Faders = what you perform, knobs = what you shape. Everything consolidated so default positions already sound good.

Main layer (2 send faders; replace delay/reverb sends):
- Fader 1: SEND (amount of dry into the granular input; also the loudness of the return). Optional: also scales feedback slightly so more send = longer tail.
- Fader 2: RETURN BLEND / CLOUD MORPH. A single macro bringing in progressively: density up, size up, diffusion up, feedback up (from "sparkly grains" to "wash"). One macro gives the "wow" without menus. Lower end = short, rhythmic grains; top = Supermassive-style wash.
  (Alternative: Fader 2 = FEEDBACK/FREEZE-amount, with freeze at top. Prefer macro above and put freeze on the shift layer.)

Shift layer (4 faders + 4 knobs + 1 large knob):
- Fader S1: SIZE (grain length 5 ms .. 500 ms, log). 
- Fader S2: DENSITY / RATE (random <-> synced; at left stochastic, at right clock-synced subdivisions; centre-detent = sync off; shows a subdivision when clocked).
- Fader S3: PITCH SET (selects interval set: unison / octave / fifth+octave / chord stack / shimmer-up; relative to the played note) with interval spread amount on knob K3.
- Fader S4: FEEDBACK (with built-in HP/LP/tanh limiting and note duck).
- Knob K1: SPREAD (per-grain pan + L/R offset + detune).
- Knob K2: JITTER/SPRAY (position spray + onset jitter + size random).
- Knob K3: PITCH AMOUNT (probability that a grain gets the interval-set pitch vs. unison; 0 = clean, 100 % = full harmonised).
- Knob K4: DIFFUSION / TONE (diffusion amount at left, LP cutoff of return at right; or a bipolar knob: left = darker, right = brighter).
- Big knob: FREEZE POSITION / SCAN (reads position inside the frozen/recorded buffer; at hard stop-left = live, turning right = freeze & scan). That keeps freeze playable with one gesture and replaces a latch button. Optional: big knob press -> latch freeze toggle if hardware allows.

Hidden/automatic behaviours (no controls): window blend auto-linked to size (short = Tukey, long = Hann), gain normalisation, duck from voice envelope, reverse probability tied to SPRAY, note-triggered burst always on at low level, freeze seam crossfade.

Default state: SEND ~ 25 %, morph ~ 40 %, size ~ 80 ms, density mid, pitch set = octave, feedback ~ 30 %, spread 50 %: should sound good from the first touch.

## 5. Sources (start points; confirm details where marked)
- Bencina, "Implementing Real-Time Granular Synthesis" (Audio Anecdotes III, 2006): https://www.rossbencina.com/code/granular-synthesis (index of chapter, verify URL) ; related Collidoscope usage: https://code.soundsoftware.ac.uk/hg/opencollidoscope/annotate/tip/CollidoscopeApp/include/PGranular.h
- Roads, Microsound (MIT Press 2001): https://mitpress.mit.edu/9780262681544/microsound/
- Truax, Granular synthesis: https://www.sfu.ca/~truax/gran.html
- Granular overlap/normalisation (Psi = L/dt): https://arxiv.org/pdf/2301.10210
- Subsample-precise granular synthesis (CCRMA): https://ccrma.stanford.edu/~berlach/220c/granular.html
- Hologram Microcosm: https://www.hologramelectronics.com/microcosm ; Sound On Sound review https://www.soundonsound.com/reviews/hologram-electronics-microcosm ; https://synthanatomy.com/2020/02/microcosm-new-super-creative-granular-looper-pedal-from-hologram.html
- Make Noise Morphagene manual: https://www.makenoisemusic.com/modules/morphagene
- Instruo Arbhar: https://instruomodular.com/product/arbhar/
- Qu-Bit Nebulae / Data Bender: https://www.qubitelectronix.com/ (product pages)
- Chase Bliss Mood / Habit: https://www.chasebliss.com/
- Red Panda Particle: https://www.redpandalab.com/
- Valhalla Supermassive / Shimmer (Sean Costello blog): https://valhalladsp.com/
- Eventide Blackhole/H90: https://www.eventideaudio.com/
- Output Portal: https://output.com/products/portal
- Tasty Chips GR-1: https://www.tastychips.net/
- softcut / norns: https://monome.org/docs/norns/ ; llllllll.co threads on Clouds quality (search "clouds grain quality" at https://llllllll.co/)
- Muffwiggler / KVR threads on Clouds flaws: not fetched; search recommended.
- Mutable Instruments Clouds source: https://github.com/pichenettes/eurorack/tree/master/clouds (covered by other agents).

## 6. Owner goals: "scatter, wide open" (Blade Runner) sound and ONE macro knob

Research note: no extra web research done for this section beyond prior knowledge (Vangelis/CS-80 lore, Lexicon 224 character, Valhalla Shimmer/Supermassive design notes, Plaits/Beads philosophy). Treat the anchor numbers as a starting design to tune by ear, not as measured facts.

### 6.1 How the Blade Runner sound is made (and the grain equivalent)
- Source: Yamaha CS-80 brass/pad (polyphonic, slow attack, ribbon pitch slides, per-voice ring-mod/filter movement) into big plate/hall reverbs and long tape-style delays (Vangelis worked with EMT plates / Lexicon-class halls; the CS-80 soundtracks are wet, dark-warm, slowly blooming) (verify on Sound On Sound "Vangelis CS-80" features, https://www.soundonsound.com/).
- What makes it "wide open": (a) slow attack and long release so the tail is the sound, (b) very dense late reverb with slow modulation (Lexicon 224/480 chorused tails, no metallic ring), (c) stereo decorrelation of the tail, (d) low-mid warmth with the top gently rolled off, (e) occasional octave/fifth glints (CS-80 brass is harmonically rich; shimmer adds the "air").
- Granular equivalent (what we implement):
  1. Big spray: read positions scattered over the whole buffer window (hundreds of ms to full buffer), not near the write head, so the cloud is smeared in time.
  2. Wide per-grain pan: uniform random pan across +-100 %, equal-power; plus 5-25 ms L/R read offset and +-3-8 cent detune per channel.
  3. Long grains (150-500 ms) with Hann/Gaussian windows and high overlap (6-12) so grains fuse into a continuous wash instead of a texture; window skew gives soft swells.
  4. Pitch set: mostly unison with probability-weighted -12, +7, +12 (fifths/octaves); upward grains go through feedback LP so the shimmer decays.
  5. Feedback 0.5-0.8 with HP ~150 Hz, LP 3-6 kHz, tanh; duck on new notes.
  6. Diffusion: 3-4 allpass per channel, slow LFO modulation (0.1-0.4 Hz, small depth) for the Lexicon-like living tail; slow motion also on spray centre and on pan distribution (LFO/random walk, 20-60 s periods).
  7. Dark tone: tilt LP on return (e.g. 5 kHz) plus a gentle low shelf lift.

### 6.2 Macro-knob designs in the wild (what to borrow)
- Mutable Plaits/Beads: one knob is "character", underlying parameters moved along curated, non-linear paths; Beads/Clouds quality knobs jump between grain engines (covered by the other agents). Lesson: the path is authored, not linear.
- Hologram Microcosm: effect-per-preset with 4 variations (A-D) and a few shared controls; the Activity/Repeats knobs act as macros per effect. Lesson: same knob, different meaning per mode; here we make one continuous path instead.
- Chase Bliss Mood / Habit: a blend/clock control that changes the character (time/loop length) while the other controls stay musical (https://www.chasebliss.com/). Lesson: let the macro drive time/pitch coupling.
- Valhalla Supermassive: named "modes" (e.g. Gemini, Hydra, Capricorn) act as authored characters selected from a list with the same controls (https://valhalladsp.com/). Lesson: anchors = named characters.
- Arturia/Elektron-style macros: each macro is a set of curves (min/max per target, with per-target shaping) layered over base parameters. Implement as a table of anchors plus interpolation.

### 6.3 Concrete anchor table (macro MOOD, 0..1, 8 anchors)

Parameters: Size (ms) | Density (grains/s, jitter %) | Spray (% of buffer span) | Pitch set with probabilities | Reverse % | Width (pan%) | Feedback | Diffusion (0-1) | Tone (LP kHz) | Mod depth/rate

| # | MOOD | Theme | Size | Density | Spray | Pitch set (prob) | Rev | Width | FB | Diff | LP | Mod |
|---|------|-------|------|---------|-------|------------------|-----|-------|----|------|----|-----|
| 0 | 0.00 | Dark / ominous | 400 | 6, 40 % | 70 | -12 (45), 0 (45), -24 (10) | 15 | 60 | 0.75 | 0.8 | 1.8 | deep 0.08 Hz |
| 1 | 0.14 | Melancholic | 250 | 10, 35 % | 50 | -12 (20), 0 (55), +3m (15), +7 (10) | 15 | 70 | 0.65 | 0.7 | 3.0 | med 0.15 Hz |
| 2 | 0.29 | Nostalgic / warm (tape) | 160 | 14, 30 % | 35 | 0 (60), +7 (15), +12 (10), -12 (15) | 10 | 80 | 0.55 | 0.6 | 4.0 | wow 0.5 Hz, +-6 cents |
| 3 | 0.43 | Blade Runner wash | 350 | 18, 50 % | 90 | 0 (45), +7 (20), +12 (20), -12 (15) | 20 | 100 | 0.72 | 0.85 | 4.5 | slow 0.12 Hz |
| 4 | 0.57 | Hopeful / airy | 120 | 24, 40 % | 60 | 0 (35), +12 (30), +7 (15), +19 (10), +4 (10) | 5 | 100 | 0.6 | 0.7 | 7.0 | light 0.25 Hz |
| 5 | 0.71 | Euphoric / shimmering | 90 | 30, 40 % | 55 | +12 (40), +19 (15), +7 (15), 0 (30) | 5 | 100 | 0.78 | 0.8 | 9.0 | med 0.3 Hz |
| 6 | 0.86 | Restless / sparkling | 40 | 50, 70 % | 80 | +12 (25), +24 (15), +7 (20), -5 (15), 0 (25) | 30 | 100 | 0.5 | 0.4 | 10 | fast 1 Hz |
| 7 | 1.00 | Chaotic / glitchy | 12 | 80, 90 % | 100 | random in +-12/+-7/+-5 set, 0 (20) | 50 | 100 | 0.4 | 0.2 | 12 | random walk, fast |

Notes: the pitch sets are semitone intervals relative to the played note (see section 3), "(prob)" sums to 100. Up-pitched weights fall off at the dark end to keep it ominous; the 0.43 anchor is the owner's target sound and sits mid-knob where it is easy to find (and is the default). Values are a first draft; tune size/FB/LP by ear first.

### 6.4 Interpolation (no clicks, no buffer jumps)
- Continuous values (size, density, spray, width, FB, diffusion, LP, mod): interpolate in a perceptual domain (log for size, density, LP; linear otherwise) with a smoothstep/Catmull-Rom between adjacent anchors (C1 continuity avoids kinks). Then one-pole slew each target (tau 30-100 ms for FB/LP/diffusion, 150-300 ms for size/density) in the audio-block loop.
- Pitch set: keep a table of intervals (e.g. -24, -12, -5, 0, +3, +4, +7, +12, +19, +24) and a probability weight per interval; interpolate the weights (linear, then renormalise) so the knob cross-fades probabilities rather than switching sets. Pitch is chosen per grain at birth, so it never glitches in flight.
- Size changes apply to newly born grains only; running grains finish with their own window. Never retarget a running grain's read pointer or window length.
- Read positions/spray: spray scales the offset drawn at grain birth; the buffer write head is untouched, so no buffer jumps. Cap offset below buffer length minus (grain length x max pitch ratio) to avoid reading across the write head.
- Reverse and pan: probabilities interpolated, drawn at birth.
- Feedback and diffusion: slew gain; never change allpass delay lengths abruptly (modulate slowly or crossfade two lines). Keep delay lengths fixed and let the macro change only gains/LFO depth.
- Hysteresis/jitter: low-pass the knob ADC (about 20 ms) and add a deadband so noise does not zip.
- Optional: soft "gravity" toward anchors is not needed; smooth curves suffice.

### 6.5 Making the same knob evolve differently per input
Analysis blocks (all cheap, one pass per audio block, about 1 % CPU):
- Envelope follower (fast attack 5 ms, slow release 200 ms) and a slow one (1 s): ratio = transient-ness. Pluck (fast decay) vs. pad (steady).
- Brightness: one-pole HP/LP energy ratio or zero-crossing rate gives a spectral-centroid proxy. Bright input raises the effective LP and darkens the macro less; dark input keeps shimmer weight down.
- Transient detector: fast/slow env ratio > threshold fires a burst of N grains (N and size tied to MOOD; at dark end few long grains, at chaotic end many tiny ones) and a short feedback duck.
- Note info from the voice (note number, gate, velocity) replaces pitch tracking: interval sets are note-relative; velocity scales burst count.
- Mappings that make pluck != pad at same MOOD:
  1. effective MOOD += k * (transient-ness - 0.5) (a pluck nudges toward the energetic anchors for a moment; a held pad drifts toward the washes), with slow slew so the change is a swell not a jump;
  2. density scales with input envelope (more grains while sound is present, tail thins when it fades) but a floor keeps the tail alive;
  3. feedback and spray open up with sustained level (pads bloom), duck on transients (plucks keep their attack);
  4. while gate is held and level is steady, spray centre drifts by a slow random walk -> pad evolves; with plucks the cloud is mostly tail.
- Keep modulation amounts to +-0.15 of MOOD so the owner still hears the knob as the dominant control.

### 6.6 Control mapping update (supersedes section 4 mapping where it conflicts)
- Macro MOOD = the large knob (TUNE position in the FX layer), always live; it drives the 8-anchor table above.
- Send layer: Fader 1 = SEND (input level to the effect); Fader 2 = RETURN / WET LEVEL (or MOOD depth-of-effect: attenuates the macro-driven parameters toward neutral so low = subtle shimmer, high = full theme).
- Shift layer (offsets on top of the macro, each +-range around the anchor value, so the macro stays the main control):
  - F S1 SIZE offset, F S2 DENSITY offset, F S3 FEEDBACK/TAIL offset, F S4 FREEZE (top = latch freeze with seam crossfade, position by the large knob in the shift layer).
  - K1 SPREAD (width), K2 SPRAY offset, K3 PITCH amount (probability scale for interval picks), K4 TONE (LP offset, bipolar).
  - Large knob in the shift layer: SCAN (position within frozen buffer) as in section 4.
- Reactivity amount (section 6.5): fixed internal constant; a user control is optional (K3 secondary or a hidden shift-layer long-press).
- Per-anchor defaults mean default MOOD = 0.43 (Blade Runner wash) sounds right on power-up.

### 6.7 Cost
- Anchor interpolation: a few dozen multiplies per block, negligible. Analysis blocks about 1 %. Added diffusion modulation and bursts are small. Higher grain counts at the chaotic end (density 80 with 12 ms grains) have a low average overlap (about 1) so CPU stays near the average case; at wash anchors overlap is highest (about 6-8) because of the long grains, so CPU peak is at anchors 3 and 5; bound with the existing overload guard.
