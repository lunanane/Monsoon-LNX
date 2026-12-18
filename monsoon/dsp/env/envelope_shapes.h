// Copyright 2026 MicroBraids-LNX.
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
//
// -----------------------------------------------------------------------------
//
// The envelope slots (menu ENV). Slot MRPH is the nine-state morph of
// envelope_morph.h (FINE walks the states); the other fifteen are shapes
// made of segments, like breakpoint vectors: each segment runs from where
// the envelope is to a level, over a time, along a curve. FINE sets the
// time scale T (8 ms .. 6 s), live, also during a note; a few segments
// have fixed times in milliseconds (a clap's spacing, a punch's hold), so
// they keep their character at any T. Three shapes are drawn anew at every
// strike (BNCE, RAND, GLTC). Runs at the block rate (4 kHz); AMOD and ASYM
// act on whichever envelope is chosen.
//
//   MRPH  the nine states on FINE: strike .. reverse (envelope_morph.h)
//   PNCH  punch: instant attack, a 6 ms hold at the top, then an
//         exponential decay over T (the hold makes the hit land)
//   STAK  accent stack: like PNCH, but a hit that arrives while the last
//         one still sounds climbs a rung (55, 70, 85, 100%); after a rest
//         it starts low again. Fast notes build up, like an acid line
//   CLAP  four hits 9 ms apart, then the tail over T
//   BNCE  a bouncing ball: each bounce lower (x0.68) and sooner (x0.68)
//   GHST  a hit and a ghost note at 38% three quarters of T later
//   BLOM  a hit that dips to a third, blooms back to 60%, then a long tail
//         (2 T): the aftersound of a string or a bell
//   GATE  a gate T long with soft 3 ms / 20 ms edges: organ, held notes
//   BELL  a smooth bell curve, rise and fall T/2 each
//   HUMP  two swells, the second bigger ("wah-WAH"), then a release
//   SWEL  a rushing swell over T, cut off in 15 ms (a reversed cymbal)
//   STRS  a staircase down: six levels, each held T/6
//   VIBE  a long decay (1.5 T) with a 5.5 Hz tremolo that deepens as the
//         note fades, like a vibraphone's motor
//   LOOP  attack and decay again and again, one cycle per T, until the
//         next trigger restarts it: pulses, a slow LFO, or buzz at short T
//   RAND  a new organic contour at every strike: three swells of random
//         height and length, falling
//   GLTC  glitch: the gate cut into nine random slices (some repeated, a
//         stutter), each on or off, trending down

#ifndef MONSOON_ENV_ENVELOPE_SHAPES_H_
#define MONSOON_ENV_ENVELOPE_SHAPES_H_

#include "stmlib/stmlib.h"

#include "stmlib/utils/dsp.h"

#include "monsoon/dsp/env/envelope.h"
#include "monsoon/dsp/env/env_resources.h"

