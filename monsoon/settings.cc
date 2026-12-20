#include "monsoon/settings.h"

#include "monsoon/dsp/voices/bank.h"

#ifndef TEST
#include "stmlib/system/storage.h"
#endif

namespace monsoon {

void LoadVoiceDefaults(Patch* patch, uint8_t voice) {
  float d[kNumVoiceControls];
  GetVoiceControlDefaults(voice, d);
  patch->p[P_VOICE_1] = d[0];
  patch->p[P_VOICE_2] = d[1];
  patch->p[P_VOICE_3] = d[2];
  patch->p[P_VOICE_4] = d[3];
  patch->p[P_VOICE_5] = d[4];
}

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
    data_.calibration.size_cv_offset = 0.505f;
    data_.calibration.texture_cv_offset = 0.505f;
    data_.calibration.preset_cv_offset = 0.5f;
    InitPatch(&data_.current);
    LoadVoiceDefaults(&data_.current, data_.current.voice);
    for (int i = 0; i < kNumPresets; ++i) {
      InitPatch(&data_.presets[i]);
      LoadVoiceDefaults(&data_.presets[i], data_.presets[i].voice);
      data_.preset_cv[i] = kNoPresetCv;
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
