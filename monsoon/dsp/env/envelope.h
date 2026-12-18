// Copyright 2012 Emilie Gillet.
//
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// 
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// 
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
// 
// See http://creativecommons.org/licenses/MIT/ for more information.

// -----------------------------------------------------------------------------
//
// AD envelope with shaped segments, a punch (fast first drop) in the decay,
// and per-strike jitter. Runs at the block rate (4 kHz).

#ifndef MONSOON_ENV_ENVELOPE_H_
#define MONSOON_ENV_ENVELOPE_H_

#include "stmlib/stmlib.h"

#include "stmlib/utils/dsp.h"

#include "monsoon/dsp/env/env_resources.h"

namespace braids {

using namespace stmlib;

// Block-rate code (4 kHz, once per block) is built for size: it costs a
// fraction of a percent of the CPU, and flash is short. The sample-rate
// loops stay fast.
#ifdef __GNUC__
#define BLOCK_RATE __attribute__((noinline, optimize("Os")))
#else
#define BLOCK_RATE
#endif

enum EnvelopeSegment {
  ENV_SEGMENT_ATTACK = 0,
  ENV_SEGMENT_DECAY = 1,
  ENV_SEGMENT_DEAD = 2,
  ENV_NUM_SEGMENTS,
};

class Envelope {
 public:
  Envelope() { }
  ~Envelope() { }

  void Init() {
    segment_ = ENV_SEGMENT_DEAD;
    value_ = 0;
    a_ = 0;
    phase_ = 0;
    level_ = 65535;
    rng_ = 0x2a2a2a2a;
    attack_ = 0;
    decay_ = 0;
    attack_curve_ = 64;
    decay_curve_ = 64;
    attack_s_ = 0;
    punch_ = 0;
    jitter_ = 0;
    jitter_attack_ = 0;
    jitter_decay_ = 0;
    jitter_punch_ = 0;
    bounce_depth_ = 0;
    bounce_length_ = 1;
    bounce_time_ = 0;
  }

  inline EnvelopeSegment segment() const {
    return static_cast<EnvelopeSegment>(segment_);
  }

  // Times as 8.8 fixed-point indices into the 128-step rate table (so the
  // FINE knob sweeps smoothly between table steps), and the shape:
  //   curve +64: exponential, fast start (RC charge / discharge)
  //          0: linear
  //        -64: inverted exponential, slow start then a fast finish
  //   attack_s 0..64: blend of the attack towards an S-curve
  //   punch 0..255: part of the level the decay loses in a fast first drop
  //     (at 1/8 of the decay time), the rest decays with the decay curve.
  //   jitter 0..65535: per-strike variation, applied at the next Trigger().
  inline void UpdateMorph(
      int32_t a_8_8, int32_t d_8_8, int8_t a_curve, int8_t d_curve,
      uint8_t attack_s, uint8_t punch, uint16_t jitter) {
    attack_ = a_8_8;
    decay_ = d_8_8;
    attack_curve_ = a_curve;
    decay_curve_ = d_curve;
    attack_s_ = attack_s;
    punch_ = punch;
    jitter_ = jitter;
  }

  // Starts a strike, from the current level (no click on a retrigger).
  inline void Trigger() {
    // Per-strike jitter, j = 0..65535.
    int32_t j = jitter_;
    int32_t r_level = Random();  // 0..65535 each
    int32_t r_attack = Random() - 32768;
    int32_t r_decay = Random() - 32768;
    int32_t r_punch = Random() - 32768;
    int32_t r_bounce = Random();
    // Level: up to 30% softer (a lighter hit).
    level_ = 65535 - ((r_level * (j >> 1) >> 16) * 19661 >> 15);
    // Attack +-10 steps, decay +-6 steps (8.8), punch +-64 (of 255).
    // r * j, scaled to +-32768 at full jitter:
    int32_t ra = (r_attack * (j >> 4)) >> 12;
    int32_t rd = (r_decay * (j >> 4)) >> 12;
    int32_t rp = (r_punch * (j >> 4)) >> 12;
    jitter_attack_ = (ra * 5) >> 6;  // 2560 = 10 << 8
    jitter_decay_ = (rd * 3) >> 6;  // 1536 = 6 << 8
    jitter_punch_ = rp >> 9;  // 64
    // Stick bounce at the attack/decay border: a dip of up to 50%, 3 to
    // 10 ms long. Only strikes with some jitter bounce, more often and
    // deeper with more.
    int32_t depth = (r_bounce * (j >> 1)) >> 16;  // 0..32767
    bounce_depth_ = depth > 4096 ? depth : 0;
    bounce_length_ = 12 + ((r_bounce & 0xff) * 28 >> 8);  // 3..10 ms
    bounce_time_ = 0;

    a_ = value_;
    segment_ = ENV_SEGMENT_ATTACK;
    phase_ = 0;
  }

  inline void Kill() {
    segment_ = ENV_SEGMENT_DEAD;
    value_ = 0;
  }

