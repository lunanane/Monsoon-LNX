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

// SUB knob -> the gains of the sines 1, 2 and 3 octaves down:
//   0    .. 0.25   -1 fades in
//   0.25 .. 0.5    -1 crossfades to -2
//   0.5  .. 0.75   -2 crossfades to -3
//   0.75 .. 0.875  -3 stays, -2 fades back in
//   0.875 .. 1     -1 fades back in: all three
// The crossfades are equal power, and the stack is trimmed so the three
// together are about as loud as one.
void Engine::SubGains(float knob, float* g) {
  const float kLevel = 0.8f;
  float x = knob < 0.0f ? 0.0f : (knob > 1.0f ? 1.0f : knob);
  float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
  if (x < 0.25f) {
    a1 = x * 4.0f;
  } else if (x < 0.5f) {
    float t = (x - 0.25f) * 4.0f;
    a1 = FastSine(0.25f - 0.25f * t);  // cos(t pi/2)
    a2 = FastSine(0.25f * t);          // sin(t pi/2)
  } else if (x < 0.75f) {
    float t = (x - 0.5f) * 4.0f;
    a2 = FastSine(0.25f - 0.25f * t);
    a3 = FastSine(0.25f * t);
  } else {
    a3 = 1.0f;
    a2 = x < 0.875f ? (x - 0.75f) * 8.0f : 1.0f;
    a1 = x < 0.875f ? 0.0f : (x - 0.875f) * 8.0f;
    // Trim: 1 at one sine, 1/sqrt(2) at two, 0.62 at three (their peaks add
    // partly: the phases are locked).
    float n = a1 * a1 + a2 * a2 + a3 * a3;
    float trim = 1.0f / (1.0f + 0.5f * (n - 1.0f));
    trim = trim < 0.62f ? 0.62f : trim;
    a1 *= trim; a2 *= trim; a3 *= trim;
  }
  g[0] = a1 * kLevel;
  g[1] = a2 * kLevel;
  g[2] = a3 * kLevel;
}

void Engine::Init(int16_t* cloud_buffer, uint16_t* reverb_buffer) {
  InitVoiceBank();
  voice_index_ = 0;
  voice_ = SelectVoice(0);
  envelope_type_ = 0;
  envelope_.Init();
  shapes_.Init();
  filter_.Init();
  cloud_.Init(cloud_buffer, reverb_buffer);
  guard_count_ = 0;
  limiter_.Init();
  dc_[0].Init(0.9995f);
  dc_[1].Init(0.9995f);
  // Some voices carry DC (minBLEP saws, sync, the chip's short noise, FM); the
  // VCA would turn it into a thump, so it goes before the VCA.
  voice_dc_[0].Init(0.9987f);
  voice_dc_[1].Init(0.9987f);
  note_ = 48.0f;
  vca_ = 0.0f;
  sub_phase_ = 0.0f;
  sub_gain_[0] = sub_gain_[1] = sub_gain_[2] = 0.0f;
  noise_.Init();
  gate_hold_ = 0;
  meters_.amp_env = meters_.filter_env = meters_.cloud = 0.0f;
  meters_.frozen = false;
  meters_.output = meters_.limiting = 0.0f;
}

