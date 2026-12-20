// Copyright 2026 Luna Nane.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
// -----------------------------------------------------------------------------
//
// CLOUD: the granular send. One mono buffer (1 s at 48 kHz, 16 bit) records
// the send and the feedback; up to 16 grains read it back, each with its own
// position, pitch, direction, pan and window, born at jittered times. The
// grains go through a tone filter into the Clouds reverb (the tail).
//
// One control, MOOD, walks through eight authored characters (dark,
// melancholic, warm, wash, airy, euphoric, sparkling, chaotic) by blending
// every parameter between neighbouring anchors. The playing nudges it: a
// note-on fires a burst of grains, sustained sound thickens and opens the
// cloud, plucks lean it toward the brighter end.
//
// Smoothness ideas after Mutable Instruments Beads (Emilie Gillet, MIT): grain
// parameters are latched at birth, every window has a minimum attack and
// release, gain is normalised for the expected overlap, grains never cross
// the write head, and freeze stops the head instead of looping a seam.

#ifndef MONSOON_DSP_CLOUD_H_
#define MONSOON_DSP_CLOUD_H_

#include <math.h>

#include "stmlib/stmlib.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/dsp/filter.h"
#include "stmlib/dsp/units.h"

#include "clouds/dsp/frame.h"
#include "monsoon/dsp/cloud_reverb.h"

