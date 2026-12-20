// Monsoon-LNX: small modulators shared by the voices' extra parameters, so a
// DRIFT, an LFO or a square sub behaves the same on every voice. Per block
// only (the per-sample parts are the voice's own); no libm, no heap.

#ifndef MONSOON_DSP_VOICES_VOICE_MODS_H_
#define MONSOON_DSP_VOICES_VOICE_MODS_H_

#include "monsoon/dsp/voice.h"

namespace monsoon {
namespace mods {

inline float Clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

// Parabolic sine of a phase in cycles (any value, wrapped here), -1..1.
inline float Sine(float ph) {
  ph -= (float)(int)ph;
  if (ph < 0.0f) ph += 1.0f;
  float u = ph < 0.5f ? ph : ph - 1.0f;
  float au = u < 0.0f ? -u : u;
  float y = 8.0f * u * (1.0f - 2.0f * au);
  float ay = y < 0.0f ? -y : y;
  return y + 0.225f * (y * ay - y);
}

// x 0..1 -> rate in Hz, logarithmic from lo to hi (per block: one table exp).
inline float RateHz(float x, float lo, float hi) {
  return lo * stmlib::SemitonesToRatio(Clamp01(x) * 12.0f * __builtin_log2f(hi / lo));
}

// x 0..1 -> -1..+1 with a small dead zone at 0.5.
inline float Bipolar(float x) {
  float b = (x - 0.5f) * 2.0f;
  const float dz = 0.04f;
  if (b > dz) return (b - dz) / (1.0f - dz);
  if (b < -dz) return (b + dz) / (1.0f - dz);
  return 0.0f;
}

// x 0..1 -> a whole number of semitones, -range..+range, 0.5 = 0.
inline float Semitones(float x, float range) {
  float s = (Clamp01(x) - 0.5f) * 2.0f * range;
  return (float)(int)(s + (s < 0.0f ? -0.5f : 0.5f));
}

// A sine LFO advanced per block.
struct Lfo {
  float phase;
  void Init(float start = 0.0f) { phase = start; }
  // Returns the value at the start of the block, then advances.
  float Next(float hz, size_t size) {
    float v = Sine(phase);
    phase += hz * (float)size * (1.0f / kSampleRate);
    phase -= (float)(int)phase;
    return v;
  }
};

// Analog-style pitch drift: band-limited random walk, about 0.3 Hz, -1..1.
// Scale it by the voice's DRIFT amount (for example x * 0.25 semitones).
struct Drift {
  uint32_t seed;
  float target, value, lp;
  int count;
  void Init(uint32_t s) { seed = s ? s : 1; target = value = lp = 0.0f; count = 0; }
  float Next(size_t size) {
    count -= (int)size;
    if (count <= 0) {
      seed = seed * 1664525u + 1013904223u;
      target = (float)(int32_t)seed * (1.0f / 2147483648.0f);
      count = 4800;  // a new target every 0.1 s
    }
    float k = (float)size * (1.0f / 9600.0f);
    value += k * (target - value);
    lp += k * (value - lp);
    return lp;
  }
};

}  // namespace mods
}  // namespace monsoon

#endif  // MONSOON_DSP_VOICES_VOICE_MODS_H_
