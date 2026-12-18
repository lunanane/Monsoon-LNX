// Monsoon-LNX: Plinky oscillator voice (stereo), after the synth voice of the Plinky firmware.
//
// The sound source only: no amplitude envelope, no filter, no VCA, no noise (the engine has them; the Plinky "low pass gate" is the
// separate class monsoon::PlinkyLpg in monsoon/dsp/plinky_lpg.h). One mono-phonic, free running voice with a NATIVE STEREO source:
// a left and a right oscillator pair.
//
//   p.timbre = Shape over the whole range, continuous:  shape = timbre * 229  (the 0..229 Shape scale of the Tracker PolySynth)
//       shape <  0.5         : SAWS, two band limited saws per side, detuned against each other by the Detune amount
//       0.5 .. 100.5         : PULSE, the two saws of a side locked into one pulse wave (second saw inverted, phase offset =
//                              pulse width), width 50 % (square) at shape 1 to 2 % at shape 100: timbre 0.002 .. 0.439
//       100.5 .. 229         : WAVETABLES, the 17 Plinky tables, 8 steps from one table to the next, the sound is the linear blend
//                              of the two neighbouring tables: table position = (shape - 101) / 8 = 0 .. 16 (WT1 at timbre 0.441,
//                              WT17 at timbre 1.0). timbre 0.5 = WT2/WT3, 0.75 = WT9.
//     (Shape is smoothed per block, a parameter move is zipper free; a jump between the three kinds restarts the band limiting state.)
//   p.color = Detune and Interval:
//       color 0 .. 0.7  : Detune 0 .. 100 (Plinky units, 0.0012 semitone each: 0 .. +-0.12 semitone, in SAWS the four saws sit at
//                         left -2d, 0 and right -d, +d; in PULSE / WT the left oscillator sits at -d and the right at +d),
//                         linear in color, Interval 0
//       color 0.7 .. 1  : Detune stays at 100 and the Interval of the RIGHT pair against the left one steps (no glide, it is a
//                         musical interval): 0.70 .. 0.75 unison, 0.75 .. 0.95 a fifth (+7 semitones), 0.95 .. 1 an octave (+12)
//   p.note drives both sides, p.accent and p.trigger are ignored (free running, the engine gates the voice).
//
// What is kept from the Plinky firmware (RunVoice): the four oscillator pitch layout, the integer phase polyBLEP saw (corrections from
// the fraction of the sample at the wrap), the pulse made of two saws with PWM, the 17 wavetables with 9 octave levels and the 16 bit
// fraction linear interpolation inside a table, the linear blend of two tables (equal weight ramps, with a cross fade when the pair
// changes inside a block), the per block linear ramps of the phase increments. 0.2 of the opposite side is mixed into each channel (the
// Plinky Width 60 default) so that the stereo image is wide but never hard split.
// What is dropped: polyphony, envelopes, LPG / SVF / ladder, noise, sub oscillators, LFO, glide, chorus, MIDI, the tracker params.
//
// 48 kHz: the phase increment constant of the pitch is 2^32 * 440 / 48000 (the original is for 44.1 kHz). The wavetable octave level
// is chosen from the phase increment (cycles per sample), which is sample rate independent: level n holds 512 >> n samples per cycle and
// is used up to the pitch whose harmonics reach Nyquist (86 Hz -> level 0 at 44.1 kHz, 93.75 Hz at 48 kHz), so no alias in the tables
// at 48 kHz either. The pitch range is limited to 0.73 Hz .. 16 kHz.
//
// RAM: about 130 bytes of state. Flash: 35 KB of const wavetable data (plinky_wavetable.h). No libm; per block only a few table based
// exp2 evaluations. Rendering is block-size independent (any size <= kMaxBlockSize).
//
// ----------------------------------------------------------------------------------------------------------------------
// Original work: Copyright (c) the authors of the Plinky firmware, https://github.com/plinkysynth/plinky_public
// ("The rest of the software of plinky is licensed under the MIT License", LICENSE.md of that repository). MIT License:
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
// files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
// modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
// Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
// ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
// (The Plinky name, logo and front panel design are not part of this grant; this is not a Plinky product.)
// ----------------------------------------------------------------------------------------------------------------------
// Port for the Tracker (44.1 kHz) and for Monsoon-LNX (48 kHz): same author as the repository this file lives in.

#ifndef MONSOON_DSP_VOICES_PLINKY_H_
#define MONSOON_DSP_VOICES_PLINKY_H_

