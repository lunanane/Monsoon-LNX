#include "monsoon/dsp/engine.h"

#include <math.h>

#include "stmlib/dsp/dsp.h"
#include "stmlib/dsp/units.h"

#include "monsoon/dsp/voices/bank.h"

namespace monsoon {

using namespace stmlib;
using clouds::ShortFrame;
using clouds::FloatFrame;

// Bipolar 0..1 -> -1..+1 with a small dead zone in the middle (a knob at noon
// is exactly 0).
static inline float Bipolar(float v) {
  float x = (v - 0.5f) * 2.0f;
  const float dz = 0.04f;
  if (x > dz) return (x - dz) / (1.0f - dz);
  if (x < -dz) return (x + dz) / (1.0f - dz);
  return 0.0f;
}

static inline float FastSine(float phase) {
  // phase 0..1 -> sine, parabolic approximation with one refinement step.
  float x = phase * 2.0f - 1.0f;           // -1..1
  float y = 4.0f * x * (1.0f - fabsf(x));  // -sin(pi x) shape
  y = 0.225f * (y * fabsf(y) - y) + y;
  return -y;
}

uint8_t Engine::num_voices() { return kNumVoices; }

void Engine::Init(int16_t* delay_l, int16_t* delay_r, uint16_t* reverb_buffer) {
  InitVoiceBank();
  voice_index_ = 0;
  voice_ = GetVoice(0);
  voice_->Init();
  envelope_type_ = 0;
  envelope_.Init();
  shapes_.Init();
  filter_.Init();
  delay_.Init(delay_l, delay_r);
  reverb_.Init(reverb_buffer);
  limiter_.Init();
  dc_[0].Init(0.9995f);
  dc_[1].Init(0.9995f);
  note_ = 48.0f;
  vca_ = 0.0f;
  sub_phase_ = 0.0f;
  rng_ = 0x12345678;
  noise_lp_ = 0.0f;
  in_lp_ = 0.0f;
  meters_.amp_env = meters_.filter_env = meters_.delay = 0.0f;
  meters_.output = meters_.limiting = 0.0f;
}

uint16_t Engine::RenderEnvelope(const Patch& patch, bool trigger, bool hold) {
  const float* p = patch.p;
  uint8_t type = patch.envelope < kNumEnvelopes ? patch.envelope : 0;
  if (type != envelope_type_) {
    envelope_type_ = type;
    if (type) shapes_.Build(static_cast<braids::EnvelopeType>(type));
  }
  if (type == 0) {
    // AD: the two faders are the two points, the DISP layer bends them.
    int32_t a = static_cast<int32_t>(p[P_ATTACK] * p[P_ATTACK] * (112 << 8));
    int32_t d = static_cast<int32_t>(p[P_DECAY] * (124 << 8));
    int32_t ac = static_cast<int32_t>((p[P_ATTACK_CURVE] - 0.5f) * 128.0f);
    int32_t dc = static_cast<int32_t>((p[P_DECAY_CURVE] - 0.5f) * 128.0f);
    CONSTRAIN(ac, -64, 64);
    CONSTRAIN(dc, -64, 64);
    uint8_t punch = static_cast<uint8_t>(p[P_PUNCH] * 230.0f);
    envelope_.UpdateMorph(a, d, ac, dc, 0, punch, 0);
    if (trigger) envelope_.Trigger();
    if (hold && envelope_.segment() == braids::ENV_SEGMENT_DECAY) {
      return envelope_.value();
    }
    return envelope_.Render();
  } else {
    if (trigger) shapes_.Trigger(static_cast<braids::EnvelopeType>(type), 0);
    // The shapes' time scale T on the DECAY fader (as FINE on MicroBraids).
    int32_t fine = static_cast<int32_t>(p[P_DECAY] * 65535.0f);
    static uint16_t held = 0;
    if (hold && !trigger) return held;
    held = shapes_.Render(braids::EnvelopeTime(fine));
    return held;
  }
}

void Engine::RenderSubBlock(
    const Patch& patch, const EngineInput& input, bool trigger,
    const ShortFrame* in, float* l, float* r, size_t size) {
  const float* p = patch.p;

  // Envelope (4 kHz) through AMOD/ASYM.
  uint16_t ad = RenderEnvelope(patch, trigger, input.hold);
  if (trigger) asym_.Trigger();
  uint16_t vca_env, filter_env;
  braids::AsymMode mode = static_cast<braids::AsymMode>(
      QuantizeParam(p[P_AMOD], kNumAmodModes));
  asym_.Process(ad, static_cast<int32_t>(p[P_ASYM] * 3840.0f), mode,
                &vca_env, &filter_env);
  float vca_e = vca_env / 65535.0f;
  float flt_e = filter_env / 65535.0f;
  meters_.amp_env = vca_e;
  meters_.filter_env = flt_e;

  // Pitch: V/OCT + transpose, glide.
  float target = input.note + floorf(Bipolar(p[P_TRANSPOSE]) * 24.0f + 0.5f);
  float g = p[P_GLIDE];
  if (g < 0.01f || (trigger && vca_ < 0.001f)) {
    note_ = target;  // no glide from silence
  } else {
    float tau = g * g * 2.0f * 4000.0f;  // sub-blocks
    note_ += (target - note_) / (1.0f + tau);
  }

  // Voice.
  VoiceParameters vp;
  vp.note = note_;
  vp.timbre = p[P_TIMBRE];
  vp.color = p[P_COLOR];
  vp.accent = 0.5f;
  vp.trigger = trigger;
  voice_->Render(vp, l, r, size);

  // Sub (sine, one octave down), noise, input before the filter.
  float sub_inc = NoteToFrequency(note_ - 12.0f) / kSampleRate;
  float sub_level = p[P_SUB] * 0.8f;
  float noise_level = p[P_NOISE] * p[P_NOISE] * 0.7f;
  float in_gain = p[P_INPUT_LEVEL] * 2.0f;
  float route = p[P_INPUT_ROUTE];
  float pre = in_gain * (1.0f - route);
  float drive = p[P_DRIVE];
  float drive_gain = 1.0f + drive * drive * 8.0f;
  for (size_t i = 0; i < size; ++i) {
    sub_phase_ += sub_inc;
    if (sub_phase_ >= 1.0f) sub_phase_ -= 1.0f;
    float s = FastSine(sub_phase_) * sub_level;
    rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
    float w = static_cast<float>(static_cast<int32_t>(rng_)) * (1.0f / 2147483648.0f);
    noise_lp_ += 0.5f * (w - noise_lp_);
    float n = noise_lp_ * noise_level;
    float il = in[i].l * (1.0f / 32768.0f);
    float ir = in[i].r * (1.0f / 32768.0f);
    l[i] += s + n + il * pre;
    r[i] += s + n + ir * pre;
    if (drive > 0.01f) {
      l[i] = SoftClip(l[i] * drive_gain);
      r[i] = SoftClip(r[i] * drive_gain);
    }
  }

  // Filter: TUNE 20 Hz .. 16 kHz, +-6 octaves of envelope (RVB, bipolar),
  // half key tracking around C4.
  float cutoff_note = 15.5f + p[P_CUTOFF] * 119.5f;
  cutoff_note += Bipolar(p[P_ENV_DEPTH]) * 72.0f * flt_e;
  cutoff_note += (note_ - 60.0f) * 0.5f;
  CONSTRAIN(cutoff_note, 10.0f, 136.0f);
  float cutoff = NoteToFrequency(cutoff_note);
  uint8_t ftype = QuantizeParam(p[P_FILTER_TYPE], FILTER_LAST);
  filter_.Process(ftype, cutoff, input.resonance, drive, l, r, size);

  // VCA (ramped), width, input after the VCA.
  float depth = p[P_VCA_DEPTH];
  float vca_target = 1.0f - (1.0f - vca_e) * depth;
  float vca_inc = (vca_target - vca_) / size;
  float width = p[P_WIDTH] * 2.0f;
  float post = in_gain * route;
  for (size_t i = 0; i < size; ++i) {
    vca_ += vca_inc;
    float a = l[i] * vca_;
    float b = r[i] * vca_;
    float m = 0.5f * (a + b);
    float sd = 0.5f * (a - b) * width;
    l[i] = m + sd + in[i].l * (1.0f / 32768.0f) * post;
    r[i] = m - sd + in[i].r * (1.0f / 32768.0f) * post;
  }
  vca_ = vca_target;
}

void Engine::Process(const Patch& patch, const EngineInput& input,
                     const ShortFrame* in, ShortFrame* out, size_t size) {
  // Voice change: the new voice starts from a clean state.
  uint8_t v = patch.voice < kNumVoices ? patch.voice : 0;
  if (v != voice_index_) {
    voice_index_ = v;
    voice_ = GetVoice(v);
    voice_->Init();
  }

  float l[kCodecBlockSize];
  float r[kCodecBlockSize];
  for (size_t done = 0; done < size; done += kSubBlockSize) {
    size_t n = size - done < kSubBlockSize ? size - done : kSubBlockSize;
    RenderSubBlock(patch, input, input.trigger && done == 0,
                   in + done, l + done, r + done, n);
  }
  dc_[0].Process(l, size);
  dc_[1].Process(r, size);

  // Sends.
  const float* p = patch.p;
  float send[kCodecBlockSize];
  float dl[kCodecBlockSize], dr[kCodecBlockSize];
  float ds = p[P_DELAY_SEND] * p[P_DELAY_SEND];
  for (size_t i = 0; i < size; ++i) send[i] = 0.5f * (l[i] + r[i]) * ds;
  delay_.Process(send, dl, dr, size, p[P_DELAY_TIME], p[P_DELAY_FEEDBACK],
                 p[P_REVERB_TONE]);

  FloatFrame rv[kCodecBlockSize];
  float rs = p[P_REVERB_SEND] * p[P_REVERB_SEND];
  for (size_t i = 0; i < size; ++i) {
    rv[i].l = (l[i] + 0.35f * dl[i]) * rs;
    rv[i].r = (r[i] + 0.35f * dr[i]) * rs;
  }
  reverb_.Process(rv, size, p[P_REVERB_SIZE], p[P_REVERB_TONE]);

  float peak_d = 0.0f;
  for (size_t i = 0; i < size; ++i) {
    l[i] += dl[i] + rv[i].l * 1.5f;
    r[i] += dr[i] + rv[i].r * 1.5f;
    float a = fabsf(dl[i]) + fabsf(dr[i]);
    if (a > peak_d) peak_d = a;
  }
  limiter_.Process(l, r, size);

  float peak = 0.0f;
  for (size_t i = 0; i < size; ++i) {
    out[i].l = Clip16(static_cast<int32_t>(l[i] * 32767.0f));
    out[i].r = Clip16(static_cast<int32_t>(r[i] * 32767.0f));
    float a = fabsf(l[i]);
    if (a > peak) peak = a;
  }
  meters_.delay += 0.05f * (peak_d - meters_.delay);
  meters_.output += 0.05f * (peak - meters_.output);
  meters_.limiting = limiter_.reduction();
}

}  // namespace monsoon
