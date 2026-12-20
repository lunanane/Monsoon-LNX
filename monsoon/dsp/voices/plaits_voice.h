// Monsoon-LNX: the Mutable Instruments Plaits engines as Monsoon voices.
//
// The Plaits code in plaits/ is (c) Emilie Gillet, MIT licence (see NOTICE.md).
// This wrapper does the part of plaits::Voice (plaits/dsp/voice.cc) that a
// voice needs, with the TRIG input patched and the TIMBRE/FM/MORPH CV inputs
// unpatched: the trigger, the internal decay envelope and its modulation of
// FM, TIMBRE and MORPH through the attenuverters, the per-engine out/aux gains
// (a negative gain means: through a limiter, at unity), and the six-op patch
// loading (all 96 built-in patches on HARMONICS). Plaits' low-pass gate is NOT
// here: Monsoon's own filter, envelope and VCA follow every voice. Plaits'
// 1 ms trigger delay is dropped too (Monsoon's envelope starts in the same
// block). The output is not inverted (Plaits inverts for its output stage).
//
// Controls (all 0..1; what HARMONICS/TIMBRE/MORPH do per engine is listed below):
//   TIMBRE (WET in DISP)  -> TIMBRE          COLOR (STER in DISP) -> MORPH
//   x0 TUNE     -> HARMONICS
//   x1 POSITION -> FM amount from the internal envelope, bipolar (0.5 = 0)
//   x2 DENSITY  -> TIMBRE modulation amount, bipolar
//                  (CHIPTUNE: its envelope shape, as on Plaits)
//   x3 SIZE     -> MORPH modulation amount, bipolar
//   x4 TEXTURE  -> DECAY of the internal envelope
//   x5 FBK      -> OUT/AUX: 0 = OUT on both sides, 0.5 = OUT left + AUX right,
//                  1 = AUX on both (continuous, equal power)
//   x6 RVB      -> ACCENT / level (the strike strength of the percussive engines;
//                  0.8 = Plaits with LEVEL unpatched)
// SPEECH, as on Plaits with TRIG patched: x1 = intonation (prosody), x3 = speed.
//
// Per engine (bank index: HARMONICS / TIMBRE / MORPH; AUX):
//  10 VCF      resonance + slope (24 dB left, 12 dB right) / cutoff / saw -> square -> pulse, sub at both ends; AUX high-pass
//  11 PDIST    modulator ratio / distortion amount / asymmetry (pulse width); AUX unsynced variant
//  12 SIXOP    patch, 96 DX7 patches (3 banks x 32) / brightness (modulator levels) / envelope + LFO time stretch; AUX = OUT
//  13 TERRAIN  terrain (8, crossfaded) / orbit radius / orbit offset; AUX a sine phase-modulated by the terrain
//  14 STRMACH  chord / chorus-filter: LP cutoff, ensemble on both sides of noon / registration (waveform mix); OUT/AUX = voices split L/R
//  15 CHIP     chord / arpeggio pattern + range (each trigger steps the arpeggio) / pulse width; AUX bass; x2 = envelope shape
//  16 VA       detune of the 2 waves / square: narrow pulse -> square -> hard-sync formants / saw: triangle -> saw -> notched; AUX sync pair
//  17 WSHAPE   waveshaper curve / fold amount / waveform asymmetry; AUX another folder
//  18 FM2      frequency ratio / modulation index / feedback (left: modulator self-FB, right: chaotic phase FB); AUX sub
//  19 GRAIN    formant 1:2 ratio / formant frequency / formant width + shape; AUX windowed-sine "filtered waveform" (Braids Z)
//  20 ADDITIVE number of spectral bumps / index of the loudest harmonic / bump shape (flat -> peaked); AUX organ drawbars
//  21 WAVETBL  bank (4 interpolated + 4 stepped) / row / column; AUX lo-fi (5-bit) version
//  22 CHORDS   chord type / inversion + transposition / waveform (drawbar organ -> wavetable scan); AUX root note only
//  23 SPEECH   formant -> SAM -> LPC vowels, then word banks / species (formant shift) / phoneme or word segment; AUX raw excitation
//  24 SWARM    pitch randomisation / grain density / grain duration + overlap; AUX sine swarm
//  25 NOISE    filter LP -> BP -> HP / clock frequency / resonance; AUX two band-passes, spaced by HARMONICS
//  26 PARTICLE frequency randomisation / density / all-pass reverb (left) -> resonant band-pass (right); AUX raw dust
//  27 STRING   inharmonicity, material / excitation brightness + dust density / decay; AUX raw exciter
//  28 MODAL    inharmonicity, material / excitation brightness + dust density / decay; AUX raw exciter
//  29 KICK     attack sharpness + overdrive / brightness / decay; AUX 808 kick
//  30 SNARE    tone : noise balance / balance of the drum modes / decay; AUX 808 snare
//  31 HIHAT    metallic : noise balance / high-pass cutoff / decay; AUX 808 hi-hat
// Already enveloped (decay on MORPH, the Monsoon envelope opens and closes on
// top): SIXOP, CHIP, STRING, MODAL, KICK, SNARE, HIHAT and SPEECH's words.
//
// RAM: one engine object plus the buffer it allocates from live in region_
// (the largest user is the particle engine's diffuser, 16 KB). The whole voice
// sits in the bank's shared arena (bank.cc); only the selected voice exists.

