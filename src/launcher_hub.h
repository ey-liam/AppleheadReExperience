#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <rex/apu/audio_driver.h>
#include <rex/apu/audio_system.h>
#include <rex/hid/input_system.h>
#include <rex/types.h>
#include <rex/ui/ui_system.h>

#include "auto_updater.h"
#include "gamepad_host.h"
#include "mod_manager.h"

namespace applehead::hub {

enum class HubAction : rex::u8 {
  kStillOpen = 0,
  kPlay,
  kQuit,
  kRestart,
};

struct HubCallbacks {
  std::function<bool()> is_spanish;
  std::function<rex::i32()> get_game_language;
  std::function<void(rex::i32)> set_game_language;

  std::function<std::string()> get_player_name;
  std::function<void(const std::string&)> set_player_name;
  std::function<std::filesystem::path()> get_game_root;
  std::function<bool()> pick_game_root;
  std::function<bool()> pick_game_file;
  std::function<bool()> has_valid_game_root;
  std::function<std::string()> get_game_copy_error;
  std::function<std::string()> get_game_copy_badge;

  std::function<bool()> get_force_virtual_kinect;
  std::function<void(bool)> set_force_virtual_kinect;
  std::function<std::string()> get_sensor_mode;
  std::function<void(const std::string&)> set_sensor_mode;
  std::function<int()> get_webcam_index;
  std::function<void(int)> set_webcam_index;
  std::function<bool()> get_mouse_cursor_control;
  std::function<void(bool)> set_mouse_cursor_control;
  std::function<bool()> get_show_virtual_hud;
  std::function<void(bool)> set_show_virtual_hud;
  std::function<bool()> get_auto_skip_intro;
  std::function<void(bool)> set_auto_skip_intro;
  std::function<bool()> get_skip_launcher;
  std::function<void(bool)> set_skip_launcher;
  std::function<bool()> get_quit_prompt;
  std::function<void(bool)> set_quit_prompt;
  std::function<bool()> get_achievement_toasts;
  std::function<void(bool)> set_achievement_toasts;
  std::function<bool()> get_nintendo_swap_ab;
  std::function<void(bool)> set_nintendo_swap_ab;
  std::function<std::string()> get_controller_glyphs;
  std::function<void(const std::string&)> set_controller_glyphs;
  std::function<int()> get_stick_deadzone;
  std::function<void(int)> set_stick_deadzone;
  std::function<bool()> get_vibration;
  std::function<void(bool)> set_vibration;

  std::function<int()> get_display_mode;
  std::function<void(int)> set_display_mode;
  std::function<int()> get_resolution_index;
  std::function<void(int)> set_resolution_index;
  std::function<std::string()> get_resolution_label;
  std::function<int()> get_aspect_index;
  std::function<void(int)> set_aspect_index;
  std::function<bool()> get_vsync;
  std::function<void(bool)> set_vsync;
  std::function<int()> get_present_mode_index;
  std::function<void(int)> set_present_mode_index;
  std::function<int()> get_frame_limit_index;
  std::function<void(int)> set_frame_limit_index;
  std::function<int()> get_hdr_index;
  std::function<void(int)> set_hdr_index;

  std::function<int()> get_gpu_backend_index;
  std::function<void(int)> set_gpu_backend_index;
  std::function<std::string()> get_gpu_backend;
  std::function<int()> get_render_scale_index;
  std::function<void(int)> set_render_scale_index;
  std::function<int()> get_scaling_index;
  std::function<void(int)> set_scaling_index;
  std::function<int()> get_scene_scale_index;
  std::function<void(int)> set_scene_scale_index;
  std::function<int()> get_sharpness_index;
  std::function<void(int)> set_sharpness_index;
  std::function<int()> get_aa_index;
  std::function<void(int)> set_aa_index;
  std::function<bool()> get_frame_gen;
  std::function<void(bool)> set_frame_gen;
  std::function<int()> get_anisotropic_index;
  std::function<void(int)> set_anisotropic_index;
  std::function<int()> get_shadow_scale_index;
  std::function<void(int)> set_shadow_scale_index;
  std::function<int()> get_lod_bias_index;
  std::function<void(int)> set_lod_bias_index;

  std::function<int()> get_yeti_blur_index;
  std::function<void(int)> set_yeti_blur_index;
  std::function<int()> get_yeti_particles_index;
  std::function<void(int)> set_yeti_particles_index;
  std::function<bool()> get_yeti_reflections;
  std::function<void(bool)> set_yeti_reflections;
  std::function<int()> get_ao_index;
  std::function<void(int)> set_ao_index;

  std::function<bool()> get_custom_textures;
  std::function<void(bool)> set_custom_textures;
  std::function<bool()> get_texture_dump;
  std::function<void(bool)> set_texture_dump;