namespace monsoon {

const int32_t kCloudBufferSize = 48000;  // 1 s, int16: 96 KB
// Allocate this many words: one guard sample before the buffer, three after,
// so the 4-point read never has to wrap.
const int32_t kCloudBufferAlloc = kCloudBufferSize + 4;
const int kMaxGrains = 16;
const int kNumIntervals = 10;
const float kCloudSampleRate = 48000.0f;

// Semitones a grain can be pitched by; MOOD sets the odds of each.
static const float kIntervals[kNumIntervals] = {
  -24.0f, -12.0f, -5.0f, 0.0f, 3.0f, 4.0f, 7.0f, 12.0f, 19.0f, 24.0f
};

struct MoodAnchor {
  float size_ms;   // grain length
  float density;   // grains per second
  float jitter;    // onset and size randomness, 0..1
  float spray;     // share of the buffer the positions scatter over
  float reverse;   // odds of a reversed grain
  float width;     // pan spread, 0..1
  float feedback;  // into the buffer
  float tail;      // reverb send
  float room;      // reverb time, 0..1
  float lp_khz;    // tone
  float detune;    // random detune per grain, cents
  float drift;     // slow motion of the scatter centre, Hz
  float shape;     // window: attack share (0.5 = bell, low = pluck, high = swell)
  float burst;     // grains fired on a note-on
  float level;     // return trim, so every mood sits at a similar loudness
  uint8_t odds[kNumIntervals];  // -24 -12 -5 0 +3 +4 +7 +12 +19 +24
};

static inline float CloudClip(float x, float lo, float hi) {
  return x < lo ? lo : (x > hi ? hi : x);
}

static const int kNumAnchors = 8;
static const MoodAnchor kMoodAnchors[kNumAnchors] = {
  // DARK: long low grains, the octave below, slow heavy drift.
  { 420.0f,  6.0f, 0.40f, 0.70f, 0.15f, 0.60f, 0.70f, 0.55f, 0.80f,  1.8f,
     6.0f, 0.08f, 0.50f, 1.0f, 1.40f, { 10, 45,  0, 45,  0,  0,  0,  0,  0,  0 } },
  // MELANCHOLIC: a minor third creeps in.
  { 260.0f, 10.0f, 0.35f, 0.50f, 0.15f, 0.70f, 0.62f, 0.50f, 0.70f,  3.0f,
     8.0f, 0.15f, 0.45f, 2.0f, 1.25f, {  0, 20,  0, 55, 15,  0, 10,  0,  0,  0 } },
  // WARM: tape-like, wow in the detune, close to the note.
  { 170.0f, 14.0f, 0.30f, 0.35f, 0.10f, 0.80f, 0.52f, 0.40f, 0.60f,  4.0f,
    12.0f, 0.50f, 0.50f, 2.0f, 1.50f, {  0, 15,  0, 60,  0,  0, 15, 10,  0,  0 } },
  // WASH: the wide-open scatter. Long grains all over the buffer, fifths and
  // octaves, a big tail.
  { 360.0f, 18.0f, 0.50f, 0.90f, 0.20f, 1.00f, 0.68f, 0.75f, 0.92f,  4.5f,
     7.0f, 0.12f, 0.55f, 3.0f, 0.95f, {  0, 15,  0, 45,  0,  0, 20, 20,  0,  0 } },
  // AIRY: lighter, a major third and octaves above.
  { 130.0f, 24.0f, 0.40f, 0.60f, 0.05f, 1.00f, 0.58f, 0.60f, 0.75f,  7.0f,
     5.0f, 0.25f, 0.40f, 3.0f, 0.90f, {  0,  0,  0, 35,  0, 10, 15, 30, 10,  0 } },
  // EUPHORIC: shimmer, octaves fed back up.
  {  95.0f, 30.0f, 0.40f, 0.55f, 0.05f, 1.00f, 0.72f, 0.65f, 0.85f,  9.0f,
     6.0f, 0.30f, 0.40f, 4.0f, 0.85f, {  0,  0,  0, 30,  0,  0, 15, 40, 15,  0 } },
  // SPARKLING: short bright grains, restless.
  {  42.0f, 50.0f, 0.70f, 0.80f, 0.30f, 1.00f, 0.45f, 0.45f, 0.65f, 10.0f,
    10.0f, 1.00f, 0.30f, 5.0f, 1.50f, {  0,  0, 15, 25,  0,  0, 20, 25,  0, 15 } },
  // CHAOTIC: tiny grains anywhere, any interval, half of them backwards.
  {  14.0f, 80.0f, 0.90f, 1.00f, 0.50f, 1.00f, 0.40f, 0.35f, 0.60f, 12.0f,
    25.0f, 3.00f, 0.20f, 6.0f, 2.20f, {  0, 15, 15, 20,  0,  0, 15, 20,  0, 15 } },
};

struct CloudControls {
  float send;      // 0..1: how much of the voice goes in
  float mood;      // 0..1
  float size;      // 0..1, 0.5 = as MOOD says (x/÷ 4)
  float density;   // 0..1, 0.5 = as MOOD says (x/÷ 4)
  float feedback;  // 0..1, 0.5 = as MOOD says; the top freezes the buffer
  float scatter;   // 0..1, 0.5 = as MOOD says: spray, width, jitter
  float reverb_hp; // 0 = off; up: a 2-pole high-pass on the tail fades in at
                   // 50 Hz (first tenth), then rises to 800 Hz at the top
};

class Cloud {
 public:
  Cloud() { }
  ~Cloud() { }

  void Init(int16_t* buffer, uint16_t* reverb_buffer) {
    for (int32_t i = 0; i < kCloudBufferAlloc; ++i) buffer[i] = 0;
    buffer_ = buffer + 1;
    write_ = 0;
    write_gain_ = 1.0f;
    head_stopped_ = false;
    for (int i = 0; i < kMaxGrains; ++i) grains_[i].active = false;
    next_grain_ = 0.0f;
    rng_ = 0x2545f491;
    reverb_.Init(reverb_buffer);
    reverb_.set_input_gain(0.4f);
    reverb_.set_diffusion(0.7f);
    lp_[0].Init();
    lp_[1].Init();
    hp_[0].Init();
    hp_[1].Init();
    fb_hp_.Init();
    for (int ch = 0; ch < 2; ++ch) {
      reverb_hp_[ch][0].Init();
      reverb_hp_[ch][1].Init();
    }
    fb_lp_.Init();
    for (int i = 0; i < 32; ++i) fb_[i] = 0.0f;
    limit_env_ = 0.0f;
    max_grains_ = kMaxGrains;
    env_fast_ = env_slow_ = 0.0f;
    env_peak_ = 0.05f;
    presence_ = 0.0f;
    pluck_ = 0.5f;
    drift_phase_ = 0.0f;
    level_ = 0.0f;
    Blend(0.43f, &target_);
    current_ = target_;
    active_grains_ = 0;
  }