#ifndef MONSOON_DSP_VOICES_PLAITS_VOICE_H_
#define MONSOON_DSP_VOICES_PLAITS_VOICE_H_

#include "monsoon/dsp/voice.h"

#include "stmlib/dsp/filter.h"
#include "stmlib/dsp/limiter.h"
#include "stmlib/utils/buffer_allocator.h"

#include "plaits/dsp/envelope.h"
#include "plaits/dsp/engine/engine.h"

namespace monsoon {

enum PlaitsModel {
  PLAITS_VA_VCF,
  PLAITS_PHASE_DISTORTION,
  PLAITS_SIX_OP,
  PLAITS_WAVE_TERRAIN,
  PLAITS_STRING_MACHINE,
  PLAITS_CHIPTUNE,
  PLAITS_VIRTUAL_ANALOG,
  PLAITS_WAVESHAPING,
  PLAITS_FM,
  PLAITS_GRAIN,
  PLAITS_ADDITIVE,
  PLAITS_WAVETABLE,
  PLAITS_CHORDS,
  PLAITS_SPEECH,
  PLAITS_SWARM,
  PLAITS_NOISE,
  PLAITS_PARTICLE,
  PLAITS_STRING,
  PLAITS_MODAL,
  PLAITS_BASS_DRUM,
  PLAITS_SNARE_DRUM,
  PLAITS_HI_HAT,
  kNumPlaitsModels
};

// Engine object + its buffer. Measured (test/voices/test_plaits.cc prints
// every engine's need): particle 224 + 16384 bytes is the largest.
const size_t kPlaitsRegionSize = 16640;

// The stock x0..x6 of each model (selecting the voice loads them).
extern const float kPlaitsDefaults[kNumPlaitsModels][kNumVoiceExtras];
extern const char* const kPlaitsNames[kNumPlaitsModels];

class PlaitsVoice : public Voice {
 public:
  explicit PlaitsVoice(uint8_t model) : model_(model < kNumPlaitsModels ? model : 0) { }
  ~PlaitsVoice() { }

  virtual void Init();
  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size);

  // Host tests: builds `model` into `buffer` and returns the bytes it used
  // (engine object + allocations), or 0 if an allocation failed.
  static size_t MeasureEngine(uint8_t model, uint8_t* buffer, size_t size);

 private:
  static plaits::Engine* Build(uint8_t model, uint8_t* region, size_t size,
                               stmlib::BufferAllocator* allocator);
  void RenderBlock(const VoiceParameters& p, bool trigger, float* out_l,
                   float* out_r, size_t size);

  uint8_t model_;
  plaits::Engine* engine_;
  float out_gain_, aux_gain_, level_;
  plaits::DecayEnvelope decay_envelope_;
  stmlib::Limiter out_limiter_, aux_limiter_;
  stmlib::DCBlocker out_dc_, aux_dc_;
  float out_[plaits::kMaxBlockSize];
  float aux_[plaits::kMaxBlockSize];
  stmlib::BufferAllocator allocator_;
  uint8_t region_[kPlaitsRegionSize] __attribute__((aligned(8)));
};

}  // namespace monsoon

#endif  // MONSOON_DSP_VOICES_PLAITS_VOICE_H_