  std::function<std::vector<std::string>()> list_audio_output_devices;
  std::function<std::string()> get_audio_output_device;
  std::function<void(const std::string&)> set_audio_output_device;
  std::function<int()> get_audio_mode_index;
  std::function<void(int)> set_audio_mode_index;
  std::function<int()> get_audio_channels_index;
  std::function<void(int)> set_audio_channels_index;
  std::function<int()> get_volume_index;
  std::function<void(int)> set_volume_index;

  std::function<bool()> has_pending_restart;
  std::function<void()> open_full_settings;
  std::function<void()> apply_low_spec_60fps;
  std::function<void()> save_settings;
  std::function<void()> open_mods_folder;
  std::function<void()> open_textures_folder;
  std::function<void()> open_saves_folder;
  std::function<void()> open_logs_folder;
  std::function<void()> clear_shader_cache;
  std::function<std::filesystem::path()> get_exe_dir;
  std::function<std::filesystem::path()> get_data_dir;
};

class LauncherHubDialog final : public rex::ui::DialogBase {
 public:
  void Bind(rex::ui::IUISystem* ui, rex::apu::IAudioSystem* audio,
            rex::hid::IInputSystem* input, HubCallbacks callbacks);
  void ReleasePreviewMic();
  void Clear();

  HubAction GetAction() const { return action_; }
  void ResetAction() { action_ = HubAction::kStillOpen; }
  const std::vector<mods::ModEntry>& GetMods() const { return mods_; }
  void RefreshDevices();

  bool NeedsContinuousPaint() const override { return true; }
  bool Draw(ImGuiIO& io) override;

 private:
  struct NavInput {
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
    bool confirm = false;
    bool back = false;
    bool reset = false;
    bool tab_prev = false;
    bool tab_next = false;
    bool sec_prev = false;
    bool sec_next = false;
  };

  NavInput PollNavInput();
  void EnsureMicPreviewState(bool want_open);
  void PollMicPreviewLevel();
  void DrawTopBar(float w, float scale, bool es, ImFont* bold, ImFont* semibold, ImFont* mono);
  void DrawOnboarding(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                      ImFont* semibold, ImFont* regular, const NavInput& nav);
  void DrawHomeTab(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                   ImFont* semibold, ImFont* regular, ImFont* mono, const NavInput& nav);
  void DrawControlsTab(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                       ImFont* semibold, ImFont* regular, ImFont* mono, const NavInput& nav);
  void DrawModsTab(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                   ImFont* semibold, ImFont* regular, ImFont* mono, const NavInput& nav);
  void DrawSettingsTab(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                       ImFont* semibold, ImFont* regular, ImFont* mono, const NavInput& nav);
  void DrawFooterBar(float w, float h, float scale, bool es, ImFont* semibold, ImFont* mono);
  void TriggerNameEdit(bool es);

  rex::ui::IUISystem* ui_ = nullptr;
  rex::apu::IAudioSystem* audio_ = nullptr;
  rex::hid::IInputSystem* input_ = nullptr;
  HubCallbacks cb_{};
  HubAction action_ = HubAction::kStillOpen;

  int active_tab_ = 0;
  int home_focus_ = 0;
  int onboarding_focus_ = 0;
  int selected_device_ = 0;
  int controls_pane_ = 0;
  int controls_row_ = 0;
  int mods_row_ = 0;
  int settings_section_ = 2;
  int settings_pane_ = 1;
  int settings_row_ = 0;
  bool scroll_focus_into_view_ = false;

  int kinect_count_ = 0;
  int kinect_v2_count_ = 0;
  int webcam_count_ = 0;
  std::vector<std::string> webcam_devices_;
  std::vector<std::string> rec_devices_;
  std::vector<std::string> playback_devices_;
  std::vector<mods::ModEntry> mods_;
  std::chrono::steady_clock::time_point last_hw_poll_{};

  rex::u32 active_pad_slot_ = 0u;
  rex::u16 prev_pad_buttons_ = 0;
  bool prev_lt_down_ = false;
  bool prev_rt_down_ = false;
  double pad_next_repeat_s_[4] = {0.0, 0.0, 0.0, 0.0};
  applehead::pad::GamepadRumblePulse rumble_;

  std::unique_ptr<rex::apu::IAudioRecording> preview_mic_;
  std::string preview_mic_device_;
  bool preview_mic_raw_ = true;
  float mic_level_smooth_ = 0.0f;
  float mic_level_dbfs_ = -90.0f;
  std::string preview_mic_error_;
  bool cache_cleared_feedback_ = false;
  applehead::updater::AutoUpdater updater_;
};

}
