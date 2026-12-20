// Monsoon-LNX: the NOISE source (STER knob).
//
// The first half of the knob fades white noise in; the second half keeps the
// level and crossfades through the colours:
//
//   0 .. 0.5     WHITE, silent -> full (squared taper)
//   0.5          WHITE    flat, every frequency equally loud
//   0.625        PINK     -3 dB / octave: rain, wind, the "natural" noise
//   0.75         BROWN    -6 dB / octave: rumble, surf, distant thunder
//   0.875        DUST     sparse random crackles (vinyl, embers)
//   1.0          TONAL    noise band-passed at the played note: a breathy,
//                         pitched whistle that follows V/OCT and glide
//
// Neighbouring colours crossfade with equal power, and every colour is
// trimmed to the same loudness, so the sweep keeps its level. L and R are two
// independent generators: clean, wide stereo noise (the old one was one mono
// stream through a low-pass, which the soft clip and limiter made harsh).
// Cost: about 25 cycles per sample and channel for the two active colours.

#ifndef MONSOON_DSP_NOISE_H_
#define MONSOON_DSP_NOISE_H_

#include <stddef.h>
#include <stdint.h>

#include "monsoon/dsp/voice.h"

namespace monsoon {

enum NoiseColour {
  NOISE_WHITE,
  NOISE_PINK,
  NOISE_BROWN,
  NOISE_DUST,
  NOISE_TONAL,
  kNumNoiseColours
};

class NoiseSource {
 public:
  void Init() {
    for (int c = 0; c < 2; ++c) {
      Channel& ch = ch_[c];
      ch.rng = c ? 0x9E3779B9u : 0x12345678u;
      for (int i = 0; i < 7; ++i) ch.pink[i] = 0.0f;
      ch.brown = 0.0f;
      ch.dust = ch.dust_lp = 0.0f;
      ch.lp = ch.bp = 0.0f;
    }
    level_ = 0.0f;
    w_[0] = 1.0f;
    w_[1] = 0.0f;
    colour_ = 0;
  }

  // Adds the noise to l / r. amount: the NOISE knob 0..1; note: the played
  // note (for TONAL).
  void Render(float amount, float note, float* l, float* r, size_t size) {
    float level, pos;
    if (amount < 0.5f) {
      float a = amount * 2.0f;
      level = a * a;
      pos = 0.0f;
    } else {
      level = 1.0f;
      pos = (amount - 0.5f) * 2.0f * (kNumNoiseColours - 1);
    }
    int a = static_cast<int>(pos);
    if (a > kNumNoiseColours - 2) a = kNumNoiseColours - 2;
    float t = pos - a;
    if (t > 1.0f) t = 1.0f;
    // Equal power: the colours are uncorrelated.
    float wa = Cos90(t), wb = Cos90(1.0f - t);
    if (level_ <= 0.0f && level <= 0.0f) {
      colour_ = a; w_[0] = wa; w_[1] = wb;
      return;
    }
    // A new pair of colours: the weights restart from the new pair, which is
    // continuous at the boundary (there one of the two weights is 0 or 1).
    if (a != colour_) {
      if (a == colour_ + 1) { w_[0] = w_[1]; w_[1] = 0.0f; }
      else if (a == colour_ - 1) { w_[1] = w_[0]; w_[0] = 0.0f; }
      else { w_[0] = wa; w_[1] = wb; }
      colour_ = a;
    }
    const float inv = 1.0f / static_cast<float>(size);
    float g0 = level_ * w_[0], g1 = level_ * w_[1];
    float dg0 = (level * wa - g0) * inv, dg1 = (level * wb - g1) * inv;
    level_ = level;
    w_[0] = wa;
    w_[1] = wb;

    // TONAL: band-pass at the note (TPT state variable, Q 10), its gain set
    // so that its loudness matches white.
    float f = NoteToFrequency(note < 12.0f ? 12.0f : (note > 112.0f ? 112.0f : note));
    float wc = 3.14159265f * f * (1.0f / kSampleRate);
    float tg = wc * (1.0f + wc * wc * (0.33333333f + wc * wc * 0.13333333f));  // tan
    const float k = 0.1f;  // 1 / Q
    float h = 1.0f / (1.0f + tg * (tg + k));
    // Power of band-passed white ~ k * tan / (1 + ...) : trim it back.
    float tonal_gain = kTonalTrim * 1.0f / __builtin_sqrtf(k * tg + 1e-6f);

    for (int c = 0; c < 2; ++c) {
      Channel& ch = ch_[c];
      float* out = c ? r : l;
      float ga = g0, gb = g1;
      for (size_t i = 0; i < size; ++i) {
        ga += dg0;
        gb += dg1;
        float w = White(&ch);
        float s = 0.0f;
        if (ga > 1e-5f) s += ga * Colour(colour_, &ch, w, tg, k, h, tonal_gain);
        if (gb > 1e-5f) s += gb * Colour(colour_ + 1, &ch, w, tg, k, h, tonal_gain);
        out[i] += s;
      }
    }
  }

