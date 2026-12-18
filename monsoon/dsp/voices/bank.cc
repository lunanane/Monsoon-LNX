#include "monsoon/dsp/voices/bank.h"

#include <new>

#include "monsoon/dsp/voices/acid.h"
#include "monsoon/dsp/voices/give.h"
#include "monsoon/dsp/voices/lofi.h"
#include "monsoon/dsp/voices/moog.h"
#include "monsoon/dsp/voices/phase.h"
#include "monsoon/dsp/voices/plinky.h"
#include "monsoon/dsp/voices/strings.h"
#include "monsoon/dsp/voices/supersaw.h"
#include "monsoon/dsp/voices/trio.h"
#include "monsoon/dsp/voices/unison.h"

namespace monsoon {

// One instance of each voice (they are small); only the selected one renders.
static PlinkyVoice v_plinky;
static MoogVoice v_moog;
static AcidVoice v_acid;
static UnisonVoice v_unison;
static TrioVoice v_trio;
static PhaseVoice v_phase;
static SupersawVoice v_supersaw;
static Strings v_strings;
static Give v_give;
static LofiVoice v_lofi;

static Voice* const kVoices[kNumVoices] = {
  &v_plinky, &v_moog, &v_acid, &v_unison, &v_trio, &v_phase, &v_supersaw, &v_strings, &v_give,
  &v_lofi,
};

void InitVoiceBank() {
  // The startup code of this firmware does not run C++ static constructors,
  // so the voices are constructed here (this sets their vtable pointers).
  new (&v_plinky) PlinkyVoice();
  new (&v_moog) MoogVoice();
  new (&v_acid) AcidVoice();
  new (&v_unison) UnisonVoice();
  new (&v_trio) TrioVoice();
  new (&v_phase) PhaseVoice();
  new (&v_supersaw) SupersawVoice();
  new (&v_strings) Strings();
  new (&v_give) Give();
  new (&v_lofi) LofiVoice();
  for (int i = 0; i < kNumVoices; ++i) kVoices[i]->Init();
}

Voice* GetVoice(uint8_t index) {
  return kVoices[index < kNumVoices ? index : 0];
}

}  // namespace monsoon
