// Monsoon-LNX voice: UNISON (port of port/synth_va UNISON, 7 detuned saws, supersaw / reese).
//
// | control       | name          | range                                           | default    |
// |---------------|---------------|-------------------------------------------------|------------|
// | TIMBRE        | SPREAD        | 0 .. +-50 cents (outer saws)                    | (panel)    |
// | COLOR         | WIDTH         | 0 mono .. 1 outer saws hard L/R                 | (panel)    |
// | x0 TUNE       | SAW COUNT     | 1 (0) .. 7 (1) saws, crossfaded                 | 1 (7 saws) |
// | x1 POSITION   | SPREAD CURVE  | <0.5 denser in the middle, 0.5 linear, >0.5 denser at the edges | 0.5 (linear) |
// | x2 DENSITY    | CENTRE LEVEL  | centre saw 0 (0) .. x1 (0.5) .. x2 (1)          | 0.5 (x1)   |
// | x3 SIZE       | DRIFT         | 0 .. +-0.25 semitone, independent per saw       | 0 (off)    |
// | x4 TEXTURE    | PHASE RESET   | 0 free running; >0 restart on trigger, random (low) .. aligned (1) | 0 (free) |
// | x5 FBK        | SQUARE SUB    | 0 .. full, square one octave below              | 0 (off)    |
// | x6 RVB        | OCTAVE SAWS   | 0 .. 1 fades 4 of the saws (+-1/3, +-1) an octave up | 0 (off) |
//
//  TIMBRE: the 7 saws sit at {-1, -2/3, -1/3, 0, 1/3, 2/3, 1} x spread (linear curve).
//  COLOR : saw i is panned to its offset x width with an equal-power law, so the detune beating
//          differs between the channels.
//  x0 SAW COUNT: the saws join in the order centre, the outer pair (+-1), +-2/3, +-1/3, each
//          one crossfaded in over 1/6 of the travel (so 3 = centre + outer pair at the full
//          spread). Level is held: the gain follows the number of saws (coherent sum at no
//          spread, power sum when detuned).
//  x1 SPREAD CURVE: offset o -> sign(o) |o|^p, p = 4 at 0 (saws bunch at the centre pitch),
//          1 at 0.5, 1/4 at 1 (saws bunch at +-spread, a reese-like two-cluster beat).
//  x2 CENTRE LEVEL: the centre saw's level against the others (normalised like SAW COUNT).
//  x3 DRIFT: every saw wanders on its own (band-limited random walk, ~0.3 Hz), as on MOOG/ACID.
//  x4 PHASE RESET: above 0 every trigger restarts the saws; at 1 they start together (with the
//          small stock stagger) for a punchy, phasey attack, lower values add a random start
//          phase per saw. The restart is a hard phase jump: under the engine's attack it is
//          part of the note start, but it is not band-limited.
//  x5 SUB: band-limited square one octave below the centre pitch, mono, up to the saws' level;
//          the mix is scaled by 1 / (1 + 0.7 sub).
//  x6 OCTAVE: the saws at +-1/3 and +-1 crossfade to a saw one octave up (same phase, doubled),
//          the supersaw "octave" trick.
//
// Native stereo (see COLOR).
// Kept: 7 band-limited saws, the original detune law and amount, the optional square sub.
// Dropped (engine does them): noise, ladder, amp envelope. Added: small deterministic start-phase
// stagger (the original starts all saws at phase 0, a click-like impulse at a note start), the
// level compensation and the width control.
// Band-limiting: 6-point polyBLEP per saw (stateless, no delay line); the octave saws use the
// doubled increment (clamped to 7.2 kHz).
// Level: gain per saw 0.14 at spread 0 (the saws add coherently) rising to 0.27 from 10 cents on
// (they decorrelate), so loudness and peak (~0.6..1.3) stay close across the timbre knob.
// The extras' gains are smoothed per block and ramped per sample (TIMBRE / COLOR gains update
// per block, as before).
// Cost (estimate from the Cortex-M4 loop, ~45 cycles per saw): about 350 cycles per sample plus
// ~60 per discontinuity: ~400 worst case before; now + ~15 gain ramps, + ~15 sub, + ~25 per
// octave saw (4): ~530 worst case (all extras on). RAM ~260 bytes.

#ifndef MONSOON_DSP_VOICES_UNISON_H_
#define MONSOON_DSP_VOICES_UNISON_H_

#include "monsoon/dsp/voices/va_common.h"
#include "monsoon/dsp/voices/voice_mods.h"

