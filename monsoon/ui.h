// Monsoon-LNX: buttons, layers, menus, LEDs (docs/DESIGN.md 3).
//
// Buttons: DISP (top left), SAVE (top right), FREEZE (the big lit one).
//
//  PLAY            the panel as printed (patch.h, PLAY layer).
//  hold FREEZE     + TUNE: resonance; + WET / STER / FBK / RVB: the voice's
//                  parameters 2..5 (1 is the DENSITY fader). Relative.
//  hold DISP       + TUNE / WET / STER: JITR, AMOD amount, drive + width;
//                  + SIZE: the cloud reverb's high-pass. While a layer is
//                  edited the LEDs show the value in 12 steps (each LED
//                  off / green / yellow / red, left to right).
//  tap DISP / SAVE voice select: previous / next voice (LEDs show it, the
//                  sound does not change); tap FREEZE = OK, applies it.
//  long DISP (1 s) LOAD: DISP / SAVE step the 16 slots, FREEZE loads the
//                  slot's voice and voice parameters (nothing else).
//  long SAVE (1 s) SAVE: same navigation, FREEZE writes the slot and the
//                  WET CV with it.
//  WET CV jack     preset CV: a still CV recalls the slot saved at it; the
//                  voice parameters glide there over 8 s.
//  hold FREEZE     + tap DISP: next envelope (MRPH + 15 shapes, wraps around).
//  hold FREEZE     + tap SAVE: next AMOD mode (9, wraps around). Both apply at
//                  once (the LEDs show the choice) and are saved on release.
//  long FREEZE     (0.6 s, alone) shows the envelope.
//  tap FREEZE      (nothing open) a manual trigger.
//  DISP + SAVE 2 s calibration (V/OCT at 1 V and 3 V; CV zeros).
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
  MODE_AMOD_SELECT,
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
  void UpdatePresetCv();
  void RecallVoice(uint8_t slot, bool morph);
  void StopGlide(int8_t id);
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
  // Preset CV (WET jack): stillness detection, the slot it points at, and
  // the glide of the voice controls towards a recalled slot.
  float pcv_ref_;
  uint16_t pcv_still_;
  int8_t pcv_slot_;
  float glide_from_[5];
  float glide_to_[5];
  bool gliding_[5];
  uint32_t glide_time_;
  uint32_t recall_show_;  // ms the recalled slot stays on the LEDs
  uint32_t both_time_;

  uint32_t tick_;
  float cpu_load_;
  float cpu_peak_;

  DISALLOW_COPY_AND_ASSIGN(Ui);
};

}  // namespace monsoon

#endif  // MONSOON_UI_H_
