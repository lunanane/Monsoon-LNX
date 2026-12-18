// Copyright 2026 MicroBraids-LNX contributors.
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
// -----------------------------------------------------------------------------
//
// ASYM: how the one envelope reaches the VCA and the filter. Menu AMOD picks
// the mode, ASYM (0..15) the amount; at ASYM 0 every mode passes the
// envelope through unchanged. Runs at the block rate (4 kHz). The amount
// comes in 1/256 steps (0..3840), so a preset morph glides it smoothly; at
// whole steps every formula gives exactly what it gave with 0..15.
//
//   LAG   the filter hears the envelope late (up to 25 ms), rounded in
//         (still reaching the full peak) and on a contrast curve that keeps
//         its level: pressure first, then the wind
//   SPLT  the VCA opens early and lingers, the filter opens late and closes
//         early (step 6's ASYM)
//   WOBL  motion: the filter wobbles at 3..9 Hz while the note sounds, with
//         a little tremolo
//   SLOW  slow motion: the filter follows through a glide of 0.1..0.8 s,
//         drifting slowly on top
//   FLUT  super fast: 20..80 Hz flutter on the filter and the VCA, a growl
//   FOLD  the filter envelope folded back on itself, up to four times: the
//         filter opens and closes again as the note decays
//   STEP  a staircase envelope, 16 steps down to 2, on the VCA and filter
//   INVR  the filter closes on the hit and opens as the note dies
//   BALL  the VCA chops faster and faster as the note decays, like a
//         bouncing ball coming to rest

#ifndef MONSOON_ENV_ASYM_H_
#define MONSOON_ENV_ASYM_H_

#include "stmlib/stmlib.h"

#include "stmlib/utils/dsp.h"

#include "monsoon/dsp/env/envelope.h"
#include "monsoon/dsp/env/env_resources.h"

namespace braids {

enum AsymMode {
  ASYM_MODE_LAG,
  ASYM_MODE_SPLIT,
  ASYM_MODE_WOBBLE,
  ASYM_MODE_SLOW,
  ASYM_MODE_FLUTTER,
  ASYM_MODE_FOLD,
  ASYM_MODE_STEP,
  ASYM_MODE_INVERT,
  ASYM_MODE_BALL,
  ASYM_MODE_LAST
};

class AsymShaper {
 public:
  AsymShaper() : phase_(0), slow_(0), step_vca_(0) { }

  // A new strike: the modes with motion start their cycle from the top.
  inline void Trigger() {
    phase_ = 1UL << 30;  // a quarter turn: the sine at its peak
  }

  // envelope 0..65535, amount 0..3840 (ASYM 0..15 in 1/256 steps). Writes
  // the VCA and filter envelopes.
  BLOCK_RATE void Process(uint16_t envelope, int32_t amount, AsymMode mode,
                          uint16_t* vca, uint16_t* filter) {
    int32_t y = envelope;
    int32_t a = amount;  // Q8
    // The delay line keeps running in every mode, so switching to LAG
    // mid-note does not start from silence.
    int32_t lagged = delay_.Process(
        envelope, mode == ASYM_MODE_LAG ? a * kEnvelopeDelayMax / 3840 : 0);
    int32_t v = y;
    int32_t f = y;
    switch (mode) {
      case ASYM_MODE_LAG:
        f = FilterCurve(lagged, a);  // a in Q8
        break;

      case ASYM_MODE_SPLIT:
        {
          int32_t bend = ((y * (65535 - y)) >> 16) * a / 7680;
          int32_t floor = a;  // the closed VCA leaks up to -24 dB
          v = floor + ((((y + bend) >> 1) * (65535 - floor)) >> 15);
          f = y - bend;
        }
        break;

      case ASYM_MODE_WOBBLE:
        {
          phase_ += 3221225 + ((a * 429497) >> 8);  // 3 Hz + 0.4 Hz a step
          int32_t s = Interpolate824(wav_sine, phase_);
          int32_t depth = y * a / 3840;
          f = y + ((depth * (s * 19661 >> 15)) >> 15);  // +-60%
          v = y - ((depth / 10) * (32768 + s) >> 16);  // 10% tremolo
        }
        break;

      case ASYM_MODE_SLOW:
        {
          if (a == 0) {
            slow_ = y << 8;
            break;
          }
          int32_t tau = 200 + ((a * 25) >> 5);  // blocks: 100 ms .. 0.8 s
          slow_ += ((y << 8) - slow_) / tau;
          phase_ += 214748;  // 0.2 Hz
          int32_t s = Interpolate824(wav_sine, phase_);
          int32_t base = slow_ >> 8;
          f = base + (((base * a / 3840) * (s >> 2)) >> 15);  // +-25%
        }
        break;

      case ASYM_MODE_FLUTTER:
        {
          // 20 Hz + 4 Hz a step; 4294967 = 256 * 16777 + 55
          phase_ += 21474836 + a * 16777 + ((a * 55) >> 8);
          int32_t s = Interpolate824(wav_sine, phase_);
          int32_t depth = y * a / 3840;
          f = y + ((depth * (s >> 1)) >> 15);  // +-50%
          v = y - ((depth / 4) * (32768 + s) >> 16);  // up to 25%
        }
        break;

      case ASYM_MODE_FOLD:
        {
          int32_t x = (y * (256 + ((a * 3) >> 4))) >> 8;  // up to 3.8 times
          x &= 131071;
          f = x > 65535 ? 131071 - x : x;
        }
        break;

      case ASYM_MODE_STEP:
        if (a >> 8) {  // steps are whole: they move at whole ASYM steps
          int32_t levels = 17 - (a >> 8);  // 16 .. 2
          int32_t q = (y * levels + 32768) >> 16;
          f = q * 65535 / levels;
          // The VCA steps too, each step rounded over about a millisecond
          // so it does not click.
          step_vca_ += (f - step_vca_) >> 2;
          v = step_vca_;
        }
        break;

      case ASYM_MODE_INVERT:
        f = y + (65535 - 2 * y) * a / 3840;
        break;

      case ASYM_MODE_BALL:
        {
          // 2 Hz at the strike, up to 2 + 2 (1 + a) Hz as the note dies.
          int32_t hz_256 = ((512 + 2 * a) * (65535 - y)) >> 16;
          phase_ += 2147484 + hz_256 * 4194;
          int32_t s = Interpolate824(wav_sine, phase_);
          int32_t gate = s * 4;  // a square with soft edges
          if (gate > 32767) gate = 32767;
          if (gate < -32767) gate = -32767;
          int32_t open = 32768 + gate;  // 1 .. 65535
          int32_t depth = (a * 4369) >> 8;  // 15 -> 65535
          int32_t gain = 65535 - ((depth * ((65535 - open) >> 1)) >> 15);
          v = y - static_cast<int32_t>(
              (static_cast<uint32_t>(y) * (65535 - gain)) >> 16);
        }
        break;

      default:
        break;
    }
    *vca = v < 0 ? 0 : (v > 65535 ? 65535 : v);
    *filter = f < 0 ? 0 : (f > 65535 ? 65535 : f);
  }

 private:
  EnvelopeDelay delay_;
  uint32_t phase_;
  int32_t slow_;  // SLOW's follower, envelope << 8
  int32_t step_vca_;

  DISALLOW_COPY_AND_ASSIGN(AsymShaper);
};

}  // namespace braids

#endif  // MONSOON_ENV_ASYM_H_
