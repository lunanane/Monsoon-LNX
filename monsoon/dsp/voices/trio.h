// TRIO: three band-limited oscillators with one wave morph (triangle -> saw -> square -> 10% pulse),
// osc 2 detuned up / osc 3 detuned down, osc 2 hard-syncable to osc 1. Stereo: osc 2 sits slightly
// right, osc 3 slightly left, osc 1 centre.
// Port of port/synth_pack1 TRIO (float, minBLEP like the original).
//
//   timbre : WAVE morph. 0 triangle, ~0.33 saw, ~0.66 square (saw - saw shifted by half a cycle),
//            1.0 10% pulse. (original t1)
//   color  : 0..0.5 DETUNE 0..~49 cents (quadratic, osc 2 up, osc 3 down; a 5 cent floor so the
//            trio always beats a little); 0.5..1 osc 2 HARD SYNC to osc 1 with an interval of
//            0..+24 semitones on top of the 49 cent detune. (original pa with SYNC switch)
//
// Kept: 3 oscs, wave morph, detune, sync, minBLEP on saw/pulse edges and sync resets.
// Dropped (engine provides): filter (LP/BP/HP), filter envelope, amp envelope, VCA. Also dropped: ring
// modulation and the osc-3 interval (original default -12 = the engine's sub; osc 3 is unison here).
// The wave morph is peak-normalised (the narrow pulse would otherwise peak at 1.8).
// CPU: ~3 osc x ~45 cycles + mix/pan ~ 190 cycles / stereo sample (+ ~2 x 20 taps per BLEP event).
// RAM: ~0.6 KB.
#ifndef MONSOON_DSP_VOICES_TRIO_H_
#define MONSOON_DSP_VOICES_TRIO_H_

#include "monsoon/dsp/voices/pack1_common.h"

namespace monsoon {

class TrioVoice : public Voice {
 public:
  TrioVoice() { Init(); }
  ~TrioVoice() { }

  virtual void Init() {
    ph_[0] = ph_[1] = ph_[2] = 0.0f;
    ph_[1] = 0.0f;
    sh_[0] = sh_[1] = sh_[2] = 0.5f;
    sm_t_.Reset();
    sm_c_.Reset();
    bl_.Clear();
    br_.Clear();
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
    float inc[3], inv[3];
    inc[0] = NoteToInc(note);
    inc[1] = NoteToInc(note + detune + interval);
    inc[2] = NoteToInc(note - detune);
    for (int i = 0; i < 3; ++i) inv[i] = 1.0f / inc[i];

    for (size_t n = 0; n < size; ++n) out_l[n] = out_r[n] = 0.0f;
    master_start_ = ph_[0];
    for (int i = 0; i < 3; ++i) {  // the shifted saw follows the (smoothed) offset
      sh_[i] = ph_[i] + w_.off;
      if (sh_[i] >= 1.0f) sh_[i] -= 1.0f;
    }

    const float kLevel = 0.38f;
    // osc 1 (centre), osc 3 (slightly left): free running
    RenderFree(0, inc[0], inv[0], kLevel, kLevel, out_l, out_r, size);
    RenderFree(2, inc[2], inv[2], kLevel, kLevel * 0.7f, out_l, out_r, size);
    // osc 2 (slightly right)
    if (sync)
      RenderSync(inc[0], inv[0], inc[1], inv[1], kLevel * 0.7f, kLevel, out_l, out_r, size);
    else
      RenderFree(1, inc[1], inv[1], kLevel * 0.7f, kLevel, out_l, out_r, size);

    bl_.Finish(out_l, size);
    br_.Finish(out_r, size);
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

  void RenderFree(int i, float inc, float inv, float gl, float gr, float* ol, float* orr, size_t size) {
    float ph = ph_[i], sh = sh_[i];
    const Wave w = w_;
    const float hs = -2.0f * w.gs, hm = -2.0f * w.gm;
    for (size_t n = 0; n < size; ++n) {
      ph += inc;
      sh += inc;
      if (ph >= 1.0f) {
        ph -= 1.0f;
        float u = ph * inv;
        bl_.Add(n, u, hs * gl);
        br_.Add(n, u, hs * gr);
      }
      if (sh >= 1.0f) {
        sh -= 1.0f;
        float u = sh * inv;
        bl_.Add(n, u, hm * gl);
        br_.Add(n, u, hm * gr);
      }
      float y = Eval(w, ph, sh);
      ol[n] += y * gl;
      orr[n] += y * gr;
    }
    ph_[i] = ph;
    sh_[i] = sh;
  }

  // Osc 2 hard-synced to osc 1. Osc 1's own phase is advanced here (ph_[0]/sh_[0] are updated by
  // RenderFree; use a local copy of the master from the block start, which is stored in m0_).
  void RenderSync(float inc1, float inv1, float inc2, float inv2, float gl, float gr,
                  float* ol, float* orr, size_t size) {
    float mph = master_start_;
    float ph = ph_[1], sh = sh_[1];
    const Wave w = w_;
    const float hs = -2.0f * w.gs, hm = -2.0f * w.gm;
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
        float jump = Eval(w, ph, sh) - before;
        bl_.Add(n, u, jump * gl);
        br_.Add(n, u, jump * gr);
      } else {
        if (wrap_a) {
          float u = ph * inv2;
          bl_.Add(n, u, hs * gl);
          br_.Add(n, u, hs * gr);
        }
        if (wrap_b) {
          float u = sh * inv2;
          bl_.Add(n, u, hm * gl);
          br_.Add(n, u, hm * gr);
        }
      }
      float y = Eval(w, ph, sh);
      ol[n] += y * gl;
      orr[n] += y * gr;
    }
    ph_[1] = ph;
    sh_[1] = sh;
  }

  float ph_[3];
  float sh_[3];  // shifted-saw phase (ph + off), tracked separately so its wraps are exact
  float master_start_;
  Wave w_;
  pack1::Smoother sm_t_, sm_c_;
  pack1::BlepBuffer bl_, br_;
};

}  // namespace monsoon

#endif
