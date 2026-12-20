// Monsoon-LNX voice: ACID (port of port/synth_va ACID, 303-style single oscillator).
//
// | control       | name          | range                                        | default       |
// |---------------|---------------|----------------------------------------------|---------------|
// | TIMBRE        | WAVE          | saw (0) -> pulse (1)                         | (panel)       |
// | COLOR         | ACCENT DEPTH  | 0 = accent ignored .. 1 = full               | (panel)       |
// | x0 TUNE       | ACCENT DECAY  | 30 ms (0) .. 150 ms (0.5) .. 600 ms (1), log | 0.5 (150 ms)  |
// | x1 POSITION   | ACCENT CHANCE | probability that a note is accented, 0..1    | 1 (every note)|
// | x2 DENSITY    | PULSE WIDTH   | 5 % (0) .. 50 % square (0.5) .. 95 % (1)     | 0.5 (square)  |
// | x3 SIZE       | SQUARE SUB    | 0 .. full, square one octave below           | 0 (off)       |
// | x4 TEXTURE    | DRIFT         | 0 .. +-0.25 semitone slow random pitch drift | 0 (off)       |
// | x5 FBK        | ACCENT BITE   | 0..100 % morph towards pulse while accented  | 0.4 (40 %)    |
// | x6 RVB        | ACCENT LEVEL  | 0..+50 % level boost while accented          | 0.5 (+25 %)   |
//
//  TIMBRE: saw minus a shifted saw (DC free); the shift is PULSE WIDTH, so 1 = a square at the
//          stock x2. PULSE WIDTH has no effect on a pure saw (TIMBRE 0 with no accent).
//  ACCENT: the original's accent acted on the filter envelope amount, which here belongs to the
//          engine. A light version lives in the source: on p.trigger an accent envelope is
//          latched with level a = min(1, color * accent * 2) (accent 0.5 = normal => a = color)
//          if the note wins the ACCENT CHANCE draw (else a = 0), and decays with ACCENT DECAY
//          (time constant). While it runs the wave morphs towards pulse by ACCENT BITE x a (more
//          fundamental and odd harmonics = "bite" ahead of the engine filter) and the level
//          rises by ACCENT LEVEL x a.
//  x3 SUB: band-limited square one octave below, mixed in up to the oscillator's level; the mix
//          is scaled by 1 / (1 + sub / 2).
//  x4 DRIFT: band-limited random walk of the pitch (~0.3 Hz), as on MOOG and UNISON.
//
// Mono (same signal on both sides).
// Kept: the band-limited saw/square oscillator, the optional sub. Dropped (engine does them):
// resonant ladder, amp envelope, slide (p.note arrives glided), drive.
// The level is normalised to the pulse's peak (about 0.9 at rest, 1.35 at full accent level).
// All extras are smoothed per block and ramped per sample; a new ACCENT DECAY is computed once
// (one expf) when the control moves.
// Cost (estimate from the Cortex-M4 loop): about 70 cycles per sample (two SawBl) + ~15 for the
// ramps, + ~10 with the sub: ~95 worst case (was ~70). RAM ~60 bytes.

#ifndef MONSOON_DSP_VOICES_ACID_H_
#define MONSOON_DSP_VOICES_ACID_H_

#include <math.h>
#include "monsoon/dsp/voices/va_common.h"
#include "monsoon/dsp/voices/voice_mods.h"

namespace monsoon {

// Extra parameters x[0..6] that give the stock sound (see the table above).
static const float kAcidDefaults[kNumVoiceExtras] = { 0.5f, 1.0f, 0.5f, 0.0f, 0.0f, 0.4f, 0.5f };

const float kAcidStockDecay = 0.99986f;     // exp(-1 / (0.150 s * 48000)), ACCENT DECAY 0.5

class AcidVoice : public Voice {
 public:
  ~AcidVoice() { }

