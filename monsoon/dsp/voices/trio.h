// TRIO: three band-limited oscillators with one wave morph (triangle -> saw -> square -> 10% pulse),
// osc 2 detuned up / osc 3 detuned down, osc 2 hard-syncable to osc 1, ring modulation (osc 2 ->
// osc 1 x osc 2), osc 2 / osc 3 intervals and levels, stereo spread, analog drift. Stereo: osc 1
// centre, osc 2 to the right, osc 3 to the left (by STEREO).
// Port of port/synth_pack1 TRIO (float, minBLEP like the original).
//
// | control | name          | range                                   | default    |
// |---------|---------------|-----------------------------------------|------------|
// | TIMBRE  | WAVE          | 0 triangle, ~0.33 saw, ~0.66 square, 1 10 % pulse (morph)  | -  |
// | COLOR   | DETUNE / SYNC | 0..0.5 detune 5..49 cents (quadratic, osc 2 up, osc 3 down); 0.5..1 osc 2 hard sync to osc 1, interval 0..+24 st (on top of 49 cents) | - |
// | x0 TUNE | OSC 3 INTERVAL| -24..+24 st, whole semitones (the original's default was -12)  | 0.5 (0 st) |
// | x1 POS  | RING MOD      | 0 = off .. 1 = osc 2 replaced by osc 1 x osc 2 (crossfade)     | 0          |
// | x2 DENS | OSC 2 LEVEL   | 0..1 (linear gain)                       | 1.0        |
// | x3 SIZE | OSC 3 LEVEL   | 0..1 (linear gain)                       | 1.0        |
// | x4 TEXT | STEREO        | 0 = mono .. 1 = osc 2 hard right, osc 3 hard left (far side gain 1 - x) | 0.3 |
// | x5 FBK  | DRIFT         | 0..1: independent slow pitch wander per osc, up to +-0.3 st    | 0          |
// | x6 RVB  | OSC 2 INTERVAL| -24..+24 st, whole semitones; with SYNC it adds to the sync interval | 0.5 (0 st) |
//
// Ring: band-limited osc 1 x band-limited osc 2 at osc 2's place and level (the product of two
// band-limited waves; its sum tones can alias a little at high notes, as in the original), through a
// 10 Hz DC blocker (near unison the product carries a slowly beating offset that would thump the VCA).
// Kept: 3 oscs, wave morph, detune, sync, ring, osc 3 interval, minBLEP on saw/pulse edges and sync resets.
// Dropped (engine provides): filter (LP/BP/HP), filter envelope, amp envelope, VCA.
// The wave morph is peak-normalised (the narrow pulse would otherwise peak at 1.8).
// Levels, ring and stereo are smoothed per block and ramped per sample; the intervals step.
// CPU: each osc renders mono with its own BLEP buffer (one 20-tap BLEP per edge, before: two, L and R):
// 3 osc x ~35 cycles + mix/ring/pan ~20 ~ 125 cycles / sample, + ~60 cycles per BLEP event
// (before: ~190 + ~120 per event). RAM: ~0.75 KB (3 mono BLEP buffers).
#ifndef MONSOON_DSP_VOICES_TRIO_H_
#define MONSOON_DSP_VOICES_TRIO_H_

#include "monsoon/dsp/voices/pack1_common.h"

namespace monsoon {

// x0..x6 defaults (see the table above): the stock sound.
static const float kTrioDefaults[kNumVoiceExtras] = {0.5f, 0.0f, 1.0f, 1.0f, 0.3f, 0.0f, 0.5f};

class TrioVoice : public Voice {
 public:
  TrioVoice() { Init(); }
  ~TrioVoice() { }