  // in_l / in_r: the dry voice (the send is taken from it). out_l / out_r:
  // the wet return only.
  void Process(const CloudControls& c, bool trigger,
               const float* in_l, const float* in_r,
               float* out_l, float* out_r, size_t n) {
    // 1. Follow the input: how present, how plucky.
    float send_gain = c.send * c.send * 1.4f;
    float in[32];
    float peak = 0.0f;
    for (size_t i = 0; i < n; ++i) {
      in[i] = 0.5f * (in_l[i] + in_r[i]) * send_gain;
      float a = fabsf(in[i]);
      if (a > peak) peak = a;
    }
    env_fast_ += (peak > env_fast_ ? 0.5f : 0.01f) * (peak - env_fast_);
    env_slow_ += (peak > env_slow_ ? 0.01f : 0.0005f) * (peak - env_slow_);
    env_peak_ = std::max(env_peak_ * 0.99995f, env_slow_);
    if (env_peak_ < 0.02f) env_peak_ = 0.02f;
    float presence = env_slow_ / env_peak_;
    presence_ += 0.002f * (presence - presence_);
    // Plucks: the fast envelope keeps falling far below the slow one.
    float pluckiness = env_slow_ > 1e-4f
        ? CloudClip(1.0f - env_fast_ / (env_slow_ * 1.5f), 0.0f, 1.0f) : 0.5f;
    pluck_ += 0.0005f * (pluckiness - pluck_);

    // 2. The character: MOOD (nudged by the playing) through the anchors,
    // then the offsets of the FREEZE layer.
    float mood = c.mood + 0.08f * (pluck_ - 0.5f) - 0.04f * presence_;
    Blend(CloudClip(mood, 0.0f, 1.0f), &target_);
    float s_oct = (c.size - 0.5f) * 4.0f;
    float d_oct = (c.density - 0.5f) * 4.0f;
    target_.size_ms *= stmlib::SemitonesToRatio(s_oct * 12.0f);
    target_.density *= stmlib::SemitonesToRatio(d_oct * 12.0f);
    float sc = c.scatter * 2.0f;  // 0..2, 1 = as MOOD says
    target_.spray = CloudClip(target_.spray * sc, 0.0f, 1.0f);
    target_.width = CloudClip(target_.width * (0.3f + 0.7f * sc), 0.0f, 1.0f);
    target_.jitter = CloudClip(target_.jitter * (0.5f + 0.5f * sc), 0.0f, 1.0f);
    bool freeze = c.feedback > 0.97f;
    float fb = target_.feedback + (c.feedback - 0.5f) * 0.7f;
    fb *= 0.9f + 0.15f * presence_;  // sustained sound blooms
    target_.feedback = CloudClip(fb, 0.0f, 0.9f);
    // Slew: sizes and rates slowly, gains quicker.
    Slew(&current_, target_);

    // 3. Grains to start in this block.
    float density = current_.density * (0.35f + 0.65f * presence_);
    float size = current_.size_ms * 0.001f * kCloudSampleRate;
    float overlap = size * density / kCloudSampleRate;
    float norm = 1.0f / sqrtf(overlap > 1.0f ? overlap : 1.0f);
    float interval = kCloudSampleRate / density;
    while (next_grain_ < static_cast<float>(n)) {
      StartGrain(static_cast<int32_t>(next_grain_), size, norm, false);
      float j = current_.jitter;
      // Jittered onsets: between a clock (jitter 0) and nearly Poisson.
      next_grain_ += interval * (1.0f + j * (2.0f * Random() - 1.0f) * 0.95f);
    }
    next_grain_ -= static_cast<float>(n);
    if (trigger) {
      int burst = static_cast<int>(current_.burst + 0.5f);
      for (int b = 0; b < burst; ++b) {
        StartGrain(static_cast<int32_t>(Random() * n), size * 0.6f, norm, true);
      }
    }

    // 4. Freeze: fade the writing out, then stop the head.
    if (freeze) {
      write_gain_ -= n / 960.0f;  // 20 ms
      if (write_gain_ <= 0.0f) {
        write_gain_ = 0.0f;
        head_stopped_ = true;
      }
    } else {
      head_stopped_ = false;
      write_gain_ += n / 960.0f;
      if (write_gain_ > 1.0f) write_gain_ = 1.0f;
    }

    // 5. Tone and feedback filters.
    float lp_f = current_.lp_khz * 1000.0f / kCloudSampleRate;
    if (lp_f > 0.45f) lp_f = 0.45f;
    lp_[0].set_f<stmlib::FREQUENCY_FAST>(lp_f);
    lp_[1].set_f<stmlib::FREQUENCY_FAST>(lp_f);
    hp_[0].set_f<stmlib::FREQUENCY_FAST>(60.0f / kCloudSampleRate);
    hp_[1].set_f<stmlib::FREQUENCY_FAST>(60.0f / kCloudSampleRate);
    fb_hp_.set_f<stmlib::FREQUENCY_FAST>(150.0f / kCloudSampleRate);
    fb_lp_.set_f<stmlib::FREQUENCY_FAST>(lp_f * 0.8f);

    // 6. Write the block (the feedback is the grains of the last block),
    // then render every grain through the whole block.
    float fb_gain = current_.feedback;
    if (!head_stopped_) {
      for (size_t i = 0; i < n; ++i) {
        float w = stmlib::SoftClip(in[i] + fb_[i] * fb_gain);
        float old = buffer_[write_] * (1.0f / 32768.0f);
        float v = old + (w - old) * write_gain_;
        int16_t q = static_cast<int16_t>(v * 32767.0f);
        buffer_[write_] = q;
        if (write_ < 3) buffer_[kCloudBufferSize + write_] = q;
        if (write_ == kCloudBufferSize - 1) buffer_[-1] = q;
        if (++write_ >= kCloudBufferSize) write_ = 0;
      }
    }
    for (size_t i = 0; i < n; ++i) out_l[i] = out_r[i] = 0.0f;
    int active = 0;
    for (int k = 0; k < kMaxGrains; ++k) {
      if (grains_[k].active) {
        ++active;
        RenderGrain(&grains_[k], out_l, out_r, n);
      }
    }
    active_grains_ = active;
    for (size_t i = 0; i < n; ++i) {
      // The pan gains sum to the grain's mono gain, so (l + r) / 2 is the
      // mono sum of the grains.
      float mono = 0.5f * (out_l[i] + out_r[i]);
      float f = fb_hp_.Process<stmlib::FILTER_MODE_HIGH_PASS>(mono);
      fb_[i] = fb_lp_.Process<stmlib::FILTER_MODE_LOW_PASS>(f);
    }

    // 7. Tone, then the tail.
    clouds::FloatFrame rv[32];
    float tail = current_.tail;
    reverb_.set_time(0.45f + 0.53f * current_.room);
    reverb_.set_lp(0.35f + 0.5f * CloudClip(current_.lp_khz / 10.0f, 0.0f, 1.0f));
    for (size_t i = 0; i < n; ++i) {
      float l = lp_[0].Process<stmlib::FILTER_MODE_LOW_PASS>(out_l[i]);
      float r = lp_[1].Process<stmlib::FILTER_MODE_LOW_PASS>(out_r[i]);
      l = hp_[0].Process<stmlib::FILTER_MODE_HIGH_PASS>(l);
      r = hp_[1].Process<stmlib::FILTER_MODE_HIGH_PASS>(r);
      out_l[i] = l;
      out_r[i] = r;
      rv[i].l = l * tail;
      rv[i].r = r * tail;
    }
    reverb_.Process(rv, n);
    // The tail's high-pass (FX-AID-LNX style, two one-poles). It always runs,
    // so turning it up does not click; at 0 the tail passes untouched.
    {
      float a = c.reverb_hp;
      float fc = 50.0f * stmlib::SemitonesToRatio(48.0f * a);  // 50 .. 800 Hz
      float f = fc / kCloudSampleRate;
      for (int ch = 0; ch < 2; ++ch) {
        reverb_hp_[ch][0].set_f<stmlib::FREQUENCY_FAST>(f);
        reverb_hp_[ch][1].set_f<stmlib::FREQUENCY_FAST>(f);
      }
      float mix = a < 0.1f ? a * 10.0f : 1.0f;
      for (size_t i = 0; i < n; ++i) {
        float l = reverb_hp_[0][1].Process<stmlib::FILTER_MODE_HIGH_PASS>(
            reverb_hp_[0][0].Process<stmlib::FILTER_MODE_HIGH_PASS>(rv[i].l));
        float r = reverb_hp_[1][1].Process<stmlib::FILTER_MODE_HIGH_PASS>(
            reverb_hp_[1][0].Process<stmlib::FILTER_MODE_HIGH_PASS>(rv[i].r));
        if (a > 0.0f) {
          rv[i].l += (l - rv[i].l) * mix;
          rv[i].r += (r - rv[i].r) * mix;
        }
      }
    }

    // 8. Level: the mood's trim, then a peak limiter (fast down, slow up),
    // so feedback and shimmer can bloom without jumping out.
    float trim = current_.level * kReturnGain;
    float lv = 0.0f;
    for (size_t i = 0; i < n; ++i) {
      float l = (out_l[i] + rv[i].l * 1.6f) * trim;
      float r = (out_r[i] + rv[i].r * 1.6f) * trim;
      float pk = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
      if (pk > limit_env_) {
        limit_env_ += 0.05f * (pk - limit_env_);
      } else {
        limit_env_ += 0.00003f * (pk - limit_env_);
      }
      float g = limit_env_ > kLimit ? kLimit / limit_env_ : 1.0f;
      l = stmlib::SoftClip(l * g);
      r = stmlib::SoftClip(r * g);
      out_l[i] = l;
      out_r[i] = r;
      float a = fabsf(l) + fabsf(r);
      if (a > lv) lv = a;
    }
    level_ += 0.05f * (lv - level_);
  }

