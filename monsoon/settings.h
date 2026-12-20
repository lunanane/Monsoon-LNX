// Monsoon-LNX: calibration, the current sound and 16 presets, in flash sector 1
// (the sector Clouds used for its settings; a Clouds/Parasites block there is
// not recognised, so the first boot starts from defaults).

#ifndef MONSOON_SETTINGS_H_
#define MONSOON_SETTINGS_H_

#include "stmlib/stmlib.h"
#include "monsoon/patch.h"

namespace monsoon {

struct Calibration {
  float pitch_offset;  // V/OCT: note = offset + adc * scale
  float pitch_scale;
  float size_cv_offset;  // SIZE / TEXTURE / WET CV jacks, nothing patched
  float texture_cv_offset;
  float preset_cv_offset;
};

// A preset slot's CV (WET jack) when it was saved; kNoPresetCv: none.
const float kNoPresetCv = -100.0f;

struct SettingsData {
  uint32_t magic;
  Calibration calibration;
  Patch current;
  Patch presets[kNumPresets];
  float preset_cv[kNumPresets];
};

const uint32_t kSettingsMagic = 0x4d4e5336;  // "MNS6": 5 voice controls, preset CV

// Loads the voice's stock settings into its five controls.
void LoadVoiceDefaults(Patch* patch, uint8_t voice);

class Settings {
 public:
  Settings() { }
  ~Settings() { }

  void Init();
  void Save();  // erases/writes flash: a short audio dropout is expected

  inline Calibration* mutable_calibration() { return &data_.calibration; }
  inline const Calibration& calibration() const { return data_.calibration; }
  inline Patch* mutable_current() { return &data_.current; }
  inline Patch* mutable_preset(uint8_t i) { return &data_.presets[i]; }
  inline bool preset_used(uint8_t i) const { return data_.presets[i].flags & 1; }
  inline float preset_cv(uint8_t i) const { return data_.preset_cv[i]; }
  inline void set_preset_cv(uint8_t i, float cv) { data_.preset_cv[i] = cv; }
  inline bool freshly_baked() const { return freshly_baked_; }

 private:
  SettingsData data_;
  uint16_t version_token_;
  bool freshly_baked_;

  DISALLOW_COPY_AND_ASSIGN(Settings);
};

}  // namespace monsoon

#endif  // MONSOON_SETTINGS_H_
