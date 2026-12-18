// Monsoon-LNX: the voices, in the order of voice selection (docs/DESIGN.md 4).
#ifndef MONSOON_DSP_VOICES_BANK_H_
#define MONSOON_DSP_VOICES_BANK_H_

#include "monsoon/dsp/voice.h"

namespace monsoon {

enum VoiceId {
  VOICE_PLINKY,
  VOICE_MOOG,
  VOICE_ACID,
  VOICE_UNISON,
  VOICE_TRIO,
  VOICE_PHASE,
  VOICE_SUPERSAW,
  VOICE_STRINGS,
  VOICE_GIVE,
  VOICE_LOFI,
  kNumVoices
};

void InitVoiceBank();
Voice* GetVoice(uint8_t index);

}  // namespace monsoon

#endif
