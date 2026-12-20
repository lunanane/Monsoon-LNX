// SUPERSAW: JP-8000 style super saw. Seven band-limited saws on the JP-8000 detune curve and
// centre/side mix curves (A. Szabo, "How to emulate the super saw", fits used as numbers), free
// running with random start phases (or reset per note), then a one-pole high-pass tracking the pitch
// (as the JP-8000 and the original), then an optional square sub. Natively stereo: the six side saws
// are spread left (low) to right (high) with constant power pans, the centre saw sits in the middle.
// Port of port/synth_pack1 SUPERSAW (float, minBLEP like the original).
//
// | control | name         | range                                                        | default |
// |---------|--------------|--------------------------------------------------------------|---------|
// | TIMBRE  | DETUNE       | 0..1 (JP-8000 curve; 1.0 = outer saws about +-1.3 st)        | -       |
// | COLOR   | MIX          | 0 = mostly the centre saw .. 1 = mostly the side saws         | -       |
// | x0 TUNE | SQUARE SUB   | 0 = off .. 1 = full: square one octave below the centre saw (after the high-pass) | 0 |
// | x1 POS  | HP TRACKING  | 0 = no high-pass .. 1 = the pitch-tracking high-pass at f0 (a low shelf between) | 1.0 |
// | x2 DENS | PHASE RESET  | 0 = free running; > 0 = saws restart on each trigger, from the random spread (just above 0) to all aligned (1: a hard attack) | 0 |
// | x3 SIZE | STEREO       | 0 = mono, 0.75 = the stock spread, 1 = outer saws hard left / right | 0.75 |
// | x4 TEXT | DRIFT        | 0..1: slow pitch wander, independent per saw, up to +-0.3 st  | 0       |
// | x5 FBK  | OCTAVE       | 0..1 fades saws 1, 3, 5, 7 (2 left, 2 right) up an octave      | 0       |
// | x6 RVB  | DETUNE LFO   | 0..1: a 0.3 Hz sine moves DETUNE by up to +-50 %              | 0       |
//
// Octave: the saw's own phase read twice as fast (one extra band-limited edge a cycle), so it stays
// locked to the saw; it fades out above about 9 kHz (no aliasing). The reset is band-limited
// (a BLEP of each saw's jump). The sub is a band-limited square; the saws are turned down by
// 0.3 x SUB so the peak stays near 1.
// Kept: 7 saws, detune and mix curves, random phases, tracking high-pass at the centre saw's frequency
// (stops tracking above ~1.9 kHz), square sub.
// Dropped: filter, amp envelope, VCA (engine). Output power-normalised.
// CPU (stock): 7 saws x ~12 cycles + 2 HP ~ 120 cycles / stereo sample, + BLEPs (7 saws x 2 channels x
// ~40 cycles per wrap; ~0.1 wraps a sample each at 1 kHz) ~ 60 -> ~200 cycles / sample.
// All on: + octave 4 x ~6 + its extra edges ~35, + sub ~10, shelf/sub mix ~8 -> ~280 (1.4x).
// RAM ~0.9 KB (3 BLEP buffers, 7 drifts).
#ifndef MONSOON_DSP_VOICES_SUPERSAW_H_
#define MONSOON_DSP_VOICES_SUPERSAW_H_

#include <math.h>
#include "monsoon/dsp/voices/pack1_common.h"

namespace monsoon {

// x0..x6 defaults (see the table above): the stock sound.
static const float kSupersawDefaults[kNumVoiceExtras] = {0.0f, 1.0f, 0.0f, 0.75f, 0.0f, 0.0f, 0.0f};

class SupersawVoice : public Voice {
 public:
  SupersawVoice() { Init(); }
  ~SupersawVoice() { }

