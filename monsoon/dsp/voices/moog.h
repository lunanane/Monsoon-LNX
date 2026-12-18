// Monsoon-LNX voice: MOOG (port of port/synth_va MOOG, Minimoog-style 2-oscillator bass).
//
//  timbre : SHAPE of both oscillators, saw (0) -> square (0.5) -> narrow pulse 5 % (1)
//           (0..0.5 raises the pulse blend, 0.5..1 narrows the width = PWM).
//  color  : oscillator 2. 0..0.5 free running, detuned 0..14 cents against osc 1 (0.25 = the
//           original +7 cents; 0 = unison, 0.5 = 14 cents); 0.5..1 HARD SYNC, osc 2 the slave,
//           ratio 1.506 (the original fifth + 7 cents) at 0.5 up to 4.0 at 1 (sync sweep).
//
// Stereo: light split of the two oscillators (osc 1 60/40 L/R, osc 2 40/60), so the detune beat
// and the sync tone widen a little; the mono sum is the plain sum.
// Kept from the original: 2 saw/pulse oscillators (pulse = saw - m * saw(+pw), DC free), PWM,
// +7 cent detune, hard sync with band-limited reset. Dropped (engine does them): sub, noise,
// ladder, amp and filter envelopes, drive, glide (p.note is already glided).
// Band-limiting: 6-point polyBLEP on every wrap and on every sync reset (the sync path runs
// with a 3-sample delay so past samples can still be corrected).
// Switching color across 0.5 (free <-> sync) is a timbre switch and may click once.
// Cost (estimate from the Cortex-M4 loop): free ~150 cycles/sample, sync ~220 + about 80 per
// BLEP event (a few a block at low pitch), ~300 worst case. RAM about 100 bytes.

#ifndef MONSOON_DSP_VOICES_MOOG_H_
#define MONSOON_DSP_VOICES_MOOG_H_

#include "monsoon/dsp/voices/va_common.h"

namespace monsoon {

class MoogVoice : public Voice {
 public:
  ~MoogVoice() { }

  virtual void Init() {
    t1_ = t2_ = 0.0f;
    m_ = 0.0f;
    pw_ = 0.5f;
    for (int i = 0; i < va::kTail; ++i) carry_m_[i] = carry_s_[i] = 0.0f;
    was_sync_ = false;
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace va;
    if (size > kMaxBlockSize) size = kMaxBlockSize;
    float note = p.note < 0.0f ? 0.0f : (p.note > 120.0f ? 120.0f : p.note);
    float timbre = Clamp01(p.timbre), color = Clamp01(p.color);

    float dt1 = ClampInc(NoteToFrequency(note) * kInvSr);
    bool sync = color >= 0.5f;
    float ratio;
    if (!sync) {
      ratio = stmlib::SemitonesToRatio(color * 28.0f * 0.01f);   // 0..14 cents
    } else {
      ratio = 1.5063f + (color - 0.5f) * 2.0f * (4.0f - 1.5063f);
    }
    float dt2 = ClampInc(dt1 * ratio);
    float inv1 = 1.0f / dt1, inv2 = 1.0f / dt2;

    // Shape targets and the per-sample ramps of the block.
    float mt, pwt;
    if (timbre < 0.5f) {
      mt = timbre * 2.0f; pwt = 0.5f;
    } else {
      mt = 1.0f; pwt = 0.5f - (timbre - 0.5f) * 2.0f * 0.45f;
    }
    float m0 = m_, pw0 = pw_;
    float m1 = m0 + 0.25f * (mt - m0), pw1 = pw0 + 0.25f * (pwt - pw0);
    m_ = m1; pw_ = pw1;
    float inv_n = 1.0f / (float)size;
    float dm = (m1 - m0) * inv_n, dpw = (pw1 - pw0) * inv_n;
    float g0 = 0.5f / PulsePeak(m0, pw0), g1 = 0.5f / PulsePeak(m1, pw1);
    float dg = (g1 - g0) * inv_n;
    float m = m0, pw = pw0, g = g0;
    float a1 = 3.0f * dt1, a2 = 3.0f * dt2;

    if (!sync) {
      was_sync_ = false;
      float t1 = t1_, t2 = t2_;
      for (size_t n = 0; n < size; ++n) {
        t1 = Wrap1(t1 + dt1);
        t2 = Wrap1(t2 + dt2);
        float y1 = PulseBl(t1, pw, m, a1, inv1);
        float y2 = PulseBl(t2, pw, m, a2, inv2);
        out_l[n] = g * (0.6f * y1 + 0.4f * y2) * 2.0f;
        out_r[n] = g * (0.4f * y1 + 0.6f * y2) * 2.0f;
        m += dm; pw += dpw; g += dg;
      }
      t1_ = t1; t2_ = t2;
      return;
    }

    // Hard sync: osc 1 master (free), osc 2 slave reset at every master wrap. Everything runs
    // with a 3-sample delay through bm / bs (naive sample n at index n + 3).
    float bm[kMaxBlockSize + kTail], bs[kMaxBlockSize + kTail];
    for (int i = 0; i < kTail; ++i) { bm[i] = was_sync_ ? carry_m_[i] : 0.0f; bs[i] = was_sync_ ? carry_s_[i] : 0.0f; }
    for (size_t i = kTail; i < size + kTail; ++i) { bm[i] = 0.0f; bs[i] = 0.0f; }
    was_sync_ = true;
    float t1 = t1_, ts = t2_;
    for (size_t n = 0; n < size; ++n) {
      int j = (int)n + kLead;
      t1 += dt1;
      bool w1 = t1 >= 1.0f;
      if (w1) t1 -= 1.0f;
      ts += dt2;
      bool wn = ts >= 1.0f;
      if (wn) ts -= 1.0f;
      bm[j] += PulseBl(t1, pw, m, a1, inv1);
      if (w1) {
        float frac = t1 * inv1;                      // samples since the reset
        float pr = ts - frac * dt2;                  // slave phase at the reset instant
        if (pr < 0.0f) pr += 1.0f;
        ts = frac * dt2;
        float qb = Wrap1(pr + pw);
        float h = -2.0f * pr - m * 2.0f * (pw - qb); // jump of saw(t) - m saw(t + pw)
        AddStep(bs, j, frac, h);
      } else {
        if (wn) AddStep(bs, j, ts * inv2, -2.0f);
        float u0 = Wrap1(ts + pw);
        if (u0 < dt2) AddStep(bs, j, u0 * inv2, 2.0f * m);
      }
      float u = Wrap1(ts + pw);
      bs[j] += (2.0f * ts - 1.0f) - m * (2.0f * u - 1.0f);
      float y1 = bm[n], y2 = bs[n];
      out_l[n] = g * (0.6f * y1 + 0.4f * y2) * 2.0f;
      out_r[n] = g * (0.4f * y1 + 0.6f * y2) * 2.0f;
      m += dm; pw += dpw; g += dg;
    }
    for (int i = 0; i < kTail; ++i) { carry_m_[i] = bm[size + i]; carry_s_[i] = bs[size + i]; }
    t1_ = t1; t2_ = ts;
  }

 private:
  float t1_, t2_, m_, pw_;
  float carry_m_[va::kTail], carry_s_[va::kTail];
  bool was_sync_;
};

}  // namespace monsoon

#endif  // MONSOON_DSP_VOICES_MOOG_H_