  // The CPU guard can lower the number of grains (4..16).
  inline void set_max_grains(int n) {
    max_grains_ = n < 4 ? 4 : (n > kMaxGrains ? kMaxGrains : n);
  }
  inline int max_grains() const { return max_grains_; }

  inline float level() const { return level_; }
  inline int active_grains() const { return active_grains_; }
  inline bool frozen() const { return head_stopped_; }

  // The blended character for a MOOD value (public for the tests).
  static void Blend(float mood, MoodAnchor* out) {
    float x = mood * (kNumAnchors - 1);
    int i = static_cast<int>(x);
    if (i >= kNumAnchors - 1) i = kNumAnchors - 2;
    float t = x - i;
    t = t * t * (3.0f - 2.0f * t);  // smoothstep: lingers at each anchor
    const MoodAnchor& a = kMoodAnchors[i];
    const MoodAnchor& b = kMoodAnchors[i + 1];
    out->size_ms = LogBlend(a.size_ms, b.size_ms, t);
    out->density = LogBlend(a.density, b.density, t);
    out->lp_khz = LogBlend(a.lp_khz, b.lp_khz, t);
    out->drift = LogBlend(a.drift, b.drift, t);
    out->jitter = a.jitter + (b.jitter - a.jitter) * t;
    out->spray = a.spray + (b.spray - a.spray) * t;
    out->reverse = a.reverse + (b.reverse - a.reverse) * t;
    out->width = a.width + (b.width - a.width) * t;
    out->feedback = a.feedback + (b.feedback - a.feedback) * t;
    out->tail = a.tail + (b.tail - a.tail) * t;
    out->room = a.room + (b.room - a.room) * t;
    out->detune = a.detune + (b.detune - a.detune) * t;
    out->shape = a.shape + (b.shape - a.shape) * t;
    out->burst = a.burst + (b.burst - a.burst) * t;
    out->level = LogBlend(a.level, b.level, t);
    for (int k = 0; k < kNumIntervals; ++k) {
      out->odds[k] = static_cast<uint8_t>(
          a.odds[k] + (b.odds[k] - a.odds[k]) * t + 0.5f);
    }
  }

