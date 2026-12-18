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
// One knob (FINE) morphs the envelope through nine states, from a struck
// membrane to a reverse swell:
//
//   STRIKE  membrane hit: instant attack, a quick snap (punch), 0.2 s
//   DRUM    hand drum / tom: a third of a second
//   PLUCK   plucked string, 0.7 s
//   RING    a struck bar, 2 s
//   BOW     bowed onset: a 25 ms S-shaped attack, 1.75 s decay
//   SWELL   0.1 s swell, 1.3 s release
//   PAD     quarter-second fade-in, 2.7 s release
//   BREATH  a breath in and out, half a second and a second
//   REVERSE a 0.75 s swell that is cut off
//
// Step3's first version kept to step2's 20%..60% (decays 0.7..3 s): on the
// module that was lush but slow, and between notes the envelope hardly
// closed, so the VCA depth made little difference. Step4 made it snappy
// (everything over within 1.3 s), which was too short at the long end;
// step6 keeps the percussive states short and gives the long ones 2..3
// times the decay. The punch only takes a quarter of the level at most, so
// the body stays loud.
//
// Jitter (menu JITR) varies every strike: level, attack and decay times,
// punch, and a "stick bounce" dip at the attack/decay border. It is
// strongest just before the knob reaches the next state.
//
// Times are indices into lut_env_portamento_increments (0 = fastest, 127 =
// slowest; at the 4 kHz block rate: 0 is 0.8 ms, 24 is 17 ms, 48 is 0.12 s,
// 72 is 0.54 s, 84 is 1 s, 100 is 2.1 s, 127 about 6 s). Curves: +64
// exponential (fast start), 0 linear, -64 slow start with a fast finish.
// S: blend towards an S-curve (slow start, soft landing), 0..64. Punch: part
// of the level lost in a fast first drop of the decay, 0..255.

#ifndef MONSOON_ENV_ENVELOPE_MORPH_H_
#define MONSOON_ENV_ENVELOPE_MORPH_H_

#include "stmlib/stmlib.h"

namespace braids {

struct EnvelopeKnot {
  uint8_t attack;
  uint8_t decay;
  int8_t attack_curve;
  int8_t decay_curve;
  uint8_t attack_s;
  uint8_t punch;
};

const int kNumEnvelopeKnots = 9;

const EnvelopeKnot kEnvelopeKnots[kNumEnvelopeKnots] = {
  // STRIKE: instant attack; the decay loses a quarter of the level in its
  // first ~25 ms (the snap), the rest is gone in 0.2 s.
  { 0, 54, 64, 64, 0, 64 },
  // DRUM: a third of a second, a little less snap.
  { 2, 64, 64, 56, 0, 56 },
  // PLUCK: 0.7 s, the tail a little straighter.
  { 4, 76, 56, 48, 0, 32 },
  // RING: 2 s, a struck bar.
  { 6, 100, 48, 32, 0, 16 },
  // BOW: a 25 ms S-curve attack, 1.75 s decay.
  { 30, 96, 8, 24, 40, 0 },
  // SWELL: 0.1 s in, 1.3 s out.
  { 46, 90, -8, 40, 56, 0 },
  // PAD: a quarter second in, 2.7 s out, RC-like at both ends.
  { 60, 106, 24, 48, 32, 0 },
  // BREATH: in for half a second, out for 1.1 s, both soft.
  { 70, 86, -8, 16, 64, 0 },
  // REVERSE: a late-rushing 0.75 s swell, cut off in 50 ms.
  { 78, 36, -56, 64, 0, 0 },
};

struct EnvelopeMorph {
  int32_t attack;  // 8.8 index
  int32_t decay;  // 8.8 index
  int8_t attack_curve;
  int8_t decay_curve;
  uint8_t attack_s;
  uint8_t punch;
  uint8_t jitter_zone;  // 0..255: how much of the JITR depth applies here
  uint8_t state;  // nearest state, 0..kNumEnvelopeKnots - 1
};

// position: 0..65535 along the path.
inline void ComputeEnvelopeMorph(uint16_t position, EnvelopeMorph* out) {
  uint32_t scaled = static_cast<uint32_t>(position) * (kNumEnvelopeKnots - 1);
  uint32_t index = scaled >> 16;
  int32_t frac = (scaled >> 8) & 0xff;  // 0..255
  if (index >= kNumEnvelopeKnots - 1) {
    index = kNumEnvelopeKnots - 2;
    frac = 256;
  }
  const EnvelopeKnot& a = kEnvelopeKnots[index];
  const EnvelopeKnot& b = kEnvelopeKnots[index + 1];
  out->attack = (a.attack << 8) + (b.attack - a.attack) * frac;
  out->decay = (a.decay << 8) + (b.decay - a.decay) * frac;
  out->attack_curve = a.attack_curve +
      (((b.attack_curve - a.attack_curve) * frac) >> 8);
  out->decay_curve = a.decay_curve +
      (((b.decay_curve - a.decay_curve) * frac) >> 8);
  out->attack_s = a.attack_s + (((b.attack_s - a.attack_s) * frac) >> 8);
  out->punch = a.punch + (((b.punch - a.punch) * frac) >> 8);
  // Jitter zone: half the depth everywhere, all of it shortly before the
  // next state (rising over the first 3/4 of the way, falling over the
  // last 1/4).
  int32_t bump = frac < 192 ? frac * 255 / 192 : (256 - frac) * 255 / 64;
  if (bump > 255) {
    bump = 255;
  }
  out->jitter_zone = 128 + (bump * 127 >> 8);
  out->state = index + (frac >= 128 ? 1 : 0);
}

}  // namespace braids

#endif  // MONSOON_ENV_ENVELOPE_MORPH_H_
