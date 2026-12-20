// Monsoon-LNX: reads the panel (ADC, gate jacks) into normalized controls.
//
// Hardware (clouds/drivers/adc.h, Monsoon port): POSITION, DENSITY, STER, FBK
// and RVB are knob + CV summed in hardware (one ADC channel, inverted);
// SIZE, TEXTURE and WET have the knob and the CV on separate channels; TUNE
// and V/OCT are separate. With the IN LEVEL mod the WET CV channel carries the
// IN LEVEL knob (docs/MOD_IN_LEVEL.md).

#ifndef MONSOON_CV_READER_H_
#define MONSOON_CV_READER_H_

#include "stmlib/stmlib.h"

#include "clouds/drivers/adc.h"
#include "clouds/drivers/gate_input.h"
#include "monsoon/settings.h"

namespace monsoon {

enum ControlId {
  CONTROL_TUNE,
  CONTROL_POSITION,  // fader 1
  CONTROL_DENSITY,   // fader 2
  CONTROL_SIZE,      // fader 3
  CONTROL_TEXTURE,   // fader 4
  CONTROL_WET,       // small knob 1
  CONTROL_STEREO,    // small knob 2
  CONTROL_FEEDBACK,  // small knob 3
  CONTROL_REVERB,    // small knob 4
  CONTROL_LAST
};

struct Controls {
  float value[CONTROL_LAST];  // 0..1, knob + CV where summed in hardware
  float size_cv;              // SIZE / TEXTURE jacks, -1..1 (separate ADC)
  float texture_cv;
  float preset_cv;            // the WET CV jack (preset recall), 0 = nothing patched
  float voct_raw;             // the V/OCT ADC value 0..1 (for calibration)
  float note;                 // calibrated V/OCT in semitones (0 V = 0)
  bool trigger;               // TRIG jack rising edge in this block
  bool hold;                  // FREEZE jack high
  bool gate;                  // TRIG jack high
};

class CvReader {
 public:
  CvReader() { }
  ~CvReader() { }

  void Init(const Calibration* calibration);
  // Once per audio block: reads the last conversion, starts the next one.
  void Read();
  inline const Controls& controls() const { return controls_; }

 private:
  clouds::Adc adc_;
  clouds::GateInput gate_input_;
  const Calibration* calibration_;
  float smoothed_[clouds::ADC_CHANNEL_LAST];
  float note_;
  Controls controls_;

  DISALLOW_COPY_AND_ASSIGN(CvReader);
};

}  // namespace monsoon

#endif  // MONSOON_CV_READER_H_