 private:
  static constexpr float kReturnGain = 1.1f;
  static constexpr float kLimit = 0.7f;

  struct Grain {
    bool active;
    int32_t wait;     // samples into the block before it starts
    float pos;        // read position in the buffer (absolute, fractional)
    float speed;      // read rate, negative = reversed
    float phase;      // window, 0..1
    float increment;
    float inv_attack;
    float inv_release;
    float attack;
    float gain_l;
    float gain_r;
    float lp;         // anti-alias state for grains pitched up
    float lp_coef;
    float kill;       // 1 = playing; ramps to 0 when it has to stop early
  };

  static inline float LogBlend(float a, float b, float t) {
    return a * powf(b / a, t);
  }

  static void Slew(MoodAnchor* c, const MoodAnchor& t) {
    const float slow = 0.004f;   // ~120 ms at 2 kHz block rate
    const float fast = 0.02f;    // ~25 ms
    c->size_ms += slow * (t.size_ms - c->size_ms);
    c->density += slow * (t.density - c->density);
    c->drift += slow * (t.drift - c->drift);
    c->jitter += fast * (t.jitter - c->jitter);
    c->spray += slow * (t.spray - c->spray);
    c->reverse = t.reverse;
    c->width += fast * (t.width - c->width);
    c->feedback += fast * (t.feedback - c->feedback);
    c->tail += fast * (t.tail - c->tail);
    c->room += slow * (t.room - c->room);
    c->lp_khz += fast * (t.lp_khz - c->lp_khz);
    c->detune += fast * (t.detune - c->detune);
    c->shape += fast * (t.shape - c->shape);
    c->burst = t.burst;
    c->level += fast * (t.level - c->level);
    for (int k = 0; k < kNumIntervals; ++k) c->odds[k] = t.odds[k];
  }

