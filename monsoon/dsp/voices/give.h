// Monsoon-LNX voice: GIVE (FM bass oscillator). Port of synth_pack2 GIVE.
//
// Sound source only: one main oscillator fading triangle <-> saw with PWM at both ends,
// through-zero linear FM from a sine modulator whose index follows an internal envelope
// (restarted on p.trigger, scaled by p.accent), and the original's three square subs at
// -1 / -2 / -3 octaves (never modulated, the -1 oct band limited, each softened by a one-pole
// low-pass at twice its frequency). The saw uses polyBLEP in both directions, so the FM
// does not alias through the steps. No filter/VCA (engine). The engine's own sine SUB is
// separate from these squares.
//
// | control | name          | range                                                   | default |
// |---------|---------------|---------------------------------------------------------|---------|
// | TIMBRE  | FM amount     | index 0 .. 3.9 rad (curve 4*(x+x^2)/2)                  | -       |
// | COLOR   | WAVE          | 0 tri+PWM, .31 tri, .38..63 tri->saw, .69 saw, 1 saw -> pulse (PWM) | - |
// | x0 TUNE | FM ENV DECAY  | time constant of the FM envelope 31 ms .. 2 s, logarithmic (0.5 = 0.25 s) | 0.5 |
// | x1 POS  | FM ENV AMOUNT | 0 = constant FM (no envelope), 0.5 = a note starts at full index and settles to 20 % of it (stock), 1 = settles to 0 (pure wave) | 0.5 |
// | x2 DENS | FM RATIO      | modulator : carrier, 6 steps of 1/6: 0.5, 1, 1.5, 2, 3, 4 (0.25 = 1:1); the frequency deviation stays the same | 0.25 |
// | x3 SIZE | PWM RATE      | the PWM LFO 0.05 .. 12.8 Hz, logarithmic (0.5 = 0.8 Hz) | 0.5     |
// | x4 TEXT | PWM DEPTH     | 0 = static .. 0.5 = stock (tri peak 0.5 +- 0.35, pulse width 15 .. 50 %) .. 1 = double (limited to 5 .. 95 %) | 0.5 |
// | x5 FBK  | SQUARE SUBS   | the original's SUBS curve: -1 oct fades in over 0 .. 0.38, -2 oct over 0.25 .. 0.69, -3 oct over 0.57 .. 1; the main oscillator gives way | 0 |
// | x6 RVB  | DRIFT         | slow analog pitch drift 0 .. +-0.25 semitone            | 0       |
//
// Mono (same signal on both outputs). RAM ~150 B.
// Cost ~110 cycles/sample (estimate) at the defaults (+~8 of per-block work at 12-frame blocks); worst case
// (all three subs in, pulse + PWM, FM) ~150.
#ifndef MONSOON_DSP_VOICES_GIVE_H_
#define MONSOON_DSP_VOICES_GIVE_H_

#include "monsoon/dsp/voice.h"
#include "monsoon/dsp/voices/voice_mods.h"

namespace monsoon {

// Stock sound of the voice (see the table above): x[0..6].
static const float kGiveDefaults[kNumVoiceExtras] = { 0.5f, 0.5f, 0.25f, 0.5f, 0.5f, 0.0f, 0.0f };

class Give : public Voice {
 public:
  Give() { Init(); }
  ~Give() { }

