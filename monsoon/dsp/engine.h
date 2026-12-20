// Monsoon-LNX: the synth engine.
//
//   voice (stereo) + noise (stereo, 5 colours) + sub (-1/-2/-3 oct)
//   + input (pre) -> drive -> filter -> VCA -> width -> + input (post) = dry
//   dry -> CLOUD send (granular + its reverb tail) ; dry + return -> limiter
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
#include "monsoon/dsp/env/envelope_morph.h"
#include "monsoon/dsp/env/envelope_shapes.h"
#include "monsoon/dsp/filter.h"
#include "monsoon/dsp/cloud.h"
#include "monsoon/dsp/fx.h"
#include "monsoon/dsp/noise.h"
#include "monsoon/dsp/voice.h"

namespace monsoon {

const size_t kCodecBlockSize = 24;
const size_t kSubBlockSize = 12;
const uint32_t kReverbBufferSize = kCloudReverbSize;  // the cloud's tail, 64 KB

struct EngineInput {
  float note;      // from V/OCT (calibrated), before transpose and glide
  bool trigger;    // a new note in this block (TRIG jack or FREEZE tap)
  bool hold;       // FREEZE jack high: the envelope holds at its peak
  bool gate;       // TRIG jack high (the voices' gate; HOLD and taps add to it)
  float resonance; // the live resonance (FREEZE + TUNE)
};

struct EngineMeters {
  float amp_env;
  float filter_env;
  float cloud;
  bool frozen;
  float output;
  float limiting;
};

class Engine {
 public:
  Engine() { }
  ~Engine() { }

  // cloud_buffer: kCloudBufferSize + 3 words.
  void Init(int16_t* cloud_buffer, uint16_t* reverb_buffer);
  void Process(const Patch& patch, const EngineInput& input,
               const clouds::ShortFrame* in, clouds::ShortFrame* out,
               size_t size);
  inline const EngineMeters& meters() const { return meters_; }
  static uint8_t num_voices();

  // The CPU guard: the audio interrupt's share of its time, measured after
  // every block. Above 85 % the cloud loses grains quickly (one per 25 ms),
  // below 65 % it gets them back slowly (one per 0.5 s).
  inline void set_cpu_load(float load) {
    if (load > 0.85f) {
      if (++guard_count_ >= 50) {
        cloud_.set_max_grains(cloud_.max_grains() - 1);
        guard_count_ = 0;
      }
    } else if (load < 0.65f) {
      if (++guard_count_ >= 1000) {
        cloud_.set_max_grains(cloud_.max_grains() + 1);
        guard_count_ = 0;
      }
    } else {
      guard_count_ = 0;
    }
  }
  inline int max_grains() const { return cloud_.max_grains(); }

 private:
  void RenderSubBlock(const Patch& patch, const EngineInput& input,
                      bool trigger, const clouds::ShortFrame* in,
                      float* l, float* r, size_t size);
  uint16_t RenderEnvelope(const Patch& patch, bool trigger, bool hold);
  static void SubGains(float knob, float* gains);

  Voice* voice_;
  uint8_t voice_index_;
  uint8_t envelope_type_;

  braids::Envelope envelope_;
  braids::EnvelopeShapes shapes_;
  braids::AsymShaper asym_;

  Filter filter_;
  Cloud cloud_;
  Limiter limiter_;
  stmlib::DCBlocker dc_[2];
  stmlib::DCBlocker voice_dc_[2];  // 10 Hz, on the voice before the VCA

  float note_;          // after glide
  float vca_;           // the VCA gain at the end of the last sub-block
  // SUB: three sines -1/-2/-3 octaves from one phase (phase locked).
  float sub_phase_;
  float sub_gain_[3];   // the gains at the end of the last sub-block
  // NOISE: two independent streams (L/R) and the state of the colours.
  NoiseSource noise_;
  int32_t gate_hold_;   // sub-blocks the gate stays high after a trigger

  EngineMeters meters_;
  int32_t guard_count_;

  DISALLOW_COPY_AND_ASSIGN(Engine);
};

}  // namespace monsoon

#endif  // MONSOON_DSP_ENGINE_H_