  BLOCK_RATE uint16_t Render() {
    if (segment_ == ENV_SEGMENT_DEAD) {
      value_ = 0;
      return 0;
    }
    if (segment_ == ENV_SEGMENT_ATTACK) {
      uint32_t increment = Increment(attack_ + jitter_attack_);
      phase_ += increment;
      if (phase_ < increment) {
        // End of the attack: the decay starts from the strike's level.
        segment_ = ENV_SEGMENT_DECAY;
        phase_ = 0;
        value_ = level_;
        return value_;
      }
      uint32_t shape = Shape(phase_, attack_curve_);
      if (attack_s_) {
        uint32_t s = SCurve(phase_ >> 16);
        shape += (static_cast<int32_t>(s - shape) * attack_s_) >> 6;
      }
      value_ = a_ + ((static_cast<int32_t>(level_) - a_) *
                     static_cast<int32_t>(shape >> 1) >> 15);
      return value_;
    }
    // Decay.
    uint32_t increment = Increment(decay_ + jitter_decay_);
    phase_ += increment;
    if (phase_ < increment) {
      Kill();
      return 0;
    }
    uint32_t body = 65535 - Shape(phase_, decay_curve_);
    int32_t punch = punch_ + jitter_punch_;
    CONSTRAIN(punch, 0, 230);
    if (punch) {
      // The fast part runs 8 times faster, exponential.
      uint32_t fast_phase = phase_ >= (1UL << 29) ? 0xffffffff : phase_ << 3;
      uint32_t fast = 65535 - Shape(fast_phase, 64);
      // gain = (1 - punch) + punch * fast
      uint32_t gain = ((255 - punch) << 8) + ((punch * fast) >> 8);
      body = body * gain >> 16;
    }
    uint32_t v = body * level_ >> 16;
    if (bounce_depth_ && bounce_time_ < bounce_length_) {
      // A parabolic dip, 4x(1-x), 0 at both ends.
      int32_t x = (bounce_time_ << 8) / bounce_length_;  // 0..255
      int32_t dip = (x * (256 - x)) >> 6;  // 0..256
      v = v * (65536 - (bounce_depth_ * dip >> 8)) >> 16;  // up to 50%
      ++bounce_time_;
    }
    value_ = v;
    return value_;
  }

  inline uint16_t value() const { return value_; }

  // Envelope value at time t (in blocks, 4 kHz) of a fresh, unjittered
  // strike with the current shape: used to draw the envelope on the display.
  BLOCK_RATE uint16_t Preview(uint32_t t) const {
    uint32_t a_inc = Increment(attack_);
    uint64_t phase = static_cast<uint64_t>(a_inc) * t;
    if (phase < (1ULL << 32)) {
      uint32_t p = phase;
      uint32_t shape = Shape(p, attack_curve_);
      if (attack_s_) {
        uint32_t s = SCurve(p >> 16);
        shape += (static_cast<int32_t>(s - shape) * attack_s_) >> 6;
      }
      return shape;
    }
    uint32_t t_attack = 0xffffffffUL / a_inc;
    uint64_t d_phase = static_cast<uint64_t>(Increment(decay_)) *
        (t - t_attack);
    if (d_phase >= (1ULL << 32)) {
      return 0;
    }
    uint32_t p = d_phase;
    uint32_t body = 65535 - Shape(p, decay_curve_);
    if (punch_) {
      uint32_t fast_phase = p >= (1UL << 29) ? 0xffffffff : p << 3;
      uint32_t fast = 65535 - Shape(fast_phase, 64);
      uint32_t gain = ((255 - punch_) << 8) + ((punch_ * fast) >> 8);
      body = body * gain >> 16;
    }
    return body;
  }

 private:
  inline uint16_t Random() {
    rng_ = rng_ * 1664525UL + 1013904223UL;
    return rng_ >> 16;
  }

 public:
  // Shared with EnvelopeShapes (envelope_shapes.h).
  static inline uint32_t Increment(int32_t index_8_8) {
    if (index_8_8 < 0) {
      index_8_8 = 0;
    } else if (index_8_8 > (127 << 8)) {
      index_8_8 = 127 << 8;
    }
    uint32_t i = index_8_8 >> 8;
    uint32_t frac = index_8_8 & 0xff;
    if (i == 127) {
      return lut_env_portamento_increments[127];
    }
    uint32_t a = lut_env_portamento_increments[i];
    uint32_t b = lut_env_portamento_increments[i + 1];
    // The table falls with the index (longer times): a >= b.
    return a - ((a - b) >> 8) * frac;
  }

  // Smoothstep 3x^2 - 2x^3 on 0..65535.
  static inline uint32_t SCurve(uint32_t x) {
    uint32_t x2 = (x * x) >> 16;
    uint32_t x3 = (x2 * x) >> 16;
    int32_t y = 3 * static_cast<int32_t>(x2) - 2 * static_cast<int32_t>(x3);
    return y < 0 ? 0 : (y > 65535 ? 65535 : y);
  }

