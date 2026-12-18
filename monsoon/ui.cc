#include "monsoon/ui.h"

#include <math.h>

namespace monsoon {

const uint32_t kLongPress = 1000;      // ms: LOAD / SAVE
const uint32_t kEnvLongPress = 600;    // ms: FREEZE alone opens envelope select
const uint32_t kCalibrationHold = 2000;
const uint32_t kMenuTimeout = 8000;
const float kMoveThreshold = 0.03f;    // a control "moved" (layer engaged)
const float kCatchWindow = 0.02f;

// What each control does in each layer. -1: nothing.
static const int8_t kLayerMap[LAYER_LAST][CONTROL_LAST] = {
  // TUNE, POSITION, DENSITY, SIZE, TEXTURE, WET, STER, FBK, RVB
  { P_CUTOFF, P_ATTACK, P_DECAY, P_CLOUD_SEND, P_CLOUD_MOOD,
    P_SUB, P_NOISE, P_GLIDE, P_ENV_DEPTH },
  { P_AMOD, P_ATTACK_CURVE, P_DECAY_CURVE, P_PUNCH, P_ASYM,
    P_TIMBRE, P_COLOR, P_WIDTH, P_DRIVE },
  { P_TRANSPOSE, P_CLOUD_SIZE, P_CLOUD_DENSITY, P_CLOUD_FEEDBACK, P_CLOUD_SCATTER,
    P_FILTER_TYPE, P_VCA_DEPTH, P_INPUT_LEVEL, P_INPUT_ROUTE },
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
  reso_caught_ = true;
  last_moved_param_ = -1;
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
  reso_caught_ = false;
}

void Ui::Poll() {
  ++tick_;
  switches_.Debounce();
  HandleButtons();
  if (mode_ == MODE_CALIBRATE) {
    UpdateCalibration();
  } else {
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
      if (b != BUTTON_SAVE) {
        // DISP and FREEZE can become a layer: remember where the controls are.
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
      cal_min_ = 1e9f;
      cal_max_ = -1e9f;
      // Nothing is patched in SIZE / TEXTURE CV: their zero.
      const Controls& c = cv_reader_->controls();
      Calibration* cal = settings_->mutable_calibration();
      cal->size_cv_offset -= c.size_cv;
      cal->texture_cv_offset -= c.texture_cv;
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
        mode_ = MODE_ENV_SELECT;
        candidate_ = patch()->envelope;
      }
      break;
  }
}

void Ui::OnTap(uint8_t button) {
  int8_t step = button == BUTTON_DISP ? -1 : 1;
  mode_time_ = 0;
  if (pressed_[BUTTON_FREEZE] || mode_ == MODE_ENV_SELECT) {
    // FREEZE held: envelope select, applied on release.
    if (mode_ != MODE_ENV_SELECT) {
      mode_ = MODE_ENV_SELECT;
      candidate_ = patch()->envelope;
    }
    freeze_tapped_buttons_ = true;
    candidate_ = (candidate_ + kNumEnvelopes + step) % kNumEnvelopes;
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
      if (candidate_ != patch()->envelope) {
        patch()->envelope = candidate_;
        save_pending_ = true;
        flash_time_ = 150;
        flash_red_ = false;
      }
      mode_ = MODE_PLAY;
      break;
    case MODE_VOICE_SELECT:
      patch()->voice = candidate_;
      save_pending_ = true;
      flash_time_ = 150;
      flash_red_ = false;
      mode_ = MODE_PLAY;
      break;
    case MODE_LOAD:
      if (settings_->preset_used(candidate_)) {
        uint8_t flags = patch()->flags;
        *patch() = *settings_->mutable_preset(candidate_);
        patch()->flags = flags;
        slot_ = candidate_;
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
          if (cal_max_ - cal_min_ > 0.15f) {
            cal->reso_min = cal_min_;
            cal->reso_max = cal_max_;
            cal->reso_source = RESO_SOURCE_KNOB;
          } else {
            cal->reso_source = RESO_SOURCE_FREEZE_TUNE;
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
  const Calibration& cal = settings_->calibration();
  Patch* p = patch();
  bool reso_on_freeze = cal.reso_source == RESO_SOURCE_FREEZE_TUNE;

  for (int i = 0; i < CONTROL_LAST; ++i) {
    float v = c.value[i];
    int8_t id = kLayerMap[layer_][i];
    if (layer_ == LAYER_FREEZE && i == CONTROL_TUNE && reso_on_freeze) {
      id = P_RESONANCE;
    }
    if (layer_ != LAYER_PLAY) {
      // Relative: the parameter moves with the control from where it is.
      // Only controls that were really moved (past the threshold) edit, so
      // ADC noise on the others cannot drift their parameters.
      if (!active_[i] && fabsf(v - snapshot_[i]) > kMoveThreshold) {
        active_[i] = true;
        p->p[id] = Clamp01(p->p[id] + (v - snapshot_[i]));
        last_moved_param_ = id;
        last_moved_time_ = tick_;
      } else if (active_[i]) {
        p->p[id] = Clamp01(p->p[id] + (v - last_[i]));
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
      if (caught_[i]) target = v;
    }
    last_[i] = v;
  }

  // Resonance from the IN LEVEL mod (WET CV jack), parked like the others.
  if (!reso_on_freeze) {
    float range = cal.reso_max - cal.reso_min;
    float v = range > 0.01f ? Clamp01((c.reso_raw - cal.reso_min) / range) : 0.0f;
    static float last_reso = 0.0f;
    float& target = p->p[P_RESONANCE];
    if (!reso_caught_) {
      bool crossed = (v - target) * (last_reso - target) <= 0.0f;
      if (fabsf(v - target) < kCatchWindow || crossed) reso_caught_ = true;
    }
    if (reso_caught_) target = v;
    last_reso = v;
  }

  // The live copy for the audio interrupt: the separate SIZE / TEXTURE CV
  // jacks modulate the sends.
  Patch live = *p;
  live.p[P_CLOUD_SEND] = Clamp01(live.p[P_CLOUD_SEND] + c.size_cv);
  live.p[P_CLOUD_MOOD] = Clamp01(live.p[P_CLOUD_MOOD] + c.texture_cv);
  live_ = live;
}

void Ui::UpdateCalibration() {
  const Controls& c = cv_reader_->controls();
  if (c.reso_raw < cal_min_) cal_min_ = c.reso_raw;
  if (c.reso_raw > cal_max_) cal_max_ = c.reso_raw;
}

void Ui::DoEvents() {
  if (save_pending_) {
    save_pending_ = false;
    settings_->Save();
  }
}

// Index display: LED = index % 4, colour = index / 4 (green, yellow, red,
// red/green alternating).
void Ui::ShowIndex(uint8_t index, bool on) {
  for (int i = 0; i < 4; ++i) leds_.set_status(i, 0, 0);
  if (!on) return;
  uint8_t led = index & 3;
  uint8_t bank = index >> 2;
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
      ShowIndex(candidate_, true);
      freeze_led = true;
      break;
    case MODE_CALIBRATE:
      for (int i = 0; i < 4; ++i) leds_.set_status(i, 0, 0);
      leds_.set_status(cal_step_, blink_fast ? 255 : 0, blink_fast ? 255 : 0);
      // LED 4 shows the IN LEVEL range learned so far (green once usable).
      leds_.set_status(3, 0, cal_max_ - cal_min_ > 0.15f ? 255 : 0);
      freeze_led = blink_slow;
      break;
    default:
      if (layer_ != LAYER_PLAY && last_moved_param_ >= 0
          && tick_ - last_moved_time_ < 2000) {
        // A bar of the value being edited: green (DISP) or yellow (FREEZE).
        float v = live_.p[last_moved_param_] * 4.0f;
        for (int i = 0; i < 4; ++i) {
          float x = v - i;
          uint8_t level = x >= 1.0f ? 255 : (x <= 0.0f ? 0 : static_cast<uint8_t>(x * 255.0f));
          leds_.set_status(i, layer_ == LAYER_FREEZE ? level : 0, level);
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
