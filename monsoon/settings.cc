#include "monsoon/settings.h"

#ifndef TEST
#include "stmlib/system/storage.h"
#endif

namespace monsoon {

#ifndef TEST
stmlib::Storage<1> storage;
#endif

void Settings::Init() {
  freshly_baked_ = false;
  bool ok = false;
#ifndef TEST
  ok = storage.ParsimoniousLoad(&data_, &version_token_) &&
      data_.magic == kSettingsMagic;
#endif
  if (!ok) {
    data_.magic = kSettingsMagic;
    // Clouds' factory defaults for the V/OCT input.
    data_.calibration.pitch_offset = 66.67f;
    data_.calibration.pitch_scale = -84.26f;
    data_.calibration.reso_min = 0.0f;
    data_.calibration.reso_max = 1.0f;
    data_.calibration.size_cv_offset = 0.505f;
    data_.calibration.texture_cv_offset = 0.505f;
    data_.calibration.reso_source = RESO_SOURCE_FREEZE_TUNE;
    InitPatch(&data_.current);
    for (int i = 0; i < kNumPresets; ++i) {
      InitPatch(&data_.presets[i]);
    }
    freshly_baked_ = true;
    Save();
  }
}

void Settings::Save() {
#ifndef TEST
  storage.ParsimoniousSave(data_, &version_token_);
#endif
}

}  // namespace monsoon
