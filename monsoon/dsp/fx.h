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

#include "clouds/dsp/fx/reverb.h"
#include "monsoon/dsp/voice.h"

namespace monsoon {

const size_t kDelayLength = 24000;  // per side: 0.5 s at 48 kHz

class PingPongDelay {
 public:
  void Init(int16_t* left, int16_t* right) {
    line_[0] = left;
    line_[1] = right;
    for (size_t i = 0; i < kDelayLength; ++i) left[i] = right[i] = 0;
    write_ = 0;
    time_ = 12000.0f;
    for (int c = 0; c < 2; ++c) {
      hp_[c].Init();
      lp_[c].Init();
    }
  }

  // send: mono input per frame; out_l/out_r receive the returns (overwrite).
  // time 0..1 (20 ms .. 0.5 s, exponential), feedback 0..1 (0 .. 0.95),
  // tone 0..1 (the band moves from dark to thin).
  void Process(const float* send, float* out_l, float* out_r, size_t size,
               float time, float feedback, float tone) {
    float target = 960.0f * stmlib::SemitonesToRatio(time * 54.2f);  // 20 ms .. 0.5 s
    if (target > kDelayLength - 4) target = kDelayLength - 4;
    float fb = feedback * 0.95f;
    float hp_f = 60.0f * stmlib::SemitonesToRatio(tone * 36.0f) / kSampleRate;
    float lp_f = 2500.0f * stmlib::SemitonesToRatio(tone * 24.0f) / kSampleRate;
    for (int c = 0; c < 2; ++c) {
      hp_[c].set_f<stmlib::FREQUENCY_FAST>(hp_f);
      lp_[c].set_f<stmlib::FREQUENCY_FAST>(lp_f);
    }
    for (size_t i = 0; i < size; ++i) {
      time_ += 0.0004f * (target - time_);
      float read = static_cast<float>(write_) - time_;
      if (read < 0.0f) read += kDelayLength;
      int32_t i0 = static_cast<int32_t>(read);
      float frac = read - i0;
      int32_t i1 = i0 + 1 >= static_cast<int32_t>(kDelayLength) ? 0 : i0 + 1;
      float tap[2];
      for (int c = 0; c < 2; ++c) {
        float a = line_[c][i0] * (1.0f / 32768.0f);
        float b = line_[c][i1] * (1.0f / 32768.0f);
        tap[c] = a + (b - a) * frac;
      }
      // Ping-pong: the send enters left, each side feeds the other.
      float in_l = send[i] + tap[1] * fb;
      float in_r = tap[0] * fb;
      in_l = lp_[0].Process<stmlib::FILTER_MODE_LOW_PASS>(
          hp_[0].Process<stmlib::FILTER_MODE_HIGH_PASS>(in_l));
      in_r = lp_[1].Process<stmlib::FILTER_MODE_LOW_PASS>(
          hp_[1].Process<stmlib::FILTER_MODE_HIGH_PASS>(in_r));
      line_[0][write_] = stmlib::Clip16(
          static_cast<int32_t>(stmlib::SoftClip(in_l) * 32767.0f));
      line_[1][write_] = stmlib::Clip16(
          static_cast<int32_t>(stmlib::SoftClip(in_r) * 32767.0f));
      if (++write_ >= kDelayLength) write_ = 0;
      out_l[i] = tap[0];
      out_r[i] = tap[1];
    }
  }

 private:
  int16_t* line_[2];
  size_t write_;
  float time_;
  stmlib::OnePole hp_[2];
  stmlib::OnePole lp_[2];
};

class Reverb {
 public:
  void Init(uint16_t* buffer) {
    reverb_.Init(buffer);
    reverb_.set_amount(1.0f);  // wet only: this is a send
    reverb_.set_input_gain(0.35f);
    reverb_.set_diffusion(0.625f);
    hp_[0].Init();
    hp_[1].Init();
  }

  // in_out: the send in, the wet return out. size 0..1, tone 0..1 (0 = low
  // cut up to ~1 kHz, 0.5 neutral, 1 = dark).
  void Process(clouds::FloatFrame* in_out, size_t n, float size, float tone) {
    reverb_.set_time(0.35f + 0.63f * size);
    float lp = tone > 0.5f ? 1.0f - (tone - 0.5f) * 1.5f : 1.0f;
    reverb_.set_lp(0.1f + 0.85f * lp);
    float cut = tone < 0.5f ? (0.5f - tone) * 2.0f : 0.0f;  // 0..1
    float hp_f = 30.0f * stmlib::SemitonesToRatio(cut * 60.0f) / kSampleRate;
    hp_[0].set_f<stmlib::FREQUENCY_FAST>(hp_f);
    hp_[1].set_f<stmlib::FREQUENCY_FAST>(hp_f);
    for (size_t i = 0; i < n; ++i) {
      in_out[i].l = hp_[0].Process<stmlib::FILTER_MODE_HIGH_PASS>(in_out[i].l);
      in_out[i].r = hp_[1].Process<stmlib::FILTER_MODE_HIGH_PASS>(in_out[i].r);
    }
    reverb_.Process(in_out, n);
  }

 private:
  clouds::Reverb reverb_;
  stmlib::OnePole hp_[2];
};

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
