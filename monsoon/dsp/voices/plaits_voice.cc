// Monsoon-LNX: the Plaits engines as Monsoon voices (see plaits_voice.h).
// Follows plaits/dsp/voice.cc (c) Emilie Gillet, MIT licence.

#include "monsoon/dsp/voices/plaits_voice.h"

#include <math.h>
#include <new>

#include "stmlib/dsp/dsp.h"
#include "stmlib/dsp/units.h"

#include "plaits/dsp/engine/additive_engine.h"
#include "plaits/dsp/engine/bass_drum_engine.h"
#include "plaits/dsp/engine/chord_engine.h"
#include "plaits/dsp/engine/fm_engine.h"
#include "plaits/dsp/engine/grain_engine.h"
#include "plaits/dsp/engine/hi_hat_engine.h"
#include "plaits/dsp/engine/modal_engine.h"
#include "plaits/dsp/engine/noise_engine.h"
#include "plaits/dsp/engine/particle_engine.h"
#include "plaits/dsp/engine/snare_drum_engine.h"
#include "plaits/dsp/engine/speech_engine.h"
#include "plaits/dsp/engine/string_engine.h"
#include "plaits/dsp/engine/swarm_engine.h"
#include "plaits/dsp/engine/virtual_analog_engine.h"
#include "plaits/dsp/engine/waveshaping_engine.h"
#include "plaits/dsp/engine/wavetable_engine.h"
#include "plaits/dsp/engine2/chiptune_engine.h"
#include "plaits/dsp/engine2/phase_distortion_engine.h"
#include "plaits/dsp/engine2/six_op_engine.h"
#include "plaits/dsp/engine2/string_machine_engine.h"
#include "plaits/dsp/engine2/virtual_analog_vcf_engine.h"
#include "plaits/dsp/engine2/wave_terrain_engine.h"

namespace monsoon {

using namespace plaits;

// x0 HARMONICS, x1 FM env, x2 TIMBRE env, x3 MORPH env, x4 DECAY, x5 OUT/AUX, x6 ACCENT.
// Plaits' panel at noon (attenuverters at 0, LEVEL unpatched = accent 0.8),
// with AUX on the right where it is a variant of the same sound (stereo).
const float kPlaitsDefaults[kNumPlaitsModels][kNumVoiceExtras] = {
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // VA-VCF (AUX = the high-pass)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.8f },  // phase distortion (AUX = unsynced)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // six-op (OUT = AUX), patch 49 of 96
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.8f },  // wave terrain
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.8f },  // string machine (voices split L/R)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // chiptune (AUX = bass)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // virtual analog
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.8f },  // waveshaping (AUX = other folder)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // 2-op FM (AUX = sub)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // grain / formant
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // additive
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // wavetable (AUX = lo-fi)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // chords (AUX = root)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // speech
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.8f },  // swarm (AUX = sine swarm)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // filtered noise
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // particle (AUX = raw dust)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // string
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // modal
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // bass drum (AUX = 808)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // snare (AUX = 808)
  { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.8f },  // hi-hat (AUX = 808)
};

const char* const kPlaitsNames[kNumPlaitsModels] = {
  "vcf", "pdist", "sixop", "terrain", "strmach", "chip",
  "va", "wshape", "fm2", "grain", "additive", "wavetbl", "chords", "speech",
  "swarm", "noise", "particle", "string", "modal", "kick", "snare", "hihat",
};

// Plaits' RegisterInstance gains (voice.cc). Negative: limiter at -gain.
static const float kGains[kNumPlaitsModels][2] = {
  { 1.0f, 1.0f }, { 0.7f, 0.7f }, { 1.0f, 1.0f }, { 0.7f, 0.7f },
  { 0.8f, 0.8f }, { 0.5f, 0.5f },
  { 0.8f, 0.8f }, { 0.7f, 0.6f }, { 0.6f, 0.6f }, { 0.7f, 0.6f },
  { 0.8f, 0.8f }, { 0.6f, 0.6f }, { 0.8f, 0.8f }, { -0.7f, 0.8f },
  { -3.0f, 1.0f }, { -1.0f, -1.0f }, { -2.0f, 1.0f }, { -1.0f, 0.8f },
  { -1.0f, 0.8f }, { 0.8f, 0.8f }, { 0.8f, 0.8f }, { 0.8f, 0.8f },
};

// Loudness against the Monsoon voices (RMS 0.2-0.7, peaks about +-1),
// measured in test/voices/test_plaits.cc: the sustained engines are brought
// to an RMS of about 0.25-0.5 with peaks <= ~1.3, the percussive ones (and
// six-op, whose patches decay) to peaks of about 1.
static const float kLevels[kNumPlaitsModels] = {
  1.0f,   // vcf
  0.85f,  // pdist
  1.2f,   // sixop
  1.0f,   // terrain
  1.8f,   // strmach
  0.9f,   // chip
  1.0f,   // va
  1.3f,   // wshape
  1.0f,   // fm2
  1.3f,   // grain
  1.15f,  // additive
  1.3f,   // wavetbl
  1.0f,   // chords
  1.3f,   // speech
  1.1f,   // swarm
  1.0f,   // noise
  1.2f,   // particle
  1.6f,   // string
  1.0f,   // modal
  1.4f,   // kick
  1.0f,   // snare
  1.0f,   // hihat
};