namespace braids {

enum EnvelopeType {
  ENV_MORPH,
  ENV_PUNCH,
  ENV_STACK,
  ENV_CLAP,
  ENV_BOUNCE,
  ENV_GHOST,
  ENV_BLOOM,
  ENV_GATE,
  ENV_BELL,
  ENV_HUMP,
  ENV_SWELL,
  ENV_STAIRS,
  ENV_VIBE,
  ENV_LOOP,
  ENV_RANDOM,
  ENV_GLITCH,
  ENV_TYPE_LAST
};

// A segment of a shape, as stored in flash. dur: in T/64 (so 64 = T, up to
// 4 T), or with kEnvAbs in blocks (0.25 ms, up to 64 ms); level 0..255; the
// curve as Envelope::Shape takes it (+64 exponential, 0 linear, -64 slow
// start), or kEnvS for an S-curve.
struct EnvSegment {
  uint8_t dur;
  uint8_t level;
  int8_t curve;
  uint8_t flags;
};

const uint8_t kEnvAbs = 1;  // dur in blocks, not scaled by T
const uint8_t kEnvHold = 2;  // stay where the envelope is
const int8_t kEnvS = 100;  // S-curve

// Shape options.
const uint8_t kEnvLoop = 1;
const uint8_t kEnvTremolo = 2;
const uint8_t kEnvStack = 4;

const EnvSegment kEnvSegments[] = {
  // PNCH (0)
  { 4, 255, 0, kEnvAbs }, { 24, 0, 0, kEnvAbs | kEnvHold }, { 64, 0, 56, 0 },
  // STAK (3)
  { 4, 255, 0, kEnvAbs }, { 12, 0, 0, kEnvAbs | kEnvHold }, { 64, 0, 48, 0 },
  // CLAP (6): the hits fall back to a sixth between them
  { 2, 255, 0, kEnvAbs }, { 34, 44, 64, kEnvAbs },
  { 2, 236, 0, kEnvAbs }, { 34, 40, 64, kEnvAbs },
  { 2, 222, 0, kEnvAbs }, { 34, 36, 64, kEnvAbs },
  { 2, 210, 0, kEnvAbs }, { 64, 0, 56, 0 },
  // GHST (14)
  { 4, 255, 0, kEnvAbs }, { 48, 8, 60, 0 },
  { 4, 96, 0, kEnvAbs }, { 28, 0, 56, 0 },
  // BLOM (18)
  { 4, 255, 0, kEnvAbs }, { 8, 88, 48, 0 },
  { 12, 152, kEnvS, 0 }, { 128, 0, 36, 0 },
  // GATE (22)
  { 12, 255, kEnvS, kEnvAbs }, { 64, 0, 0, kEnvHold }, { 80, 0, 40, kEnvAbs },
  // BELL (25)
  { 32, 255, kEnvS, 0 }, { 32, 0, kEnvS, 0 },
  // HUMP (27)
  { 14, 160, kEnvS, 0 }, { 10, 96, kEnvS, 0 },
  { 14, 255, kEnvS, 0 }, { 40, 0, 28, 0 },
  // SWEL (31)
  { 64, 255, -56, 0 }, { 60, 0, 64, kEnvAbs },
  // STRS (33)
  { 4, 255, 0, kEnvAbs }, { 11, 0, 0, kEnvHold },
  { 4, 200, 0, kEnvAbs }, { 11, 0, 0, kEnvHold },
  { 4, 150, 0, kEnvAbs }, { 11, 0, 0, kEnvHold },
  { 4, 105, 0, kEnvAbs }, { 11, 0, 0, kEnvHold },
  { 4, 65, 0, kEnvAbs }, { 11, 0, 0, kEnvHold },
  { 4, 30, 0, kEnvAbs }, { 11, 0, 0, kEnvHold },
  { 4, 0, 0, kEnvAbs },
  // VIBE (46)
  { 4, 255, 0, kEnvAbs }, { 96, 0, 36, 0 },
  // LOOP (48)
  { 8, 255, -16, kEnvAbs }, { 64, 0, 56, 0 },
};

struct EnvShapeInfo {
  uint8_t first;
  uint8_t count;  // 0: drawn at every strike
  uint8_t options;
};

const EnvShapeInfo kEnvShapes[ENV_TYPE_LAST] = {
  { 0, 0, 0 },  // MRPH: not here
  { 0, 3, 0 },
  { 3, 3, kEnvStack },
  { 6, 8, 0 },
  { 0, 0, 0 },  // BNCE
  { 14, 4, 0 },
  { 18, 4, 0 },
  { 22, 3, 0 },
  { 25, 2, 0 },
  { 27, 4, 0 },
  { 31, 2, 0 },
  { 33, 13, 0 },
  { 46, 2, kEnvTremolo },
  { 48, 2, kEnvLoop },
  { 0, 0, 0 },  // RAND
  { 0, 0, 0 },  // GLTC
};

const uint8_t kEnvMaxSegments = 20;

// Building a shape, a strike and the preview run once per note or display
// refresh: built for size, not inlined (flash is short).
#ifdef __GNUC__
#define ENV_COLD __attribute__((noinline, optimize("Os")))
#else
#define ENV_COLD
#endif

// VIBE's tremolo: 5.5 Hz at the block rate, starting at its quietest point.
const uint32_t kTremoloIncrement = 5905580;
const uint32_t kTremoloStart = 3UL << 30;

// T in blocks for FINE (0..65535): 8 ms .. 6 s, exponential (the same rate
// table as the morph's times, indices 16..127).
inline uint32_t EnvelopeTime(int32_t fine) {
  int32_t index = (16 << 8) + ((fine * 111) >> 8);
  return 0xffffffffUL / Envelope::Increment(index);
}

class EnvelopeShapes {
 public:
  EnvelopeShapes() { }
  ~EnvelopeShapes() { }

  void Init() {
    n_ = 0;
    seg_ = 0;
    value_ = 0;
    start_ = 0;
    phase_ = 0;
    trem_phase_ = 0;
    stack_ = 0;
    time_scale_ = 256;
    level_scale_ = 65535;
    options_ = 0;
    dead_ = true;
    rng_ = 0x5eed1234;
  }