  virtual void Init() {
    ph_ = 0.0f; pm_ = 0.0f; pwm_ph_ = 0.0f;
    env_ = 0.0f; vel_ = 1.0f;
    t_ = c_ = 0.0f; first_ = true;
    idx_prev_ = 0.0f; wt_prev_ = 0.0f; ws_prev_ = 1.0f; m_prev_ = 0.0f;
    for (int k = 0; k < kNumVoiceExtras; ++k) xs_[k] = kGiveDefaults[k];
    sub_ph_ = 0;
    for (int k = 0; k < 3; ++k) { sub_g_[k] = 0.0f; sub_lp_[k] = 0.0f; }
    main_g_ = 1.0f;
    drift_.Init(0x6A3Fu);
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    float tt = p.timbre < 0.f ? 0.f : (p.timbre > 1.f ? 1.f : p.timbre);
    float cc = p.color < 0.f ? 0.f : (p.color > 1.f ? 1.f : p.color);
    if (first_) {
      t_ = tt; c_ = cc;
      for (int k = 0; k < kNumVoiceExtras; ++k) xs_[k] = mods::Clamp01(p.x[k]);
      first_ = false;
    }
    t_ += 0.25f * (tt - t_);
    c_ += 0.25f * (cc - c_);
    for (int k = 0; k < kNumVoiceExtras; ++k) xs_[k] += 0.0625f * (mods::Clamp01(p.x[k]) - xs_[k]);
    // FM RATIO is stepped: read the raw control (a step may click once, never blows up).
    const int ri = (int)(mods::Clamp01(p.x[2]) * 5.999f);
    static const float kRatio[6] = { 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f };
    const float ratio = kRatio[ri];

    if (p.trigger) {
      env_ = 1.0f;
      float a = p.accent < 0.f ? 0.f : (p.accent > 1.f ? 1.f : p.accent);
      vel_ = 0.5f + a;   // 0.5 accent = 1
    }
    float rs = 1.0f / (float)size;
    // FM index, block target. Envelope amount a (stock 0.8: settles to 20 %), e = 1 - a + a * env * vel.
    float amt = xs_[1] < 0.5f ? 1.6f * xs_[1] : 0.8f + 0.4f * (xs_[1] - 0.5f);
    float idx_base = 2.0f * (t_ + t_ * t_);
    float ev = env_ * vel_;
    float e = 0.2f + 0.8f * env_ * vel_ + (0.8f - amt) * (1.0f - ev);
    if (e > 1.5f) e = 1.5f;
    float idx = idx_base * e;
    {
      // envelope time constant: 12000 samples (0.25 s) at 0.5, x 1/8 .. x 8
      float tau = 12000.0f * stmlib::SemitonesToRatio((xs_[0] - 0.5f) * 72.0f);
      env_ *= 1.0f - (float)size * (1.0f / tau);
    }

    // WAVE map
    float wt, ws, m, tdepth = 0.0f;
    float c = c_;
    if (c < 0.31f) { wt = 1.0f; ws = 0.0f; m = 0.0f; tdepth = 1.0f - c * (1.0f / 0.31f); }
    else if (c < 0.38f) { wt = 1.0f; ws = 0.0f; m = 0.0f; }
    else if (c < 0.63f) { float u = (c - 0.38f) * 4.0f; wt = 1.0f - u; ws = u; m = 0.0f; }
    else if (c < 0.69f) { wt = 0.0f; ws = 1.0f; m = 0.0f; }
    else { wt = 0.0f; ws = 1.0f; m = (c - 0.69f) * (1.0f / 0.31f); }

    float drift = drift_.Next(size) * 0.25f * xs_[6];
    float f0 = NoteToFrequency(p.note + drift);
    float inc = f0 * (1.0f / kSampleRate);
    if (inc > 0.2f) inc = 0.2f;
    const float minc = inc * ratio;

    // PWM LFO (0.8 Hz stock)
    float pwm_rate = 0.8f * stmlib::SemitonesToRatio((xs_[3] - 0.5f) * 96.0f);
    pwm_ph_ += pwm_rate * (1.0f / kSampleRate) * (float)size;
    pwm_ph_ -= (float)(int)pwm_ph_;
    float lfo = PSin(pwm_ph_) * (2.0f * xs_[4]);
    float peak = 0.5f + 0.35f * tdepth * lfo;
    float off = 0.325f + 0.175f * lfo;        // 0.15 .. 0.5 at the stock depth
    peak = peak < 0.05f ? 0.05f : (peak > 0.95f ? 0.95f : peak);
    off = off < 0.05f ? 0.05f : (off > 0.95f ? 0.95f : off);
    float rise = 2.0f / peak, fall = 2.0f / (1.0f - peak);

    // Square subs (the original's curve: three overlapping linear fade-ins).
    const float sx = xs_[5] * 127.0f;
    float sg[3];
    sg[0] = Ramp01(sx * (1.0f / 48.0f)) * 0.42f;
    sg[1] = Ramp01((sx - 32.0f) * (1.0f / 56.0f)) * 0.36f;
    sg[2] = Ramp01((sx - 72.0f) * (1.0f / 55.0f)) * 0.30f;
    float mg = 1.0f;
    if (sx > 0.0f) {
      float drop = (sg[0] * (1.0f / 0.42f) + sg[1] * (1.0f / 0.36f) + sg[2] * (1.0f / 0.30f)) * (1.0f / 3.0f);
      mg = (0.90f - 0.28f * drop) * (1.0f / 0.90f);
      // the original's sums are relative to a 0.90 main: rescale, then trim the total so the peak stays near 1
      float tot = mg;
      for (int k = 0; k < 3; ++k) { sg[k] *= 1.0f / 0.90f; tot += sg[k]; }
      float norm = 1.0f / (1.0f + 0.55f * (tot - 1.0f));
      mg *= norm;
      for (int k = 0; k < 3; ++k) sg[k] *= norm;
    }
    const bool subs_on = sx > 0.0f || sub_g_[0] > 0.0f || sub_g_[1] > 0.0f || sub_g_[2] > 0.0f ||
                         sub_lp_[0] != 0.0f || sub_lp_[1] != 0.0f || sub_lp_[2] != 0.0f;

    float di = (idx - idx_prev_) * rs, dwt = (wt - wt_prev_) * rs;
    float dws = (ws - ws_prev_) * rs, dm = (m - m_prev_) * rs;
    float ci = idx_prev_, cwt = wt_prev_, cws = ws_prev_, cm = m_prev_;
    idx_prev_ = idx; wt_prev_ = wt; ws_prev_ = ws; m_prev_ = m;

    for (size_t n = 0; n < size; ++n) {
      ci += di; cwt += dwt; cws += dws; cm += dm;
      // sine modulator
      pm_ += minc; if (pm_ >= 1.0f) pm_ -= 1.0f;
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
      out_l[n] = v;
    }

    if (subs_on) {
      // One 32-bit phase at inc / 8 (the -3 oct square); -2 / -1 oct are its phase x 2 / x 4, so the three
      // squares are its top bits. -1 oct: polyBLEP at both edges (no division: 1 / dt per block); -2 / -3 oct
      // naive (their one-pole at 2 x f leaves the aliasing below about -60 dB).
      const uint32_t sinc = (uint32_t)(inc * 0.125f * 4294967296.0f);
      const uint32_t dt1 = (sinc << 2) | 1u;                // -1 oct increment (never 0)
      const float inv1 = 1.0f / (float)dt1;
      float gcur[3], gstep[3], aco[3];
      bool on[3];
      for (int k = 0; k < 3; ++k) {
        gcur[k] = sub_g_[k];
        gstep[k] = (sg[k] - sub_g_[k]) * rs;
        on[k] = sg[k] > 0.0f || sub_g_[k] > 0.0f || sub_lp_[k] != 0.0f;
        sub_g_[k] = sg[k];
        float w = 12.566371f * inc * 0.125f * (float)(4 >> k);  // one-pole at 2 x the sub's frequency
        aco[k] = w / (1.0f + w);
      }
      float mcur = main_g_, mstep = (mg - main_g_) * rs;
      main_g_ = mg;
      uint32_t sp = sub_ph_;
      float lp0 = sub_lp_[0], lp1 = sub_lp_[1], lp2 = sub_lp_[2];
      for (size_t n = 0; n < size; ++n) {
        sp += sinc;
        mcur += mstep;
        float acc = out_l[n] * mcur;
        if (on[0]) {
          const uint32_t q = sp << 2;
          const float sgn = (q & 0x80000000u) ? -1.0f : 1.0f;
          const uint32_t e = q & 0x7FFFFFFFu;
          const uint32_t d = e < 0x80000000u - e ? e : 0x80000000u - e;   // distance to the nearest edge
          float v = sgn;
          if (d < dt1) { float t = 1.0f - (float)d * inv1; v -= sgn * t * t; }
          gcur[0] += gstep[0];
          lp0 += aco[0] * (gcur[0] * v - lp0);
          acc += lp0;
        }
        if (on[1]) {
          gcur[1] += gstep[1];
          const float v = (sp & 0x40000000u) ? -gcur[1] : gcur[1];
          lp1 += aco[1] * (v - lp1);
          acc += lp1;
        }
        if (on[2]) {
          gcur[2] += gstep[2];
          const float v = (sp & 0x80000000u) ? -gcur[2] : gcur[2];
          lp2 += aco[2] * (v - lp2);
          acc += lp2;
        }
        out_l[n] = acc;
      }
      // a sub faded out: let its low-pass settle, then switch it off
      if (sg[0] <= 0.0f && lp0 < 1e-5f && lp0 > -1e-5f) lp0 = 0.0f;
      if (sg[1] <= 0.0f && lp1 < 1e-5f && lp1 > -1e-5f) lp1 = 0.0f;
      if (sg[2] <= 0.0f && lp2 < 1e-5f && lp2 > -1e-5f) lp2 = 0.0f;
      sub_lp_[0] = lp0; sub_lp_[1] = lp1; sub_lp_[2] = lp2;
      sub_ph_ = sp;
    } else {
      sub_ph_ += (uint32_t)(inc * 0.125f * 4294967296.0f) * (uint32_t)size;
      main_g_ = mg;
    }

    for (size_t n = 0; n < size; ++n) {
      float o = SoftClip(out_l[n] * 0.95f);
      out_l[n] = o; out_r[n] = o;
    }
  }

 private:
  static inline float Ramp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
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
  float xs_[kNumVoiceExtras];
  uint32_t sub_ph_;
  float sub_g_[3], sub_lp_[3], main_g_;
  mods::Drift drift_;
  bool first_;
};

}  // namespace monsoon
#endif