#include "monsoon/dsp/voice.h"
#include "monsoon/dsp/voices/plinky_wavetable.h"

namespace monsoon {
namespace plinky {

// 2^x, relative error < 2e-5 (series on the fraction, exponent by bit pattern). No libm. Per block use only.
inline float Exp2Fast(float x) {
  if (x < -120.0f) x = -120.0f;
  if (x > 120.0f) x = 120.0f;
  int32_t i = (int32_t)x;
  float f = x - (float)i;
  if (f < 0.0f) { f += 1.0f; i -= 1; }
  float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * (0.0096181f + f * (0.0013333f + f * 0.000154f)))));
  union { uint32_t u; float f; } c;
  c.u = (uint32_t)(i + 127) << 23;
  return p * c.f;
}

// Phase increment (2^32 = one cycle per sample) of a pitch in semitones (69 = 440 Hz at 48 kHz), limited to 0.73 Hz .. 16 kHz.
// 19.480612928 = 32 + log2(440 / 48000) - 69 / 12  (the 44.1 kHz original has 19.602868678)
inline int32_t SemiToDphase(float semis) {
  float d = Exp2Fast(semis * (1.0f / 12.0f) + 19.480612928f);
  if (d < 65536.0f) d = 65536.0f;
  if (d > 1.4316558e9f) d = 1.4316558e9f;
  return (int32_t)d;
}

// One band limited saw sample (the Plinky integer polyBLEP). ph = phase after the increment, dph = the increment, prev = the delayed,
// already corrected sample (updated). Returns the sample of one step ago, -1 .. +1. At a wrap ft = the fraction of the sample since
// the wrap (0 .. 65535, one integer divide): the delayed sample loses (ft*ft)/2, the new one gains ((65535-ft)^2)/2.
inline float BlepSaw(uint32_t ph, uint32_t dph, uint32_t& prev) {
  uint32_t nw = ph;
  if (__builtin_expect(ph < dph, 0)) {
    uint32_t ft = ph / (dph >> 16);
    if (ft > 65535u) ft = 65535u;
    prev -= (ft * ft) >> 1;
    ft = 65535u - ft;
    nw += (ft * ft) >> 1;
  }
  uint32_t o = prev;
  prev = nw;
  return (float)(int32_t)(o + 0x80000000u) * (1.0f / 2147483648.0f);
}

// Octave level of a phase increment: level 0 = 512 samples per cycle for increments below 2^23, every octave up halves the table.
// Table of level n starts at kWtLevelOff[n] in a table's 1031 values.
static const uint16_t kWtLevelOff[9] = { 0, 513, 770, 899, 964, 997, 1014, 1023, 1028 };
inline int WtLevel(int32_t dph) {
  uint32_t d = dph < (int32_t)(1 << 22) ? (uint32_t)(1 << 22) : (uint32_t)dph;
  int lv = 9 - __builtin_clz(d);
  return lv > 8 ? 8 : lv;
}
inline const int16_t* WtTable(int table, int level) { return WtData() + table * kWtSize + kWtLevelOff[level]; }

// One sample of the blend of tb (a table at its level) and tb + kWtSize (the next table): phase ph (32 bit), shift = level + 7,
// w = weight of the second table 0 .. 1. Result -1 .. +1 for the nominal +-16384 of the data.
inline float WtSample(const int16_t* tb, uint32_t ph, int shift, float w) {
  const uint32_t i = ph >> shift;
  const uint32_t i2 = i >> 16, fr = i & 0xFFFFu;
  const int32_t a0 = tb[i2], a1 = tb[i2 + 1], b0 = tb[i2 + kWtSize], b1 = tb[i2 + 1 + kWtSize];
  const float ya = (float)(int32_t)(((uint32_t)a0 << 16) + (uint32_t)(a1 - a0) * fr);
  const float yb = (float)(int32_t)(((uint32_t)b0 << 16) + (uint32_t)(b1 - b0) * fr);
  return (ya + (yb - ya) * w) * (1.0f / 1073741824.0f);
}

}  // namespace plinky

class PlinkyVoice : public Voice {
 public:
  PlinkyVoice() { Init(); }
  ~PlinkyVoice() { }

