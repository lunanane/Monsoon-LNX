// LOFI: chip voice. Pulse 12.5 / 25 / 50 / 75 %, 4-bit triangle, 4-bit saw, four 32 x 4 bit wave-RAM
// tables (sine, organ, bass, voice) and the 15-bit LFSR noise (long and short/metallic). Every staircase
// is minBLEP band-limited (the noise is not, as in the original). Pitch sweep, vibrato, octave, a chip
// arpeggio of the playing note, duty modulation of the pulse waves. Mono (same signal on both outputs).
// Port of port/synth_pack1 LOFI (float).
//
// | control | name       | range                                                          | default |
// |---------|------------|----------------------------------------------------------------|---------|
// | TIMBRE  | WAVE       | 12 steps: pulse 12.5, 25, 50, 75, tri, saw, W sine, W organ, W bass, W voice, noise long, noise short | - |
// | COLOR   | CRUSH      | 0 = clean .. 1: sample hold 1..16 samples (quadratic) and 15 down to 3 bits together | - |
// | x0 TUNE | SWEEP      | 0.5 = off; below falls, above rises (rate b|b| x 160 st/s, b = -1..1), +-48 st, restarts on each trigger | 0.5 |
// | x1 POS  | VIBRATO    | depth 0..+-1 st (sine; restarts on each trigger)                | 0       |
// | x2 DENS | LFO RATE   | 0.5..20 Hz (log; 0.65 = 5.5 Hz), vibrato and duty LFO           | 0.65    |
// | x3 SIZE | OCTAVE     | -2..+2 octaves, 5 steps (0.5 = 0)                               | 0.5     |
// | x4 TEXT | ARP        | 12 steps: off, oct, 5th, maj, min, sus4, maj7, min7, dom7, dim, maj+oct, min+oct (up, from the root; restarts on each trigger) | 0 (off) |
// | x5 FBK  | ARP RATE   | 4..50 Hz (log; 0.5 = 14 Hz), one note per step                  | 0.5     |
// | x6 RVB  | DUTY LFO   | pulse waves only: the LFO moves the duty by up to +-12 / 32 (1/32 steps, kept within 1..31 / 32) | 0 |
//
// The noise is clocked 32 x the note pitch (so it tracks pitch like the original); its note is
// limited to MIDI 90, tonal waves to 108 (after sweep, vibrato, octave and arp).
// Kept: waves, LFSR modes, minBLEP on the steps, bit + rate crush, sweep (the original's law, per
// 32-sample block), vibrato, octave, plus an arpeggio and duty LFO the original did not have. Wave tables
// are normalised to a peak of 1.0 each (the original left narrow pulses louder); a modulated pulse is
// DC-free and peak-normalised at every duty.
// Dropped: stepped envelope, amp envelope, VCA (engine).
// CPU: ~55 cycles / sample, +20-tap BLEP (x~40 cycles) per step: 32 steps per cycle, so a note at
// 440 Hz has ~15 000 steps a second = 0.3 BLEP per sample ~ 70 cycles / sample avg, up to ~250 for
// high notes (3 steps a sample, clamped: unchanged, the clamp applies after all pitch offsets);
// + ~2 cycles / sample for the per-block pitch and duty work. RAM ~0.3 KB.
#ifndef MONSOON_DSP_VOICES_LOFI_H_
#define MONSOON_DSP_VOICES_LOFI_H_

#include "monsoon/dsp/voices/pack1_common.h"

namespace monsoon {

// x0..x6 defaults (see the table above): the stock sound.
static const float kLofiDefaults[kNumVoiceExtras] = {0.5f, 0.0f, 0.65f, 0.5f, 0.0f, 0.5f, 0.0f};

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
    sweep_ = 0.0f;
    arp_ph_ = 0.0f;
    arp_step_ = 0;
    lfo_.Init(0.0f);
    bl_.Clear();
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    using namespace pack1;
    // 12 chords for the arpeggio (semitones above the root; first entry = length)
    static const int8_t kArp[12][5] = {
      {1, 0}, {2, 0, 12}, {2, 0, 7}, {3, 0, 4, 7}, {3, 0, 3, 7}, {3, 0, 5, 7},
      {4, 0, 4, 7, 11}, {4, 0, 3, 7, 10}, {4, 0, 4, 7, 10}, {3, 0, 3, 6}, {4, 0, 4, 7, 12}, {4, 0, 3, 7, 12}};
    int z = int(Clamp(p.timbre, 0.0f, 0.9999f) * 12.0f);
    bool noise = z >= 10;
    float c = Clamp(p.color, 0.0f, 1.0f);

    // ---- pitch: sweep, vibrato, octave, arpeggio (per block)
    if (p.trigger) {
      sweep_ = 0.0f;
      lfo_.Init(0.0f);
      arp_ph_ = 0.0f;
      arp_step_ = 0;
    }
    float lfo = lfo_.Next(mods::RateHz(p.x[2], 0.5f, 20.0f), size);
    int chord = int(Clamp(p.x[4], 0.0f, 0.9999f) * 12.0f);
    int len = kArp[chord][0];
    if (arp_step_ >= len) arp_step_ = 0;
    float off = sweep_ + mods::Clamp01(p.x[1]) * lfo + 12.0f * mods::Semitones(p.x[3], 2.0f) +
                float(kArp[chord][1 + arp_step_]);
    float b = mods::Bipolar(p.x[0]);
    sweep_ = Clamp(sweep_ + b * (b < 0.0f ? -b : b) * 0.1063f * (float(size) * (1.0f / 32.0f)), -48.0f, 48.0f);
    arp_ph_ += mods::RateHz(p.x[5], 4.0f, 50.0f) * float(size) * kInvSampleRate;
    if (arp_ph_ >= 1.0f) {
      arp_ph_ -= float(int(arp_ph_));
      if (++arp_step_ >= len) arp_step_ = 0;
    }

    float note = Clamp(p.note + off, 0.0f, noise ? 90.0f : 108.0f);
    float inc = NoteToInc(note, 0.5f);
    float inv = 1.0f / inc;
    const float* tab = kLofiWaves[z > 9 ? 9 : z];
    int sh = (z == 11) ? 6 : 1;
    if (noise && lfsr_ == 0) lfsr_ = 1;

    // ---- DUTY LFO: a DC-free, peak-normalised pulse of d / 32 (pulse waves only)
    float duty_tab[32];
    float dd = mods::Clamp01(p.x[6]);
    if (z < 4 && dd > 0.0f) {
      static const int kBase[4] = {4, 8, 16, 24};
      float fd = float(kBase[z]) + dd * lfo * 12.0f;
      int d = int(fd + (fd < 0.0f ? -0.5f : 0.5f));
      if (d < 1) d = 1;
      if (d > 31) d = 31;
      float m = 1.0f / float(32 - d > d ? 32 - d : d);
      float hi = float(32 - d) * m, lo = -float(d) * m;
      for (int i = 0; i < 32; ++i) duty_tab[i] = i < d ? hi : lo;
      tab = duty_tab;
    }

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
  float ph_, lev_, held_, sweep_, arp_ph_;
  int idx_, hc_, arp_step_;
  mods::Lfo lfo_;
  uint16_t lfsr_;
  pack1::BlepBuffer bl_;
};

}  // namespace monsoon

#endif