  // Segment progress 0..65535 for a phase, bent by the curve.
  static inline uint16_t Shape(uint32_t phase, int8_t curve) {
    int32_t linear = phase >> 16;
    int32_t bent;
    int32_t amount;
    if (curve >= 0) {
      bent = Interpolate824(lut_env_expo, phase);
      amount = curve;
    } else {
      bent = 65535 - Interpolate824(lut_env_expo, ~phase);
      amount = -curve;
    }
    return linear + ((bent - linear) * amount >> 6);
  }

 private:

  // Shape, from the morph.
  int32_t attack_;
  int32_t decay_;
  int8_t attack_curve_;
  int8_t decay_curve_;
  uint8_t attack_s_;
  uint8_t punch_;
  uint16_t jitter_;

  // This strike.
  uint16_t level_;
  int32_t jitter_attack_;
  int32_t jitter_decay_;
  int32_t jitter_punch_;
  int32_t bounce_depth_;  // 0..32767
  uint32_t bounce_length_;  // blocks
  uint32_t bounce_time_;

  size_t segment_;
  uint16_t a_;
  uint16_t value_;
  uint32_t phase_;
  uint32_t rng_;

  DISALLOW_COPY_AND_ASSIGN(Envelope);
};

// ASYM's filter envelope lag: the envelope stored once per millisecond
// (every 4th block; 32 entries cover 32 ms) and read back up to 25 ms late
// with linear interpolation, the newest stretch interpolated towards the
// current value; then a one-pole smoother with a time constant of a fifth
// of the delay (up to 5 ms), so a fast attack arrives rounded, with some
// inertia, instead of opening the filter by octaves in one block. The
// smoother catches the peak: it keeps rising towards the highest delayed
// value until it gets there, then follows the decay, so a short peak (a
// punch) still opens the filter all the way, just a little later. (Step7's
// plain smoother lost up to 45% of a strike's peak.) 64 bytes of RAM.
const int32_t kEnvelopeDelayMax = 100;  // blocks at 4 kHz: 25 ms

class EnvelopeDelay {
 public:
  EnvelopeDelay() : clock_(0), smooth_(0), hold_(0) {
    for (int i = 0; i < 32; ++i) {
      line_[i] = 0;
    }
  }

  // Call once per block; delay in blocks, 0..kEnvelopeDelayMax.
  inline uint16_t Process(uint16_t value, int32_t delay) {
    uint32_t now = clock_++;
    if ((now & 3) == 0) {
      line_[(now >> 2) & 31] = value;
    }
    if (delay <= 0) {
      smooth_ = value;
      hold_ = 0;
      return value;
    }
    if (now < static_cast<uint32_t>(delay)) {
      smooth_ = 0;
      hold_ = 0;
      return 0;  // just started
    }
    uint32_t t = now - delay;
    uint32_t k = t >> 2;
    int32_t a = line_[k & 31];
    int32_t b;
    int32_t span = 4;
    if (((k + 1) << 2) <= now) {
      b = line_[(k + 1) & 31];
    } else {
      b = value;
      span = now - (k << 2);  // 1..3, since t < now
    }
    int32_t delayed = a + (b - a) * static_cast<int32_t>(t & 3) / span;
    if (delayed > hold_) {
      hold_ = delayed;
    }
    int32_t divisor = 1 + delay / 5;
    smooth_ += (hold_ - smooth_) / divisor;
    // Reached the peak (to within the division's rounding): follow again.
    if (smooth_ + (hold_ >> 6) + divisor >= hold_) {
      hold_ = delayed;
    }
    return smooth_;
  }

 private:
  uint16_t line_[32];
  uint32_t clock_;
  int32_t smooth_;
  int32_t hold_;  // the peak the smoother is still rising towards

  DISALLOW_COPY_AND_ASSIGN(EnvelopeDelay);
};

// ASYM's curve on the (delayed) filter envelope: a contrast curve,
// y + k * y * (1 - y) * (2y - 1) with k = asym / 15. Below half the filter
// envelope is pushed down (the swell comes in late), above half pulled up
// (the peak opens wider); 0, half and full stay where they are, so the
// filter keeps its level. (Step7's expansion, y - k/2 * y * (1 - y),
// pulled everything down: 10..15% less filter on average.)
// asym is ASYM in 1/256 steps (0..3840).
inline uint16_t FilterCurve(int32_t y, int32_t asym) {
  int32_t p = (y * (65535 - y)) >> 16;  // 0..16383
  int32_t term = ((p * (2 * y - 65535)) >> 16) * asym / 3840;  // +-6300
  int32_t f = y + term;
  return f < 0 ? 0 : (f > 65535 ? 65535 : f);
}

}  // namespace braids

#endif  // MONSOON_ENV_ENVELOPE_H_
