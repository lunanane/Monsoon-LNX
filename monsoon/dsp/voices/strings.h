// Monsoon-LNX voice: STRINGS (string machine). Port of synth_pack2 STRINGS.
//
// Sound source only: four band-limited saws (16', 8', 8' detuned +7 ct, 4' -4 ct),
// high shelf (above 3 kHz), 2-pole brightness low-pass (key tracked, opens with
// timbre) and the 3-tap BBD-style ensemble (0.6 Hz + 6 Hz LFOs, taps 120 deg apart),
// plus the original's delayed vibrato and BOW swell. No amp envelope / VCA / main
// filter (engine does those; the original BOW's slow 120 ms attack is the engine's
// ATTACK: set it to taste).
//
// | control | name           | range                                         | default |
// |---------|----------------|-----------------------------------------------|---------|
// | TIMBRE  | REGISTER       | 0 = 8' (+ some 16') dark cello, 0.5 = 8' + 4', 1 = bright 4' violins | - |
// | COLOR   | ENSEMBLE depth | 0 = dry solo saws (mono) .. 1 = full wide chorus | -   |
// | x0 TUNE | OCTAVE (16')   | 16' level x0 .. x2 of the stock amount (it fades with REGISTER); level held when raised | 0.5 |
// | x1 POS  | BRIGHT         | low-pass offset -24 .. +24 semitones (dead zone at the centre) | 0.5 |
// | x2 DENS | VIBRATO depth  | 0 .. +-50 cents; starts 250 ms after a trigger, fades in over 340 ms | 0 |
// | x3 SIZE | VIBRATO rate   | 1 .. 12 Hz, logarithmic (0.686 = 5.5 Hz)      | 0.686   |
// | x4 TEXT | BOW            | swell on every trigger: starts flat and dark and settles. 0.5 = the original BOW (20 cents flat, 17 semitones darker, 60 ms); 1 = 40 cents, 34 st, 90 ms | 0 |
// | x5 FBK  | SHELF          | high shelf above 3 kHz: 0 = flat, 0.6 = +4 dB, 1 = +6 dB | 0.6 |
// | x6 RVB  | ENSEMBLE RATE  | both chorus LFOs x0.35 .. x2.8 (0.5 = 0.6 Hz / 6 Hz) | 0.5 |
//
// Stereo (taps are mixed differently into L and R).
// RAM: 256-float delay line (1024 B) + ~150 B state.
// Cost ~190 cycles/stereo sample (estimate); the extras are per block only (~+12 cycles/sample at 12-frame blocks).
#ifndef MONSOON_DSP_VOICES_STRINGS_H_
#define MONSOON_DSP_VOICES_STRINGS_H_

#include "monsoon/dsp/voice.h"
#include "monsoon/dsp/voices/voice_mods.h"

namespace monsoon {

// Stock sound of the voice (see the table above): x[0..6].
static const float kStringsDefaults[kNumVoiceExtras] = { 0.5f, 0.5f, 0.0f, 0.686f, 0.0f, 0.6f, 0.5f };

class Strings : public Voice {
 public:
  Strings() { Init(); }
  ~Strings() { }

