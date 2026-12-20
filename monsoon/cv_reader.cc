#include "monsoon/cv_reader.h"

#include <math.h>

namespace monsoon {

using namespace clouds;

struct Transformation {
  bool flip;
  float coefficient;  // one-pole smoothing per block (2 kHz)
};

static const Transformation kTransformations[ADC_CHANNEL_LAST] = {
  { true, 0.1f },    // ADC_POSITION_POTENTIOMETER_CV
  { true, 0.1f },    // ADC_DENSITY_POTENTIOMETER_CV
  { false, 0.1f },   // ADC_SIZE_POTENTIOMETER
  { false, 0.2f },   // ADC_SIZE_CV
  { false, 0.05f },  // ADC_PITCH_POTENTIOMETER (TUNE)
  { false, 1.0f },   // ADC_V_OCT_CV
  { false, 0.1f },   // ADC_WET_POTENTIOMETER
  { false, 0.1f },   // ADC_WET_CV (preset CV)
  { true, 0.1f },    // ADC_STEREO_POTENTIOMETER_CV
  { true, 0.1f },    // ADC_FEEDBACK_POTENTIOMETER_CV
  { true, 0.1f },    // ADC_REVERB_POTENTIOMETER_CV
  { false, 0.1f },   // ADC_TEXTURE_POTENTIOMETER
  { false, 0.2f },   // ADC_TEXTURE_CV
};

void CvReader::Init(const Calibration* calibration) {
  adc_.Init();
  gate_input_.Init();
  calibration_ = calibration;
  for (int i = 0; i < ADC_CHANNEL_LAST; ++i) smoothed_[i] = 0.5f;
  note_ = 0.0f;
  for (int i = 0; i < CONTROL_LAST; ++i) controls_.value[i] = 0.0f;
  controls_.note = 0.0f;
  controls_.trigger = controls_.hold = controls_.gate = false;
  adc_.Convert();
}

static inline float Clamp01(float x) {
  return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

void CvReader::Read() {
  for (int i = 0; i < ADC_CHANNEL_LAST; ++i) {
    float v = adc_.float_value(i);
    if (kTransformations[i].flip) v = 1.0f - v;
    smoothed_[i] += kTransformations[i].coefficient * (v - smoothed_[i]);
  }
  const Calibration& c = *calibration_;
  Controls& k = controls_;
  k.size_cv = c.size_cv_offset - smoothed_[ADC_SIZE_CV];
  k.texture_cv = c.texture_cv_offset - smoothed_[ADC_TEXTURE_CV];
  k.preset_cv = c.preset_cv_offset - smoothed_[ADC_WET_CV];
  k.value[CONTROL_TUNE] = Clamp01(smoothed_[ADC_PITCH_POTENTIOMETER]);
  k.value[CONTROL_POSITION] = Clamp01(smoothed_[ADC_POSITION_POTENTIOMETER_CV]);
  k.value[CONTROL_DENSITY] = Clamp01(smoothed_[ADC_DENSITY_POTENTIOMETER_CV]);
  k.value[CONTROL_SIZE] = Clamp01(smoothed_[ADC_SIZE_POTENTIOMETER]);
  k.value[CONTROL_TEXTURE] = Clamp01(smoothed_[ADC_TEXTURE_POTENTIOMETER]);
  k.value[CONTROL_WET] = Clamp01(smoothed_[ADC_WET_POTENTIOMETER]);
  k.value[CONTROL_STEREO] = Clamp01(smoothed_[ADC_STEREO_POTENTIOMETER_CV]);
  k.value[CONTROL_FEEDBACK] = Clamp01(smoothed_[ADC_FEEDBACK_POTENTIOMETER_CV]);
  k.value[CONTROL_REVERB] = Clamp01(smoothed_[ADC_REVERB_POTENTIOMETER_CV]);

  // V/OCT, with the Clouds hysteresis: jumps follow at once, small moves are
  // smoothed (ADC noise).
  k.voct_raw = smoothed_[ADC_V_OCT_CV];
  float note = c.pitch_offset + k.voct_raw * c.pitch_scale;
  if (fabsf(note - note_) > 0.5f) {
    note_ = note;
  } else {
    note_ += 0.2f * (note - note_);
  }
  k.note = note_;

  gate_input_.Read();
  k.trigger = gate_input_.trigger_rising_edge();
  k.hold = gate_input_.freeze();
  k.gate = gate_input_.gate();
  adc_.Convert();
}

}  // namespace monsoon