uint16_t Engine::RenderEnvelope(const Patch& patch, bool trigger, bool hold) {
  const float* p = patch.p;
  uint8_t type = patch.envelope < kNumEnvelopes ? patch.envelope : 0;
  if (type != envelope_type_) {
    envelope_type_ = type;
    if (type) shapes_.Build(static_cast<braids::EnvelopeType>(type));
  }
  // FINE of MicroBraids-LNX on the POSITION fader, JITR in the DISP layer.
  int32_t fine = static_cast<int32_t>(p[P_ENVELOPE] * 65535.0f);
  CONSTRAIN(fine, 0, 65535);
  uint32_t jitter_depth = static_cast<uint32_t>(p[P_JITTER] * 256.0f);
  if (type == 0) {
    // MRPH: the nine-state morph; JITR weighted by where FINE sits between
    // two states (as braids.cc).
    braids::EnvelopeMorph morph;
    braids::ComputeEnvelopeMorph(static_cast<uint16_t>(fine), &morph);
    uint32_t jitter = jitter_depth * morph.jitter_zone >> 8;
    envelope_.UpdateMorph(morph.attack, morph.decay, morph.attack_curve,
                          morph.decay_curve, morph.attack_s, morph.punch,
                          static_cast<uint16_t>(jitter));
    if (trigger) envelope_.Trigger();
    if (hold && envelope_.segment() == braids::ENV_SEGMENT_DECAY) {
      return envelope_.value();
    }
    return envelope_.Render();
  } else {
    // The shapes: time scale T on FINE, the full JITR depth on each strike.
    if (trigger) {
      shapes_.Trigger(static_cast<braids::EnvelopeType>(type),
                      static_cast<uint16_t>(jitter_depth));
    }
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
  float target = input.note;
  float g = p[P_GLIDE];
  if (g < 0.01f || (trigger && vca_ < 0.001f)) {
    note_ = target;  // no glide from silence
  } else {
    float tau = g * g * 2.0f * 4000.0f;  // sub-blocks
    note_ += (target - note_) / (1.0f + tau);
  }

  // Voice. The gate: TRIG jack, HOLD, and at least 10 ms after any trigger
  // (a FREEZE tap), so gate-driven voices (six-op FM) always sound.
  if (trigger) gate_hold_ = 40;  // sub-blocks of 0.25 ms
  else if (gate_hold_ > 0) --gate_hold_;
  VoiceParameters vp;
  vp.note = note_;
  // The voice's five controls -> its own TIMBRE, COLOR and extras.
  float controls[kNumVoiceControls] = {
    p[P_VOICE_1], p[P_VOICE_2], p[P_VOICE_3], p[P_VOICE_4], p[P_VOICE_5] };
  float extras[kNumVoiceExtras];
  MapVoiceControls(voice_index_, controls, &vp.timbre, &vp.color, extras);
  vp.accent = 0.5f;
  vp.trigger = trigger;
  vp.gate = input.gate || input.hold || gate_hold_ > 0;
  vp.x = extras;
  voice_->Render(vp, l, r, size);
  voice_dc_[0].Process(l, size);
  voice_dc_[1].Process(r, size);

  // NOISE (stereo, five colours: noise.h), added to the voice.
  noise_.Render(p[P_NOISE], note_, l, r, size);

  // SUB: sines 1, 2 and 3 octaves down, from one phase at -3 octaves.
  float sub_target[3];
  SubGains(p[P_SUB], sub_target);
  float sub_inc = NoteToFrequency(note_ - 36.0f) / kSampleRate;
  float inv = 1.0f / static_cast<float>(size);
  float g1 = sub_gain_[0], g2 = sub_gain_[1], g3 = sub_gain_[2];
  float d1 = (sub_target[0] - g1) * inv;
  float d2 = (sub_target[1] - g2) * inv;
  float d3 = (sub_target[2] - g3) * inv;
  bool sub_on = g1 + g2 + g3 + sub_target[0] + sub_target[1] + sub_target[2] > 0.0f;

  // Inputs: unity gain, into the filter (enveloped).
  float in_gain = 1.0f;
  float route = 0.0f;
  float pre = in_gain * (1.0f - route);
  float drive = p[P_DRIVE_WIDTH];
  float drive_gain = 1.0f + drive * drive * 8.0f;
  for (size_t i = 0; i < size; ++i) {
    float s = 0.0f;
    sub_phase_ += sub_inc;
    if (sub_phase_ >= 1.0f) sub_phase_ -= 1.0f;
    if (sub_on) {
      g1 += d1; g2 += d2; g3 += d3;
      float p3 = sub_phase_;
      float p2 = p3 * 2.0f; p2 -= static_cast<float>(static_cast<int>(p2));
      float p1 = p3 * 4.0f; p1 -= static_cast<float>(static_cast<int>(p1));
      s = g1 * FastSine(p1) + g2 * FastSine(p2) + g3 * FastSine(p3);
    }
    float il = in[i].l * (1.0f / 32768.0f);
    float ir = in[i].r * (1.0f / 32768.0f);
    l[i] += s + il * pre;
    r[i] += s + ir * pre;
    if (drive > 0.01f) {
      l[i] = SoftClip(l[i] * drive_gain);
      r[i] = SoftClip(r[i] * drive_gain);
    }
  }
  sub_gain_[0] = sub_target[0];
  sub_gain_[1] = sub_target[1];
  sub_gain_[2] = sub_target[2];

  // Filter: TUNE 20 Hz .. 16 kHz, +-6 octaves of envelope (RVB, bipolar),
  // half key tracking around C4.
  float cutoff_note = 15.5f + p[P_CUTOFF] * 119.5f;
  cutoff_note += p[P_ENV_DEPTH] * 96.0f * flt_e;  // up to +8 octaves
  cutoff_note += (note_ - 60.0f) * 0.5f;
  CONSTRAIN(cutoff_note, 10.0f, 136.0f);
  float cutoff = NoteToFrequency(cutoff_note);
  uint8_t ftype = FILTER_LP24;
  filter_.Process(ftype, cutoff, input.resonance, drive, l, r, size);

  // VCA (ramped), width, input after the VCA.
  float depth = 1.0f;  // fully enveloped
  float vca_target = 1.0f - (1.0f - vca_e) * depth;
  float vca_inc = (vca_target - vca_) / size;
  float width = 1.0f + p[P_DRIVE_WIDTH];  // as the voice is .. 200 %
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
    voice_ = SelectVoice(v);  // built in the shared voice arena, initialised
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

  // The granular send.
  const float* p = patch.p;
  CloudControls cc;
  cc.send = p[P_CLOUD_SEND];
  cc.mood = p[P_CLOUD_MOOD];
  // MOOD alone sets the cloud: its fine offsets stay at the centre.
  cc.size = 0.5f;
  cc.density = 0.5f;
  cc.feedback = 0.5f;
  cc.scatter = 0.5f;
  cc.reverb_hp = p[P_REVERB_HP];
  float wl[kCodecBlockSize], wr[kCodecBlockSize];
  cloud_.Process(cc, input.trigger, l, r, wl, wr, size);
  for (size_t i = 0; i < size; ++i) {
    l[i] += wl[i];
    r[i] += wr[i];
  }
  limiter_.Process(l, r, size);

  float peak = 0.0f;
  for (size_t i = 0; i < size; ++i) {
    out[i].l = Clip16(static_cast<int32_t>(l[i] * 32767.0f));
    out[i].r = Clip16(static_cast<int32_t>(r[i] * 32767.0f));
    float a = fabsf(l[i]);
    if (a > peak) peak = a;
  }
  meters_.cloud = cloud_.level();
  meters_.frozen = cloud_.frozen();
  meters_.output += 0.05f * (peak - meters_.output);
  meters_.limiting = limiter_.reduction();
}

}  // namespace monsoon
