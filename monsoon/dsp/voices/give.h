// Monsoon-LNX voice: GIVE (FM bass oscillator). Port of synth_pack2 GIVE.
//
// Sound source only: one main oscillator fading triangle <-> saw with PWM at both ends,
// through-zero linear FM from a 1:1 sine whose index follows an internal envelope
// (restarted on p.trigger, scaled by p.accent). The saw uses polyBLEP in both
// directions, so the FM does not alias through the steps. No subs/filter/VCA (engine).
//
//   timbre = FM amount: index 0 .. 3.9 rad (curve 4*(x+x^2)/2); the envelope makes a note
//            start growly (full index) and settle to 20 % of it
//   color  = WAVE: 0 tri+PWM, .31 tri, .38..63 tri->saw, .69 saw, 1 saw -> pulse (PWM)
//
// Mono (same signal on both outputs). RAM ~70 B. Cost ~110 cycles/sample (estimate).
#ifndef MONSOON_DSP_VOICES_GIVE_H_
#define MONSOON_DSP_VOICES_GIVE_H_

#include "monsoon/dsp/voice.h"

namespace monsoon {

class Give : public Voice {
 public:
  Give() { Init(); }
  ~Give() { }

  virtual void Init() {
    ph_ = 0.0f; pm_ = 0.0f; pwm_ph_ = 0.0f;
    env_ = 0.0f; vel_ = 1.0f;
    t_ = c_ = 0.0f; first_ = true;
    idx_prev_ = 0.0f; wt_prev_ = 0.0f; ws_prev_ = 1.0f; m_prev_ = 0.0f;
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    float tt = p.timbre < 0.f ? 0.f : (p.timbre > 1.f ? 1.f : p.timbre);
    float cc = p.color < 0.f ? 0.f : (p.color > 1.f ? 1.f : p.color);
    if (first_) { t_ = tt; c_ = cc; first_ = false; }
    t_ += 0.25f * (tt - t_);
    c_ += 0.25f * (cc - c_);
    if (p.trigger) {
      env_ = 1.0f;
      float a = p.accent < 0.f ? 0.f : (p.accent > 1.f ? 1.f : p.accent);
      vel_ = 0.5f + a;   // 0.5 accent = 1
    }
    float rs = 1.0f / (float)size;
    // FM index, block target (envelope tau ~0.25 s, floor 20 %)
    float idx_base = 2.0f * (t_ + t_ * t_);
    float e = 0.2f + 0.8f * env_ * vel_;
    if (e > 1.5f) e = 1.5f;
    float idx = idx_base * e;
    env_ *= 1.0f - (float)size * (1.0f / 12000.0f);   // tau ~0.25 s

    // WAVE map
    float wt, ws, m, tdepth = 0.0f;
    float c = c_;
    if (c < 0.31f) { wt = 1.0f; ws = 0.0f; m = 0.0f; tdepth = 1.0f - c * (1.0f / 0.31f); }
    else if (c < 0.38f) { wt = 1.0f; ws = 0.0f; m = 0.0f; }
    else if (c < 0.63f) { float u = (c - 0.38f) * 4.0f; wt = 1.0f - u; ws = u; m = 0.0f; }
    else if (c < 0.69f) { wt = 0.0f; ws = 1.0f; m = 0.0f; }
    else { wt = 0.0f; ws = 1.0f; m = (c - 0.69f) * (1.0f / 0.31f); }

    float f0 = NoteToFrequency(p.note);
    float inc = f0 * (1.0f / kSampleRate);
    if (inc > 0.2f) inc = 0.2f;

    // PWM LFO 0.8 Hz
    pwm_ph_ += 0.8f * (1.0f / kSampleRate) * (float)size;
    pwm_ph_ -= (float)(int)pwm_ph_;
    float lfo = PSin(pwm_ph_);
    float peak = 0.5f + 0.35f * tdepth * lfo;
    float off = 0.325f + 0.175f * lfo;        // 0.15 .. 0.5
    float rise = 2.0f / peak, fall = 2.0f / (1.0f - peak);

    float di = (idx - idx_prev_) * rs, dwt = (wt - wt_prev_) * rs;
    float dws = (ws - ws_prev_) * rs, dm = (m - m_prev_) * rs;
    float ci = idx_prev_, cwt = wt_prev_, cws = ws_prev_, cm = m_prev_;
    idx_prev_ = idx; wt_prev_ = wt; ws_prev_ = ws; m_prev_ = m;

    for (size_t n = 0; n < size; ++n) {
      ci += di; cwt += dwt; cws += dws; cm += dm;
      // 1:1 modulator
      pm_ += inc; if (pm_ >= 1.0f) pm_ -= 1.0f;
      float inc_s = inc * (1.0f + ci * PSin(pm_));
      ph_ += inc_s;
      ph_ -= (float)(int)ph_;
      if (ph_ < 0.0f) ph_ += 1.0f;
      float dt = inc_s < 0.0f ? -inc_s : inc_s;
      if (dt > 0.45f) dt = 0.45f;
      float v = 0.0f;
      if (cwt > 0.0f) {
        float q = ph_ + 0.75f; q -= (float)(int)q;
        float tri = q < peak ? -1.0f + rise * q : 1.0f - fall * (q - peak);
        v += cwt * tri;
      }
      if (cws > 0.0f) {
        float s = Saw(ph_, dt);
        if (cm > 0.0f) {
          float q = ph_ + off; q -= (float)(int)q;
          s = (s - cm * Saw(q, dt)) * (1.0f / (1.0f + 0.5f * cm));
        }
        v += cws * s;
      }
      float o = SoftClip(v * 0.95f);
      out_l[n] = o; out_r[n] = o;
    }
  }

 private:
  static inline float Saw(float p, float dt) {
    float v = 2.0f * p - 1.0f;
    if (p < dt) { float u = p / dt; v -= 2.0f * u - u * u - 1.0f; }
    else if (p > 1.0f - dt) { float u = (p - 1.0f) / dt; v -= u * u + 2.0f * u + 1.0f; }
    return v;
  }
  static inline float SoftClip(float u) {
    if (u > 1.0f) u = 1.0f; else if (u < -1.0f) u = -1.0f;
    return 1.5f * u - 0.5f * u * u * u;
  }
  static inline float PSin(float ph) {
    ph -= (float)(int)ph;
    float u = ph < 0.5f ? ph : ph - 1.0f;
    float au = u < 0.0f ? -u : u;
    float y = 8.0f * u * (1.0f - 2.0f * au);
    float ay = y < 0.0f ? -y : y;
    return y + 0.225f * (y * ay - y);
  }

  float ph_, pm_, pwm_ph_, env_, vel_;
  float t_, c_;
  float idx_prev_, wt_prev_, ws_prev_, m_prev_;
  bool first_;
};

}  // namespace monsoon
#endif
