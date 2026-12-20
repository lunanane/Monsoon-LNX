// Monsoon-LNX: the sound parameters (a preset is one Patch).
//
// Every continuous parameter is a float 0..1 in Patch::p[]; the engine maps it
// to its unit. Discrete parameters (voice, envelope, AMOD) are
// separate bytes or quantized from their float.

#ifndef MONSOON_PATCH_H_
#define MONSOON_PATCH_H_

#include <stdint.h>

namespace monsoon {

enum ParamId {
  // PLAY layer
  P_CUTOFF,          // TUNE
  P_RESONANCE,       // FREEZE + TUNE
  P_ENVELOPE,        // fader POSITION: FINE of MicroBraids-LNX (MRPH morph / shape time T)
  P_VOICE_1,         // fader DENSITY: the voice's first parameter
  P_CLOUD_SEND,      // fader SIZE: into the granular cloud
  P_CLOUD_MOOD,      // fader TEXTURE: the cloud's whole character
  P_SUB,             // WET
  P_NOISE,           // STER
  P_GLIDE,           // FBK
  P_ENV_DEPTH,       // RVB: envelope -> cutoff, 0..+8 octaves (MicroBraids-LNX FLT)
  // FREEZE layer: resonance (TUNE) and the voice's parameters 2..5
  P_VOICE_2,         // WET
  P_VOICE_3,         // STER
  P_VOICE_4,         // FBK
  P_VOICE_5,         // RVB
  // DISP layer: settings
  P_JITTER,          // TUNE: JITR, per-strike jitter (MicroBraids-LNX)
  P_ASYM,            // WET: AMOD amount (0 = plain envelope)
  P_DRIVE_WIDTH,     // STER: drive into the filter and stereo width together
  P_REVERB_HP,       // SIZE: the cloud reverb's high-pass, off .. 50 Hz .. 800 Hz
  // No control: FREEZE held + SAVE taps step it
  P_AMOD,            // AMOD mode (9 zones)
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
const uint8_t kNumEnvelopes = 16;  // 0 = MRPH (the FINE morph), 1..15 = the shapes PNCH..GLTC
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
    0.6f, 0.2f, 0.25f, 0.5f, 0.3f, 0.43f, 0.0f, 0.0f, 0.0f, 0.25f,
    0.5f, 0.5f, 0.5f, 0.5f,  // replaced by voice 0's defaults
    0.0f, 0.0f, 0.0f, 0.0f,
    0.0f,
  };
  for (int i = 0; i < P_LAST; ++i) patch->p[i] = kDefaults[i];
  patch->voice = 0;
  patch->envelope = 0;
  patch->flags = 0;
  patch->padding = 0;
}

}  // namespace monsoon

#endif  // MONSOON_PATCH_H_
