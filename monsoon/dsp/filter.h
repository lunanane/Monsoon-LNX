// Monsoon-LNX: the shared stereo filter.
//
//  LP24  4-pole ladder (one-sample feedback, saturated input), self-oscillates
//        at the top of the resonance range; bass compensated.
//  LP12 / BP / HP  2-pole state variable filter (stmlib::Svf, TPT), round, no
//        self-oscillation (the MicroBraids-LNX "SEM" family).
//  LPG   the Plinky low pass gate (plinky_lpg.h).
//
// Coefficients are set once per control block (4 kHz); Process runs per sample.

#ifndef MONSOON_DSP_FILTER_H_
#define MONSOON_DSP_FILTER_H_

#include <math.h>

#include "stmlib/dsp/dsp.h"
#include "stmlib/dsp/filter.h"

#include "monsoon/patch.h"
#include "monsoon/dsp/voice.h"
#include "monsoon/dsp/plinky_lpg.h"

namespace monsoon {

class Ladder {
 public:
  void Init() {
    for (int i = 0; i < 4; ++i) s_[i] = 0.0f;
    y_ = 0.0f;
    g_ = 0.1f;
    k_ = 0.0f;
  }
  // f = cutoff / sample rate, resonance 0..1.
  inline void set_f_r(float f, float resonance) {
    if (f > 0.45f) f = 0.45f;
    float g = stmlib::OnePole::tan<stmlib::FREQUENCY_FAST>(f);
    g_ = g / (1.0f + g);
    k_ = resonance * resonance * 4.4f;
  }
  inline float Process(float in) {
    float x = in * (1.0f + 0.6f * k_) - k_ * y_;
    x = stmlib::SoftClip(x);
    for (int i = 0; i < 4; ++i) {
      float v = (x - s_[i]) * g_;
      float y = v + s_[i];
      s_[i] = y + v;
      x = y;
    }
    y_ = x;
    return x;
  }

 private:
  float s_[4];
  float y_;
  float g_;
  float k_;
};

class Filter {
 public:
  void Init() {
    for (int c = 0; c < 2; ++c) {
      ladder_[c].Init();
      svf_[c].Init();
    }
    lpg_.Init();
    type_ = FILTER_LP24;
  }

  // cutoff in Hz, resonance and drive 0..1 (drive only shapes the LPG; the
  // engine's drive stage sits before the filter for every type).
  void Process(uint8_t type, float cutoff, float resonance, float drive,
               float* l, float* r, size_t size) {
    if (type != type_) {
      // A type change resets the states that the new type takes over, so a
      // ringing state of the old filter does not click.
      type_ = type;
      for (int c = 0; c < 2; ++c) {
        ladder_[c].Init();
        svf_[c].Init();
      }
    }
    float f = cutoff / kSampleRate;
    if (f < 0.0002f) f = 0.0002f;
    if (f > 0.45f) f = 0.45f;
    switch (type) {
      case FILTER_LP24:
        for (int c = 0; c < 2; ++c) ladder_[c].set_f_r(f, resonance);
        for (size_t i = 0; i < size; ++i) {
          l[i] = ladder_[0].Process(l[i]);
          r[i] = ladder_[1].Process(r[i]);
        }
        break;
      case FILTER_LP12:
      case FILTER_BP:
      case FILTER_HP:
        {
          float q = 0.5f + resonance * resonance * 12.0f;
          for (int c = 0; c < 2; ++c) {
            svf_[c].set_f_q<stmlib::FREQUENCY_FAST>(f, q);
          }
          if (type == FILTER_LP12) {
            svf_[0].Process<stmlib::FILTER_MODE_LOW_PASS>(l, l, size);
            svf_[1].Process<stmlib::FILTER_MODE_LOW_PASS>(r, r, size);
          } else if (type == FILTER_BP) {
            svf_[0].Process<stmlib::FILTER_MODE_BAND_PASS_NORMALIZED>(l, l, size);
            svf_[1].Process<stmlib::FILTER_MODE_BAND_PASS_NORMALIZED>(r, r, size);
          } else {
            svf_[0].Process<stmlib::FILTER_MODE_HIGH_PASS>(l, l, size);
            svf_[1].Process<stmlib::FILTER_MODE_HIGH_PASS>(r, r, size);
          }
        }
        break;
      case FILTER_LPG:
      default:
        {
          // The LPG takes a 0..1 cutoff: map 20 Hz .. 16 kHz back onto it.
          float c01 = log2f(cutoff * (1.0f / 20.0f)) * (1.0f / 9.64f);
          if (c01 < 0.0f) c01 = 0.0f;
          if (c01 > 1.0f) c01 = 1.0f;
          lpg_.Process(c01, resonance, drive, l, r, size);
        }
        break;
    }
  }

 private:
  Ladder ladder_[2];
  stmlib::Svf svf_[2];
  PlinkyLpg lpg_;
  uint8_t type_;
};

}  // namespace monsoon

#endif  // MONSOON_DSP_FILTER_H_