template<typename T>
static Engine* Place(uint8_t* region, size_t size, stmlib::BufferAllocator* a) {
  static_assert(sizeof(T) + 8 <= kPlaitsRegionSize, "engine larger than the region");
  T* e = new (region) T();
  size_t offset = (sizeof(T) + 7) & ~size_t(7);
  a->Init(region + offset, size - offset);
  e->Init(a);
  return e;
}

Engine* PlaitsVoice::Build(uint8_t m, uint8_t* r, size_t s, stmlib::BufferAllocator* a) {
  switch (m) {
    case PLAITS_VA_VCF: return Place<VirtualAnalogVCFEngine>(r, s, a);
    case PLAITS_PHASE_DISTORTION: return Place<PhaseDistortionEngine>(r, s, a);
    case PLAITS_SIX_OP: return Place<SixOpEngine>(r, s, a);
    case PLAITS_WAVE_TERRAIN: return Place<WaveTerrainEngine>(r, s, a);
    case PLAITS_STRING_MACHINE: return Place<StringMachineEngine>(r, s, a);
    case PLAITS_CHIPTUNE: return Place<ChiptuneEngine>(r, s, a);
    case PLAITS_VIRTUAL_ANALOG: return Place<VirtualAnalogEngine>(r, s, a);
    case PLAITS_WAVESHAPING: return Place<WaveshapingEngine>(r, s, a);
    case PLAITS_FM: return Place<FMEngine>(r, s, a);
    case PLAITS_GRAIN: return Place<GrainEngine>(r, s, a);
    case PLAITS_ADDITIVE: return Place<AdditiveEngine>(r, s, a);
    case PLAITS_WAVETABLE: return Place<WavetableEngine>(r, s, a);
    case PLAITS_CHORDS: return Place<ChordEngine>(r, s, a);
    case PLAITS_SPEECH: return Place<SpeechEngine>(r, s, a);
    case PLAITS_SWARM: return Place<SwarmEngine>(r, s, a);
    case PLAITS_NOISE: return Place<NoiseEngine>(r, s, a);
    case PLAITS_PARTICLE: return Place<ParticleEngine>(r, s, a);
    case PLAITS_STRING: return Place<StringEngine>(r, s, a);
    case PLAITS_MODAL: return Place<ModalEngine>(r, s, a);
    case PLAITS_BASS_DRUM: return Place<BassDrumEngine>(r, s, a);
    case PLAITS_SNARE_DRUM: return Place<SnareDrumEngine>(r, s, a);
    default: return Place<HiHatEngine>(r, s, a);
  }
}

size_t PlaitsVoice::MeasureEngine(uint8_t model, uint8_t* buffer, size_t size) {
  // Call with a buffer much larger than the region: the count is then exact.
  stmlib::BufferAllocator a;
  Build(model, buffer, size, &a);
  return size - a.free();
}

void PlaitsVoice::Init() {
  engine_ = Build(model_, region_, kPlaitsRegionSize, &allocator_);
  // Plaits: LoadUserData + Reset when an engine becomes active. No user data
  // here: the six-op engine then plays its 96 built-in patches.
  engine_->LoadUserData(NULL);
  engine_->Reset();
  out_gain_ = kGains[model_][0];
  aux_gain_ = kGains[model_][1];
  decay_envelope_.Init();
  out_limiter_.Init();
  aux_limiter_.Init();
  out_dc_.Init(0.9993f);  // 5 Hz
  aux_dc_.Init(0.9993f);
  level_ = kLevels[model_];
  // One silent block settles the engines' integrators and interpolators (the
  // wavetable engine's differentiator would start with a jump of 11).
  EngineParameters e;
  e.trigger = TRIGGER_LOW;
  e.note = 60.0f;
  e.timbre = e.morph = e.harmonics = 0.5f;
  e.accent = 0.8f;
  bool enveloped = false;
  engine_->Render(e, out_, aux_, kBlockSize, &enveloped);
}

// Plaits' attenuverter response (voice.h, ApplyModulations).
static inline float Modulate(float base, float amount, float envelope, float lo, float hi) {
  amount *= std::max(fabsf(amount) - 0.05f, 0.05f);
  amount *= 1.05f;
  float v = base + amount * envelope;
  CONSTRAIN(v, lo, hi);
  return v;
}

