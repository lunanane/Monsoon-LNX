// Shared helpers for the pack-1 voices (TRIO, PHASE, LOFI, SUPERSAW): a minBLEP residual
// buffer (20-tap minimum-phase band-limited step, 64 sub-sample rows, linear interpolation
// between rows) and small float utilities. No divides or libm in the per-sample paths.
#ifndef MONSOON_DSP_VOICES_PACK1_COMMON_H_
#define MONSOON_DSP_VOICES_PACK1_COMMON_H_

#include "monsoon/dsp/voice.h"
#include "monsoon/dsp/voices/pack1_tables.h"
#include "monsoon/dsp/voices/voice_mods.h"

namespace monsoon {
namespace pack1 {

const float kInvSampleRate = 1.0f / 48000.0f;

inline float Clamp(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

// Phase increment (cycles / sample) of a MIDI note, limited to stay below Nyquist.
inline float NoteToInc(float note, float max_inc = 0.45f) {
  float inc = NoteToFrequency(note) * kInvSampleRate;
  return inc > max_inc ? max_inc : inc;
}

// One-pole block smoother; snaps on the first call.
struct Smoother {
  float v;
  bool fresh;
  void Reset() { v = 0.0f; fresh = true; }
  float Process(float target, float k) {
    if (fresh) { v = target; fresh = false; } else { v += k * (target - v); }
    return v;
  }
};

// Block-rate one-pole for the extra parameters: moves k of the way a block, snaps when within 1e-5
// (so a control returned to 0 reaches exactly 0 and the voice's "off" paths are exact), snaps on the
// first call. Begin() also gives a per-sample linear ramp from the last block's value (no zipper).
struct Ramp {
  float v;
  bool fresh;
  void Reset() { v = 0.0f; fresh = true; }
  float Next(float target, float k) {
    if (fresh) { v = target; fresh = false; return v; }
    float d = target - v;
    v = (d < 1e-5f && d > -1e-5f) ? target : v + k * d;
    return v;
  }
  // Returns the value for sample 0; *step is added per sample (0 when settled).
  float Begin(float target, float k, size_t size, float* step) {
    float start = fresh ? target : v;
    Next(target, k);
    *step = (v - start) * (1.0f / float(size));
    return start;
  }
};

// Sum of the minBLEP residual of a unit step, averaged over the sub-sample offset: a train of steps of
// height h at r steps a sample adds a DC of -kBlepResidualSum x h x r (the minimum-phase step lags).
const float kBlepResidualSum = -3.2569f;

// Residual of band-limited steps. Usage per block: Add(n, u, h) for every discontinuity of height h
// that happened u (0..1) samples before the naive sample n; then Finish() adds the residual to the
// output and shifts the tail into the next block.
struct BlepBuffer {
  float b[kMaxBlockSize + kBlepTaps];
  void Clear() { for (size_t i = 0; i < kMaxBlockSize + kBlepTaps; ++i) b[i] = 0.0f; }
  inline void Add(size_t n, float u, float h) {
    float s = u * float(kBlepRows);
    int i = int(s);
    if (i < 0) i = 0;
    if (i > kBlepRows - 1) i = kBlepRows - 1;
    float f = s - float(i);
    if (f > 1.0f) f = 1.0f;
    const float* r0 = kMinBlep[i];
    const float* r1 = kMinBlep[i + 1];
    float* d = b + n;
    for (int k = 0; k < kBlepTaps; ++k) d[k] += h * (r0[k] + f * (r1[k] - r0[k]));
  }
  void Finish(float* out, size_t size) {
    for (size_t n = 0; n < size; ++n) out[n] += b[n];
    for (int i = 0; i < kBlepTaps; ++i) b[i] = b[i + size];
    for (size_t i = kBlepTaps; i < kMaxBlockSize + kBlepTaps; ++i) b[i] = 0.0f;
  }
};

}  // namespace pack1
}  // namespace monsoon

#endif
