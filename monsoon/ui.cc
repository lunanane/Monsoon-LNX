#include "monsoon/ui.h"

#include <math.h>

#include "monsoon/dsp/voices/bank.h"

namespace monsoon {

const uint32_t kLongPress = 1000;      // ms: LOAD / SAVE
const uint32_t kEnvLongPress = 600;    // ms: FREEZE alone opens envelope select
const uint32_t kCalibrationHold = 2000;
const uint32_t kMenuTimeout = 8000;
const float kMoveThreshold = 0.03f;    // a control "moved" (layer engaged)
const float kCatchWindow = 0.02f;
// Preset CV (WET jack), in reading units (about 0.1 per volt).
const float kPresetCvNone = 0.02f;     // below: nothing patched, saved without a CV
const float kPresetCvWindow = 0.012f;  // recall: the nearest slot within this
const float kPresetCvStill = 0.004f;   // the CV counts as still within this...
const uint16_t kPresetCvStillTime = 2; // ...for this many ms
const uint32_t kGlideTime = 8000;      // ms: recall morph of the voice controls
const uint32_t kRecallShow = 500;
static const int8_t kVoiceParams[5] = {
  P_VOICE_1, P_VOICE_2, P_VOICE_3, P_VOICE_4, P_VOICE_5 };

// What each control does in each layer. -1: nothing.
static const int8_t kLayerMap[LAYER_LAST][CONTROL_LAST] = {
  // TUNE, POSITION, DENSITY, SIZE, TEXTURE, WET, STER, FBK, RVB
  { P_CUTOFF, P_ENVELOPE, P_VOICE_1, P_CLOUD_SEND, P_CLOUD_MOOD,
    P_SUB, P_NOISE, P_GLIDE, P_ENV_DEPTH },
  // DISP: settings
  { P_JITTER, -1, -1, P_REVERB_HP, -1, P_ASYM, P_DRIVE_WIDTH, -1, -1 },
  // FREEZE: resonance and the voice's parameters 2..5
  { P_RESONANCE, -1, -1, -1, -1, P_VOICE_2, P_VOICE_3, P_VOICE_4, P_VOICE_5 },
};

static inline float Clamp01(float x) {
  return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

void Ui::Init(Settings* settings, CvReader* cv_reader, Engine* engine) {
  settings_ = settings;
  cv_reader_ = cv_reader;
  engine_ = engine;
  switches_.Init();
  leds_.Init();
  mode_ = MODE_PLAY;
  layer_ = LAYER_PLAY;
  for (int i = 0; i < BUTTON_LAST; ++i) {
    press_time_[i] = 0;
    long_done_[i] = false;
    pressed_[i] = false;
  }
  layer_used_ = false;
  freeze_tapped_buttons_ = false;
  // At power-on the panel owns the PLAY parameters.
  const Controls& c = cv_reader_->controls();
  for (int i = 0; i < CONTROL_LAST; ++i) {
    last_[i] = snapshot_[i] = c.value[i];
    caught_[i] = true;
    active_[i] = false;
  }
  last_moved_param_ = -1;
  pcv_ref_ = c.preset_cv;
  pcv_still_ = 0;
  pcv_slot_ = -1;
  for (int k = 0; k < 5; ++k) gliding_[k] = false;
  glide_time_ = 0;
  recall_show_ = 0;
  last_moved_time_ = 0;
  candidate_ = 0;
  slot_ = 0;
  mode_time_ = 0;
  flash_time_ = 0;
  flash_red_ = false;
  manual_trigger_ = false;
  save_pending_ = false;
  cal_step_ = 0;
  both_time_ = 0;
  tick_ = 0;
  cpu_load_ = cpu_peak_ = 0.0f;
  live_ = *patch();
}

void Ui::Snapshot() {
  const Controls& c = cv_reader_->controls();
  for (int i = 0; i < CONTROL_LAST; ++i) {
    snapshot_[i] = c.value[i];
    active_[i] = false;
  }
}

bool Ui::AnyControlMoved() const {
  const Controls& c = cv_reader_->controls();
  for (int i = 0; i < CONTROL_LAST; ++i) {
    if (fabsf(c.value[i] - snapshot_[i]) > kMoveThreshold) return true;
  }
  return false;
}

void Ui::ParkAll() {
  for (int i = 0; i < CONTROL_LAST; ++i) caught_[i] = false;
}

void Ui::StopGlide(int8_t id) {
  for (int k = 0; k < 5; ++k) {
    if (kVoiceParams[k] == id) gliding_[k] = false;
  }
}

// A slot holds the voice and its five controls; only those are applied.
// morph: the controls glide there over 8 s from where they are (a different
// voice switches at once); otherwise they jump (LOAD).
void Ui::RecallVoice(uint8_t slot, bool morph) {
  const Patch& s = *settings_->mutable_preset(slot);
  Patch* p = patch();
  p->voice = s.voice;
  for (int k = 0; k < 5; ++k) {
    int8_t id = kVoiceParams[k];
    if (morph) {
      glide_from_[k] = p->p[id];
      glide_to_[k] = s.p[id];
      gliding_[k] = true;
    } else {
      p->p[id] = s.p[id];
      gliding_[k] = false;
    }
  }
  glide_time_ = 0;
  caught_[CONTROL_DENSITY] = false;  // the fader picks the new value up
  slot_ = slot;
}

void Ui::UpdatePresetCv() {
  // The glide.
  bool any = false;
  for (int k = 0; k < 5; ++k) any = any || gliding_[k];
  if (any) {
    ++glide_time_;
    float t = glide_time_ >= kGlideTime ? 1.0f
        : static_cast<float>(glide_time_) / kGlideTime;
    for (int k = 0; k < 5; ++k) {
      if (!gliding_[k]) continue;
      patch()->p[kVoiceParams[k]] = glide_from_[k] + (glide_to_[k] - glide_from_[k]) * t;
      if (t >= 1.0f) gliding_[k] = false;
    }
  }
  if (recall_show_) --recall_show_;

  // Recall: once the CV holds still, the nearest slot within the window. A CV
  // that stays on its slot does not reload it; leaving and coming back does.
  float cv = cv_reader_->controls().preset_cv;
  if (fabsf(cv - pcv_ref_) > kPresetCvStill) {
    pcv_ref_ = cv;
    pcv_still_ = 0;
    return;
  }
  if (pcv_still_ < kPresetCvStillTime) {
    if (++pcv_still_ < kPresetCvStillTime) return;
  } else {
    return;  // already evaluated at this CV
  }
  int8_t best = -1;
  float best_d = kPresetCvWindow;
  for (int i = 0; i < kNumPresets; ++i) {
    float s = settings_->preset_cv(i);
    if (!settings_->preset_used(i) || s == kNoPresetCv) continue;
    float d = fabsf(cv - s);
    if (d <= best_d) { best_d = d; best = i; }
  }
  if (best == pcv_slot_) return;
  pcv_slot_ = best;
  if (best >= 0 && mode_ != MODE_SAVE && mode_ != MODE_CALIBRATE) {
    RecallVoice(best, true);
    recall_show_ = kRecallShow;
  }
}

void Ui::Poll() {
  ++tick_;
  switches_.Debounce();
  HandleButtons();
  if (mode_ != MODE_CALIBRATE) {
    UpdatePresetCv();
    UpdateParameters();
  }
  if (mode_ == MODE_VOICE_SELECT || mode_ == MODE_LOAD || mode_ == MODE_SAVE) {
    if (++mode_time_ > kMenuTimeout) mode_ = MODE_PLAY;
  }
  if (flash_time_) --flash_time_;
  PaintLeds();
}

void Ui::HandleButtons() {
  bool any_just_pressed = false;
  for (int b = 0; b < BUTTON_LAST; ++b) {
    bool p = switches_.pressed(b);
    if (switches_.just_pressed(b)) {
      press_time_[b] = 0;
      long_done_[b] = false;
      any_just_pressed = true;
      // DISP, FREEZE and SAVE can become a layer: remember where the
      // controls are (not while a layer is already being edited).
      if (layer_ == LAYER_PLAY) {
        Snapshot();
        layer_used_ = false;
      }
      if (b == BUTTON_FREEZE) freeze_tapped_buttons_ = false;
    }
    if (p) ++press_time_[b];
    pressed_[b] = p;
  }
  (void)any_just_pressed;

  // DISP + SAVE held: calibration.
  if (pressed_[BUTTON_DISP] && pressed_[BUTTON_SAVE]) {
    long_done_[BUTTON_DISP] = long_done_[BUTTON_SAVE] = true;  // no tap, no menu
    if (++both_time_ == kCalibrationHold && mode_ != MODE_CALIBRATE) {
      mode_ = MODE_CALIBRATE;
      cal_step_ = 0;
      // Nothing is patched in SIZE / TEXTURE / WET CV: their zero.
      const Controls& c = cv_reader_->controls();
      Calibration* cal = settings_->mutable_calibration();
      cal->size_cv_offset -= c.size_cv;
      cal->texture_cv_offset -= c.texture_cv;
      cal->preset_cv_offset -= c.preset_cv;
    }
  } else {
    both_time_ = 0;
  }

  // Layers: a held DISP / FREEZE with a control moving.
  if (mode_ == MODE_PLAY || mode_ == MODE_VOICE_SELECT) {
    if (pressed_[BUTTON_DISP] && !pressed_[BUTTON_SAVE] && !long_done_[BUTTON_DISP]
        && layer_ == LAYER_PLAY && AnyControlMoved()) {
      layer_ = LAYER_DISP;
      layer_used_ = true;
      mode_ = MODE_PLAY;
    }
    if (pressed_[BUTTON_FREEZE] && !freeze_tapped_buttons_
        && layer_ == LAYER_PLAY && AnyControlMoved()) {
      layer_ = LAYER_FREEZE;
      layer_used_ = true;
      mode_ = MODE_PLAY;
    }
  }

  // Long presses.
  for (int b = 0; b < BUTTON_LAST; ++b) {
    if (!pressed_[b] || long_done_[b] || layer_used_) continue;
    uint32_t threshold = b == BUTTON_FREEZE ? kEnvLongPress : kLongPress;
    if (press_time_[b] >= threshold) {
      long_done_[b] = true;
      OnLongPress(b);
    }
  }

  // Releases.
  for (int b = 0; b < BUTTON_LAST; ++b) {
    if (!switches_.released(b)) continue;
    if (b == BUTTON_FREEZE) {
      OnFreezeRelease();
      continue;
    }
    if (b == BUTTON_DISP && layer_ == LAYER_DISP) {
      layer_ = LAYER_PLAY;
      ParkAll();
      continue;
    }
    if (!long_done_[b]) OnTap(b);
  }
}

void Ui::OnLongPress(uint8_t button) {
  if (mode_ == MODE_CALIBRATE) return;
  switch (button) {
    case BUTTON_DISP:
      if (mode_ == MODE_LOAD) {
        mode_ = MODE_PLAY;  // a second long press leaves
      } else {
        mode_ = MODE_LOAD;
        candidate_ = slot_;
        mode_time_ = 0;
      }
      break;
    case BUTTON_SAVE:
      if (mode_ == MODE_SAVE) {
        mode_ = MODE_PLAY;
      } else {
        mode_ = MODE_SAVE;
        candidate_ = slot_;
        mode_time_ = 0;
      }
      break;
    case BUTTON_FREEZE:
      if (mode_ == MODE_PLAY && layer_ == LAYER_PLAY) {
        mode_ = MODE_ENV_SELECT;  // shows the envelope while held
      }
      break;
  }
}

void Ui::OnTap(uint8_t button) {
  int8_t step = button == BUTTON_DISP ? -1 : 1;
  mode_time_ = 0;
  if (pressed_[BUTTON_FREEZE]) {
    // FREEZE held: DISP steps the envelope, SAVE the AMOD mode. Both act at
    // once, so the change can be heard; FREEZE's release saves.
    freeze_tapped_buttons_ = true;
    if (button == BUTTON_DISP) {
      patch()->envelope = (patch()->envelope + 1) % kNumEnvelopes;
      mode_ = MODE_ENV_SELECT;
    } else {
      uint8_t m = QuantizeParam(patch()->p[P_AMOD], kNumAmodModes);
      m = (m + 1) % kNumAmodModes;
      patch()->p[P_AMOD] = (m + 0.5f) / kNumAmodModes;
      mode_ = MODE_AMOD_SELECT;
    }
    return;
  }
  switch (mode_) {
    case MODE_PLAY:
      mode_ = MODE_VOICE_SELECT;
      candidate_ = (patch()->voice + Engine::num_voices() + step)
          % Engine::num_voices();
      break;
    case MODE_VOICE_SELECT:
      candidate_ = (candidate_ + Engine::num_voices() + step)
          % Engine::num_voices();
      break;
    case MODE_LOAD:
    case MODE_SAVE:
      candidate_ = (candidate_ + kNumPresets + step) % kNumPresets;
      break;
    default:
      break;
  }
}

void Ui::OnFreezeRelease() {
  if (layer_ == LAYER_FREEZE) {
    layer_ = LAYER_PLAY;
    ParkAll();
    return;
  }
  switch (mode_) {
    case MODE_ENV_SELECT:
    case MODE_AMOD_SELECT:
      // Already applied by the taps: store it.
      if (freeze_tapped_buttons_) {
        save_pending_ = true;
        flash_time_ = 150;
        flash_red_ = false;
      }
      mode_ = MODE_PLAY;
      break;
    case MODE_VOICE_SELECT:
      if (candidate_ != patch()->voice) {
        // A new voice starts from its own stock settings.
        patch()->voice = candidate_;
        LoadVoiceDefaults(patch(), candidate_);
      }
      save_pending_ = true;
      flash_time_ = 150;
      flash_red_ = false;
      mode_ = MODE_PLAY;
      break;
    case MODE_LOAD:
      if (settings_->preset_used(candidate_)) {
        RecallVoice(candidate_, false);
        ParkAll();
        save_pending_ = true;
        flash_time_ = 250;
        flash_red_ = false;
      }
      mode_ = MODE_PLAY;
      break;
    case MODE_SAVE:
      *settings_->mutable_preset(candidate_) = *patch();
      settings_->mutable_preset(candidate_)->flags |= 1;
      {
        // The WET CV goes with the slot (none if nothing is patched); a CV
        // belongs to one slot, so another slot at the same CV loses it.
        float cv = cv_reader_->controls().preset_cv;
        bool has_cv = fabsf(cv) >= kPresetCvNone;
        for (int i = 0; i < kNumPresets; ++i) {
          if (has_cv && i != candidate_
              && fabsf(settings_->preset_cv(i) - cv) <= kPresetCvWindow) {
            settings_->set_preset_cv(i, kNoPresetCv);
          }
        }
        settings_->set_preset_cv(candidate_, has_cv ? cv : kNoPresetCv);
        pcv_slot_ = has_cv ? candidate_ : -1;
      }
      slot_ = candidate_;
      save_pending_ = true;
      flash_time_ = 400;
      flash_red_ = true;
      mode_ = MODE_PLAY;
      break;
    case MODE_CALIBRATE:
      {
        const Controls& c = cv_reader_->controls();
        Calibration* cal = settings_->mutable_calibration();
        if (cal_step_ == 0) {
          cal_c1_ = c.voct_raw;  // 1 V
          cal_step_ = 1;
        } else {
          float c3 = c.voct_raw;  // 3 V
          if (fabsf(c3 - cal_c1_) > 0.05f) {
            cal->pitch_scale = 24.0f / (c3 - cal_c1_);
            cal->pitch_offset = 12.0f - cal_c1_ * cal->pitch_scale;
          }
          save_pending_ = true;
          flash_time_ = 400;
          flash_red_ = false;
          mode_ = MODE_PLAY;
        }
      }
      break;
    default:
      if (!long_done_[BUTTON_FREEZE] && !freeze_tapped_buttons_) {
        manual_trigger_ = true;
      }
      break;
  }
}

void Ui::UpdateParameters() {
  const Controls& c = cv_reader_->controls();
  Patch* p = patch();

  for (int i = 0; i < CONTROL_LAST; ++i) {
    float v = c.value[i];
    int8_t id = kLayerMap[layer_][i];
    if (id < 0) {
      // Nothing on this control in this layer.
    } else if (layer_ != LAYER_PLAY) {
      // Relative: the parameter moves with the control from where it is.
      // Only controls that were really moved (past the threshold) edit, so
      // ADC noise on the others cannot drift their parameters.
      if (!active_[i] && fabsf(v - snapshot_[i]) > kMoveThreshold) {
        active_[i] = true;
        p->p[id] = Clamp01(p->p[id] + (v - snapshot_[i]));
        StopGlide(id);
        last_moved_param_ = id;
        last_moved_time_ = tick_;
      } else if (active_[i]) {
        p->p[id] = Clamp01(p->p[id] + (v - last_[i]));
        StopGlide(id);
        last_moved_param_ = id;
        last_moved_time_ = tick_;
      }
    } else if (pressed_[BUTTON_DISP] || pressed_[BUTTON_FREEZE]) {
      // A button is down but no layer yet: the PLAY parameters wait, so the
      // first move of a layer edit does not also nudge them.
    } else {
      float& target = p->p[id];
      if (!caught_[i]) {
        bool crossed = (v - target) * (last_[i] - target) <= 0.0f;
        if (fabsf(v - target) < kCatchWindow || crossed) caught_[i] = true;
      }
      if (caught_[i]) {
        target = v;
        StopGlide(id);
      }
    }
    last_[i] = v;
  }

  // The live copy for the audio interrupt: the separate SIZE / TEXTURE CV
  // jacks modulate the sends.
  Patch live = *p;
  live.p[P_CLOUD_SEND] = Clamp01(live.p[P_CLOUD_SEND] + c.size_cv);
  live.p[P_CLOUD_MOOD] = Clamp01(live.p[P_CLOUD_MOOD] + c.texture_cv);
  live_ = live;
}

void Ui::DoEvents() {
  if (save_pending_) {
    save_pending_ = false;
    settings_->Save();
  }
}

// Index display: LED = index % 4, colour = (index / 4) % 4 (green, yellow,
// red, red/green alternating). Indices 16..31 (the Plaits voices) show the
// same pattern blinking.
void Ui::ShowIndex(uint8_t index, bool on) {
  for (int i = 0; i < 4; ++i) leds_.set_status(i, 0, 0);
  if (!on) return;
  if (index >= 16 && ((tick_ >> 8) & 1)) return;
  uint8_t led = index & 3;
  uint8_t bank = (index >> 2) & 3;
  uint8_t red = 0, green = 0;
  switch (bank) {
    case 0: green = 255; break;
    case 1: red = 255; green = 255; break;
    case 2: red = 255; break;
    default:
      if ((tick_ >> 7) & 1) red = 255; else green = 255;
      break;
  }
  leds_.set_status(led, red, green);
}

void Ui::PaintLeds() {
  bool blink_slow = (tick_ >> 8) & 1;
  bool blink_fast = (tick_ >> 6) & 1;
  const EngineMeters& m = engine_->meters();
  bool freeze_led = m.amp_env > 0.3f;

  if (flash_time_) {
    for (int i = 0; i < 4; ++i) {
      leds_.set_status(i, flash_red_ ? 255 : 0, flash_red_ ? 0 : 255);
    }
    leds_.set_freeze(true);
    leds_.Write();
    return;
  }

  switch (mode_) {
    case MODE_VOICE_SELECT:
      ShowIndex(candidate_, true);
      break;
    case MODE_LOAD:
      ShowIndex(candidate_, settings_->preset_used(candidate_) ? blink_slow : blink_fast && blink_slow);
      break;
    case MODE_SAVE:
      ShowIndex(candidate_, blink_fast);
      freeze_led = blink_fast;
      break;
    case MODE_ENV_SELECT:
      ShowIndex(patch()->envelope, true);
      freeze_led = true;
      break;
    case MODE_AMOD_SELECT:
      // Same LED code as the envelopes; the FREEZE LED blinks to tell them apart.
      ShowIndex(QuantizeParam(patch()->p[P_AMOD], kNumAmodModes), true);
      freeze_led = blink_fast;
      break;
    case MODE_CALIBRATE:
      for (int i = 0; i < 4; ++i) leds_.set_status(i, 0, 0);
      leds_.set_status(cal_step_, blink_fast ? 255 : 0, blink_fast ? 255 : 0);
      freeze_led = blink_slow;
      break;
    default:
      if (recall_show_ && layer_ == LAYER_PLAY) {
        // A slot recalled by the preset CV.
        ShowIndex(slot_, true);
      } else if (layer_ != LAYER_PLAY && last_moved_param_ >= 0
          && tick_ - last_moved_time_ < 2000) {
        // The value being edited, in 12 steps over the four LEDs: each LED
        // fills off -> green -> yellow -> red before the next one starts.
        int steps = static_cast<int>(live_.p[last_moved_param_] * 12.0f + 0.5f);
        for (int i = 0; i < 4; ++i) {
          int s = steps - 3 * i;
          s = s < 0 ? 0 : (s > 3 ? 3 : s);
          uint8_t red = s >= 2 ? 255 : 0;
          uint8_t green = s == 1 || s == 2 ? 255 : 0;
          leds_.set_status(i, red, green);
        }
        freeze_led = layer_ == LAYER_FREEZE;
      } else {
        uint8_t amp = static_cast<uint8_t>(m.amp_env * 255.0f);
        uint8_t flt = static_cast<uint8_t>(m.filter_env * 255.0f);
        float d = m.cloud * 2.0f;
        uint8_t dly = static_cast<uint8_t>((d > 1.0f ? 1.0f : d) * 255.0f);
        float o = m.output * 1.2f;
        uint8_t out = static_cast<uint8_t>((o > 1.0f ? 1.0f : o) * 255.0f);
        leds_.set_status(0, 0, amp);
        leds_.set_status(1, 0, flt);
        // LED 3: the cloud's return, yellow; red while frozen.
        leds_.set_status(2, m.frozen ? 255 : dly, m.frozen ? 0 : dly);
        if (m.limiting > 0.05f) {
          leds_.set_status(3, 255, 0);
        } else {
          leds_.set_status(3, 0, out);
        }
#ifdef PROFILE_LOAD
        // LED 4: the CPU peak of the last second. Green < 50 %, yellow
        // < 75 %, red above; LED 3 blinks red if a block ever ran over.
        {
          float load = cpu_peak_;
          if ((tick_ & 1023) == 0) cpu_peak_ = cpu_load_;
          if (load < 0.5f) leds_.set_status(3, 0, 255);
          else if (load < 0.75f) leds_.set_status(3, 255, 255);
          else leds_.set_status(3, 255, 0);
          static bool overrun = false;
          if (load >= 1.0f) overrun = true;
          if (overrun) leds_.set_status(2, blink_fast ? 255 : 0, 0);
        }
#endif
      }
      break;
  }
  leds_.set_freeze(freeze_led);
  leds_.Write();
}

void Ui::Panic() {
  while (1) {
    for (int i = 0; i < 4; ++i) leds_.set_status(i, 255, 0);
    leds_.Write();
  }
}

}  // namespace monsoon
