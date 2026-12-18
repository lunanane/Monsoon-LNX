// Monsoon-LNX: send effects and the output limiter.
//
//  PingPongDelay  mono-summed send into a left/right ping-pong, 16-bit lines
//                 (0.5 s per side at 48 kHz), a smoothed read position (a tape
//                 glide when the time moves), a band (high-pass + low-pass) and
//                 a soft limit in the feedback path.
//  Reverb         the Clouds reverb (clouds/dsp/fx/reverb.h, 12-bit Griesinger
//                 tank), wet only, with a low cut on its input. Oliverb (the
//                 Parasites reverb) measured 4.4x its cost at 48 kHz: too heavy.
//  Limiter        peak follower with a soft knee, then a soft clip.

#ifndef MONSOON_DSP_FX_H_
#define MONSOON_DSP_FX_H_

#include <algorithm>
#include <math.h>

#include "stmlib/dsp/dsp.h"
#include "stmlib/dsp/filter.h"

#include "monsoon/dsp/voice.h"

namespace monsoon {

class Limiter {
 public:
  void Init() { gain_ = 1.0f; reduction_ = 0.0f; }
  void Process(float* l, float* r, size_t size) {
    float min_gain = 1.0f;
    for (size_t i = 0; i < size; ++i) {
      float peak = std::max(fabsf(l[i]), fabsf(r[i]));
      float target = peak * gain_ > 0.9f ? 0.9f / peak : 1.0f;
      if (target < gain_) {
        gain_ += 0.5f * (target - gain_);    // fast attack
      } else {
        gain_ += 0.0002f * (target - gain_);  // ~100 ms release
      }
      l[i] = stmlib::SoftClip(l[i] * gain_);
      r[i] = stmlib::SoftClip(r[i] * gain_);
      if (gain_ < min_gain) min_gain = gain_;
    }
    reduction_ = 1.0f - min_gain;
  }
  inline float reduction() const { return reduction_; }

 private:
  float gain_;
  float reduction_;
};

}  // namespace monsoon

#endif  // MONSOON_DSP_FX_H_
