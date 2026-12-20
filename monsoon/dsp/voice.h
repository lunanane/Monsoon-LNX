// Monsoon-LNX: common voice interface.
//
// A voice is the sound source only: oscillator(s) and whatever is part of its
// timbre (detune, sync, PD, chorus/ensemble, internal tone shaping). The shared
// engine adds SUB, NOISE, drive, the filter, the AD envelope and the VCA, so a
// voice has NO amplitude envelope, NO main filter and NO VCA of its own: it is
// free running, and the engine gates it.
//
// Rules for every voice:
//  - 48 kHz, blocks of at most kMaxBlockSize frames.
//  - Output peaks around +-1.0 (it may exceed slightly; the engine has headroom).
//  - No heap, no virtual calls inside the per-sample loop, no sinf/expf/powf per
//    sample (use tables or the helpers in stmlib/dsp; per-block calls are fine).
//  - Tables are const (they live in flash). Keep RAM state small (< 2 KB) unless
//    the voice really needs a buffer (say so in its header).
//  - Mono voices write the same signal to both outputs; stereo voices spread
//    with color/timbre or natively (L/R oscillator pairs).

#ifndef MONSOON_DSP_VOICE_H_
#define MONSOON_DSP_VOICE_H_

#include <stddef.h>
#include <stdint.h>

namespace monsoon {

const float kSampleRate = 48000.0f;
const size_t kMaxBlockSize = 32;

// The VOICE layer (hold SAVE + move a control) edits TIMBRE, COLOR and seven
// more parameters of the selected voice. x[] is in panel order:
//   x[0] TUNE   x[1] fader POSITION   x[2] fader DENSITY   x[3] fader SIZE
//   x[4] fader TEXTURE   x[5] knob FBK   x[6] knob RVB
// (TIMBRE sits on WET and COLOR on STER, as in the DISP layer.)
// Each voice publishes kXxxDefaults[kNumVoiceExtras]: the values that give its
// stock sound; selecting a voice loads them. Every x is 0..1; a voice may
// ignore any of them (unused slots are listed as "-" in its header).
const int kNumVoiceExtras = 7;

struct VoiceParameters {
  float note;     // MIDI note number, fractional (60.0 = C4 = 261.63 Hz); glide is already applied
  float timbre;   // 0..1, the voice's first parameter (see each voice's header)
  float color;    // 0..1, the voice's second parameter
  float accent;   // 0..1, velocity-like; 0.5 = normal
  bool trigger;   // true for the block in which a new note starts
  bool gate;      // true while the note is held (TRIG jack high, FREEZE jack HOLD, or 10 ms after a tap)
  const float* x; // kNumVoiceExtras extra parameters, 0..1, never null
};

class Voice {
 public:
  // No virtual destructor: voices are never deleted (no heap), and a virtual
  // destructor would pull operator delete into the firmware.
  ~Voice() { }
  virtual void Init() = 0;
  // Renders `size` frames (size <= kMaxBlockSize) into out_l / out_r (overwrite, do not add).
  virtual void Render(const VoiceParameters& p, float* out_l, float* out_r, size_t size) = 0;
};

// MIDI note -> frequency in Hz.
inline float NoteToFrequency(float note);

}  // namespace monsoon

#include "stmlib/dsp/units.h"

namespace monsoon {
inline float NoteToFrequency(float note) {
  // stmlib::SemitonesToRatio is table based (cheap, per block).
  return 440.0f * stmlib::SemitonesToRatio(note - 69.0f);
}
}  // namespace monsoon

#endif  // MONSOON_DSP_VOICE_H_