  virtual void Init() {
    t_ = 0.0f;
    acc_ = 0.0f;
    m_ = 0.0f;
    sub_sign_ = 1.0f;
    seed_ = 0x2545F491u;
    decay_x_ = 0.5f;
    decay_ = kAcidStockDecay;
    drift_.Init(0x0BADBEEFu);
    first_ = true;
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace va;
    if (size > kMaxBlockSize) size = kMaxBlockSize;
    const float* x = p.x;
    float note = p.note < 0.0f ? 0.0f : (p.note > 120.0f ? 120.0f : p.note);
    float timbre = Clamp01(p.timbre), color = Clamp01(p.color);
    if (p.trigger) {
      // x1 ACCENT CHANCE: the draw is in [0, 1), so 1 always accents and 0 never does.
      seed_ = seed_ * 1664525u + 1013904223u;
      float draw = (float)(seed_ >> 8) * (1.0f / 16777216.0f);
      float a = color * Clamp01(p.accent) * 2.0f;
      if (draw >= Clamp01(x[1])) a = 0.0f;
      acc_ = a > 1.0f ? 1.0f : a;
    }
    // x0 ACCENT DECAY: 30 ms .. 150 ms (0.5, the stock constant) .. 600 ms, log per half.
    float xd = Clamp01(x[0]);
    if (xd != decay_x_) {
      decay_x_ = xd;
      if (xd == 0.5f) {
        decay_ = kAcidStockDecay;
      } else {
        float tau = xd < 0.5f ? 0.150f * stmlib::SemitonesToRatio((0.5f - xd) * 2.0f * -27.863f)
                              : 0.150f * stmlib::SemitonesToRatio((xd - 0.5f) * 2.0f * 24.0f);
        decay_ = expf(-1.0f / (tau * kSampleRate));   // per control move only
      }
    }
    float decay = decay_;

    float dr = drift_.Next(size);                      // x4 DRIFT
    float drift = Clamp01(x[4]) * 0.25f;
    if (drift > 0.0f) note += drift * dr;

    float dt = ClampInc(NoteToFrequency(note) * kInvSr);
    float inv = 1.0f / dt, dt2 = 3.0f * dt;
    float m0 = m_;
    float m1 = m0 + 0.25f * (timbre - m0);
    m_ = m1;
    float inv_n = 1.0f / (float)size;
    float dm = (m1 - m0) * inv_n;

    float pw1 = Smooth(&pw_s_, 0.5f + 0.9f * (Clamp01(x[2]) - 0.5f), 0.25f, first_);  // x2
    float sub1 = Smooth(&sub_s_, Clamp01(x[3]), 0.25f, first_);                       // x3
    float bite1 = Smooth(&bite_s_, Clamp01(x[5]), 0.25f, first_);                     // x5
    float lvl1 = Smooth(&lvl_s_, Clamp01(x[6]) * 0.5f, 0.25f, first_);                // x6
    if (first_) {
      pw_ = pw1; sub_ = sub1; bite_ = bite1; lvl_ = lvl1;
      first_ = false;
    }
    float pw = pw_, dpw = (pw1 - pw_) * inv_n;
    float bite = bite_, dbite = (bite1 - bite_) * inv_n;
    float lvl = lvl_, dlvl = (lvl1 - lvl_) * inv_n;
    // Sub mix: the sub at 0.9 x sub, everything scaled by 1 / (1 + sub / 2).
    bool sub_on = sub_ > 0.0f || sub1 > 0.0f;
    float sn0 = 1.0f / (1.0f + 0.5f * sub_), sn1 = 1.0f / (1.0f + 0.5f * sub1);
    float sg0 = 0.9f * sub_ * sn0, sg1 = 0.9f * sub1 * sn1;
    float sn = sn0, dsn = (sn1 - sn0) * inv_n, sg = sg0, dsg = (sg1 - sg0) * inv_n;
    pw_ = pw1; sub_ = sub1; bite_ = bite1; lvl_ = lvl1;
    // Peak normalisation (the pulse peaks at 1 for a 50 % width, more for others), per block
    // from the shape at the block start and end.
    bool square = pw == 0.5f && pw1 == 0.5f;
    float pk0 = 1.0f, pk1 = 1.0f;
    if (!square) {
      pk0 = 1.0f / PulsePeak(m0 + (1.0f - m0) * bite * acc_, pw);
      float acc_end = acc_;
      for (size_t n = 0; n < size; ++n) acc_end *= decay;
      pk1 = 1.0f / PulsePeak(m1 + (1.0f - m1) * bite1 * acc_end, pw1);
    }
    float pk = pk0, dpk = (pk1 - pk0) * inv_n;

    float m = m0, t = t_, acc = acc_, sb = sub_sign_;
    for (size_t n = 0; n < size; ++n) {
      t += dt;
      if (t >= 1.0f) { t -= 1.0f; sb = -sb; }
      float me = m + (1.0f - m) * bite * acc;          // accent: towards pulse
      float y = SawBl(t, dt2, inv) - me * SawBl(Wrap1(t + pw), dt2, inv);
      y *= 0.9f * (1.0f + lvl * acc);
      if (!square) y *= pk;
      if (sub_on) y = y * sn + sg * SubSquare(sb, t, dt2, inv);
      out_l[n] = y;
      out_r[n] = y;
      m += dm; pw += dpw; bite += dbite; lvl += dlvl; pk += dpk; sn += dsn; sg += dsg;
      acc *= decay;
    }
    t_ = t;
    acc_ = acc;
    sub_sign_ = sb;
  }

 private:
  float t_, acc_, m_, sub_sign_;
  uint32_t seed_;
  float decay_x_, decay_;
  bool first_;
  float pw_s_, sub_s_, bite_s_, lvl_s_;
  float pw_, sub_, bite_, lvl_;
  mods::Drift drift_;
};

}  // namespace monsoon

#endif  // MONSOON_DSP_VOICES_ACID_H_
