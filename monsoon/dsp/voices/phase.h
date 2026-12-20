// PHASE: Casio-CZ style phase distortion. A cosine is read through a piecewise-linear warped phase;
// 8 waves (saw, square, pulse, double sine, saw-pulse, and three resonant waves: resonance carrier
// under a saw / triangle / trapezoid window). A second line (detuned or at an interval) shares the
// warp; ring (line 1 x line 2); LINE SPLIT puts line 1 left and line 2 right. Mono until line 2 is
// split.
// Port of port/synth_pack1 PHASE (float).
//
// | control | name          | range                                                       | default |
// |---------|---------------|-------------------------------------------------------------|---------|
// | TIMBRE  | DCW           | distortion amount 0..1 (0 = plain cosine; 1 = full saw / narrow pulse / resonance 16x) | - |
// | COLOR   | WAVE          | 8 steps: saw, square, pulse, double sine, saw-pulse, reso+saw, reso+tri, reso+trapezoid | - |
// | x0 TUNE | LINE 2 TUNE   | 0..+24 st, 24 x^2 (fine detune low, intervals high; 0.063 = 10 cents) | 0.063 |
// | x1 POS  | LINE 2 LEVEL  | 0 = off .. 1 = line 1 and line 2 equal (y = l1 + x (l2 - l1) / 2)    | 0     |
// | x2 DENS | RING          | 0 = off .. 1 = line 1 x line 2 only (crossfade; works without LINE 2 LEVEL) | 0 |
// | x3 SIZE | DCW ENV AMT   | 0..1: DCW = timbre + x (0.5 + 0.8 accent) env                 | 0.7     |
// | x4 TEXT | DCW ENV DECAY | T60 50 ms .. 3 s (log; 0.508 = 0.4 s)                        | 0.508   |
// | x5 FBK  | LINE SPLIT    | 0 = mono .. 1 = line 1 left, line 2 right (scaled by LINE 2 LEVEL) | 0  |
// | x6 RVB  | DRIFT         | 0..1: slow pitch wander, independent per line, up to +-0.3 st | 0       |
//
// DCW envelope: on p.trigger it restarts at 1 and decays (T60 = DCW ENV DECAY), so a note opens bright
// and settles to `timbre`. Line 2 uses line 1's warp (as the original); while line 2 is heard, the
// anti-alias segment limit and the resonance limit follow the higher line (blended in with its level).
// Kept: all 8 waves, wave-width limiting against aliasing (min segment width 4 x increment, resonance
// carrier below 0.4 fs), 10 Hz DC blocker (the resonant waves are not DC free), line 2, ring.
// Dropped: amp envelope, VCA (engine).
// CPU: line 1 ~75 cycles / sample + ~120 per 8-sample sub-block setup ~ 90 cycles / sample (as before);
// with line 2 or ring on: + ~30 (second warp read) + ~15 (mix, ring, second DC blocker) ~ 135.
// RAM: ~0.2 KB.
#ifndef MONSOON_DSP_VOICES_PHASE_H_
#define MONSOON_DSP_VOICES_PHASE_H_

#include <math.h>
#include "monsoon/dsp/voices/pack1_common.h"

namespace monsoon {

// x0..x6 defaults (see the table above): the stock sound.
static const float kPhaseDefaults[kNumVoiceExtras] = {0.063f, 0.0f, 0.0f, 0.7f, 0.5079f, 0.0f, 0.0f};

class PhaseVoice : public Voice {
 public:
  PhaseVoice() { Init(); }
  ~PhaseVoice() { }