  // The segments of a shape, for the display's preview before any strike.
  ENV_COLD void Build(EnvelopeType type) {
    options_ = kEnvShapes[type].options;
    if (type == ENV_BOUNCE) {
      BuildBounce();
    } else if (type == ENV_RANDOM) {
      BuildRandom();
    } else if (type == ENV_GLITCH) {
      BuildGlitch();
    } else {
      const EnvShapeInfo& info = kEnvShapes[type];
      n_ = info.count;
      for (uint8_t i = 0; i < n_; ++i) {
        const EnvSegment& s = kEnvSegments[info.first + i];
        segs_[i].dur = s.flags & kEnvAbs ? s.dur : s.dur << 4;
        segs_[i].level = s.level * 257;
        segs_[i].curve = s.curve;
        segs_[i].flags = s.flags;
      }
    }
  }

  // A strike. jitter 0..65535 (JITR): up to 30% softer and +-20% in time.
  ENV_COLD void Trigger(EnvelopeType type, uint16_t jitter) {
    if (kEnvShapes[type].options & kEnvStack) {
      // Still sounding (above 10%): one rung up; after a rest: the bottom.
      stack_ = value_ > 6554 ? (stack_ < 3 ? stack_ + 1 : 3) : 0;
    }
    Build(type);
    int32_t j = jitter;
    int32_t r_level = Random();
    int32_t r_time = Random() - 32768;
    level_scale_ = 65535 - ((r_level * (j >> 1) >> 16) * 19661 >> 15);
    time_scale_ = 256 + (((r_time * (j >> 4)) >> 12) * 51 >> 15);
    if (options_ & kEnvStack) {
      level_scale_ = (level_scale_ >> 1) * (36045 + 9830 * stack_) >> 15;
    }
    seg_ = 0;
    start_ = value_;
    phase_ = 0;
    trem_phase_ = kTremoloStart;
    dead_ = false;
  }

  // t: T in blocks (EnvelopeTime). Returns 0..65535.
  BLOCK_RATE uint16_t Render(uint32_t t) {
    if (dead_) {
      value_ = 0;
      return 0;
    }
    t = t * time_scale_ >> 8;
    for (uint8_t guard = 0; guard <= kEnvMaxSegments; ++guard) {
      if (seg_ >= n_) {
        if (options_ & kEnvLoop) {
          seg_ = 0;
          phase_ = 0;
          continue;
        }
        dead_ = true;
        value_ = 0;
        return 0;
      }
      const Segment& s = segs_[seg_];
      uint32_t d = Duration(s, t);
      int32_t target = s.flags & kEnvHold ? start_ : s.level;
      uint32_t increment = d ? 0xffffffffUL / d : 0;
      // A segment of d blocks ends on its d-th block (within half a step
      // of the end), at its level.
      uint32_t remaining = 0xffffffffUL - phase_;
      if (d == 0 || remaining < increment ||
          remaining - increment < (increment >> 1)) {
        // The segment is over: on to the next one, from its level.
        value_ = target;
        start_ = target;
        phase_ = 0;
        ++seg_;
        if (d == 0) {
          continue;
        }
        break;
      }
      phase_ += increment;
      value_ = start_ + ((target - start_) *
          static_cast<int32_t>(Progress(phase_, s.curve) >> 1) >> 15);
      break;
    }
    if (options_ & kEnvTremolo) {
      trem_phase_ += kTremoloIncrement;
    }
    return Output(value_, trem_phase_);
  }

  // The value at time u (blocks) of this shape, unjittered, from silence:
  // the display's tiny plot.
  ENV_COLD uint16_t Preview(uint32_t u, uint32_t t) const {
    int32_t start = 0;
    uint32_t time = 0;
    uint32_t total = 0;
    for (uint8_t i = 0; i < n_; ++i) {
      total += Duration(segs_[i], t);
    }
    if ((options_ & kEnvLoop) && total) {
      u %= total;
    }
    for (uint8_t i = 0; i < n_; ++i) {
      const Segment& s = segs_[i];
      uint32_t d = Duration(s, t);
      int32_t target = s.flags & kEnvHold ? start : s.level;
      if (d && u < time + d) {
        uint32_t phase = (u - time) * (0xffffffffUL / d);
        int32_t v = start + ((target - start) *
            static_cast<int32_t>(Progress(phase, s.curve) >> 1) >> 15);
        return Output(v, kTremoloStart + u * kTremoloIncrement);
      }
      time += d;
      start = target;
    }
    return 0;
  }

 private:
  struct Segment {
    uint16_t dur;  // in T/1024, or in blocks with kEnvAbs
    uint16_t level;
    int8_t curve;
    uint8_t flags;
  };

  static inline uint32_t Duration(const Segment& s, uint32_t t) {
    return s.flags & kEnvAbs ? s.dur : (s.dur * t) >> 10;
  }

  static inline uint32_t Progress(uint32_t phase, int8_t curve) {
    return curve == kEnvS ? Envelope::SCurve(phase >> 16)
                          : Envelope::Shape(phase, curve);
  }