namespace monsoon {

// Extra parameters x[0..6] that give the stock sound (see the table above).
static const float kUnisonDefaults[kNumVoiceExtras] = { 1.0f, 0.5f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f };

// Saw offsets (x spread), the order in which SAW COUNT brings them in (the centre is always
// there), and the saws OCTAVE moves up.
static const float kUnisonOffset[7] = { -1.0f, -2.0f / 3.0f, -1.0f / 3.0f, 0.0f,
                                        1.0f / 3.0f, 2.0f / 3.0f, 1.0f };
static const int kUnisonRank[7] = { 1, 3, 5, 0, 6, 4, 2 };
static const bool kUnisonOctave[7] = { true, false, true, false, true, false, true };

class UnisonVoice : public Voice {
 public:
  ~UnisonVoice() { }

  virtual void Init() {
    for (int i = 0; i < kNumSaws; ++i) {
      t_[i] = 0.03f * (float)i;   // small stagger: no cancellation at spread 0
      drift_[i].Init(0x9E3779B9u * (uint32_t)(i + 1));
    }
    tsub_ = 0.0f;
    sub_sign_ = 1.0f;
    seed_ = 0x51ED270Bu;
    curve_x_ = 0.5f;
    for (int i = 0; i < kNumSaws; ++i) off_[i] = kUnisonOffset[i];
    first_ = true;
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace va;
    if (size > kMaxBlockSize) size = kMaxBlockSize;
    const float* x = p.x;
    float note = p.note < 0.0f ? 0.0f : (p.note > 120.0f ? 120.0f : p.note);
    float spread = Clamp01(p.timbre) * 0.5f;            // semitones (50 cents)
    float width = Clamp01(p.color);
    // saws decorrelate within a few cents of spread: 0.14 (coherent sum) -> 0.27 (detuned)
    float gk = spread * 10.0f; if (gk > 1.0f) gk = 1.0f;
    const float kGain = 0.14f + 0.13f * gk;
    float base = NoteToFrequency(note) * kInvSr;

    // x1 SPREAD CURVE (recomputed only when it moves).
    float xc = Clamp01(x[1]);
    if (xc != curve_x_) {
      curve_x_ = xc;
      float b = mods::Bipolar(xc);
      for (int i = 0; i < kNumSaws; ++i) {
        float o = kUnisonOffset[i];
        if (b == 0.0f || o == 0.0f) { off_[i] = o; continue; }
        float a = o < 0.0f ? -o : o;
        // |o|^p = 2^(p log2 |o|), p = 4^-b; one table exp per saw.
        float pexp = stmlib::SemitonesToRatio(-24.0f * b);
        float mag = stmlib::SemitonesToRatio(12.0f * pexp * __builtin_log2f(a));
        off_[i] = o < 0.0f ? -mag : mag;
      }
    }

    // x4 PHASE RESET.
    float reset = Clamp01(x[4]);
    if (p.trigger && reset > 0.0f) {
      for (int i = 0; i < kNumSaws; ++i) {
        seed_ = seed_ * 1664525u + 1013904223u;
        float r = (float)(seed_ >> 8) * (1.0f / 16777216.0f);
        float ph = 0.03f * (float)i + (1.0f - reset) * r;
        ph -= (float)(int)ph;
        t_[i] = ph;
      }
      tsub_ = 0.0f;
    }

    // x0 SAW COUNT and x2 CENTRE LEVEL -> per-saw weights, normalised.
    float count = 1.0f + 6.0f * Smooth(&count_s_, Clamp01(x[0]), 0.25f, first_);
    float centre = 2.0f * Smooth(&centre_s_, Clamp01(x[2]), 0.25f, first_);
    float w[kNumSaws];
    float s1 = 0.0f, s2 = 0.0f;
    for (int i = 0; i < kNumSaws; ++i) {
      float wi;
      if (i == 3) {
        wi = centre;
      } else {
        float c = count - (float)kUnisonRank[i];
        wi = c < 0.0f ? 0.0f : (c > 1.0f ? 1.0f : c);
      }
      w[i] = wi; s1 += wi; s2 += wi * wi;
    }
    if (s1 < 1.0f) s1 = 1.0f;
    if (s2 < 1.0f) s2 = 1.0f;
    float norm = (1.0f - gk) * ((float)kNumSaws / s1) + gk * sqrtf((float)kNumSaws / s2);

    float sub1 = Smooth(&sub_s_, Clamp01(x[5]), 0.25f, first_);       // x5
    float oct1 = Smooth(&oct_s_, Clamp01(x[6]), 0.25f, first_);       // x6
    float sn = 1.0f / (1.0f + 0.7f * sub1);
    float subg1 = sub1 * sn;

    // x3 DRIFT, independent per saw.
    float drift = Clamp01(x[3]) * 0.25f;

    float dt[kNumSaws], dt2[kNumSaws], inv[kNumSaws], gl[kNumSaws], gr[kNumSaws], wn[kNumSaws];
    float odt2[kNumSaws], oinv[kNumSaws];
    for (int i = 0; i < kNumSaws; ++i) {
      float dr = drift_[i].Next(size);
      float st = spread * off_[i];
      if (drift > 0.0f) st += drift * dr;
      float d = ClampInc(base * stmlib::SemitonesToRatio(st));
      dt[i] = d; dt2[i] = 3.0f * d; inv[i] = 1.0f / d;
      float od = ClampInc(2.0f * d);
      odt2[i] = 3.0f * od; oinv[i] = 1.0f / od;
      // equal power pan (sqrt law, one VSQRT per side, per block only)
      float pan = 0.5f + 0.5f * width * kUnisonOffset[i];      // 0 = left, 1 = right
      gl[i] = kGain * sqrtf(1.0f - pan);
      gr[i] = kGain * sqrtf(pan);
      wn[i] = w[i] * norm * sn;                          // the extras' share, ramped
    }
    if (first_) {
      for (int i = 0; i < kNumSaws; ++i) wn_[i] = wn[i];
      oct_ = oct1; subg_ = subg1;
      first_ = false;
    }
    float inv_n = 1.0f / (float)size;
    float cw[kNumSaws], dw[kNumSaws];
    for (int i = 0; i < kNumSaws; ++i) {
      cw[i] = wn_[i]; dw[i] = (wn[i] - wn_[i]) * inv_n; wn_[i] = wn[i];
    }
    float oct = oct_, doct = (oct1 - oct_) * inv_n;
    float subg = subg_, dsubg = (subg1 - subg_) * inv_n;
    bool oct_on = oct > 0.0f || oct1 > 0.0f;
    bool sub_on = subg > 0.0f || subg1 > 0.0f;
    oct_ = oct1; subg_ = subg1;
    float dsub = ClampInc(base), sw = 3.0f * dsub, sinv = 1.0f / dsub;

    float t[kNumSaws];
    for (int i = 0; i < kNumSaws; ++i) t[i] = t_[i];
    float ts = tsub_, sb = sub_sign_;
    for (size_t n = 0; n < size; ++n) {
      float l = 0.0f, r = 0.0f;
      if (!oct_on) {
        for (int i = 0; i < kNumSaws; ++i) {
          t[i] = Wrap1(t[i] + dt[i]);
          float y = cw[i] * SawBl(t[i], dt2[i], inv[i]);
          l += gl[i] * y;
          r += gr[i] * y;
        }
      } else {
        for (int i = 0; i < kNumSaws; ++i) {
          t[i] = Wrap1(t[i] + dt[i]);
          float y = SawBl(t[i], dt2[i], inv[i]);
          if (kUnisonOctave[i]) {
            float t2 = t[i] + t[i];
            if (t2 >= 1.0f) t2 -= 1.0f;
            y += oct * (SawBl(t2, odt2[i], oinv[i]) - y);
          }
          y *= cw[i];
          l += gl[i] * y;
          r += gr[i] * y;
        }
      }
      ts += dsub;                                   // runs always: the sub keeps its phase
      if (ts >= 1.0f) { ts -= 1.0f; sb = -sb; }
      if (sub_on) {
        float s = subg * SubSquare(sb, ts, sw, sinv);
        l += s; r += s;
        subg += dsubg;
      }
      out_l[n] = l;
      out_r[n] = r;
      for (int i = 0; i < kNumSaws; ++i) cw[i] += dw[i];
      oct += doct;
    }
    for (int i = 0; i < kNumSaws; ++i) t_[i] = t[i];
    tsub_ = ts; sub_sign_ = sb;
  }

 private:
  static const int kNumSaws = 7;
  float t_[kNumSaws];
  float off_[kNumSaws];
  float wn_[kNumSaws];
  mods::Drift drift_[kNumSaws];
  float tsub_, sub_sign_;
  uint32_t seed_;
  float curve_x_;
  float count_s_, centre_s_, sub_s_, oct_s_;
  float oct_, subg_;
  bool first_;
};

}  // namespace monsoon

#endif  // MONSOON_DSP_VOICES_UNISON_H_
