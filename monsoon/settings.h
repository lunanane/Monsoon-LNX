// Monsoon-LNX: calibration, the current sound and 16 presets, in flash sector 1
// (the sector Clouds used for its settings; a Clouds/Parasites block there is
// not recognised, so the first boot starts from defaults).

#ifndef MONSOON_SETTINGS_H_
#define MONSOON_SETTINGS_H_

#include "stmlib/stmlib.h"
#include "monsoon/patch.h"

namespace monsoon {

enum ResoSource {
  RESO_SOURCE_FREEZE_TUNE = 0,  // unmodded unit: resonance on FREEZE + TUNE
  RESO_SOURCE_KNOB = 1,         // IN LEVEL mod: the WET CV jack carries the knob
};

struct Calibration {
  float pitch_offset;  // V/OCT: note = offset + adc * scale
  float pitch_scale;
  float reso_min;      // WET CV reading at IN LEVEL fully left / right
  float reso_max;
  float size_cv_offset;  // SIZE / TEXTURE CV jacks, nothing patched
  float texture_cv_offset;
  uint8_t reso_source;
  uint8_t padding[3];
};

struct SettingsData {
  uint32_t magic;
  Calibration calibration;
  Patch current;
  Patch presets[kNumPresets];
};

const uint32_t kSettingsMagic = 0x4d4e5332;  // "MNS2": the cloud replaced delay + reverb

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
  inline bool freshly_baked() const { return freshly_baked_; }

 private:
  SettingsData data_;
  uint16_t version_token_;
  bool freshly_baked_;

  DISALLOW_COPY_AND_ASSIGN(Settings);
};

}  // namespace monsoon

#endif  // MONSOON_SETTINGS_H_