  virtual void Init() {
    ph_[0] = ph_[1] = ph_[2] = 0.0f;
    sh_[0] = sh_[1] = sh_[2] = 0.5f;
    sm_t_.Reset();
    for (int i = 0; i < 3; ++i) b_[i].Clear();
    ring_.Reset();
    rdc_x_ = rdc_y_ = 0.0f;
    lev2_.Reset();
    lev3_.Reset();
    far_.Reset();
    drift_[0].Init(0x2F6B1u);
    drift_[1].Init(0x51A3Du);
    drift_[2].Init(0x7C915u);
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace pack1;
    float t = sm_t_.Process(Clamp(p.timbre, 0.0f, 1.0f), 0.25f);
    float c = Clamp(p.color, 0.0f, 1.0f);

    // ---- wave morph (original t1 0..127: 0..42 tri->saw, 42..84 saw->square, 84..127 square->10%)
    float x = t * 127.0f;
    float gt = 0.0f, gs = 1.0f, m = 0.0f, off = 0.5f;
    if (x < 42.0f) {
      gt = (42.0f - x) * (1.0f / 42.0f);
      gs = 1.0f - gt;
    } else if (x < 84.0f) {
      m = (x - 42.0f) * (1.0f / 42.0f);
    } else {
      m = 1.0f;
      off = 0.5f - 0.4f * (x - 84.0f) * (1.0f / 43.0f);
    }
    float norm = 1.0f / (1.0f + m * (1.0f - 2.0f * off));
    w_.gt = gt * norm;
    w_.gs = gs * norm;
    w_.gm = -m * gs * norm;
    w_.off = off;

    // ---- pitch
    float note = p.note;
    float detune, interval = 0.0f;
    bool sync = c >= 0.5f;
    if (!sync) {
      float d = c * 2.0f;
      detune = 0.05f + 0.44f * d * d;
    } else {
      detune = 0.49f;
      interval = (c - 0.5f) * 48.0f;
    }
    float i3 = mods::Semitones(p.x[0], 24.0f);
    float i2 = mods::Semitones(p.x[6], 24.0f);
    float dr = mods::Clamp01(p.x[5]) * 0.3f;
    float d0 = drift_[0].Next(size) * dr;
    float d1 = drift_[1].Next(size) * dr;
    float d2 = drift_[2].Next(size) * dr;
    float inc[3], inv[3];
    inc[0] = NoteToInc(note + d0);
    inc[1] = NoteToInc(note + detune + interval + i2 + d1);
    inc[2] = NoteToInc(note - detune + i3 + d2);
    for (int i = 0; i < 3; ++i) inv[i] = 1.0f / inc[i];

    float o[3][kMaxBlockSize];
    master_start_ = ph_[0];
    for (int i = 0; i < 3; ++i) {  // the shifted saw follows the (smoothed) offset
      sh_[i] = ph_[i] + w_.off;
      if (sh_[i] >= 1.0f) sh_[i] -= 1.0f;
    }
    RenderFree(0, inc[0], inv[0], o[0], size);
    RenderFree(2, inc[2], inv[2], o[2], size);
    if (sync)
      RenderSync(inc[0], inv[0], inc[1], inv[1], o[1], size);
    else
      RenderFree(1, inc[1], inv[1], o[1], size);
    for (int i = 0; i < 3; ++i) b_[i].Finish(o[i], size);

    // ---- mix: osc 1 centre, osc 2 right, osc 3 left; ring crossfades osc 2 -> osc 1 x osc 2
    const float kLevel = 0.38f;
    float drg, dl2, dl3, dfar;
    float rg = ring_.Begin(mods::Clamp01(p.x[1]), 0.25f, size, &drg);
    float l2 = lev2_.Begin(mods::Clamp01(p.x[2]), 0.25f, size, &dl2);
    float l3 = lev3_.Begin(mods::Clamp01(p.x[3]), 0.25f, size, &dl3);
    float fr = far_.Begin(1.0f - mods::Clamp01(p.x[4]), 0.25f, size, &dfar);
    const float* o0 = o[0];
    const float* o1 = o[1];
    const float* o2 = o[2];
    if (rg == 0.0f && drg == 0.0f) {
      rdc_x_ = rdc_y_ = 0.0f;
      for (size_t n = 0; n < size; ++n) {
        float a = kLevel * o0[n];
        float b = kLevel * l2 * o1[n];
        float e = kLevel * l3 * o2[n];
        out_l[n] = a + e + b * fr;
        out_r[n] = a + e * fr + b;
        l2 += dl2; l3 += dl3; fr += dfar;
      }
    } else {
      float rx = rdc_x_, ry = rdc_y_;
      for (size_t n = 0; n < size; ++n) {
        float rm = o0[n] * o1[n];  // DC blocked (10 Hz): at unison the product has a slow offset
        ry = rm - rx + 0.998691f * ry;
        rx = rm;
        float s2 = o1[n] + rg * (ry - o1[n]);
        float a = kLevel * o0[n];
        float b = kLevel * l2 * s2;
        float e = kLevel * l3 * o2[n];
        out_l[n] = a + e + b * fr;
        out_r[n] = a + e * fr + b;
        rg += drg; l2 += dl2; l3 += dl3; fr += dfar;
      }
      rdc_x_ = rx;
      rdc_y_ = ry;
    }
  }