  inline float Random() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return (rng_ >> 8) * (1.0f / 16777216.0f);
  }

  float PickInterval() {
    int total = 0;
    for (int k = 0; k < kNumIntervals; ++k) total += current_.odds[k];
    if (total == 0) return 0.0f;
    float r = Random() * total;
    for (int k = 0; k < kNumIntervals; ++k) {
      r -= current_.odds[k];
      if (r < 0.0f) return kIntervals[k];
    }
    return 0.0f;
  }

  void StartGrain(int32_t wait, float size, float norm, bool burst) {
    Grain* g = NULL;
    int busy = 0;
    for (int i = 0; i < kMaxGrains; ++i) {
      if (grains_[i].active) {
        ++busy;
      } else if (!g) {
        g = &grains_[i];
      }
    }
    // All busy (or the CPU guard says so): skip it, never cut a grain.
    if (!g || busy >= max_grains_) return;

    float j = current_.jitter;
    float duration = size * (1.0f + 0.35f * j * (2.0f * Random() - 1.0f));
    float semitones = PickInterval()
        + current_.detune * 0.01f * (2.0f * Random() - 1.0f);
    float ratio = stmlib::SemitonesToRatio(semitones);
    bool reverse = !burst && Random() < current_.reverse;
    float speed = reverse ? -ratio : ratio;

    // Where: scattered around a slowly drifting centre; bursts read the
    // newest sound (the echo of the attack).
    float span = current_.spray * 0.85f * kCloudBufferSize;
    float delay;
    if (burst) {
      delay = 400.0f + Random() * 0.08f * kCloudBufferSize;
    } else {
      drift_phase_ += current_.drift / 50.0f;  // ~per grain, coarse is fine
      if (drift_phase_ > 1.0f) drift_phase_ -= 1.0f;
      float centre = 0.5f + 0.3f * sinf(6.2831853f * drift_phase_);
      delay = 400.0f + span * CloudClip(
          centre + (Random() - 0.5f), 0.0f, 1.0f);
    }

    // Never cross the write head: trim the position, then the length.
    float consumption = speed - (head_stopped_ ? 0.0f : 1.0f);
    // Margins wide enough for the once-per-block check in RenderGrain.
    const float lo = 160.0f;
    const float hi = kCloudBufferSize - 320.0f;
    if (consumption > 0.0f) {
      float need = lo + consumption * duration;
      if (need > hi) {
        duration = (hi - lo) / consumption;
        need = hi;
      }
      if (delay < need) delay = need;
      if (delay > hi) delay = hi;
    } else if (consumption < 0.0f) {
      float room = hi + consumption * duration;  // max start delay
      if (room < lo) {
        duration = (hi - lo) / -consumption;
        room = lo;
      }
      if (delay > room) delay = room;
      if (delay < lo) delay = lo;
    }

    // Window: a minimum of 1 ms in, 8 ms out, so nothing clicks.
    const float min_attack = 48.0f;
    const float min_release = 384.0f;
    if (duration < min_attack + min_release) {
      duration = min_attack + min_release;
    }
    float attack = reverse ? 1.0f - current_.shape : current_.shape;
    if (burst) attack = 0.15f;
    float a_lo = min_attack / duration;
    float a_hi = 1.0f - min_release / duration;
    attack = CloudClip(attack, a_lo, a_hi);

    // Pan: equal power around the centre.
    float pan = 0.5f + current_.width * (Random() - 0.5f);
    g->gain_l = sqrtf(1.0f - pan) * norm * 1.41f;
    g->gain_r = sqrtf(pan) * norm * 1.41f;
    g->attack = attack;
    g->inv_attack = 1.0f / attack;
    g->inv_release = 1.0f / (1.0f - attack);
    g->phase = 0.0f;
    g->increment = 1.0f / duration;
    float head = static_cast<float>(write_)
        + (head_stopped_ ? 0.0f : static_cast<float>(wait));
    float pos = head - 1.0f - delay;
    while (pos < 0.0f) pos += kCloudBufferSize;
    while (pos >= kCloudBufferSize) pos -= kCloudBufferSize;
    g->pos = pos;
    g->speed = speed;
    g->wait = wait;
    g->lp = 0.0f;
    float a = fabsf(speed);
    g->lp_coef = a > 1.3f ? 1.1f / a : 1.0f;
    g->kill = 1.0f;
    g->active = true;
  }