  // The level scale (jitter, accent) and VIBE's tremolo at a phase.
  inline uint16_t Output(int32_t v, uint32_t trem_phase) const {
    v = v * (level_scale_ >> 1) >> 15;
    if (options_ & kEnvTremolo) {
      int32_t s = Interpolate824(wav_sine, trem_phase);  // -32767..32767
      // Depth up to 45%, growing as the note fades from its peak.
      int32_t depth = (29491 * (65535 - v)) >> 16;
      int32_t trem = (32768 + s) >> 1;  // 0..32767
      v -= ((v * depth) >> 16) * trem >> 15;
    }
    return v < 0 ? 0 : (v > 65535 ? 65535 : v);
  }

  // 0..65535, unsigned: products with it stay in 32 bits.
  inline uint32_t Random() {
    rng_ = rng_ * 1664525UL + 1013904223UL;
    return rng_ >> 16;
  }

  inline void Add(uint16_t dur, int32_t level, int8_t curve, uint8_t flags) {
    if (n_ < kEnvMaxSegments) {
      Segment& s = segs_[n_++];
      s.dur = dur;
      s.level = level < 0 ? 0 : (level > 65535 ? 65535 : level);
      s.curve = curve;
      s.flags = flags;
    }
  }

  // Eight bounces, each 0.68 times lower and sooner than the last; the
  // first gap is T/2. A little randomness in the ratio, every strike.
  ENV_COLD void BuildBounce() {
    n_ = 0;
    int32_t height = 65535;
    int32_t gap = 512;  // T/2 in T/1024
    for (uint8_t k = 0; k < 8 && gap >= 8; ++k) {
      Add(4, height, 0, kEnvAbs);
      Add(gap, 0, 64, 0);
      int32_t ratio = 42598 + (Random() >> 4);  // 0.65 .. 0.71
      height = (height >> 1) * ratio >> 15;
      gap = gap * ratio >> 16;
    }
  }

  // Three swells: a first peak (70..100%), then twice a valley (15..55%
  // of the peak before) and a new peak (55..100% of a falling trend, 80%
  // then 55%), each of random length on S-curves; then a release.
  ENV_COLD void BuildRandom() {
    n_ = 0;
    int32_t peak = 45875 + (Random() * 19660 >> 16);
    Add(8, peak, 0, kEnvAbs);
    for (uint8_t i = 0; i < 2; ++i) {
      int32_t valley = (9830 + (Random() * 26214 >> 16)) * (peak >> 1) >> 15;
      Add(102 + (Random() * 154 >> 16), valley, kEnvS, 0);  // T/10 .. T/4
      int32_t trend = i ? 36045 : 52428;
      peak = (36045 + (Random() * 29490 >> 16)) * (trend >> 1) >> 15;
      Add(128 + (Random() * 213 >> 16), peak, kEnvS, 0);  // T/8 .. T/3
    }
    Add(256 + (Random() * 256 >> 16), 0, 40, 0);  // T/4 .. T/2
  }

  // Nine slices of 1..3 T/12: the first on at full, then each on
  // (55..100%, trending down) or off, some repeating the slice before (a
  // stutter).
  ENV_COLD void BuildGlitch() {
    n_ = 0;
    int32_t level = 65535;
    uint16_t dur = 85;
    for (uint8_t i = 0; i < 9; ++i) {
      uint32_t r = Random();
      if (i == 0 || (r & 0xff) >= 77) {  // 70%: a new slice
        dur = 85 * (1 + ((r >> 8) % 3));
        bool on = i == 0 || (r >> 12) >= 4;  // 75% on
        level = on ? (36045 + (Random() * 29490 >> 16)) *
            ((65535 - i * 4369) >> 1) >> 15 : 0;
        if (i == 0) {
          level = 65535;  // it opens on a full hit
        }
      }
      Add(2, level, 0, kEnvAbs);  // 0.5 ms edges: sharp, not a click
      Add(dur, 0, 0, kEnvHold);
    }
    Add(2, 0, 0, kEnvAbs);
  }

  Segment segs_[kEnvMaxSegments];
  uint8_t n_;
  uint8_t seg_;
  uint8_t options_;
  uint8_t stack_;
  bool dead_;
  int32_t value_;
  int32_t start_;
  uint32_t phase_;
  uint32_t trem_phase_;
  int32_t time_scale_;  // 8.8
  int32_t level_scale_;  // 0..65535
  uint32_t rng_;

  DISALLOW_COPY_AND_ASSIGN(EnvelopeShapes);
};

}  // namespace braids

#endif  // MONSOON_ENV_ENVELOPE_SHAPES_H_