  virtual void Init() {
    for (int i = 0; i < 4; ++i) { ph_[i] = 0; pv_[i] = 0; dph_[i] = 65536; }
    ph_[2] = 0x55555555u;
    ph_[3] = 0xAAAAAAAAu;
    off_ = 0;
    s_shape_ = s_det_ = s_wt_ = 0.0f;
    wt_prev_ = -1.0f;
    mode_ = -1;
    fresh_ = true;
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace plinky;
    const float n_inv = 1.0f / (float)size;
    const float smooth = 0.0019f * (float)size;  // ~ 12 ms one pole, whatever the block size (0.06 at 32)

    // ---- control: timbre -> shape, color -> detune / interval
    float timbre = p.timbre < 0.0f ? 0.0f : (p.timbre > 1.0f ? 1.0f : p.timbre);
    float color = p.color < 0.0f ? 0.0f : (p.color > 1.0f ? 1.0f : p.color);
    const float shape_t = timbre * 229.0f;
    const int mode = shape_t < 0.5f ? 0 : (shape_t <= 100.5f ? 1 : 2);
    const float det_t = (color >= 0.7f ? 1.0f : color * (1.0f / 0.7f)) * 100.0f;
    const float interval = color < 0.75f ? 0.0f : (color < 0.95f ? 7.0f : 12.0f);
    if (fresh_) { s_shape_ = shape_t; s_det_ = det_t; }
    s_shape_ += (shape_t - s_shape_) * smooth;
    s_det_ += (det_t - s_det_) * smooth;
    const float detune = s_det_ * 0.0012f;

    // ---- targets
    const float base = p.note;
    int32_t td[4];
    if (mode != 0) {
      td[0] = SemiToDphase(base - detune);
      td[1] = SemiToDphase(base + detune + interval);
      td[2] = td[0];
      td[3] = td[1];
    } else {
      td[0] = SemiToDphase(base - 2.0f * detune);
      td[2] = SemiToDphase(base);
      td[1] = SemiToDphase(base - detune + interval);
      td[3] = SemiToDphase(base + detune + interval);
    }
    float sh = s_shape_;
    sh = sh < 1.0f ? 1.0f : (sh > 100.0f ? 100.0f : sh);
    const uint32_t off_t = (uint32_t)((0.5f - 0.48f * (sh - 1.0f) * (1.0f / 99.0f)) * 4294967040.0f);
    if (fresh_) {
      for (int i = 0; i < 4; ++i) dph_[i] = td[i];
      off_ = off_t;
    }
    int32_t dd[4];
    for (int i = 0; i < 4; ++i) dd[i] = (td[i] - dph_[i]) / (int32_t)size;
    const int32_t doff = (int32_t)(off_t - off_) / (int32_t)size;

    // kind change: the delayed saw samples are stale, restart them at the phases
    if (mode != mode_) {
      if (mode == 1) {
        pv_[0] = ph_[0]; pv_[1] = ph_[1]; pv_[2] = ph_[0] + off_; pv_[3] = ph_[1] + off_;
      } else {
        for (int i = 0; i < 4; ++i) pv_[i] = ph_[i];
      }
      mode_ = mode;
    }

    // ---- wavetable position (0 .. 16): smoothed like the other controls
    const int16_t *tl0 = 0, *tl1 = 0, *tr0 = 0, *tr1 = 0;
    int shl = 7, shr = 7;
    float w0 = 0.0f, dw = 0.0f, w1 = 0.0f, dxf = 0.0f;
    if (mode == 2) {
      float tgt = (shape_t - 101.0f) * (1.0f / 8.0f);
      tgt = tgt < 0.0f ? 0.0f : (tgt > 16.0f ? 16.0f : tgt);
      s_wt_ = wt_prev_ < 0.0f ? tgt : s_wt_ + (tgt - s_wt_) * smooth;
      const float pos = s_wt_;
      const float pos0 = wt_prev_ < 0.0f ? pos : wt_prev_;
      wt_prev_ = pos;
      int a1 = (int)pos; if (a1 > kWtTables - 2) a1 = kWtTables - 2;
      int a0 = (int)pos0; if (a0 > kWtTables - 2) a0 = kWtTables - 2;
      const int lv_l = WtLevel(dph_[0] > td[0] ? dph_[0] : td[0]);
      const int lv_r = WtLevel(dph_[1] > td[1] ? dph_[1] : td[1]);
      shl = lv_l + 7;
      shr = lv_r + 7;
      tl0 = WtTable(a0, lv_l);
      tr0 = WtTable(a0, lv_r);
      w0 = pos0 - (float)a0;
      if (a0 != a1) {
        tl1 = WtTable(a1, lv_l);
        tr1 = WtTable(a1, lv_r);
        w1 = pos - (float)a1;
        dxf = n_inv;
      } else {
        dw = ((pos - (float)a1) - w0) * n_inv;
      }
    } else {
      wt_prev_ = -1.0f;
    }

    switch (mode) {
      case 0: Loop<0>(out_l, out_r, size, dd, 0, tl0, tl1, tr0, tr1, shl, shr, w0, dw, w1, dxf); break;
      case 1: Loop<1>(out_l, out_r, size, dd, doff, tl0, tl1, tr0, tr1, shl, shr, w0, dw, w1, dxf); break;
      default: Loop<2>(out_l, out_r, size, dd, 0, tl0, tl1, tr0, tr1, shl, shr, w0, dw, w1, dxf); break;
    }
    for (int i = 0; i < 4; ++i) dph_[i] = td[i];
    off_ = off_t;
    fresh_ = false;
  }

