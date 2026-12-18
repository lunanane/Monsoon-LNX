// Monsoon-LNX: the Plinky "low pass gate" as a reusable stereo filter, after the synth voice of the Plinky firmware
// (plinky_public, sw/Core/Src/plinky.c, RunVoice). MIT License, Copyright (c) the authors of the Plinky firmware; the licence text
// is in monsoon/dsp/voices/plinky.h and applies here as well. This is not a Plinky product.
//
// The original filter (two coupled one pole stages with feedback of their difference and a leak), per channel:
//     y1 += (in - (y2 - y1) * res - y1) * k;   y1 *= 0.999;
//     y2 += (y1 - y2) * k;                     y2 *= 0.999;      out = y2
// where in = signal * g. In the Plinky voice g and k both follow the amplitude envelope a (g = 0.35 a, k = a^2 * cutGain,
// cutGain = 2^((cutoff - 60) * 0.08), cutoff 0..100, res = 2 r^2 with r = resonance 0..1): the louder, the brighter. Here the
// envelope belongs to the engine, so the filter is exposed as a plain low pass with the gate stripped out:
//
//   cutoff_0_1    -> k = 2^(4.917 * (cutoff - 1)): exponential, 0.033 (about 250 Hz at 48 kHz, the original's lowest setting
//                    retuned from 44.1 kHz: 2^-4.8 * 44.1 / 48) at 0, fully open (k = 1) at 1. k is the per sample coefficient,
//                    the corner is about k * fs / 2 pi for small k. The 44.1 kHz original at the same envelope would run
//                    k * 1.088 higher for the same Hz; this mapping already includes that retune.
//   resonance_0_1 -> res = 2 r^2 (original). 0 = two cascaded one poles (12 dB, soft), 1 = res 2, strongly peaked (the leak 0.999
//                    keeps it from self oscillating forever; the output soft clip keeps it bounded).
//   drive_0_1     -> input gain 1 + 3 drive (the original level range 1..4 from its Drive 0..100), the output goes through the
//                    same cubic soft clip the tracker voice uses (x - 0.148 x^3, +-1.5 -> +-1), and the output is divided by
//                    (1 + 1.5 drive) so that the loudness stays roughly level while the harmonics build up. drive 0 is the
//                    linear filter with unity gain in the pass band.
//
// Per block (any size) k and the drive gain are ramped linearly over the block, res is held. State: 4 floats, no libm, no heap.
// A state that left +-1e4 (never seen) is cleared at the end of the block like the original.
//
// CPU: about 45 cycles per stereo sample.
#ifndef MONSOON_DSP_PLINKY_LPG_H_
#define MONSOON_DSP_PLINKY_LPG_H_

#include <stddef.h>
#include <stdint.h>

namespace monsoon {

class PlinkyLpg {
 public:
  PlinkyLpg() { Init(); }

  void Init() {
    y1l_ = y2l_ = y1r_ = y2r_ = 0.0f;
    k_ = 1.0f;
    gain_ = 1.0f;
    fresh_ = true;
  }

  // In place, n frames (any n).
  void Process(float cutoff_0_1, float resonance_0_1, float drive_0_1, float* l, float* r, size_t n) {
    if (n == 0) return;
    float c = cutoff_0_1 < 0.0f ? 0.0f : (cutoff_0_1 > 1.0f ? 1.0f : cutoff_0_1);
    float rr = resonance_0_1 < 0.0f ? 0.0f : (resonance_0_1 > 1.0f ? 1.0f : resonance_0_1);
    float d = drive_0_1 < 0.0f ? 0.0f : (drive_0_1 > 1.0f ? 1.0f : drive_0_1);
    const float k_t = Exp2(4.917f * (c - 1.0f));
    const float gain_t = 1.0f + 3.0f * d;
    const float comp = 1.0f / (1.0f + 1.5f * d);
    if (fresh_) { k_ = k_t; gain_ = gain_t; fresh_ = false; }
    const float inv = 1.0f / (float)n;
    const float dk = (k_t - k_) * inv, dg = (gain_t - gain_) * inv;
    const float res = 2.0f * rr * rr;
    float k = k_, g = gain_;
    float y1l = y1l_, y2l = y2l_, y1r = y1r_, y2r = y2r_;
    for (size_t i = 0; i < n; ++i) {
      k += dk;
      g += dg;
      const float xl = l[i] * g, xr = r[i] * g;
      y1l += (xl - (y2l - y1l) * res - y1l) * k;
      y1l *= 0.999f;
      y2l += (y1l - y2l) * k;
      y2l *= 0.999f;
      y1r += (xr - (y2r - y1r) * res - y1r) * k;
      y1r *= 0.999f;
      y2r += (y1r - y2r) * k;
      y2r *= 0.999f;
      l[i] = SoftClip(y2l) * comp;
      r[i] = SoftClip(y2r) * comp;
    }
    k_ = k_t;
    gain_ = gain_t;
    const float lim = 1.0e4f;
    if (!(y1l > -lim && y1l < lim && y2l > -lim && y2l < lim && y1r > -lim && y1r < lim && y2r > -lim && y2r < lim))
      y1l = y2l = y1r = y2r = 0.0f;
    y1l_ = y1l; y2l_ = y2l; y1r_ = y1r; y2r_ = y2r;
  }

 private:
  static float SoftClip(float x) {
    if (x > 1.5f) return 1.0f;
    if (x < -1.5f) return -1.0f;
    return x - 0.148148148f * x * x * x;
  }
  // 2^x, per block only, no libm
  static float Exp2(float x) {
    if (x < -120.0f) x = -120.0f;
    int32_t i = (int32_t)x;
    float f = x - (float)i;
    if (f < 0.0f) { f += 1.0f; i -= 1; }
    float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * (0.0096181f + f * (0.0013333f + f * 0.000154f)))));
    union { uint32_t u; float f; } c;
    c.u = (uint32_t)(i + 127) << 23;
    return p * c.f;
  }

  float y1l_, y2l_, y1r_, y2r_;
  float k_, gain_;
  bool fresh_;
};

}  // namespace monsoon

#endif  // MONSOON_DSP_PLINKY_LPG_H_
