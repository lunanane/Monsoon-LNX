// PHASE: Casio-CZ style phase distortion. A cosine is read through a piecewise-linear warped phase;
// 8 waves (saw, square, pulse, double sine, saw-pulse, and three resonant waves: resonance carrier
// under a saw / triangle / trapezoid window). Mono (same signal on both outputs).
// Port of port/synth_pack1 PHASE (float).
//
//   timbre : DCW, the distortion amount 0..1 (0 = plain cosine; 1 = full saw / narrow pulse / resonance
//            16x the fundamental). (original t2)
//   color  : WAVE, 8 equal steps over 0..1: saw, square, pulse, double sine, saw-pulse, resonance+saw,
//            resonance+triangle, resonance+trapezoid. Stepped, not crossfaded. (original t1)
//
// The original DCW envelope is kept as an internal decay: on p.trigger an envelope restarts at 1 and
// decays (T60 about 0.4 s); DCW = timbre + 0.7 * (0.5 + 0.8 * accent) * env, clamped to 0..1 (the original
// default amount 90/127 with its velocity scaling). So a note opens bright and settles to `timbre`.
// Kept: all 8 waves, wave-width limiting against aliasing (min segment width 4 x increment, resonance
// carrier below 0.4 fs), 10 Hz DC blocker (the resonant waves are not DC free).
// Dropped: amp envelope, VCA, optional second line (detuned) and ring modulation.
// CPU: ~75 cycles / sample + ~120 per 8-sample sub-block setup (4 divides) ~ 90 cycles / sample.
// RAM: ~80 bytes.
#ifndef MONSOON_DSP_VOICES_PHASE_H_
#define MONSOON_DSP_VOICES_PHASE_H_

#include "monsoon/dsp/voices/pack1_common.h"

namespace monsoon {

class PhaseVoice : public Voice {
 public:
  PhaseVoice() { Init(); }
  ~PhaseVoice() { }

  virtual void Init() {
    ph_ = 0.0f;
    env_ = 0.0f;
    dc_x_ = dc_y_ = 0.0f;
    d_prev_ = 0.0f;
    first_ = true;
    sm_t_.Reset();
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace pack1;
    if (p.trigger) env_ = 1.0f;
    float timbre = sm_t_.Process(Clamp(p.timbre, 0.0f, 1.0f), 0.3f);
    int w = int(Clamp(p.color, 0.0f, 0.9999f) * 8.0f);
    float inc = NoteToInc(p.note, 0.4f);

    float amt = 0.7f * (0.5f + 0.8f * Clamp(p.accent, 0.0f, 1.0f));
    float dend = Clamp(timbre + amt * env_, 0.0f, 1.0f);
    env_ *= 0.98855f;  // per 32-sample block: T60 0.4 s
    if (first_) { d_prev_ = dend; first_ = false; }

    float wmin = 4.0f * inc;
    float rmax = 0.4f / inc;
    size_t nsub = (size + 7) >> 3;
    size_t n = 0;
    for (size_t j = 0; j < nsub; ++j) {
      float d = d_prev_ + (dend - d_prev_) * float(j + 1) / float(nsub);
      Setup(w, d, wmin, rmax);
      size_t end = n + 8 > size ? size : n + 8;
      for (; n < end; ++n) {
        ph_ += inc;
        if (ph_ >= 1.0f) ph_ -= 1.0f;
        float y = w >= 5 ? EvalRes(w, ph_) : EvalPw(ph_);
        float o = y - dc_x_ + kDcPole * dc_y_;
        dc_x_ = y;
        dc_y_ = o;
        out_l[n] = out_r[n] = o * 0.75f;
      }
    }
    d_prev_ = dend;
  }

 private:
  static constexpr float kDcPole = 0.998691f;  // 1 - 2 pi 10 Hz / 48 kHz

  static inline float CosQ(float q) {  // q in [0,1)
    float x = q * 512.0f;
    int i = int(x);
    float f = x - float(i);
    return pack1::kCos[i] + (pack1::kCos[i + 1] - pack1::kCos[i]) * f;
  }

  void Setup(int w, float d, float wmin, float rmax) {
    using namespace pack1;
    for (int i = 0; i < 4; ++i) { base_[i] = 0.0f; slope_[i] = 0.0f; }
    b_[0] = b_[1] = b_[2] = 1.0f;
    if (w >= 5) {
      r_ = 1.0f + 15.0f * d;
      if (r_ > rmax) r_ = rmax;
      if (r_ < 1.0f) r_ = 1.0f;
      return;
    }
    if (w == 0) {  // SAW
      float k = Clamp(0.5f - d * 0.4974f, wmin, 0.5f);
      b_[0] = k;
      base_[1] = 0.5f;
      slope_[0] = 0.5f / k;
      slope_[1] = 0.5f / (1.0f - k);
    } else if (w == 1) {  // SQUARE
      float k = Clamp(0.5f - d * 0.4974f, wmin, 0.5f);
      b_[0] = k; b_[1] = 0.5f; b_[2] = 0.5f + k;
      base_[1] = 0.5f; base_[2] = 0.5f;
      slope_[0] = slope_[2] = 0.5f / k;
    } else if (w == 2) {  // PULSE
      float wd = Clamp(1.0f - d * 0.95f, wmin, 1.0f);
      b_[0] = wd;
      slope_[0] = 1.0f / wd;
    } else if (w == 3) {  // DOUBLE SINE
      b_[0] = 0.5f;
      base_[1] = 0.5f - 0.5f * d;
      slope_[0] = slope_[1] = 1.0f + d;
    } else {  // SAW-PULSE
      float k = Clamp(0.25f - d * 0.2487f, wmin, 0.25f);
      b_[0] = k; b_[1] = 0.5f;
      base_[1] = 0.5f;
      slope_[0] = 0.5f / k;
      slope_[1] = 0.5f / (0.5f - k);
    }
  }

  inline float EvalPw(float ph) const {
    int i;
    float bb;
    if (ph < b_[0]) { i = 0; bb = 0.0f; }
    else if (ph < b_[1]) { i = 1; bb = b_[0]; }
    else if (ph < b_[2]) { i = 2; bb = b_[1]; }
    else { i = 3; bb = b_[2]; }
    float q = base_[i] + (ph - bb) * slope_[i];
    q -= float(int(q));
    return CosQ(q);
  }

  inline float EvalRes(int w, float ph) const {
    float x = ph * r_;
    float q = x - float(int(x));
    float c = CosQ(q);
    float wv;
    if (w == 5) wv = 1.0f - ph;
    else if (w == 6) wv = ph < 0.5f ? 2.0f * ph : 2.0f - 2.0f * ph;
    else { wv = 2.0f - 2.0f * ph; if (wv > 1.0f) wv = 1.0f; }
    return wv * (1.0f - c) - 1.0f;
  }

  float ph_, env_, dc_x_, dc_y_, d_prev_;
  bool first_;
  float b_[3], base_[4], slope_[4], r_;
  pack1::Smoother sm_t_;
};

}  // namespace monsoon

#endif
