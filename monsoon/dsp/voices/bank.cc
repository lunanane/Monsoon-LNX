#include "monsoon/dsp/voices/bank.h"

#include <new>
#include <string.h>

#include "monsoon/dsp/voices/give.h"
#include "monsoon/dsp/voices/moog.h"
#include "monsoon/dsp/voices/plaits_voice.h"
#include "monsoon/dsp/voices/plinky.h"
#include "monsoon/dsp/voices/unison.h"

namespace monsoon {

template<size_t a, size_t b> struct Max { static const size_t value = a > b ? a : b; };

static const size_t kArenaSize =
    Max<sizeof(PlaitsVoice),
    Max<sizeof(PlinkyVoice),
    Max<sizeof(MoogVoice),
    Max<sizeof(UnisonVoice), sizeof(Give)>::value>::value>::value>::value;

// The one voice that exists. (The startup code of this firmware does not run
// C++ static constructors; the placement new below sets the vtable pointer.)
static uint8_t arena[kArenaSize] __attribute__((aligned(8)));

static const char* const kMonsoonNames[kFirstPlaitsVoice] = {
  "plinky", "moog", "unison", "give",
};

static const float* const kMonsoonDefaults[kFirstPlaitsVoice] = {
  kPlinkyDefaults, kMoogDefaults, kUnisonDefaults, kGiveDefaults,
};

void InitVoiceBank() {
  SelectVoice(0);
}

Voice* SelectVoice(uint8_t index) {
  if (index >= kNumVoices) index = 0;
  // Zeroed first, as a static instance was: a voice whose Init leaves a member
  // alone finds 0 there, not the previous voice's state.
  memset(arena, 0, sizeof(arena));
  Voice* v;
  switch (index) {
    case VOICE_PLINKY: v = new (arena) PlinkyVoice(); break;
    case VOICE_MOOG: v = new (arena) MoogVoice(); break;
    case VOICE_UNISON: v = new (arena) UnisonVoice(); break;
    case VOICE_GIVE: v = new (arena) Give(); break;
    default: v = new (arena) PlaitsVoice(index - kFirstPlaitsVoice); break;
  }
  v->Init();
  return v;
}

const float* GetVoiceDefaults(uint8_t index) {
  if (index >= kNumVoices) index = 0;
  return index < kFirstPlaitsVoice ? kMonsoonDefaults[index]
                                   : kPlaitsDefaults[index - kFirstPlaitsVoice];
}

// Where each of the five controls goes: TIMBRE, COLOR, an extra (0..6) or
// nowhere. SPREAD_OCT (UNISON's fader): TIMBRE follows the whole control and
// the octave saws (x6) fade in over its top half.
enum { SPREAD_OCT = -4, NONE = -3, TIMBRE = -2, COLOR = -1 };

static const int8_t kMonsoonMap[kFirstPlaitsVoice][kNumVoiceControls] = {
  // DENSITY fader, FREEZE + WET, FREEZE + STER, FREEZE + FBK, FREEZE + RVB
  { TIMBRE, COLOR, 0, 3, NONE },       // PLINKY: shape, detune -> interval, interval, width
  { TIMBRE, COLOR, 6, 0, 1 },          // MOOG: shape, detune -> sync, square sub, osc 2 coarse, osc mix
  { SPREAD_OCT, 5, 0, 1, COLOR },      // UNISON: spread + octave saws, square sub, saw count, spread curve, width
  { TIMBRE, COLOR, 5, 1, NONE },       // GIVE: FM, wave, subs, FM envelope
};
// Plaits: HARMONICS, TIMBRE, MORPH, OUT <-> AUX.
static const int8_t kPlaitsMap[kNumVoiceControls] = { 0, TIMBRE, COLOR, 5, NONE };

static const int8_t* VoiceMap(uint8_t index) {
  return index < kFirstPlaitsVoice ? kMonsoonMap[index] : kPlaitsMap;
}

void GetVoiceControlDefaults(uint8_t index, float* controls) {
  if (index >= kNumVoices) index = 0;
  const int8_t* map = VoiceMap(index);
  const float* x = GetVoiceDefaults(index);
  for (int i = 0; i < kNumVoiceControls; ++i) {
    controls[i] = map[i] >= 0 ? x[map[i]] : 0.5f;
  }
}

void MapVoiceControls(uint8_t index, const float* controls,
                      float* timbre, float* color, float* extras) {
  if (index >= kNumVoices) index = 0;
  const int8_t* map = VoiceMap(index);
  const float* x = GetVoiceDefaults(index);
  for (int i = 0; i < kNumVoiceExtras; ++i) extras[i] = x[i];
  *timbre = 0.5f;
  *color = 0.5f;
  for (int i = 0; i < kNumVoiceControls; ++i) {
    switch (map[i]) {
      case NONE: break;
      case TIMBRE: *timbre = controls[i]; break;
      case SPREAD_OCT:
        *timbre = controls[i];
        extras[6] = controls[i] > 0.5f ? (controls[i] - 0.5f) * 2.0f : 0.0f;
        break;
      case COLOR: *color = controls[i]; break;
      default: extras[map[i]] = controls[i]; break;
    }
  }
}

const char* GetVoiceName(uint8_t index) {
  if (index >= kNumVoices) index = 0;
  return index < kFirstPlaitsVoice ? kMonsoonNames[index]
                                   : kPlaitsNames[index - kFirstPlaitsVoice];
}

}  // namespace monsoon
