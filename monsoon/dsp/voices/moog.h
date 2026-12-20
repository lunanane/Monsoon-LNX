// Monsoon-LNX voice: MOOG (port of port/synth_va MOOG, Minimoog-style 2-oscillator bass).
//
// | control       | name         | range                                        | default     |
// |---------------|--------------|----------------------------------------------|-------------|
// | TIMBRE        | SHAPE        | saw (0) -> square (0.5) -> 5 % pulse (1)     | (panel)     |
// | COLOR         | OSC 2        | 0..0.5 detune 0..14 cents, 0.5..1 HARD SYNC  | (panel)     |
// | x0 TUNE       | OSC 2 COARSE | -12..+12 semitones, stepped, 0.5 = 0         | 0.5 (0 st)  |
// | x1 POSITION   | OSC MIX      | 0 osc 1 only, 0.5 equal, 1 osc 2 only        | 0.5         |
// | x2 DENSITY    | PWM DEPTH    | 0 off .. 1 = pulse width +-0.45              | 0 (off)     |
// | x3 SIZE       | PWM RATE     | 0.05..8 Hz, logarithmic                      | 0.5 (0.6 Hz)|
// | x4 TEXTURE    | STEREO       | 0 mono .. 1 osc 1 hard left, osc 2 hard right| 0.2 (60/40) |
// | x5 FBK        | DRIFT        | 0 .. +-0.25 semitone slow random pitch drift | 0 (off)     |
// | x6 RVB        | SQUARE SUB   | 0 .. full, square one octave below osc 1     | 0 (off)     |
//
//  TIMBRE: 0..0.5 raises the pulse blend, 0.5..1 narrows the width.
//  COLOR : 0..0.5 osc 2 free running, detuned 0..14 cents against osc 1 (0.25 = the original
//          +7 cents); 0.5..1 HARD SYNC, osc 2 the slave, ratio 1.506 (the original fifth + 7
//          cents) at 0.5 up to 4.0 at 1 (sync sweep).
//  x0 COARSE transposes osc 2 in semitones; in sync mode it scales the sync ratio by the same
//          interval (-12 st = half: 0.75..2.0).
//  x1 OSC MIX: both at full level in the middle; towards 0 osc 2 fades out, towards 1 osc 1.
//  x2/x3 PWM: a sine LFO moves the pulse width of both oscillators around the TIMBRE setting
//          (clamped to 5..95 %). It acts on the pulse part only: none at TIMBRE 0 (pure saw),
//          growing to full at TIMBRE 0.5 and above.
//  x4 STEREO: osc 1 panned left and osc 2 right by this amount (linear, the mono sum stays the
//          plain mix); the louder side is held at the stock level.
//  x5 DRIFT: each oscillator wanders independently (band-limited random walk, ~0.3 Hz), so the
//          detune beat breathes like an old analog.
//  x6 SUB: band-limited square one octave below osc 1 (the original's square sub, Minimoog-ish),
//          mono, added at up to the oscillators' level; the mix is scaled by 1 / (1 + sub / 2).
//
// Stereo: the two oscillators are split by STEREO (stock 60/40), so the detune beat and the sync
// tone widen a little.
// Kept from the original: 2 saw/pulse oscillators (pulse = saw - m * saw(+pw), DC free), PWM,
// +7 cent detune, hard sync with band-limited reset, square sub. Dropped (engine does them):
// noise, ladder, amp and filter envelopes, drive, glide (p.note is already glided).
// Band-limiting: 6-point polyBLEP on every wrap and on every sync reset (the sync path runs
// with a 3-sample delay so past samples can still be corrected); the sub shares osc 1's kernel.
// Sync fix (2026-12): the slave's own wrap and its pulse edge are now also band-limited when they
// fall into a reset sample, and the pulse edge is found from its actual travel (a moving width,
// PWM or TIMBRE, used to skip it). Before, each was an unfiltered step: hard sync now has about
// 20..25 dB less aliasing; free running is bit-identical to the previous voice.
// Switching color across 0.5 (free <-> sync) is a timbre switch and may click once; so may a
// COARSE step. All other extras are smoothed per block and ramped per sample.
// Cost (estimate from the Cortex-M4 loop): free ~150 cycles/sample (+~10 gain ramps, +~15 with
// the sub), sync ~220 + about 80 per BLEP event (+~10 edge tracking and ramps, +~20 with the
// sub): ~340 worst case (was ~300). RAM ~180 bytes, ~460 bytes of stack in sync.

#ifndef MONSOON_DSP_VOICES_MOOG_H_
#define MONSOON_DSP_VOICES_MOOG_H_

#include "monsoon/dsp/voices/va_common.h"
#include "monsoon/dsp/voices/voice_mods.h"

namespace monsoon {

// Extra parameters x[0..6] that give the stock sound (see the table above).
static const float kMoogDefaults[kNumVoiceExtras] = { 0.5f, 0.5f, 0.0f, 0.5f, 0.2f, 0.0f, 0.0f };

class MoogVoice : public Voice {
 public:
  ~MoogVoice() { }