 private:
  // mode 0 saws, 1 pulse, 2 wavetable. Unused arguments are zero.
  template <int MODE>
  void Loop(float* out_l, float* out_r, size_t n, const int32_t* dd, int32_t doff, const int16_t* tl0, const int16_t* tl1,
            const int16_t* tr0, const int16_t* tr1, int shl, int shr, float w0, float dw, float w1, float dxf) {
    using namespace plinky;
    const float kSide = 0.8f, kOther = 0.2f;  // Plinky Width 60
    const float gain = MODE == 2 ? 0.9f : 0.5f;
    const float sl = kSide * gain, sr = kOther * gain;
    uint32_t ph0 = ph_[0], ph1 = ph_[1], ph2 = ph_[2], ph3 = ph_[3];
    uint32_t pv0 = pv_[0], pv1 = pv_[1], pv2 = pv_[2], pv3 = pv_[3];
    int32_t dp0 = dph_[0], dp1 = dph_[1], dp2 = dph_[2], dp3 = dph_[3];
    const int32_t dd0 = dd[0], dd1 = dd[1], dd2 = dd[2], dd3 = dd[3];
    uint32_t off = off_;
    float w = w0, xf = 0.0f;
    for (size_t i = 0; i < n; ++i) {
      float xl, xr;
      if (MODE == 2) {
        dp0 += dd0; ph0 += (uint32_t)dp0;
        dp1 += dd1; ph1 += (uint32_t)dp1;
        xl = WtSample(tl0, ph0, shl, w);
        xr = WtSample(tr0, ph1, shr, w);
        if (tl1) {
          xf += dxf;
          xl += (WtSample(tl1, ph0, shl, w1) - xl) * xf;
          xr += (WtSample(tr1, ph1, shr, w1) - xr) * xf;
        } else {
          w += dw;
        }
      } else if (MODE == 1) {
        off += (uint32_t)doff;
        dp0 += dd0; ph0 += (uint32_t)dp0;
        dp1 += dd1; ph1 += (uint32_t)dp1;
        xl = BlepSaw(ph0, (uint32_t)dp0, pv0) - BlepSaw(ph0 + off, (uint32_t)dp0, pv2);
        xr = BlepSaw(ph1, (uint32_t)dp1, pv1) - BlepSaw(ph1 + off, (uint32_t)dp1, pv3);
      } else {
        dp0 += dd0; ph0 += (uint32_t)dp0;
        dp1 += dd1; ph1 += (uint32_t)dp1;
        dp2 += dd2; ph2 += (uint32_t)dp2;
        dp3 += dd3; ph3 += (uint32_t)dp3;
        xl = BlepSaw(ph0, (uint32_t)dp0, pv0) + BlepSaw(ph2, (uint32_t)dp2, pv2);
        xr = BlepSaw(ph1, (uint32_t)dp1, pv1) + BlepSaw(ph3, (uint32_t)dp3, pv3);
      }
      out_l[i] = xl * sl + xr * sr;
      out_r[i] = xr * sl + xl * sr;
    }
    ph_[0] = ph0; ph_[1] = ph1; ph_[2] = ph2; ph_[3] = ph3;
    pv_[0] = pv0; pv_[1] = pv1; pv_[2] = pv2; pv_[3] = pv3;
  }

  uint32_t ph_[4];     // 0 = left A, 1 = right A, 2 = left B, 3 = right B
  uint32_t pv_[4];     // delayed (already corrected) saw samples
  int32_t dph_[4];     // phase increments at the end of the last block
  uint32_t off_;       // pulse width offset (phase) at the end of the last block
  float s_shape_, s_det_, s_wt_, wt_prev_;
  int mode_;
  bool fresh_;
};

}  // namespace monsoon

#endif  // MONSOON_DSP_VOICES_PLINKY_H_