  virtual void Init() {
    for (int i = 0; i < kDelay; ++i) buf_[i] = 0.0f;
    w_ = 0;
    uint32_t s = 0x1234567u;
    for (int i = 0; i < 4; ++i) {
      s = s * 1664525u + 1013904223u;
      ph_[i] = (float)(s >> 8) * (1.0f / 16777216.0f);
    }
    lfo_slow_ = 0.0f; lfo_fast_ = 0.3f;
    lp1_ = lp2_ = sh_ = 0.0f;
    t_ = c_ = 0.0f; first_ = true;
    for (int k = 0; k < 3; ++k) dprev_[k] = 104.0f;
    for (int k = 0; k < kNumVoiceExtras; ++k) xs_[k] = kStringsDefaults[k];
    vib_.Init(0.0f);
    since_trig_ = kVibStart + kVibFade;  // a drone that was never triggered has its vibrato
    bow_ = 0.0f;
  }

  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) {
    float tt = p.timbre < 0.f ? 0.f : (p.timbre > 1.f ? 1.f : p.timbre);
    float cc = p.color < 0.f ? 0.f : (p.color > 1.f ? 1.f : p.color);
    if (first_) {
      t_ = tt; c_ = cc;
      for (int k = 0; k < kNumVoiceExtras; ++k) xs_[k] = mods::Clamp01(p.x[k]);
      first_ = false;
    }
    t_ += 0.25f * (tt - t_);
    c_ += 0.0625f * (cc - c_);
    for (int k = 0; k < kNumVoiceExtras; ++k) xs_[k] += 0.0625f * (mods::Clamp01(p.x[k]) - xs_[k]);
    const float x_oct = xs_[0], x_bright = xs_[1], x_vib = xs_[2], x_vrate = xs_[3];
    const float x_bow = xs_[4], x_shelf = xs_[5], x_erate = xs_[6];

    // Trigger: restart the vibrato delay and the BOW swell.
    if (p.trigger) { since_trig_ = 0; bow_ = 1.0f; }
    float bow = bow_ * x_bow;            // 0..1; 0.5 = the original law
    {
      const float tau = 2880.0f * (0.5f + x_bow);  // samples: 60 ms at 0.5
      bow_ *= 1.0f / (1.0f + (float)size / tau);
    }

    // Vibrato (per block): delayed, then faded in. Depth 0 .. 0.5 semitone.
    float vib_lfo = vib_.Next(mods::RateHz(x_vrate, 1.0f, 12.0f), size);
    float vg = (float)(since_trig_ - kVibStart) * (1.0f / (float)kVibFade);
    vg = vg < 0.0f ? 0.0f : (vg > 1.0f ? 1.0f : vg);
    if (since_trig_ < kVibStart + kVibFade) since_trig_ += (int32_t)size;
    float pitch_mod = 0.5f * x_vib * vg * vib_lfo - 0.4f * bow;

    // Registers (piecewise linear).
    float g8, g4;
    if (t_ < 0.5f) { g8 = 0.30f - 0.24f * t_; g4 = 0.36f * t_; }
    else { float u = t_ - 0.5f; g8 = 0.18f - 0.24f * u; g4 = 0.18f + 0.14f * u; }
    float g8a = g8 * 0.6f, g8b = g8 * 0.4f * (c_ > 0.5f ? 1.0f : 0.4f + 1.2f * c_);
    float g16s = 0.14f * (1.0f - t_) + 0.04f;
    float oct = 2.0f * x_oct;            // 1 at the default
    float g16 = g16s * oct;
    float gain[4] = { g16, g8a, g8b, g4 };
    if (oct > 1.0f) {
      // more 16': hold the sum of the gains (peak level) where it was at the stock amount
      float base = g16s + g8a + g8b + g4;
      float norm = base / (base + g16s * (oct - 1.0f) * 0.7f);
      for (int i = 0; i < 4; ++i) gain[i] *= norm;
    }

    float f0 = NoteToFrequency(p.note + pitch_mod);
    float inc[4];
    const float kSr = 1.0f / kSampleRate;
    inc[0] = 0.5f * 1.001735f * f0 * kSr;   // 16' +3 ct
    inc[1] = f0 * kSr;                       // 8'
    inc[2] = 1.004055f * f0 * kSr;           // 8' +7 ct
    inc[3] = 2.0f * 0.997692f * f0 * kSr;    // 4' -4 ct
    float inv[4];
    for (int i = 0; i < 4; ++i) { if (inc[i] > 0.45f) inc[i] = 0.45f; inv[i] = 1.0f / inc[i]; }

    // Brightness low-pass: key tracked, opens with register, BRIGHT offset, BOW darkening.
    float bright = 24.0f * mods::Bipolar(x_bright) - 34.0f * bow;
    float fc = 2500.0f * stmlib::SemitonesToRatio(0.25f * (p.note - 60.0f) + 12.0f * t_ + bright);
    if (fc > 16000.0f) fc = 16000.0f;
    float x = 6.2831853f * fc * kSr;
    float a = x / (1.0f + x);

    // Ensemble delays (samples), ramped across the block.
    float dnew[3];
    float depth = c_;
    for (int k = 0; k < 3; ++k) {
      float off = (float)k * (1.0f / 3.0f);
      dnew[k] = 104.0f + depth * (88.0f * PSin(lfo_slow_ + off) + 8.0f * PSin(lfo_fast_ + off));
    }
    float erate = stmlib::SemitonesToRatio((x_erate - 0.5f) * 36.0f);   // 1 at the default
    lfo_slow_ += 0.6f * 32.0f * kSr * (float)size * (1.0f / 32.0f) * erate;
    lfo_fast_ += 6.0f * 32.0f * kSr * (float)size * (1.0f / 32.0f) * erate;
    lfo_slow_ -= (float)(int)lfo_slow_; lfo_fast_ -= (float)(int)lfo_fast_;
    float dstep[3], d[3];
    float rs = 1.0f / (float)size;
    for (int k = 0; k < 3; ++k) { d[k] = dprev_[k]; dstep[k] = (dnew[k] - d[k]) * rs; dprev_[k] = dnew[k]; }

    float comp = 1.0f + 0.45f * depth;
    // shelf: 0.6 = +4 dB; above 0.6 the level is trimmed a little (the boost is all treble)
    const float shelf = x_shelf;
    if (shelf > 0.6f) comp *= 1.0f / (1.0f + 0.3f * (shelf - 0.6f));
    // L/R tap mix: centre tap shared, outer taps opposite.
    const float lm0 = 0.60f, lm1 = 0.30f, lm2 = 0.10f;

    for (size_t n = 0; n < size; ++n) {
      float s = 0.0f;
      for (int i = 0; i < 4; ++i) {
        float ph = ph_[i] + inc[i];
        if (ph >= 1.0f) ph -= 1.0f;
        ph_[i] = ph;
        float v = 2.0f * ph - 1.0f;
        if (ph < inc[i]) { float u = ph * inv[i]; v -= 2.0f * u - u * u - 1.0f; }
        else if (ph > 1.0f - inc[i]) { float u = (ph - 1.0f) * inv[i]; v -= u * u + 2.0f * u + 1.0f; }
        s += gain[i] * v;
      }
      // high shelf
      sh_ += 0.3198f * (s - sh_);
      s += shelf * (s - sh_);
      // 2-pole low-pass
      lp1_ += a * (s - lp1_);
      lp2_ += a * (lp1_ - lp2_);
      buf_[w_] = lp2_;
      float tap[3];
      for (int k = 0; k < 3; ++k) {
        d[k] += dstep[k];
        float rp = (float)(w_ + kDelay) - d[k];
        int i = (int)rp;
        float fr = rp - (float)i;
        float b0 = buf_[i & (kDelay - 1)], b1 = buf_[(i + 1) & (kDelay - 1)];
        tap[k] = b0 + (b1 - b0) * fr;
      }
      w_ = (w_ + 1) & (kDelay - 1);
      float l = (lm0 * tap[0] + lm1 * tap[1] + lm2 * tap[2]) * comp;
      float r = (lm2 * tap[0] + lm1 * tap[1] + lm0 * tap[2]) * comp;
      out_l[n] = SoftClip(l * kLevel);
      out_r[n] = SoftClip(r * kLevel);
    }
  }

 private:
  static const int kDelay = 256;
  static const int32_t kVibStart = 12000;   // 250 ms
  static const int32_t kVibFade = 16384;    // 340 ms
  static constexpr float kLevel = 1.35f;
  static inline float SoftClip(float u) {
    if (u > 1.0f) u = 1.0f; else if (u < -1.0f) u = -1.0f;
    return 1.5f * u - 0.5f * u * u * u;
  }
  // phase 0..inf (wrapped here) -> parabolic sine.
  static inline float PSin(float ph) {
    ph -= (float)(int)ph;
    float u = ph < 0.5f ? ph : ph - 1.0f;
    float au = u < 0.0f ? -u : u;
    float y = 8.0f * u * (1.0f - 2.0f * au);
    float ay = y < 0.0f ? -y : y;
    return y + 0.225f * (y * ay - y);
  }

  float buf_[kDelay];
  int w_;
  float ph_[4];
  float lfo_slow_, lfo_fast_;
  float lp1_, lp2_, sh_;
  float t_, c_;
  float dprev_[3];
  float xs_[kNumVoiceExtras];
  mods::Lfo vib_;
  int32_t since_trig_;
  float bow_;
  bool first_;
};

}  // namespace monsoon
#endif
