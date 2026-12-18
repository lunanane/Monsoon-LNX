// Monsoon-LNX: the synth engine.
//
//   voice (stereo) + sub + noise + input (pre) -> drive -> filter -> VCA
//   -> width -> + input (post) = dry
//   dry -> delay send -> ping-pong delay ; dry + delay -> reverb send -> Oliverb
//   dry + returns -> limiter -> out
//
// Audio runs at 48 kHz in codec blocks of 24 frames; the envelope (the
// MicroBraids-LNX code, made for a 4 kHz block rate) runs once per sub-block
// of 12 frames, which is exactly 4 kHz, and is ramped per sample.

#ifndef MONSOON_DSP_ENGINE_H_
#define MONSOON_DSP_ENGINE_H_

#include "stmlib/stmlib.h"

#include "clouds/dsp/frame.h"
#include "monsoon/patch.h"
#include "monsoon/dsp/env/asym.h"
#include "monsoon/dsp/env/envelope.h"
#include "monsoon/dsp/env/envelope_shapes.h"
#include "monsoon/dsp/filter.h"
#include "monsoon/dsp/fx.h"
#include "monsoon/dsp/voice.h"

namespace monsoon {

const size_t kCodecBlockSize = 24;
const size_t kSubBlockSize = 12;
const uint32_t kReverbBufferSize = 16384;  // uint16 words (Oliverb)

struct EngineInput {
  float note;      // from V/OCT (calibrated), before transpose and glide
  bool trigger;    // a new note in this block (TRIG jack or FREEZE tap)
  bool hold;       // FREEZE jack high: the envelope holds at its peak
  float resonance; // the live resonance (knob mod or FREEZE + TUNE)
};

struct EngineMeters {
  float amp_env;
  float filter_env;
  float delay;
  float output;
  float limiting;
};

class Engine {
 public:
  Engine() { }
  ~Engine() { }

  void Init(int16_t* delay_l, int16_t* delay_r, uint16_t* reverb_buffer);
  void Process(const Patch& patch, const EngineInput& input,
               const clouds::ShortFrame* in, clouds::ShortFrame* out,
               size_t size);
  inline const EngineMeters& meters() const { return meters_; }
  static uint8_t num_voices();

 private:
  void RenderSubBlock(const Patch& patch, const EngineInput& input,
                      bool trigger, const clouds::ShortFrame* in,
                      float* l, float* r, size_t size);
  uint16_t RenderEnvelope(const Patch& patch, bool trigger, bool hold);

  Voice* voice_;
  uint8_t voice_index_;
  uint8_t envelope_type_;

  braids::Envelope envelope_;
  braids::EnvelopeShapes shapes_;
  braids::AsymShaper asym_;

  Filter filter_;
  PingPongDelay delay_;
  Reverb reverb_;
  Limiter limiter_;
  stmlib::DCBlocker dc_[2];

  float note_;          // after glide
  float vca_;           // the VCA gain at the end of the last sub-block
  float sub_phase_;
  uint32_t rng_;
  float noise_lp_;
  float in_lp_;

  EngineMeters meters_;

  DISALLOW_COPY_AND_ASSIGN(Engine);
};

}  // namespace monsoon

#endif  // MONSOON_DSP_ENGINE_H_
