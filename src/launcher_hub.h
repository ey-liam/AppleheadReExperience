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
#include <rex/types.h>
#include <rex/ui/ui_system.h>

#include "auto_updater.h"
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
  std::function<bool()> has_valid_game_root;

  std::function<bool()> get_force_virtual_kinect;
  std::function<void(bool)> set_force_virtual_kinect;
  std::function<std::string()> get_sensor_mode;
  std::function<void(const std::string&)> set_sensor_mode;
  std::function<bool()> get_mouse_cursor_control;
  std::function<void(bool)> set_mouse_cursor_control;
  std::function<bool()> get_show_virtual_hud;
  std::function<void(bool)> set_show_virtual_hud;
  std::function<bool()> get_auto_skip_intro;
  std::function<void(bool)> set_auto_skip_intro;
  std::function<bool()> get_skip_launcher;
  std::function<void(bool)> set_skip_launcher;

  std::function<bool()> get_fullscreen;
  std::function<void(bool)> set_fullscreen;
  std::function<std::string()> get_resolution_label;
  std::function<void(int)> step_resolution;
  std::function<std::string()> get_aspect_mode;
  std::function<void(int)> step_aspect_mode;
  std::function<std::string()> get_gpu_backend;
  std::function<void(int)> step_gpu_backend;
  std::function<std::string()> get_render_scale_label;
  std::function<void(int)> step_render_scale;
  std::function<std::string()> get_aa_label;
  std::function<void(int)> step_aa;
  std::function<bool()> get_frame_gen;
  std::function<void(bool)> set_frame_gen;
  std::function<std::string()> get_hdr_label;
  std::function<void(int)> step_hdr;
  std::function<std::string()> get_ao_label;
  std::function<void(int)> step_ao;
  std::function<std::string()> get_yeti_blur_label;
  std::function<void(int)> step_yeti_blur;
  std::function<std::string()> get_yeti_particles_label;
  std::function<void(int)> step_yeti_particles;
  std::function<bool()> get_yeti_reflections;
  std::function<void(bool)> set_yeti_reflections;
  std::function<bool()> get_custom_textures;
  std::function<void(bool)> set_custom_textures;
  std::function<bool()> get_texture_dump;
  std::function<void(bool)> set_texture_dump;

  std::function<std::string()> get_audio_mode_label;
  std::function<void(int)> step_audio_mode;
  std::function<std::string()> get_audio_channels_label;
  std::function<void(int)> step_audio_channels;
  std::function<rex::i32()> get_volume;
  std::function<void(int)> step_volume;

  std::function<bool()> has_pending_restart;
  std::function<void()> open_full_settings;
  std::function<void()> save_settings;
  std::function<void()> open_mods_folder;
  std::function<void()> open_textures_folder;
  std::function<void()> open_saves_folder;
  std::function<void()> open_logs_folder;
  std::function<void()> clear_shader_cache;
  std::function<std::filesystem::path()> get_exe_dir;
};

class LauncherHubDialog final : public rex::ui::DialogBase {
 public:
  void Bind(rex::ui::IUISystem* ui, rex::apu::IAudioSystem* audio, HubCallbacks callbacks);
  void ReleasePreviewMic();
  void Clear();

  HubAction GetAction() const { return action_; }
  void ResetAction() { action_ = HubAction::kStillOpen; }
  const std::vector<mods::ModEntry>& GetMods() const { return mods_; }
  void RefreshDevices();

  bool NeedsContinuousPaint() const override { return true; }
  bool Draw(ImGuiIO& io) override;

 private:
  void EnsureMicPreviewState(bool want_open);
  void PollMicPreviewLevel();
  void DrawTopBar(float w, float scale, bool es, ImFont* bold, ImFont* semibold, ImFont* mono);
  void DrawOnboarding(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                      ImFont* semibold, ImFont* regular);
  void DrawHomeTab(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                   ImFont* semibold, ImFont* regular, ImFont* mono);
  void DrawControlsTab(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                       ImFont* semibold, ImFont* regular, ImFont* mono);
  void DrawGraphicsTab(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                       ImFont* semibold, ImFont* regular);
  void DrawAudioTab(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                    ImFont* semibold, ImFont* regular);
  void DrawModsTab(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                   ImFont* semibold, ImFont* regular, ImFont* mono);
  void DrawSettingsTab(float w, float h, float scale, bool es, ImFont* title_font, ImFont* bold,
                       ImFont* semibold, ImFont* regular);
  void DrawFooterBar(float w, float h, float scale, bool es, ImFont* semibold, ImFont* mono);
  void TriggerNameEdit(bool es);

  rex::ui::IUISystem* ui_ = nullptr;
  rex::apu::IAudioSystem* audio_ = nullptr;
  HubCallbacks cb_{};
  HubAction action_ = HubAction::kStillOpen;

  int active_tab_ = 0;
  int selected_device_ = 0;
  int focused_mic_row_ = 0;

  int kinect_count_ = 0;
  std::vector<std::string> rec_devices_;
  std::vector<mods::ModEntry> mods_;
  std::chrono::steady_clock::time_point last_hw_poll_{};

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
