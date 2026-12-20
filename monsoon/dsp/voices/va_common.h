// Monsoon-LNX: shared helpers of the virtual-analog voices (MOOG, ACID, UNISON).
//
// Band-limiting: a 6-point polyBLEP (the step response of a quintic B-spline kernel, 3 samples to
// each side of the discontinuity). It replaces the original's 20-tap table minBLEP: no flash
// table, about 10 cycles per saw per sample plus ~60 per discontinuity (the kernel costs
// ~-3.7 dB at 10 kHz, like a mild analog roll-off).

#ifndef MONSOON_DSP_VOICES_VA_COMMON_H_
#define MONSOON_DSP_VOICES_VA_COMMON_H_

#include "monsoon/dsp/voice.h"

namespace monsoon {
namespace va {

const float kInvSr = 1.0f / kSampleRate;
const float kMaxInc = 0.15f;    // highest phase increment (7.2 kHz); keeps the 3-sample kernels apart
const int kLead = 3;            // samples a step corrects before itself (and after: kLead - 1 + 1)
const int kTail = 2 * kLead;    // carry length of the delayed (sync) path
const float kMinInc = 1.0e-5f;

inline float ClampInc(float inc) {
  return inc < kMinInc ? kMinInc : (inc > kMaxInc ? kMaxInc : inc);
}

inline float Clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

// Half of the smoothed step at distance x >= 0 (samples) from the discontinuity, x in [0, 3]:
// Q(0) = 0.5, Q(3) = 0. The band-limited correction of a step of height h at signed distance d
// (d > 0 after the step) is -h * sgn(d) * Q(|d|). Q = 1 - S, S the step response of the
// quintic B-spline (polynomials from the truncated-power formula, exact).
inline float Q(float x) {
  if (x < 1.0f) {
    float x2 = x * x;
    return 0.5f + x * (-0.55f + x2 * (0.16666667f + x2 * (-0.05f + 0.013888889f * x)));
  }
  if (x < 2.0f) {
    return 0.47916667f + x * (-0.425f + x * (-0.3125f + x * (0.58333333f + x * (-0.3125f +
           x * (0.075f - 0.0069444444f * x)))));
  }
  float a = 3.0f - x;
  float a2 = a * a;
  return a2 * a2 * a2 * (1.0f / 720.0f);
}

// Band-limited sawtooth at phase t in [0,1) (rising -1..1, one drop of -2 at the wrap).
// w = 3 * increment, inv = 1 / increment.
inline float SawBl(float t, float w, float inv) {
  float y = 2.0f * t - 1.0f;
  if (t < w) {
    y += 2.0f * Q(t * inv);                 // just after the drop
  } else if (t > 1.0f - w) {
    y -= 2.0f * Q((1.0f - t) * inv);        // just before the drop
  }
  return y;
}

inline float Wrap1(float x) { return x >= 1.0f ? x - 1.0f : x; }

// Pulse as the original builds it: saw(t) - m * saw(t + off). m 0 = saw, m 1 = pulse of width
// `off` (0.5 = square). DC free.
inline float PulseBl(float t, float off, float m, float w, float inv) {
  return SawBl(t, w, inv) - m * SawBl(Wrap1(t + off), w, inv);
}

// Peak of saw(t) - m * saw(t + pw), used to normalise the level to about +-1.
inline float PulsePeak(float m, float pw) {
  float a = 1.0f - m, b = 1.0f - 2.0f * pw, c = 2.0f * m * pw, d = 2.0f * m * (1.0f - pw);
  float v1 = a + c;                 // |-(1-m) - 2 m pw|
  float v2 = a * b - c;
  float v3 = a * b + d;
  float v4 = a + d;
  if (v2 < 0.0f) v2 = -v2;
  if (v3 < 0.0f) v3 = -v3;
  float p = v1 > v2 ? v1 : v2;
  if (v3 > p) p = v3;
  if (v4 > p) p = v4;
  return p < 0.05f ? 0.05f : p;
}

// Band-limited square sub one octave below an oscillator, derived from that oscillator's phase:
// s = +-1 is flipped by the caller at every wrap of the parent (phase t, w = 3 * increment,
// inv = 1 / increment), so the sub's steps fall on the parent's wraps and share its kernel.
// About 10 cycles a sample (+ one Q near a wrap). Peak 1, DC free.
inline float SubSquare(float s, float t, float w, float inv) {
  if (t < w) return s * (1.0f - 2.0f * Q(t * inv));              // just after the flip
  if (t > 1.0f - w) return s * (1.0f - 2.0f * Q((1.0f - t) * inv)); // just before the flip
  return s;
}

// Per-block one-pole towards a target (k 0..1), used for the extra parameters. snap = true (the
// first block after Init) jumps straight to the target.
inline float Smooth(float* state, float target, float k, bool snap) {
  if (snap) *state = target;
  else *state += k * (target - *state);
  return *state;
}

// Adds a band-limited step of height h to buf around index j. The step happened `frac`
// (0..1) samples before sample j. buf[j-3 .. j+2] are corrected; the caller keeps a 3-sample
// delay (naive sample n lives in buf[n + 3]) so the past samples are still editable.
inline void AddStep(float* buf, int j, float frac, float h) {
  buf[j - 3] += h * Q(3.0f - frac);
  buf[j - 2] += h * Q(2.0f - frac);
  buf[j - 1] += h * Q(1.0f - frac);
  buf[j]     -= h * Q(frac);
  buf[j + 1] -= h * Q(frac + 1.0f);
  buf[j + 2] -= h * Q(frac + 2.0f);
}

}  // namespace va
}  // namespace monsoon

#endif  // MONSOON_DSP_VOICES_VA_COMMON_H_
