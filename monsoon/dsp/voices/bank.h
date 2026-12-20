// Monsoon-LNX: the voices, in the order of voice selection (docs/DESIGN.md 4).
//
// Only the selected voice exists: SelectVoice() builds it (placement new +
// Init) in one shared arena, so the voices share their RAM (the largest is a
// Plaits voice, about 17 KB with its engine buffer). The 4 Monsoon voices
// come first, then 22 Plaits engines (plaits_voice.h).
//
// Each voice is played with up to five controls: parameter 1 on the DENSITY
// fader, 2..5 on WET, STER, FBK and RVB with FREEZE held.
// MapVoiceControls() turns them into the voice's own TIMBRE, COLOR and
// extras; whatever is not mapped stays at the voice's stock setting.
#ifndef MONSOON_DSP_VOICES_BANK_H_
#define MONSOON_DSP_VOICES_BANK_H_

#include "monsoon/dsp/voice.h"

namespace monsoon {

enum VoiceId {
  VOICE_PLINKY,
  VOICE_MOOG,
  VOICE_UNISON,
  VOICE_GIVE,
  // Plaits 1.2 (Emilie Gillet, MIT): the six engine2 models, then the 16 classic ones.
  VOICE_PLAITS_VA_VCF,
  VOICE_PLAITS_PHASE_DISTORTION,
  VOICE_PLAITS_SIX_OP,
  VOICE_PLAITS_WAVE_TERRAIN,
  VOICE_PLAITS_STRING_MACHINE,
  VOICE_PLAITS_CHIPTUNE,
  VOICE_PLAITS_VIRTUAL_ANALOG,
  VOICE_PLAITS_WAVESHAPING,
  VOICE_PLAITS_FM,
  VOICE_PLAITS_GRAIN,
  VOICE_PLAITS_ADDITIVE,
  VOICE_PLAITS_WAVETABLE,
  VOICE_PLAITS_CHORDS,
  VOICE_PLAITS_SPEECH,
  VOICE_PLAITS_SWARM,
  VOICE_PLAITS_NOISE,
  VOICE_PLAITS_PARTICLE,
  VOICE_PLAITS_STRING,
  VOICE_PLAITS_MODAL,
  VOICE_PLAITS_BASS_DRUM,
  VOICE_PLAITS_SNARE_DRUM,
  VOICE_PLAITS_HI_HAT,
  kNumVoices
};

const int kFirstPlaitsVoice = VOICE_PLAITS_VA_VCF;

void InitVoiceBank();

// Builds voice `index` in the shared arena (the previous voice is gone: nothing
// may keep a pointer to it) and Inits it. Out-of-range indices give voice 0.
Voice* SelectVoice(uint8_t index);

// kNumVoiceExtras values: the stock x0..x6 of the voice.
const float* GetVoiceDefaults(uint8_t index);

const int kNumVoiceControls = 5;

// The four control values (0..1) of a freshly selected voice.
void GetVoiceControlDefaults(uint8_t index, float* controls);

// controls[4] -> the voice's TIMBRE, COLOR and kNumVoiceExtras extras.
void MapVoiceControls(uint8_t index, const float* controls,
                      float* timbre, float* color, float* extras);

// Short lower-case name, for tests and docs.
const char* GetVoiceName(uint8_t index);

}  // namespace monsoon

#endif