 private:
  struct Wave {
    float gt, gs, gm, off;
  };

  static inline float Eval(const Wave& w, float ph, float sh) {
    float a = 2.0f * ph - 1.0f;
    float tri = 2.0f * (a < 0.0f ? -a : a) - 1.0f;
    return w.gt * tri + w.gs * a + w.gm * (2.0f * sh - 1.0f);
  }

  void RenderFree(int i, float inc, float inv, float* out, size_t size) {
    float ph = ph_[i], sh = sh_[i];
    const Wave w = w_;
    const float hs = -2.0f * w.gs, hm = -2.0f * w.gm;
    pack1::BlepBuffer& bb = b_[i];
    for (size_t n = 0; n < size; ++n) {
      ph += inc;
      sh += inc;
      if (ph >= 1.0f) {
        ph -= 1.0f;
        bb.Add(n, ph * inv, hs);
      }
      if (sh >= 1.0f) {
        sh -= 1.0f;
        bb.Add(n, sh * inv, hm);
      }
      out[n] = Eval(w, ph, sh);
    }
    ph_[i] = ph;
    sh_[i] = sh;
  }

  // Osc 2 hard-synced to osc 1, whose phase from the block start is in master_start_.
  void RenderSync(float inc1, float inv1, float inc2, float inv2, float* out, size_t size) {
    float mph = master_start_;
    float ph = ph_[1], sh = sh_[1];
    const Wave w = w_;
    const float hs = -2.0f * w.gs, hm = -2.0f * w.gm;
    pack1::BlepBuffer& bb = b_[1];
    for (size_t n = 0; n < size; ++n) {
      mph += inc1;
      ph += inc2;
      sh += inc2;
      bool wrap_a = false, wrap_b = false;
      if (ph >= 1.0f) { ph -= 1.0f; wrap_a = true; }
      if (sh >= 1.0f) { sh -= 1.0f; wrap_b = true; }
      if (mph >= 1.0f) {
        mph -= 1.0f;
        float u = mph * inv1;
        float before = Eval(w, ph, sh);
        float d = inc2 * u;
        ph = d;
        sh = d + w.off;
        if (sh >= 1.0f) sh -= 1.0f;
        bb.Add(n, u, Eval(w, ph, sh) - before);
      } else {
        if (wrap_a) bb.Add(n, ph * inv2, hs);
        if (wrap_b) bb.Add(n, sh * inv2, hm);
      }
      out[n] = Eval(w, ph, sh);
    }
    ph_[1] = ph;
    sh_[1] = sh;
  }

  float ph_[3];
  float sh_[3];  // shifted-saw phase (ph + off), tracked separately so its wraps are exact
  float master_start_;
  float rdc_x_, rdc_y_;  // ring DC blocker
  Wave w_;
  pack1::Smoother sm_t_;
  pack1::Ramp ring_, lev2_, lev3_, far_;
  mods::Drift drift_[3];
  pack1::BlepBuffer b_[3];
};

}  // namespace monsoon

#endif