  static inline float Window(float phase, float attack, float inv_attack,
                              float inv_release) {
    float t = phase < attack
        ? phase * inv_attack : (1.0f - phase) * inv_release;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
  }

  // One grain through the block. The window (and a kill fade) is computed at
  // both ends of the block and ramped linearly in between: over 0.5 ms that
  // is indistinguishable from the smoothstep, and keeps the inner loop to the
  // read, the anti-alias pole and the two pan gains.
  void RenderGrain(Grain* g, float* out_l, float* out_r, size_t n) {
    size_t i = 0;
    if (g->wait > 0) {
      i = g->wait;
      g->wait = 0;
    }
    const float size = static_cast<float>(kCloudBufferSize);
    size_t left = static_cast<size_t>((1.0f - g->phase) / g->increment) + 1;
    size_t len = n - i < left ? n - i : left;
    float phase_end = g->phase + g->increment * len;
    float kill_end = g->kill < 1.0f ? g->kill - len / 64.0f : 1.0f;
    if (kill_end < 0.0f) kill_end = 0.0f;
    float e = Window(g->phase, g->attack, g->inv_attack, g->inv_release)
        * g->kill;
    float e_end = Window(phase_end > 1.0f ? 1.0f : phase_end, g->attack,
                         g->inv_attack, g->inv_release) * kill_end;
    float de = len ? (e_end - e) / len : 0.0f;

    float pos = g->pos;
    float lp = g->lp;
    const float speed = g->speed;
    const float lp_coef = g->lp_coef;
    // The buffer holds int16: the scale goes into the pan gains.
    const float gl = g->gain_l * (1.0f / 32768.0f);
    const float gr = g->gain_r * (1.0f / 32768.0f);
    const int16_t* b = buffer_;
    float* l = out_l + i;
    float* r = out_r + i;
    for (size_t j = 0; j < len; ++j) {
      int32_t k = static_cast<int32_t>(pos);
      float f = pos - static_cast<float>(k);
      const int16_t* p = b + k;
      float xm1 = p[-1];
      float x0 = p[0];
      float x1 = p[1];
      float x2 = p[2];
      // 4-point Hermite.
      float c = (x1 - xm1) * 0.5f;
      float v = x0 - x1;
      float w = c + v;
      float a = w + v + (x2 - x0) * 0.5f;
      float bb = w + a;
      float s = (((a * f) - bb) * f + c) * f + x0;
      lp += lp_coef * (s - lp);
      float y = lp * e;
      e += de;
      l[j] += y * gl;
      r[j] += y * gr;
      pos += speed;
      if (pos >= size) {
        pos -= size;
      } else if (pos < 0.0f) {
        pos += size;
      }
    }
    g->phase = phase_end;
    g->kill = kill_end;
    g->pos = pos;
    g->lp = lp;
    if (phase_end >= 1.0f || kill_end <= 0.0f) {
      g->active = false;
      return;
    }
    float kill = g->kill;
    // Once per block: if the head could reach the grain before its fade-out
    // ends (freeze toggled under it), start fading now. The look-ahead
    // covers the next block plus the 64-sample fade.
    float d = static_cast<float>(write_) - 1.0f - pos;
    if (d < 0.0f) d += size;
    float consumption = speed - (head_stopped_ ? 0.0f : 1.0f);
    float reach = fabsf(consumption) * static_cast<float>(n + 64) + 16.0f;
    bool close = consumption > 0.0f ? d < reach : d > size - 8.0f - reach;
    if (kill >= 1.0f && close) g->kill = 0.999f;
  }

  int16_t* buffer_;
  int32_t write_;
  float write_gain_;
  bool head_stopped_;

  Grain grains_[kMaxGrains];
  float next_grain_;
  uint32_t rng_;

  MoodAnchor target_;
  MoodAnchor current_;

  CloudReverb reverb_;
  stmlib::OnePole lp_[2];
  stmlib::OnePole hp_[2];
  stmlib::OnePole fb_hp_;
  stmlib::OnePole fb_lp_;
  stmlib::OnePole reverb_hp_[2][2];
  float fb_[32];
  float limit_env_;
  int max_grains_;

  float env_fast_;
  float env_slow_;
  float env_peak_;
  float presence_;
  float pluck_;
  float drift_phase_;
  float level_;
  int active_grains_;

  DISALLOW_COPY_AND_ASSIGN(Cloud);
};

}  // namespace monsoon

#endif  // MONSOON_DSP_CLOUD_H_