// Plaits' ChannelPostProcessor without the LPG: a negative gain means the
// limiter at -gain, then the clip of Plaits' 16-bit DAC (+-1 here; the
// particle engine's resonant clicks rely on it), a DC blocker (some engines,
// wave terrain and phase distortion, carry DC, which Monsoon's VCA would turn
// into thumps), then the loudness trim.
static inline void PostProcess(float gain, float level, stmlib::Limiter* limiter,
                               stmlib::DCBlocker* dc, float* buf, size_t size) {
  if (gain < 0.0f) {
    limiter->Process(-gain, buf, size);
    gain = 1.0f;
  }
  for (size_t i = 0; i < size; ++i) {
    float s = buf[i] * gain;
    buf[i] = s > 1.0f ? 1.0f : (s < -1.0f ? -1.0f : s);
  }
  dc->Process(buf, size);
  for (size_t i = 0; i < size; ++i) buf[i] *= level;
}

void PlaitsVoice::RenderBlock(const VoiceParameters& p, bool trigger, float* out_l,
                              float* out_r, size_t size) {
  const float* x = p.x;
  // TRIG patched: the note's trigger is the rising edge (also a retrigger
  // within a held gate), HIGH while the gate is held (the six-op envelopes
  // sustain on it). A gate that rises without a new note (HOLD) is no edge.
  bool high = p.gate || trigger;
  bool rising = trigger;
  if (rising) decay_envelope_.Trigger();

  EngineParameters e;
  e.trigger = (rising ? TRIGGER_RISING_EDGE : TRIGGER_LOW) | (high ? TRIGGER_HIGH : TRIGGER_LOW);

  float decay = x[4];
  const float short_decay = (200.0f * kBlockSize) / kSampleRate *
      stmlib::SemitonesToRatio(-96.0f * decay);
  decay_envelope_.Process(short_decay * 2.0f);
  const float env = decay_envelope_.value();

  float accent = x[6] * p.accent * 2.0f;
  CONSTRAIN(accent, 0.0f, 1.0f);
  e.accent = accent;

  e.harmonics = x[0];
  CONSTRAIN(e.harmonics, 0.0f, 1.0f);

  const float fm_amount = (x[1] - 0.5f) * 2.0f;
  const float timbre_amount = (x[2] - 0.5f) * 2.0f;
  const float morph_amount = (x[3] - 0.5f) * 2.0f;

  float env_amplitude = 1.0f;
  float env_amplitude_timbre = 1.0f;
  if (model_ == PLAITS_SPEECH) {
    env_amplitude = 2.0f - e.harmonics * 6.0f;
    CONSTRAIN(env_amplitude, 0.0f, 1.0f);
    SpeechEngine* s = static_cast<SpeechEngine*>(engine_);
    s->set_prosody_amount(fm_amount);
    s->set_speed(morph_amount);
  } else if (model_ == PLAITS_CHIPTUNE) {
    env_amplitude_timbre = 0.0f;
    static_cast<ChiptuneEngine*>(engine_)->set_envelope_shape(timbre_amount);
  }

  e.note = Modulate(p.note, fm_amount, env_amplitude * env * env * 48.0f, -119.0f, 120.0f);
  e.timbre = Modulate(p.timbre, timbre_amount, env_amplitude_timbre * env, 0.0f, 1.0f);
  e.morph = Modulate(p.color, morph_amount, env_amplitude * env, 0.0f, 1.0f);

  bool already_enveloped = false;
  engine_->Render(e, out_, aux_, size, &already_enveloped);

  PostProcess(out_gain_, level_, &out_limiter_, &out_dc_, out_, size);
  PostProcess(aux_gain_, level_, &aux_limiter_, &aux_dc_, aux_, size);

  // OUT/AUX: per side an equal-power crossfade from OUT to AUX; the left side
  // moves over the upper half of the control, the right over the lower half.
  float b = x[5];
  CONSTRAIN(b, 0.0f, 1.0f);
  float a_l = b * 2.0f - 1.0f;
  float a_r = b * 2.0f;
  CONSTRAIN(a_l, 0.0f, 1.0f);
  CONSTRAIN(a_r, 0.0f, 1.0f);
  // sin/cos of a * pi/2 by a parabola, close enough for a pan (per block).
  float s_l = a_l * (2.0f - a_l), c_l = 1.0f - a_l * a_l;
  float s_r = a_r * (2.0f - a_r), c_r = 1.0f - a_r * a_r;
  for (size_t i = 0; i < size; ++i) {
    out_l[i] = c_l * out_[i] + s_l * aux_[i];
    out_r[i] = c_r * out_[i] + s_r * aux_[i];
  }
}

void PlaitsVoice::Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
  // Monsoon calls with 12 frames (= Plaits' kBlockSize); longer calls are cut
  // into 12-frame blocks, which is what the envelope timing assumes.
  bool trigger = p.trigger;
  while (size) {
    size_t n = size < kBlockSize ? size : kBlockSize;
    RenderBlock(p, trigger, out_l, out_r, n);
    trigger = false;
    out_l += n;
    out_r += n;
    size -= n;
  }
}

}  // namespace monsoon
