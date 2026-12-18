// Monsoon-LNX voice: UNISON (port of port/synth_va UNISON, 7 detuned saws, supersaw / reese).
//
//  timbre : SPREAD, 0 .. +-50 cents; the 7 saws sit at {-1, -2/3, -1/3, 0, 1/3, 2/3, 1} x spread.
//  color  : stereo WIDTH, 0 = all saws centred (mono), 1 = the outer saws hard L/R.
//
// Native stereo: saw i is panned to (i - 3) / 3 x width with an equal-power law, so the detune
// beating differs between the channels.
// Kept: 7 band-limited saws, the original detune law and amount. Dropped (engine does them): sub,
// noise, ladder, amp envelope. Added: small deterministic start-phase stagger (the original starts
// all saws at phase 0, a click-like impulse at a note start), the level compensation and the width control.
// Band-limiting: 6-point polyBLEP per saw (stateless, no delay line).
// Level: gain per saw 0.14 at spread 0 (the saws add coherently) rising to 0.27 from 10 cents on
// (they decorrelate), so loudness and peak (~0.6..1.3) stay close across the timbre knob.
// Cost (estimate from the Cortex-M4 loop, ~45 cycles per saw): about 350 cycles per sample plus
// ~60 per discontinuity (~0.5 a sample at C5, 7 saws): ~400 worst case, well inside 1200. RAM ~60 bytes.

#ifndef MONSOON_DSP_VOICES_UNISON_H_
#define MONSOON_DSP_VOICES_UNISON_H_

#include "monsoon/dsp/voices/va_common.h"

namespace monsoon {

class UnisonVoice : public Voice {
 public:
  ~UnisonVoice() { }

  virtual void Init() {
    for (int i = 0; i < kNumSaws; ++i) {
      t_[i] = 0.03f * (float)i;   // small stagger: no cancellation at spread 0
    }
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace va;
    if (size > kMaxBlockSize) size = kMaxBlockSize;
    float note = p.note < 0.0f ? 0.0f : (p.note > 120.0f ? 120.0f : p.note);
    float spread = Clamp01(p.timbre) * 0.5f;            // semitones (50 cents)
    float width = Clamp01(p.color);
    // saws decorrelate within a few cents of spread: 0.14 (coherent sum) -> 0.27 (detuned)
    float gk = spread * 10.0f; if (gk > 1.0f) gk = 1.0f;
    const float kGain = 0.14f + 0.13f * gk;
    float base = NoteToFrequency(note) * kInvSr;

    static const float kOffset[kNumSaws] = { -1.0f, -2.0f / 3.0f, -1.0f / 3.0f, 0.0f,
                                             1.0f / 3.0f, 2.0f / 3.0f, 1.0f };
    float dt[kNumSaws], dt2[kNumSaws], inv[kNumSaws], gl[kNumSaws], gr[kNumSaws];
    for (int i = 0; i < kNumSaws; ++i) {
      float d = ClampInc(base * stmlib::SemitonesToRatio(spread * kOffset[i]));
      dt[i] = d; dt2[i] = 3.0f * d; inv[i] = 1.0f / d;
      // equal power pan (sqrt law, one VSQRT per side, per block only)
      float pan = 0.5f + 0.5f * width * kOffset[i];      // 0 = left, 1 = right
      gl[i] = kGain * sqrtf(1.0f - pan);
      gr[i] = kGain * sqrtf(pan);
    }
    float t[kNumSaws];
    for (int i = 0; i < kNumSaws; ++i) t[i] = t_[i];
    for (size_t n = 0; n < size; ++n) {
      float l = 0.0f, r = 0.0f;
      for (int i = 0; i < kNumSaws; ++i) {
        t[i] = Wrap1(t[i] + dt[i]);
        float y = SawBl(t[i], dt2[i], inv[i]);
        l += gl[i] * y;
        r += gr[i] * y;
      }
      out_l[n] = l;
      out_r[n] = r;
    }
    for (int i = 0; i < kNumSaws; ++i) t_[i] = t[i];
  }

 private:
  static const int kNumSaws = 7;
  float t_[kNumSaws];
};

}  // namespace monsoon

#endif  // MONSOON_DSP_VOICES_UNISON_H_