  virtual void Init() {
    t1_ = t2_ = 0.0f;
    m_ = 0.0f;
    pw_ = 0.5f;
    for (int i = 0; i < va::kTail; ++i) carry_m_[i] = carry_s_[i] = carry_b_[i] = 0.0f;
    was_sync_ = false;
    sub_sign_ = 1.0f;
    u_prev_ = 0.5f;
    lfo_.Init(0.0f);
    drift1_.Init(0x1234567u);
    drift2_.Init(0x7654321u);
    first_ = true;
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace va;
    if (size > kMaxBlockSize) size = kMaxBlockSize;
    const float* x = p.x;
    float note = p.note < 0.0f ? 0.0f : (p.note > 120.0f ? 120.0f : p.note);
    float timbre = Clamp01(p.timbre), color = Clamp01(p.color);

    // DRIFT (x5): independent slow pitch wander per oscillator, up to +-0.25 st.
    float dr1 = drift1_.Next(size), dr2 = drift2_.Next(size);
    float drift = Clamp01(x[5]) * 0.25f;
    float note1 = note, note2 = note;
    if (drift > 0.0f) { note1 += drift * dr1; note2 += drift * dr2; }

    float dt1 = ClampInc(NoteToFrequency(note1) * kInvSr);
    bool sync = color >= 0.5f;
    float ratio;
    if (!sync) {
      ratio = stmlib::SemitonesToRatio(color * 28.0f * 0.01f);   // 0..14 cents
    } else {
      ratio = 1.5063f + (color - 0.5f) * 2.0f * (4.0f - 1.5063f);
    }
    float coarse = mods::Semitones(x[0], 12.0f);                 // x0: osc 2 COARSE
    if (coarse != 0.0f) ratio *= stmlib::SemitonesToRatio(coarse);
    float dt2;
    if (drift > 0.0f) {
      dt2 = ClampInc(NoteToFrequency(note2) * kInvSr * ratio);
    } else {
      dt2 = ClampInc(dt1 * ratio);
    }
    float inv1 = 1.0f / dt1, inv2 = 1.0f / dt2;

    // Shape targets (+ PWM, x2 depth / x3 rate) and the per-sample ramps of the block.
    float mt, pwt;
    if (timbre < 0.5f) {
      mt = timbre * 2.0f; pwt = 0.5f;
    } else {
      mt = 1.0f; pwt = 0.5f - (timbre - 0.5f) * 2.0f * 0.45f;
    }
    float lfo = lfo_.Next(mods::RateHz(x[3], 0.05f, 8.0f), size);
    float depth = Clamp01(x[2]);
    if (depth > 0.0f) {
      pwt += depth * 0.45f * lfo;
      pwt = pwt < 0.05f ? 0.05f : (pwt > 0.95f ? 0.95f : pwt);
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

    // Mix (x1), stereo (x4) and sub (x6) gains: smoothed per block, ramped per sample.
    float mix = Smooth(&mix_s_, Clamp01(x[1]), 0.25f, first_);
    float spr = Smooth(&spr_s_, Clamp01(x[4]), 0.25f, first_);
    float sub = Smooth(&sub_s_, Clamp01(x[6]), 0.25f, first_);
    float w1 = 2.0f * (1.0f - mix), w2 = 2.0f * mix;
    if (w1 > 1.0f) w1 = 1.0f;
    if (w2 > 1.0f) w2 = 1.0f;
    float pa = 0.5f + 0.5f * spr, pb = 0.5f - 0.5f * spr;      // osc 1: pa left, pb right
    float cl = pa * w1 + pb * w2, cr = pb * w1 + pa * w2;
    float louder = cl > cr ? cl : cr;
    float sub_norm = 1.0f / (1.0f + 0.5f * sub);
    float norm = 2.0f * sub_norm / louder;                       // 2 = the stock gain
    float c_new[5] = { norm * pa * w1, norm * pb * w2, norm * pb * w1, norm * pa * w2,
                       sub * sub_norm };
    if (first_) {
      for (int i = 0; i < 5; ++i) c_[i] = c_new[i];
      first_ = false;
    }
    float c[5], dc[5];
    for (int i = 0; i < 5; ++i) { c[i] = c_[i]; dc[i] = (c_new[i] - c_[i]) * inv_n; c_[i] = c_new[i]; }
    bool sub_on = c[4] > 0.0f || c_new[4] > 0.0f;
    float sb = sub_sign_;

    if (!sync) {
      was_sync_ = false;
      float t1 = t1_, t2 = t2_;
      for (size_t n = 0; n < size; ++n) {
        t1 += dt1;
        if (t1 >= 1.0f) { t1 -= 1.0f; sb = -sb; }
        t2 = Wrap1(t2 + dt2);
        float y1 = PulseBl(t1, pw, m, a1, inv1);
        float y2 = PulseBl(t2, pw, m, a2, inv2);
        float s = sub_on ? c[4] * SubSquare(sb, t1, a1, inv1) : 0.0f;
        out_l[n] = g * (c[0] * y1 + c[1] * y2) + s;
        out_r[n] = g * (c[2] * y1 + c[3] * y2) + s;
        m += dm; pw += dpw; g += dg;
        for (int i = 0; i < 5; ++i) c[i] += dc[i];
      }
      t1_ = t1; t2_ = t2;
      sub_sign_ = sb;
      return;
    }

    // Hard sync: osc 1 master (free), osc 2 slave reset at every master wrap. Everything runs
    // with a 3-sample delay through bm / bs / bb (naive sample n at index n + 3).
    float bm[kMaxBlockSize + kTail], bs[kMaxBlockSize + kTail], bb[kMaxBlockSize + kTail];
    for (int i = 0; i < kTail; ++i) {
      bm[i] = was_sync_ ? carry_m_[i] : 0.0f;
      bs[i] = was_sync_ ? carry_s_[i] : 0.0f;
      bb[i] = was_sync_ ? carry_b_[i] : 0.0f;
    }
    for (size_t i = kTail; i < size + kTail; ++i) { bm[i] = 0.0f; bs[i] = 0.0f; bb[i] = 0.0f; }
    float up = was_sync_ ? u_prev_ : Wrap1(t2_ + pw0);   // the pulse edge phase at the last sample
    was_sync_ = true;
    float t1 = t1_, ts = t2_;
    float du = dt2 + dpw;                            // travel of the slave's pulse edge
    float inv_du = du > 1.0e-6f ? 1.0f / du : 0.0f;
    for (size_t n = 0; n < size; ++n) {
      int j = (int)n + kLead;
      t1 += dt1;
      bool w1 = t1 >= 1.0f;
      if (w1) { t1 -= 1.0f; sb = -sb; }
      float s0 = ts;
      ts += dt2;
      bool wn = ts >= 1.0f;
      if (wn) ts -= 1.0f;
      bm[j] += PulseBl(t1, pw, m, a1, inv1);
      if (sub_on) bb[j] = SubSquare(sb, t1, a1, inv1);
      if (w1) {
        float frac = t1 * inv1;                      // samples since the reset
        float pr = ts - frac * dt2;                  // slave phase at the reset instant
        if (pr < 0.0f) pr += 1.0f;
        // Slave edges in the same sample (they used to be missed): its own wrap and its pulse
        // edge before the reset, its pulse edge after it.
        float len = (1.0f - frac) * dt2;             // slave travel before the reset
        if (s0 + len >= 1.0f) AddStep(bs, j, 1.0f - (1.0f - s0) * inv2, -2.0f);
        float lu = (1.0f - frac) * du;               // pulse edge travel before the reset
        if (du > 0.0f && up + lu >= 1.0f) AddStep(bs, j, Clamp01(1.0f - (1.0f - up) * inv_du), 2.0f * m);
        ts = frac * dt2;
        if (pw + ts >= 1.0f) AddStep(bs, j, (ts - (1.0f - pw)) * inv2, 2.0f * m);
        float qb = Wrap1(pr + pw);
        float h = -2.0f * pr - m * 2.0f * (pw - qb); // jump of saw(t) - m saw(t + pw)
        AddStep(bs, j, frac, h);
      } else {
        if (wn) AddStep(bs, j, ts * inv2, -2.0f);
        // The pulse edge moves at dt2 plus the width's own motion (which can speed it up or,
        // at very low notes with a fast width change, reverse it): crossings are found from
        // its actual travel since the last sample.
        float u0 = Wrap1(ts + pw);
        float d = u0 - up;
        if (d < -0.5f) {                             // wrapped forwards
          d += 1.0f;
          AddStep(bs, j, Clamp01(u0 / d), 2.0f * m);
        } else if (d > 0.5f) {                       // wrapped backwards
          d = 1.0f - d;
          AddStep(bs, j, Clamp01((1.0f - u0) / d), -2.0f * m);
        }
      }
      float u = Wrap1(ts + pw);
      up = u;
      bs[j] += (2.0f * ts - 1.0f) - m * (2.0f * u - 1.0f);
      float y1 = bm[n], y2 = bs[n];
      float s = c[4] * bb[n];
      out_l[n] = g * (c[0] * y1 + c[1] * y2) + s;
      out_r[n] = g * (c[2] * y1 + c[3] * y2) + s;
      m += dm; pw += dpw; g += dg;
      for (int i = 0; i < 5; ++i) c[i] += dc[i];
    }
    for (int i = 0; i < kTail; ++i) {
      carry_m_[i] = bm[size + i]; carry_s_[i] = bs[size + i]; carry_b_[i] = bb[size + i];
    }
    t1_ = t1; t2_ = ts;
    u_prev_ = up;
    sub_sign_ = sb;
  }

 private:
  float t1_, t2_, m_, pw_;
  float carry_m_[va::kTail], carry_s_[va::kTail], carry_b_[va::kTail];
  bool was_sync_, first_;
  float sub_sign_, u_prev_;
  float mix_s_, spr_s_, sub_s_;
  float c_[5];
  mods::Lfo lfo_;
  mods::Drift drift1_, drift2_;
};

}  // namespace monsoon

#endif  // MONSOON_DSP_VOICES_MOOG_H_