 private:
  struct Channel {
    uint32_t rng;
    float pink[7];
    float brown;
    float dust, dust_lp;
    float lp, bp;  // the TONAL band-pass
  };

  // Trims: white, pink and tonal at RMS 0.2; brown 0.18 (it sounds louder);
  // dust 0.08 (crackles sound louder than their RMS, and peak near 1).
  static constexpr float kWhite = 0.35f;
  static constexpr float kPinkTrim = 0.35f * 0.3227f;
  static constexpr float kBrownTrim = 0.35f * 0.0390f;
  static constexpr float kDustTrim = 0.35f * 0.832f;
  static constexpr float kTonalTrim = 0.35f * 1.0f;

  // cos(t * pi / 2), t 0..1 (equal-power fade), polynomial.
  static inline float Cos90(float t) {
    float x = t * t;
    return 1.0f + x * (-1.2337006f + x * (0.2536695f - x * 0.0208635f));
  }

  static inline float White(Channel* ch) {
    // xorshift32: the top bits of a full-period 32-bit generator, uniform -1..1.
    uint32_t x = ch->rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    ch->rng = x;
    return static_cast<float>(static_cast<int32_t>(x)) * (1.0f / 2147483648.0f);
  }

  static inline float Colour(int colour, Channel* ch, float w, float tg, float k,
                             float h, float tonal_gain) {
    switch (colour) {
      case NOISE_WHITE:
        return w * kWhite;
      case NOISE_PINK: {
        // Paul Kellet's refined pink filter (within 0.05 dB from 9 Hz).
        float* b = ch->pink;
        b[0] = 0.99886f * b[0] + w * 0.0555179f;
        b[1] = 0.99332f * b[1] + w * 0.0750759f;
        b[2] = 0.96900f * b[2] + w * 0.1538520f;
        b[3] = 0.86650f * b[3] + w * 0.3104856f;
        b[4] = 0.55000f * b[4] + w * 0.5329522f;
        b[5] = -0.7616f * b[5] - w * 0.0168980f;
        float p = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362f;
        b[6] = w * 0.115926f;
        return p * kPinkTrim;
      }
      case NOISE_BROWN:
        // Leaky integrator: -6 dB / octave above 8 Hz (no DC drift).
        ch->brown = 0.999f * ch->brown + w;
        return ch->brown * kBrownTrim;
      case NOISE_DUST: {
        // About 180 random crackles a second, each a short decaying impulse
        // of random size and sign, softened by a gentle low-pass.
        uint32_t u = ch->rng;
        if ((u >> 24) < 1u && ((u >> 16) & 0xFFu) < 245u) {
          ch->dust += White(ch) * 6.0f;  // its own draw: size and sign
        }
        ch->dust *= 0.82f;
        ch->dust_lp += 0.45f * (ch->dust - ch->dust_lp);
        return ch->dust_lp * kDustTrim;
      }
      default: {
        // TONAL: one step of the band-pass, normalised to unit peak gain.
        float hp = (w - (k + tg) * ch->bp - ch->lp) * h;
        float v1 = tg * hp;
        float bp = v1 + ch->bp;
        ch->bp = bp + v1;
        float v2 = tg * bp;
        float lp = v2 + ch->lp;
        ch->lp = lp + v2;
        return bp * k * tonal_gain;
      }
    }
  }

  Channel ch_[2];
  float level_;
  float w_[2];
  int colour_;
};

}  // namespace monsoon

#endif  // MONSOON_DSP_NOISE_H_
