// Monsoon-LNX voice: ACID (port of port/synth_va ACID, 303-style single oscillator).
//
//  timbre : WAVE, saw (0) -> square (1) (saw minus a half-cycle shifted saw, DC free).
//  color  : ACCENT depth, 0 = p.accent is ignored, 1 = full. It drives the light accent circuit
//           below (the 303's accent makes a note louder and brighter).
//
// Mono (same signal on both sides).
// Kept: the band-limited saw/square oscillator. Dropped (engine does them): resonant ladder,
// amp envelope, slide (p.note arrives glided), sub, drive.
// The original's accent acted only on the filter envelope amount, which here belongs to the
// engine. Without any accent the voice would lose the part of the 303 character that lives in
// the source, so a light version is kept: on p.trigger an accent envelope is latched with level
// a = min(1, color * accent * 2) (accent 0.5 = normal => a = color) and decays with tau 150 ms.
// While it runs, the wave morphs up to 40 % towards square (more fundamental and odd harmonics
// = "bite" ahead of the engine filter) and the level rises by up to 25 %.
// Cost (estimate from the Cortex-M4 loop): about 70 cycles per sample (two SawBl), RAM 12 bytes.

#ifndef MONSOON_DSP_VOICES_ACID_H_
#define MONSOON_DSP_VOICES_ACID_H_

#include "monsoon/dsp/voices/va_common.h"

namespace monsoon {

class AcidVoice : public Voice {
 public:
  ~AcidVoice() { }

  virtual void Init() {
    t_ = 0.0f;
    acc_ = 0.0f;
    m_ = 0.0f;
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace va;
    if (size > kMaxBlockSize) size = kMaxBlockSize;
    float note = p.note < 0.0f ? 0.0f : (p.note > 120.0f ? 120.0f : p.note);
    float timbre = Clamp01(p.timbre), color = Clamp01(p.color);
    if (p.trigger) {
      float a = color * Clamp01(p.accent) * 2.0f;
      acc_ = a > 1.0f ? 1.0f : a;
    }
    const float kDecay = 0.99986f;      // exp(-1 / (0.150 s * 48000))

    float dt = ClampInc(NoteToFrequency(note) * kInvSr);
    float inv = 1.0f / dt, dt2 = 3.0f * dt;
    float m0 = m_;
    float m1 = m0 + 0.25f * (timbre - m0);
    m_ = m1;
    float dm = (m1 - m0) / (float)size;
    float m = m0, t = t_, acc = acc_;
    for (size_t n = 0; n < size; ++n) {
      t = Wrap1(t + dt);
      float me = m + (1.0f - m) * 0.4f * acc;           // accent: towards square
      float y = SawBl(t, dt2, inv) - me * SawBl(Wrap1(t + 0.5f), dt2, inv);
      // saw peaks at 1, square at 1: the blend peaks at about 1 throughout.
      y *= 0.9f * (1.0f + 0.25f * acc);
      out_l[n] = y;
      out_r[n] = y;
      m += dm;
      acc *= kDecay;
    }
    t_ = t;
    acc_ = acc;
  }

 private:
  float t_, acc_, m_;
};

}  // namespace monsoon

#endif  // MONSOON_DSP_VOICES_ACID_H_