  virtual void Init() {
    ph_ = ph2_ = 0.0f;
    env_ = 0.0f;
    dc_x_[0] = dc_y_[0] = dc_x_[1] = dc_y_[1] = 0.0f;
    d_prev_ = 0.0f;
    first_ = true;
    sm_t_.Reset();
    lg_.Reset();
    rg_.Reset();
    split_.Reset();
    blend_.Reset();
    decay_x_ = -1.0f;
    decay_size_ = 0;
    decay_k_ = 0.98855f;
    drift_[0].Init(0x3A7E9u);
    drift_[1].Init(0x6D215u);
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace pack1;
    if (p.trigger) env_ = 1.0f;
    float timbre = sm_t_.Process(Clamp(p.timbre, 0.0f, 1.0f), 0.3f);
    int w = int(Clamp(p.color, 0.0f, 0.9999f) * 8.0f);
    float dr = mods::Clamp01(p.x[6]) * 0.3f;
    float d1 = drift_[0].Next(size) * dr;
    float d2 = drift_[1].Next(size) * dr;
    float inc = NoteToInc(p.note + d1, 0.4f);
    float t2 = mods::Clamp01(p.x[0]);
    float inc2 = NoteToInc(p.note + 24.0f * t2 * t2 + d2, 0.4f);

    // line 2 level, ring, split: per block smoothed, per sample ramped
    float dlg, drg, dsp;
    float lg = lg_.Begin(mods::Clamp01(p.x[1]), 0.25f, size, &dlg);
    float rg = rg_.Begin(mods::Clamp01(p.x[2]), 0.25f, size, &drg);
    float sp = split_.Begin(mods::Clamp01(p.x[5]), 0.25f, size, &dsp);
    bool two = !(lg == 0.0f && dlg == 0.0f && rg == 0.0f && drg == 0.0f);

    float amt = mods::Clamp01(p.x[3]) * (0.5f + 0.8f * Clamp(p.accent, 0.0f, 1.0f));
    float dend = Clamp(timbre + amt * env_, 0.0f, 1.0f);
    env_ *= DecayCoefficient(p.x[4], size);
    if (first_) { d_prev_ = dend; first_ = false; }

    // anti-alias limits follow the higher line while line 2 is heard
    float bl = blend_.Next(two ? Clamp(4.0f * (lg_.v + rg_.v), 0.0f, 1.0f) : 0.0f, 0.25f);
    float ieff = inc + bl * ((inc2 > inc ? inc2 : inc) - inc);
    float wmin = 4.0f * ieff;
    float rmax = 0.4f / ieff;
    size_t nsub = (size + 7) >> 3;
    size_t n = 0;
    if (!two) {
      ph2_ += inc2 * float(size);  // keep line 2 free running
      ph2_ -= float(int(ph2_));
      for (size_t j = 0; j < nsub; ++j) {
        float d = d_prev_ + (dend - d_prev_) * float(j + 1) / float(nsub);
        Setup(w, d, wmin, rmax);
        size_t end = n + 8 > size ? size : n + 8;
        for (; n < end; ++n) {
          ph_ += inc;
          if (ph_ >= 1.0f) ph_ -= 1.0f;
          float y = w >= 5 ? EvalRes(w, ph_) : EvalPw(ph_);
          float o = y - dc_x_[0] + kDcPole * dc_y_[0];
          dc_x_[0] = y;
          dc_y_[0] = o;
          out_l[n] = out_r[n] = o * 0.75f;
        }
      }
      dc_x_[1] = dc_x_[0];
      dc_y_[1] = dc_y_[0];
    } else {
      for (size_t j = 0; j < nsub; ++j) {
        float d = d_prev_ + (dend - d_prev_) * float(j + 1) / float(nsub);
        Setup(w, d, wmin, rmax);
        size_t end = n + 8 > size ? size : n + 8;
        for (; n < end; ++n) {
          ph_ += inc;
          if (ph_ >= 1.0f) ph_ -= 1.0f;
          ph2_ += inc2;
          if (ph2_ >= 1.0f) ph2_ -= 1.0f;
          float y1 = w >= 5 ? EvalRes(w, ph_) : EvalPw(ph_);
          float y2 = w >= 5 ? EvalRes(w, ph2_) : EvalPw(ph2_);
          float h = lg * 0.5f * (y2 - y1);
          float l = y1 + h - sp * h;
          float r = y1 + h + sp * h;
          float rm = y1 * y2;
          l += rg * (rm - l);
          r += rg * (rm - r);
          float ol = l - dc_x_[0] + kDcPole * dc_y_[0];
          float orr = r - dc_x_[1] + kDcPole * dc_y_[1];
          dc_x_[0] = l;
          dc_y_[0] = ol;
          dc_x_[1] = r;
          dc_y_[1] = orr;
          out_l[n] = ol * 0.75f;
          out_r[n] = orr * 0.75f;
          lg += dlg; rg += drg; sp += dsp;
        }
      }
    }
    d_prev_ = dend;
  }

 private:
  static constexpr float kDcPole = 0.998691f;  // 1 - 2 pi 10 Hz / 48 kHz
  static constexpr float kDecayDefault = 0.5079f;  // log(8) / log(60): T60 0.4 s

  // Per-block envelope factor: 0.98855 per 32 samples at T60 0.4 s, scaled to T60 = 0.4 s x
  // 60^(x - 0.5079) (50 ms .. 3 s). powf only when x or the block size change.
  float DecayCoefficient(float x, size_t size) {
    x = mods::Clamp01(x);
    if (x != decay_x_ || size != decay_size_) {
      decay_x_ = x;
      decay_size_ = size;
      float e = powf(60.0f, kDecayDefault - x) * (float(size) * (1.0f / 32.0f));
      decay_k_ = powf(0.98855f, e);
    }
    return decay_k_;
  }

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

  float ph_, ph2_, env_, dc_x_[2], dc_y_[2], d_prev_;
  bool first_;
  float b_[3], base_[4], slope_[4], r_;
  float decay_x_, decay_k_;
  size_t decay_size_;
  pack1::Smoother sm_t_;
  pack1::Ramp lg_, rg_, split_, blend_;
  mods::Drift drift_[2];
};

}  // namespace monsoon

#endif
