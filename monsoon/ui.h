// Monsoon-LNX: buttons, layers, menus, LEDs (docs/DESIGN.md 3).
//
// Buttons: DISP (top left), SAVE (top right), FREEZE (the big lit one).
//
//  PLAY            the panel as printed (patch.h, PLAY layer).
//  hold DISP       + move a control: the DISP layer (envelope curves, AMOD,
//                  timbre, color, width, drive). Controls change relatively.
//  hold FREEZE     + move a control: the FREEZE layer (transpose, delay,
//                  reverb, filter type, VCA depth, input level/route).
//  tap DISP / SAVE voice select: previous / next voice (LEDs show it, the
//                  sound does not change); tap FREEZE = OK, applies it.
//  long DISP (1 s) LOAD: DISP / SAVE step the 16 slots, FREEZE loads.
//  long SAVE (1 s) SAVE: same navigation, FREEZE writes the slot.
//  hold FREEZE     + tap DISP / SAVE: envelope select (AD + 15 shapes); the
//                  choice is applied when FREEZE is released.
//  tap FREEZE      (nothing open) a manual trigger.
//  DISP + SAVE 2 s calibration (V/OCT at 1 V and 3 V, IN LEVEL range).
//
// After a layer or a preset load the PLAY controls are parked: a control takes
// over its parameter again only once it passes the parameter's value.

#ifndef MONSOON_UI_H_
#define MONSOON_UI_H_

#include "stmlib/stmlib.h"

#include "clouds/drivers/leds.h"
#include "clouds/drivers/switches.h"
#include "monsoon/cv_reader.h"
#include "monsoon/dsp/engine.h"
#include "monsoon/patch.h"
#include "monsoon/settings.h"

namespace monsoon {

enum Button {
  BUTTON_DISP,
  BUTTON_SAVE,
  BUTTON_FREEZE,
  BUTTON_LAST
};

enum Layer {
  LAYER_PLAY,
  LAYER_DISP,
  LAYER_FREEZE,
  LAYER_LAST
};

enum UiMode {
  MODE_PLAY,
  MODE_VOICE_SELECT,
  MODE_LOAD,
  MODE_SAVE,
  MODE_ENV_SELECT,
  MODE_CALIBRATE,
};

class Ui {
 public:
  Ui() { }
  ~Ui() { }

  void Init(Settings* settings, CvReader* cv_reader, Engine* engine);
  void Poll();      // 1 kHz (SysTick)
  void DoEvents();  // main loop: flash writes

  // For the audio interrupt.
  inline const Patch& live_patch() const { return live_; }
  inline float resonance() const { return live_.p[P_RESONANCE]; }
  inline bool ConsumeTrigger() {
    bool t = manual_trigger_;
    manual_trigger_ = false;
    return t;
  }

  void Panic();

  // PROFILE_LOAD builds: the audio interrupt's share of its time budget.
  inline void set_cpu_load(float load) {
    cpu_load_ = load;
    if (load > cpu_peak_) cpu_peak_ = load;
  }

 private:
  void HandleButtons();
  void OnTap(uint8_t button);
  void OnLongPress(uint8_t button);
  void OnFreezeRelease();
  void UpdateParameters();
  void UpdateCalibration();
  void PaintLeds();
  void ShowIndex(uint8_t index, bool on);
  void ParkAll();
  bool AnyControlMoved() const;
  void Snapshot();
  inline Patch* patch() { return settings_->mutable_current(); }

  Settings* settings_;
  CvReader* cv_reader_;
  Engine* engine_;
  clouds::Switches switches_;
  clouds::Leds leds_;

  Patch live_;           // current + CV, read by the audio interrupt

  UiMode mode_;
  Layer layer_;
  uint32_t press_time_[BUTTON_LAST];
  bool long_done_[BUTTON_LAST];
  bool pressed_[BUTTON_LAST];
  bool layer_used_;      // the held button has been used as a layer
  bool freeze_tapped_buttons_;
  float snapshot_[CONTROL_LAST];
  float last_[CONTROL_LAST];
  bool caught_[CONTROL_LAST];
  bool active_[CONTROL_LAST];  // moved past the threshold since the button went down
  bool reso_caught_;
  int8_t last_moved_param_;
  uint32_t last_moved_time_;

  uint8_t candidate_;    // voice / slot / envelope being chosen
  uint8_t slot_;         // last loaded / saved preset
  uint32_t mode_time_;   // ms since the last action in a menu
  uint32_t flash_time_;  // confirmation flash
  bool flash_red_;
  bool manual_trigger_;
  volatile bool save_pending_;

  uint8_t cal_step_;
  float cal_c1_;
  float cal_min_, cal_max_;
  uint32_t both_time_;

  uint32_t tick_;
  float cpu_load_;
  float cpu_peak_;

  DISALLOW_COPY_AND_ASSIGN(Ui);
};

}  // namespace monsoon

#endif  // MONSOON_UI_H_
