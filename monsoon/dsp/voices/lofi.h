// LOFI: chip voice. Pulse 12.5 / 25 / 50 / 75 %, 4-bit triangle, 4-bit saw, four 32 x 4 bit wave-RAM
// tables (sine, organ, bass, voice) and the 15-bit LFSR noise (long and short/metallic). Every staircase is minBLEP band-limited (the
// noise is not, as in the original). Mono (same signal on both outputs).
// Port of port/synth_pack1 LOFI (float).
//
//   timbre : WAVE, 12 equal steps over 0..1: pulse 12.5, 25, 50, 75, tri, saw, W sine, W organ, W bass,
//            W voice, noise long, noise short. Stepped. The noise is clocked 32 x the note pitch (so it
//            tracks pitch like the original; its note is limited to MIDI 90). (original t1)
//   color  : CRUSH 0..1: sample-rate reduction (hold 1..16 samples, quadratic) and bit reduction
//            (15 down to 3 bits) together. 0 = clean. (original t2)
//
// Kept: waves, LFSR modes, minBLEP on the steps, bit + rate crush. Wave tables are normalised to a peak of
// 1.0 each (the original left narrow pulses louder).
// Dropped: pitch sweep and vibrato (the controls are used by timbre/color; the engine has pitch
// modulation), octave switch, stepped envelope, amp envelope, VCA.
// CPU: ~55 cycles / sample, +20-tap BLEP (x~40 cycles) per step: 32 steps per cycle, so a note at
// 440 Hz has ~15 000 steps a second = 0.3 BLEP per sample ~ 70 cycles / sample avg, up to ~250 for
// high notes (3 steps a sample, clamped). RAM ~0.3 KB.
#ifndef MONSOON_DSP_VOICES_LOFI_H_
#define MONSOON_DSP_VOICES_LOFI_H_

#include "monsoon/dsp/voices/pack1_common.h"

namespace monsoon {

class LofiVoice : public Voice {
 public:
  LofiVoice() { Init(); }
  ~LofiVoice() { }

  virtual void Init() {
    ph_ = 0.0f;
    idx_ = 0;
    lev_ = pack1::kLofiWaves[0][0];
    lfsr_ = 1;
    hc_ = 0;
    held_ = 0.0f;
    bl_.Clear();
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace pack1;
    int z = int(Clamp(p.timbre, 0.0f, 0.9999f) * 12.0f);
    bool noise = z >= 10;
    float c = Clamp(p.color, 0.0f, 1.0f);
    float note = Clamp(p.note, 0.0f, noise ? 90.0f : 108.0f);
    float inc = NoteToInc(note, 0.5f);
    float inv = 1.0f / inc;
    const float* tab = kLofiWaves[z > 9 ? 9 : z];
    int sh = (z == 11) ? 6 : 1;
    if (noise && lfsr_ == 0) lfsr_ = 1;

    float buf[kMaxBlockSize];
    float ph = ph_, lev = lev_;
    int idx = idx_;
    uint16_t lfsr = lfsr_;
    for (size_t n = 0; n < size; ++n) {
      ph += inc;
      if (ph >= 1.0f) ph -= 1.0f;
      int ni = int(ph * 32.0f);
      if (ni > 31) ni = 31;
      while (idx != ni) {
        idx = (idx + 1) & 31;
        if (noise) {
          uint16_t fb = (lfsr ^ (lfsr >> sh)) & 1;
          lfsr = (lfsr >> 1) | (fb << 14);
          lev = (lfsr & 1) ? -1.0f : 1.0f;
        } else {
          float nl = tab[idx];
          if (nl != lev) {
            float dp = ph - float(idx) * (1.0f / 32.0f);
            if (dp < 0.0f) dp += 1.0f;  // the step lies before the phase wrap
            float u = Clamp(dp * inv, 0.0f, 0.9999f);
            bl_.Add(n, u, nl - lev);
            lev = nl;
          }
        }
      }
      buf[n] = lev;
    }
    ph_ = ph; lev_ = lev; idx_ = idx; lfsr_ = lfsr;
    bl_.Finish(buf, size);

    if (c > 0.0f) {
      int hold = 1 + int(c * c * 15.75f);
      int kb = int(c * 12.99f);
      float q = float(32768 >> kb);
      float iq = 1.0f / q;
      for (size_t n = 0; n < size; ++n) {
        if (hc_ <= 0) {
          int v = int(buf[n] * q + 49152.5f) - 49152;
          held_ = float(v) * iq;
          hc_ = hold;
        }
        --hc_;
        buf[n] = held_;
      }
    }
    for (size_t n = 0; n < size; ++n) out_l[n] = out_r[n] = buf[n];
  }

 private:
  float ph_, lev_, held_;
  int idx_, hc_;
  uint16_t lfsr_;
  pack1::BlepBuffer bl_;
};

}  // namespace monsoon

#endif
