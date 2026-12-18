// Monsoon-LNX: the sound parameters (a preset is one Patch).
//
// Every continuous parameter is a float 0..1 in Patch::p[]; the engine maps it
// to its unit. Discrete parameters (voice, envelope, AMOD, filter type) are
// separate bytes or quantized from their float.

#ifndef MONSOON_PATCH_H_
#define MONSOON_PATCH_H_

#include <stdint.h>

namespace monsoon {

enum ParamId {
  // PLAY layer (the panel as printed, see docs/DESIGN.md 3.1)
  P_CUTOFF,          // TUNE
  P_RESONANCE,       // IN LEVEL (modded) / FREEZE + TUNE
  P_ATTACK,          // fader POSITION
  P_DECAY,           // fader DENSITY
  P_DELAY_SEND,      // fader SIZE
  P_REVERB_SEND,     // fader TEXTURE
  P_SUB,             // WET
  P_NOISE,           // STER
  P_GLIDE,           // FBK
  P_ENV_DEPTH,       // RVB, bipolar around 0.5
  // DISP layer
  P_AMOD,            // TUNE: AMOD mode (9 zones)
  P_ATTACK_CURVE,    // POSITION: -64..+64 around 0.5
  P_DECAY_CURVE,     // DENSITY
  P_PUNCH,           // SIZE
  P_ASYM,            // TEXTURE: AMOD amount
  P_TIMBRE,          // WET
  P_COLOR,           // STER
  P_WIDTH,           // FBK: stereo width, 0.5 = as the voice is
  P_DRIVE,           // RVB
  // FREEZE layer
  P_TRANSPOSE,       // TUNE: -24..+24 semitones around 0.5
  P_DELAY_TIME,      // POSITION
  P_DELAY_FEEDBACK,  // DENSITY
  P_REVERB_SIZE,     // SIZE
  P_REVERB_TONE,     // TEXTURE: low cut (left) .. dark (right), 0.5 neutral
  P_FILTER_TYPE,     // WET: LP24 / LP12 / BP / HP / LPG
  P_VCA_DEPTH,       // STER: 0 = drone, 1 = fully enveloped
  P_INPUT_LEVEL,     // FBK
  P_INPUT_ROUTE,     // RVB: 0 = into the filter (enveloped) .. 1 = after the VCA
  P_LAST
};

enum FilterType {
  FILTER_LP24,
  FILTER_LP12,
  FILTER_BP,
  FILTER_HP,
  FILTER_LPG,
  FILTER_LAST
};

const uint8_t kNumAmodModes = 9;   // braids::AsymMode
const uint8_t kNumEnvelopes = 16;  // 0 = AD (two faders), 1..15 = braids shapes PNCH..GLTC
const uint8_t kNumPresets = 16;

struct Patch {
  float p[P_LAST];
  uint8_t voice;
  uint8_t envelope;
  uint8_t flags;    // bit 0: preset slot in use
  uint8_t padding;
};

inline uint8_t QuantizeParam(float v, uint8_t n) {
  int32_t i = static_cast<int32_t>(v * n);
  return i < 0 ? 0 : (i >= n ? n - 1 : i);
}

inline void InitPatch(Patch* patch) {
  static const float kDefaults[P_LAST] = {
    0.6f, 0.2f, 0.05f, 0.4f, 0.2f, 0.25f, 0.0f, 0.0f, 0.0f, 0.65f,
    0.0f, 0.5f, 0.75f, 0.0f, 0.0f, 0.5f, 0.5f, 0.5f, 0.0f,
    0.5f, 0.45f, 0.35f, 0.5f, 0.5f, 0.0f, 1.0f, 0.5f, 0.0f,
  };
  for (int i = 0; i < P_LAST; ++i) patch->p[i] = kDefaults[i];
  patch->voice = 0;
  patch->envelope = 0;
  patch->flags = 0;
  patch->padding = 0;
}

}  // namespace monsoon

#endif  // MONSOON_PATCH_H_
