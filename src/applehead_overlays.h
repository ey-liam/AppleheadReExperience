#pragma once

#include <functional>
#include <string>

#include <imgui.h>

#include <rex/hid/input_system.h>
#include <rex/ui/ui_system.h>

#include "gamepad_host.h"

namespace applehead::overlays {

struct OverlayCallbacks {
  std::function<bool()> is_spanish;
  std::function<std::string()> get_sensor_mode;
  std::function<void(const std::string&)> set_sensor_mode;
  std::function<void()> open_advanced_settings;
  std::function<void()> continue_original_credits;
};

class AppleheadModalOverlays {
 public:
  void Bind(rex::ui::IUISystem* ui, rex::hid::IInputSystem* input, OverlayCallbacks callbacks);
  void Clear();

  void OpenKinectTuner(bool from_game_guide = false);
  void OpenRecompCredits();
  void CloseAll();

  bool IsAnyOpen() const { return kinect_tuner_open_ || credits_open_; }
  bool IsKinectTunerOpen() const { return kinect_tuner_open_; }
  bool IsCreditsOpen() const { return credits_open_; }

  void Draw(ImGuiIO& io);

 private:
  void SetModalOpen(bool kinect_open, bool credits_open, bool from_game_guide = false);
  void DrawKinectTuner(ImGuiIO& io, bool es);
  void DrawRecompCredits(ImGuiIO& io, bool es);

  rex::ui::IUISystem* ui_ = nullptr;
  rex::hid::IInputSystem* input_ = nullptr;
  OverlayCallbacks cb_{};

  bool kinect_tuner_open_ = false;
  bool credits_open_ = false;
  bool holding_ui_block_ = false;
  bool guide_ui_notified_ = false;
  bool show_depth_view_ = false;
  float credits_scroll_y_ = 0.0f;
  bool credits_manual_scroll_ = false;
  int tuner_focus_ = 0;
  rex::u16 prev_pad_buttons_ = 0;
  double pad_next_repeat_s_[4] = {0.0, 0.0, 0.0, 0.0};
  rex::u32 active_pad_slot_ = 0u;
  applehead::pad::GamepadRumblePulse rumble_;
};

}
