// Copyright 2014 Emilie Gillet (clouds/dsp/fx/reverb.h), 2026 Luna Nane.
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
// The cloud's tail: the Clouds reverb (Griesinger topology from Dattorro's
// paper) made bigger and cleaner for 48 kHz. Every delay is 1.85x the Clouds
// length (a larger hall than Clouds had at 32 kHz), the lines are 16 bit with
// 6 dB of headroom and rounding (Clouds: 12 bit, truncated: its tails turn
// gritty as they fade), and the LFOs are set for 48 kHz. 32K words = 64 KB,
// all of the CCM. Wet only.

#ifndef MONSOON_DSP_CLOUD_REVERB_H_
#define MONSOON_DSP_CLOUD_REVERB_H_

#include "stmlib/stmlib.h"

#include "clouds/dsp/frame.h"
#include "clouds/dsp/fx/fx_engine.h"

namespace monsoon {

const uint32_t kCloudReverbSize = 32768;  // uint16 words

class CloudReverb {
 public:
  CloudReverb() { }
  ~CloudReverb() { }

  void Init(uint16_t* buffer) {
    engine_.Init(buffer);
    engine_.SetLFOFrequency(clouds::LFO_1, 0.5f / 48000.0f);
    engine_.SetLFOFrequency(clouds::LFO_2, 0.3f / 48000.0f);
    lp_ = 0.7f;
    diffusion_ = 0.625f;
    input_gain_ = 0.2f;
    reverb_time_ = 0.5f;
    lp_decay_1_ = lp_decay_2_ = 0.0f;
  }

  // in_out: the send in, the wet return out.
  void Process(clouds::FloatFrame* in_out, size_t size) {
    typedef E::Reserve<209,
      E::Reserve<300,
      E::Reserve<446,
      E::Reserve<738,
      E::Reserve<3058,
      E::Reserve<3770,
      E::Reserve<6310,
      E::Reserve<3539,
      E::Reserve<3077,
      E::Reserve<8847> > > > > > > > > > Memory;
    E::DelayLine<Memory, 0> ap1;
    E::DelayLine<Memory, 1> ap2;
    E::DelayLine<Memory, 2> ap3;
    E::DelayLine<Memory, 3> ap4;
    E::DelayLine<Memory, 4> dap1a;
    E::DelayLine<Memory, 5> dap1b;
    E::DelayLine<Memory, 6> del1;
    E::DelayLine<Memory, 7> dap2a;
    E::DelayLine<Memory, 8> dap2b;
    E::DelayLine<Memory, 9> del2;
    E::Context c;

    const float kap = diffusion_;
    const float klp = lp_;
    const float krt = reverb_time_;
    // Half level inside (the lines hold +-2), double on the way out.
    const float gain = input_gain_ * 0.5f;

    float lp_1 = lp_decay_1_;
    float lp_2 = lp_decay_2_;

    while (size--) {
      float wet;
      float apout = 0.0f;
      engine_.Start(&c);

      c.Interpolate(ap1, 18.0f, clouds::LFO_1, 110.0f, 1.0f);
      c.Write(ap1, 185, 0.0f);

      c.Read(in_out->l + in_out->r, gain);

      c.Read(ap1 TAIL, kap);
      c.WriteAllPass(ap1, -kap);
      c.Read(ap2 TAIL, kap);
      c.WriteAllPass(ap2, -kap);
      c.Read(ap3 TAIL, kap);
      c.WriteAllPass(ap3, -kap);
      c.Read(ap4 TAIL, kap);
      c.WriteAllPass(ap4, -kap);
      c.Write(apout);

      c.Load(apout);
      c.Interpolate(del2, 8600.0f, clouds::LFO_2, 180.0f, krt);
      c.Lp(lp_1, klp);
      c.Read(dap1a TAIL, -kap);
      c.WriteAllPass(dap1a, kap);
      c.Read(dap1b TAIL, kap);
      c.WriteAllPass(dap1b, -kap);
      c.Write(del1, 2.0f);
      c.Write(wet, 0.0f);
      in_out->l = wet * 2.0f;

      c.Load(apout);
      c.Read(del1 TAIL, krt);
      c.Lp(lp_2, klp);
      c.Read(dap2a TAIL, kap);
      c.WriteAllPass(dap2a, -kap);
      c.Read(dap2b TAIL, -kap);
      c.WriteAllPass(dap2b, kap);
      c.Write(del2, 2.0f);
      c.Write(wet, 0.0f);
      in_out->r = wet * 2.0f;

      ++in_out;
    }

    lp_decay_1_ = lp_1;
    lp_decay_2_ = lp_2;
  }

  inline void set_input_gain(float input_gain) { input_gain_ = input_gain; }
  inline void set_time(float reverb_time) { reverb_time_ = reverb_time; }
  inline void set_diffusion(float diffusion) { diffusion_ = diffusion; }
  inline void set_lp(float lp) { lp_ = lp; }

 private:
  typedef clouds::FxEngine<kCloudReverbSize, clouds::FORMAT_16_BIT_X2> E;
  E engine_;

  float input_gain_;
  float reverb_time_;
  float diffusion_;
  float lp_;

  float lp_decay_1_;
  float lp_decay_2_;

  DISALLOW_COPY_AND_ASSIGN(CloudReverb);
};

}  // namespace monsoon

#endif  // MONSOON_DSP_CLOUD_REVERB_H_