  virtual void Init() {
    uint32_t seed = 0x1234567u;
    for (int i = 0; i < 7; ++i) {
      seed = seed * 1664525u + 1013904223u;
      ph_[i] = start_[i] = float(seed >> 8) * (1.0f / 16777216.0f);
      drift_[i].Init(0x9E3779B9u * uint32_t(i + 1));
    }
    sub_ph_ = 0.0f;
    x1_[0] = x1_[1] = y1_[0] = y1_[1] = 0.0f;
    sm_t_.Reset();
    sm_c_.Reset();
    width_.Reset();
    oct_.Reset();
    sub_.Reset();
    hp_.Reset();
    rgain_.Reset();
    lfo_.Init(0.0f);
    bl_.Clear();
    br_.Clear();
    bs_.Clear();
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
    float lfo = lfo_.Next(0.3f, size);
    float ld = mods::Clamp01(p.x[6]);
    if (ld > 0.0f) D *= 1.0f + 0.5f * ld * lfo;

    float gc = 0.99785f - 0.55366f * mix;
    float gs = 0.044372f + 1.2841f * mix - 0.73764f * mix * mix;
    // constant power pans, saw 0 (lowest) left .. saw 6 right; centre saw both sides.
    // STEREO: 0 mono .. 0.75 these (+-3/16 pi .. ) .. 1 hard (+-pi/4 for the outer saws)
    static const float kPanL[7] = {1.387f, 1.3066f, 1.1759f, 1.0f, 0.7857f, 0.5412f, 0.2759f};
    static const float kPanR[7] = {0.2759f, 0.5412f, 0.7857f, 1.0f, 1.1759f, 1.3066f, 1.387f};
    static const float kHardL[7] = {1.41421f, 1.36603f, 1.22474f, 1.0f, 0.70711f, 0.36603f, 0.0f};
    static const float kHardR[7] = {0.0f, 0.36603f, 0.70711f, 1.0f, 1.22474f, 1.36603f, 1.41421f};
    float wd = width_.Next(mods::Clamp01(p.x[3]), 0.25f);
    float panl[7], panr[7];
    if (wd >= 0.75f) {
      float t = (wd - 0.75f) * 4.0f;
      for (int i = 0; i < 7; ++i) {
        panl[i] = kPanL[i] + t * (kHardL[i] - kPanL[i]);
        panr[i] = kPanR[i] + t * (kHardR[i] - kPanR[i]);
      }
    } else {
      float t = (0.75f - wd) * (1.0f / 0.75f);
      for (int i = 0; i < 7; ++i) {
        panl[i] = kPanL[i] + t * (1.0f - kPanL[i]);
        panr[i] = kPanR[i] + t * (1.0f - kPanR[i]);
      }
    }
    float pw = gc * gc;
    for (int i = 0; i < 7; ++i) if (i != 3) pw += gs * gs * 0.5f * (panl[i] * panl[i] + panr[i] * panr[i]);
    float norm = 0.45f / sqrtf(pw);

    float f0 = NoteToFrequency(p.note);
    float dr = mods::Clamp01(p.x[4]) * 0.3f;
    float inc[7], inv[7], gl[7], gr[7];
    for (int i = 0; i < 7; ++i) {
      float dv = drift_[i].Next(size);
      float ii = f0 * (1.0f + kOff[i] * D) * kInvSampleRate;
      if (dr > 0.0f) ii *= stmlib::SemitonesToRatio(dv * dr);
      inc[i] = ii > 0.45f ? 0.45f : ii;
      inv[i] = 1.0f / inc[i];
      float g = (i == 3 ? gc : gs) * norm;
      gl[i] = g * panl[i];
      gr[i] = g * panr[i];
    }
    // tracking high-pass at the centre saw's frequency: y = a (y1 + x - x1), a = 1 - 2 pi f / fs
    float hi = inc[3] > 0.0396f ? 0.0396f : inc[3];
    float a = 1.0f - 6.2831853f * hi;

    // OCTAVE: saws 0, 2, 4, 6, faded out between inc 0.2 and 0.25 (9.6 .. 12 kHz) against aliasing
    float og = oct_.Next(mods::Clamp01(p.x[5]), 0.25f);
    float oge[7];
    for (int i = 0; i < 7; ++i) {
      oge[i] = 0.0f;
      if (og > 0.0f && !(i & 1)) oge[i] = og * Clamp((0.25f - inc[i]) * 20.0f, 0.0f, 1.0f);
    }

    // PHASE RESET on a trigger: jump to start_ x (1 - r), band-limited
    float rs = mods::Clamp01(p.x[2]);
    bool reset = p.trigger && rs > 0.0f;
    if (reset) {
      for (int i = 0; i < 7; ++i) {
        float np = start_[i] * (1.0f - rs);
        float jump = Value(np, oge[i]) - Value(ph_[i], oge[i]);
        bl_.Add(0, 0.0f, jump * gl[i]);
        br_.Add(0, 0.0f, jump * gr[i]);
        ph_[i] = np;
      }
    }

    float ph[7];
    for (int i = 0; i < 7; ++i) ph[i] = ph_[i];
    if (og == 0.0f) {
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
    } else {
      for (size_t n = 0; n < size; ++n) {
        float l = 0.0f, r = 0.0f;
        for (int i = 0; i < 7; ++i) {
          float q0 = ph[i];
          float q = q0 + inc[i];
          if (q >= 1.0f) {
            q -= 1.0f;
            float u = q * inv[i];
            bl_.Add(n, u, -2.0f * gl[i]);
            br_.Add(n, u, -2.0f * gr[i]);
          } else if (oge[i] > 0.0f && q0 < 0.5f && q >= 0.5f) {  // the octave saw's mid-cycle edge
            float u = (q - 0.5f) * inv[i];
            float h = -2.0f * oge[i];
            bl_.Add(n, u, h * gl[i]);
            br_.Add(n, u, h * gr[i]);
          }
          ph[i] = q;
          float s = Value(q, oge[i]);
          l += gl[i] * s;
          r += gr[i] * s;
        }
        out_l[n] = l;
        out_r[n] = r;
      }
    }
    for (int i = 0; i < 7; ++i) ph_[i] = ph[i];
    bl_.Finish(out_l, size);
    br_.Finish(out_r, size);

    // high-pass, then HP TRACKING as a dry / high-passed crossfade (a low shelf). The dry path has its
    // edges' DC removed (minBLEP saws carry a DC proportional to their edge rate; the high-pass took it out)
    float dh;
    float h = hp_.Begin(mods::Clamp01(p.x[1]), 0.25f, size, &dh);
    float dcl = 0.0f, dcr = 0.0f;
    for (int i = 0; i < 7; ++i) {
      float e = -2.0f * kBlepResidualSum * inc[i] * (1.0f + oge[i]);
      dcl += e * gl[i];
      dcr += e * gr[i];
    }
    for (size_t n = 0; n < size; ++n) {
      float xl = out_l[n], xr = out_r[n];
      y1_[0] = a * (y1_[0] + xl - x1_[0]);
      y1_[1] = a * (y1_[1] + xr - x1_[1]);
      x1_[0] = xl;
      x1_[1] = xr;
      if (h == 1.0f && dh == 0.0f) {
        out_l[n] = y1_[0];
        out_r[n] = y1_[1];
      } else {
        xl -= dcl;
        xr -= dcr;
        out_l[n] = xl + h * (y1_[0] - xl);
        out_r[n] = xr + h * (y1_[1] - xr);
        h += dh;
      }
    }

    // SQUARE SUB, an octave below the centre saw, after the high-pass
    float dsg;
    float sg = sub_.Begin(mods::Clamp01(p.x[0]), 0.25f, size, &dsg);
    float sinc = inc[3] * 0.5f;
    if (reset) {
      float jump = (sub_ph_ < 0.5f ? -1.0f : 1.0f) + 1.0f;  // to phase 0 (+1)
      bs_.Add(0, 0.0f, jump);
      sub_ph_ = 0.0f;
    }
    // output gain: aligned saws (PHASE RESET) add up to ~1.7x the peak, so the voice is turned down by
    // 1 / (1 + 0.6 r^2) while reset is on; the saws make room for the sub
    float dgr;
    float gr0 = rgain_.Begin(1.0f / (1.0f + 0.6f * rs * rs), 0.25f, size, &dgr);
    bool sub_on = !(sg == 0.0f && dsg == 0.0f);
    float sq[kMaxBlockSize];
    if (!sub_on) {
      sub_ph_ += sinc * float(size);  // keep it running in time
      sub_ph_ -= float(int(sub_ph_));
      bs_.Clear();
    } else {
      float sp = sub_ph_, sinv = 1.0f / sinc;
      for (size_t n = 0; n < size; ++n) {
        float q0 = sp;
        sp += sinc;
        if (sp >= 1.0f) {
          sp -= 1.0f;
          bs_.Add(n, sp * sinv, 2.0f);
        } else if (q0 < 0.5f && sp >= 0.5f) {
          bs_.Add(n, (sp - 0.5f) * sinv, -2.0f);
        }
        sq[n] = sp < 0.5f ? 1.0f : -1.0f;
      }
      sub_ph_ = sp;
      bs_.Finish(sq, size);
    }
    if (sub_on || !(gr0 == 1.0f && dgr == 0.0f)) {
      for (size_t n = 0; n < size; ++n) {
        float k = gr0 - 0.25f * sg;
        float s = sub_on ? 0.35f * sg * sq[n] : 0.0f;
        out_l[n] = out_l[n] * k + s;
        out_r[n] = out_r[n] * k + s;
        sg += dsg;
        gr0 += dgr;
      }
    }
  }

 private:
  // the saw at phase q, faded by o towards the saw at twice its rate (same phase)
  static inline float Value(float q, float o) {
    float s = 2.0f * q - 1.0f;
    if (o == 0.0f) return s;
    float q2 = 2.0f * q;
    if (q2 >= 1.0f) q2 -= 1.0f;
    return s + o * ((2.0f * q2 - 1.0f) - s);
  }

  float ph_[7], start_[7];
  float sub_ph_;
  float x1_[2], y1_[2];
  pack1::Smoother sm_t_, sm_c_;
  pack1::Ramp width_, oct_, sub_, hp_, rgain_;
  mods::Lfo lfo_;
  mods::Drift drift_[7];
  pack1::BlepBuffer bl_, br_, bs_;
};

}  // namespace monsoon

#endif
