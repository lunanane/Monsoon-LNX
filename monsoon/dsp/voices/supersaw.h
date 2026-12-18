// SUPERSAW: JP-8000 style super saw. Seven band-limited saws on the JP-8000 detune curve and
// centre/side mix curves (A. Szabo, "How to emulate the super saw", fits used as numbers), free
// running with random start phases, then a one-pole high-pass tracking the pitch (as the JP-8000 and
// the original). Natively stereo: the six side saws are spread left (low) to right (high) with constant
// power pans, the centre saw sits in the middle.
// Port of port/synth_pack1 SUPERSAW (float, minBLEP like the original).
//
//   timbre : DETUNE 0..1 (JP-8000 11th order polynomial; 1.0 = outer saws about +-1.3 semitone). (original t1)
//   color  : MIX 0..1: 0 = mostly the centre saw, 1 = mostly the side saws. (original t2)
//
// Kept: 7 saws, detune and mix curves, random phases (fixed at Init: free running, so each note
// catches the cloud at a different state), tracking high-pass at the centre saw's frequency (stops
// tracking above ~1.9 kHz).
// Dropped: square sub, filter, amp envelope, VCA (engine). Output power-normalised.
// CPU: 7 saws x ~12 cycles + 2 HP ~ 120 cycles / stereo sample, + BLEPs (7 saws x 2 channels x ~40
// cycles per wrap; ~0.1 wraps a sample each at 1 kHz) ~ 60 -> ~200 cycles / sample. RAM ~0.5 KB.
#ifndef MONSOON_DSP_VOICES_SUPERSAW_H_
#define MONSOON_DSP_VOICES_SUPERSAW_H_

#include <math.h>
#include "monsoon/dsp/voices/pack1_common.h"

namespace monsoon {

class SupersawVoice : public Voice {
 public:
  SupersawVoice() { Init(); }
  ~SupersawVoice() { }

  virtual void Init() {
    uint32_t seed = 0x1234567u;
    for (int i = 0; i < 7; ++i) {
      seed = seed * 1664525u + 1013904223u;
      ph_[i] = float(seed >> 8) * (1.0f / 16777216.0f);
    }
    x1_[0] = x1_[1] = y1_[0] = y1_[1] = 0.0f;
    sm_t_.Reset();
    sm_c_.Reset();
    bl_.Clear();
    br_.Clear();
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace pack1;
    float x = sm_t_.Process(Clamp(p.timbre, 0.0f, 1.0f), 0.25f);
    float mix = sm_c_.Process(Clamp(p.color, 0.0f, 1.0f), 0.25f);

    // JP-8000 detune D(x) (Horner), side saw i at f0 (1 + off_i D)
    static const float kDet[12] = {10028.7312f, -50818.8652f, 111363.4808f, -138150.6761f, 106649.6679f,
                                   -53046.9642f, 17019.9518f, -3425.0836f, 404.2703f, -24.1878f, 0.6717f, 0.0030f};
    static const float kOff[7] = {-0.11002313f, -0.06288439f, -0.01952356f, 0.0f, 0.01991221f, 0.06216538f,
                                  0.10745242f};
    float D = 0.0f;
    for (int i = 0; i < 12; ++i) D = D * x + kDet[i];
    if (D < 0.0f) D = 0.0f;

    float gc = 0.99785f - 0.55366f * mix;
    float gs = 0.044372f + 1.2841f * mix - 0.73764f * mix * mix;
    // constant power pans, saw 0 (lowest) left .. saw 6 right; centre saw both sides
    static const float kPanL[7] = {1.387f, 1.3066f, 1.1759f, 1.0f, 0.7857f, 0.5412f, 0.2759f};
    static const float kPanR[7] = {0.2759f, 0.5412f, 0.7857f, 1.0f, 1.1759f, 1.3066f, 1.387f};
    float pw = gc * gc;
    for (int i = 0; i < 7; ++i) if (i != 3) pw += gs * gs * 0.5f * (kPanL[i] * kPanL[i] + kPanR[i] * kPanR[i]);
    float norm = 0.45f / sqrtf(pw);

    float f0 = NoteToFrequency(p.note);
    float inc[7], inv[7], gl[7], gr[7];
    for (int i = 0; i < 7; ++i) {
      float ii = f0 * (1.0f + kOff[i] * D) * kInvSampleRate;
      inc[i] = ii > 0.45f ? 0.45f : ii;
      inv[i] = 1.0f / inc[i];
      float g = (i == 3 ? gc : gs) * norm;
      gl[i] = g * kPanL[i];
      gr[i] = g * kPanR[i];
    }
    // tracking high-pass at the centre saw's frequency: y = a (y1 + x - x1), a = 1 - 2 pi f / fs
    float hi = inc[3] > 0.0396f ? 0.0396f : inc[3];
    float a = 1.0f - 6.2831853f * hi;

    float ph[7];
    for (int i = 0; i < 7; ++i) ph[i] = ph_[i];
    for (size_t n = 0; n < size; ++n) {
      float l = 0.0f, r = 0.0f;
      for (int i = 0; i < 7; ++i) {
        float q = ph[i] + inc[i];
        if (q >= 1.0f) {
          q -= 1.0f;
          float u = q * inv[i];
          bl_.Add(n, u, -2.0f * gl[i]);
          br_.Add(n, u, -2.0f * gr[i]);
        }
        ph[i] = q;
        float s = 2.0f * q - 1.0f;
        l += gl[i] * s;
        r += gr[i] * s;
      }
      out_l[n] = l;
      out_r[n] = r;
    }
    for (int i = 0; i < 7; ++i) ph_[i] = ph[i];
    bl_.Finish(out_l, size);
    br_.Finish(out_r, size);
    for (size_t n = 0; n < size; ++n) {
      float xl = out_l[n], xr = out_r[n];
      y1_[0] = a * (y1_[0] + xl - x1_[0]);
      y1_[1] = a * (y1_[1] + xr - x1_[1]);
      x1_[0] = xl;
      x1_[1] = xr;
      out_l[n] = y1_[0];
      out_r[n] = y1_[1];
    }
  }

 private:
  float ph_[7];
  float x1_[2], y1_[2];
  pack1::Smoother sm_t_, sm_c_;
  pack1::BlepBuffer bl_, br_;
};

}  // namespace monsoon

#endif
