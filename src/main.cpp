#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <sys/wait.h>
#include <unistd.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <imgui.h>

#include <rex/app/title_app.h>
#include <rex/apu/audio_system.h>
#include <rex/gpu/graphics_system.h>
#include <rex/hid/input_system.h>
#include <rex/hid/pad.h>
#include <rex/kernel/title_paths.h>
#include <rex/logging/log_category.h>
#include <rex/path_settings.h>
#include <rex/result.h>
#include <rex/setting.h>
#include <rex/settings_registry.h>
#include <rex/string/text.h>
#include <rex/ui/dialog.h>
#include <rex/ui/game_menu.h>
#include <rex/ui/style.h>
#include <rex/ui/ui_system.h>
#include <rex/utility.h>
#include <rex/xam/user_profile.h>

#include <native_x_renderer/native_x_renderer.h>

#include "applehead_gfx_hooks.h"
#include "applehead_overlays.h"
#include "auto_updater.h"
#include "game_copy_validator.h"
#include "gamepad_host.h"
#include "generated/default/AppleheadReExperience_init.h"
#include "kinect_nui_bridge.h"
#include "launcher_hub.h"
#include "mod_manager.h"
#include "native_x_renderer_profile.h"
#include "recomp_achievements_bridge.h"
#include "runtime_prereqs.h"
#include "shape360_menu_mod.h"
#include "version.h"
#include "webcam_tracker.h"

namespace {

class AppleheadSettings final : public rex::SettingOwner {
 public:
  AppleheadSettings() : SettingOwner("applehead") {}

  REX_SETTING(bool, force_virtual_kinect, false,
              "Use Virtual Kinect (mouse/keyboard) even if a physical sensor is connected");
  REX_SETTING(std::string, sensor_mode, "kinect_v1",
              "Preferred motion sensor mode: kinect_v1, kinect_v2, webcam, or virtual");
  REX_SETTING(rex::i32, webcam_index, 0,
              "Preferred webcam device index (0 = first detected camera)");
  REX_SETTING(bool, auto_skip_intro, false,
              "Automatically perform a virtual hand wave during the opening attract video");
  REX_SETTING(bool, auto_start_title, false,
              "Automatically wave on the title screen to enter the main menu (Virtual Kinect)",
              rex::kNoSave);
  REX_SETTING(bool, mouse_cursor_control, true,
              "Control the Virtual Kinect hand cursor with the mouse inside the game window");
  REX_SETTING(bool, show_virtual_hud, true,
              "Show the Virtual Kinect hand reticle and clickable toolbar on screen");
  REX_SETTING(std::string, aspect_mode, "auto",
              "Render aspect ratio mode: auto, stretch, 16:9, 16:10, 21:9, 32:9, or 4:3");
  REX_SETTING(rex::i32, game_language, 0,
              "Xbox 360 title XLanguage ID (0 = Follow system language, 5 = Spanish, 1 = English)");
  REX_SETTING(std::string, player_name, "",
              "Custom Xbox 360 profile display name (up to 15 ASCII chars; empty = User)");
  REX_SETTING(std::string, perf_profile, "performance",
              "GPU performance profile: performance, balanced, or accurate");
  REX_SETTING(std::string, gpu_backend, "native",
              "Graphics backend: native (NativeXRenderer Vulkan), d3d12, or vulkan");
  REX_SETTING(std::string, audio_output_device, "",
              "Preferred Windows audio output device name (empty = system default)");
  REX_SETTING(std::string, audio_channels, "auto",
              "Audio channel mix: auto, stereo, or mono");
  REX_SETTING(bool, audio_low_latency, false,
              "Legacy low-latency toggle (superseded by audio_mode)");
  REX_SETTING(std::string, audio_mode, "stable",
              "Audio timing profile: stable (recommended, anti-stutter), balanced, or low_latency");
  REX_SETTING(bool, custom_textures, true,
              "Load external HD texture packs from textures/ beside the executable");
  REX_SETTING(std::string, hdr_mode, "off",
              "HDR output mode: off (SDR) or auto_hdr (DXGI Swapchain for Windows Auto HDR / RTX HDR)");
  REX_SETTING(std::string, yeti_blur_mode, "original",
              "Yeti post-processing mode: original, reduced, or off");
  REX_SETTING(std::string, yeti_particles, "normal",
              "Yeti stage particle density: off, reduced, normal, or ultra");
  REX_SETTING(bool, yeti_reflections, true,
              "Enable Yeti planar floor reflection pass");
  REX_SETTING(bool, skip_launcher, false,
              "Skip the Pre-Launch Hub and boot straight into the game");
  REX_SETTING(bool, nintendo_swap_ab, true,
              "Swap A/B confirm and back buttons to match Nintendo controller labels");
  REX_SETTING(std::string, controller_glyphs, "auto",
              "Controller button prompts: auto, xbox, playstation, nintendo, or keyboard");
  REX_SETTING(rex::i32, stick_deadzone_pct, 22,
              "Analog stick deadzone percentage (10 to 50)");
  REX_SETTING(std::string, mic_device, "default",
              "Singing microphone: '' (disabled), 'default' (Windows default), or device name");
  REX_SETTING(bool, log_menu_buttons, false,
              "Diagnostic logging of active radial menu widgets",
              rex::kNoSave);
  REX_SETTING(bool, test_camera_silhouette, false,
              "Diagnostic synthetic player silhouette for GPU Player Projection verification",
              rex::kNoSave);
};

template <typename T>
void ApplyRuntimeSetting(rex::Setting<T>& setting, const T& value) {
  if (auto r = setting.Set(rex::SettingLayer::kRuntime, value); !r) {
    REXLOG_WARN("Failed to update {}: {}", setting.GetName(), r.error().GetDescription());
  }
}

void ApplyRegistryText(rex::SettingLayer layer, std::string_view name, std::string_view text) {
  if (auto r = REX_SETTINGS().SetText(layer, name, text); !r) {
    REXLOG_WARN("Failed to set {}='{}': {}", name, text, r.error().GetDescription());
  }
}

bool IsTemporalUpscalerMode(std::string_view aa) {
  return aa == "dlaa" || aa.rfind("fsr_", 0) == 0 || aa.rfind("dlss_", 0) == 0;
}

void ApplyAntialiasingMode(std::string_view aa, rex::SettingLayer layer) {
  ApplyRegistryText(layer, "native_x_renderer.antialiasing", aa);
  if (IsTemporalUpscalerMode(aa)) {
    ApplyRegistryText(layer, "native_x_renderer.scene_scale", "0");
  } else {
    ApplyRegistryText(layer, "native_x_renderer.frame_generation", "false");
  }
}

void ApplyAspectMode(std::string_view mode, rex::SettingLayer layer,
                     bool include_native_startup = true, bool native_backend_active = false) {
  if (mode == "stretch") {
    ApplyRegistryText(layer, "gpu.xenos.present_letterbox", "false");
    ApplyRegistryText(layer, "gpu.xenos.present_aspect", "");
    ApplyRegistryText(layer, "ui.aspect_ratio", "stretch");
    if (include_native_startup) {
      ApplyRegistryText(layer, "native_x_renderer.fill_screen", "true");
      ApplyRegistryText(layer, "native_x_renderer.aspect", "0");
    }
  } else if (mode == "16:9" || mode == "16:10" || mode == "21:9" || mode == "32:9" ||
             mode == "4:3") {
    ApplyRegistryText(layer, "gpu.xenos.present_letterbox", "true");
    ApplyRegistryText(layer, "gpu.xenos.present_aspect", mode == "32:9" ? "21:9" : mode);
    ApplyRegistryText(layer, "ui.aspect_ratio",
                      native_backend_active ? "stretch" : (mode == "32:9" ? "stretch" : mode));
    if (include_native_startup) {
      if (mode == "16:10") {
        ApplyRegistryText(layer, "native_x_renderer.fill_screen", "true");
        ApplyRegistryText(layer, "native_x_renderer.aspect", "1.6");
      } else if (mode == "21:9") {
        ApplyRegistryText(layer, "native_x_renderer.fill_screen", "true");
        ApplyRegistryText(layer, "native_x_renderer.aspect", "2.3889");
      } else if (mode == "32:9") {
        ApplyRegistryText(layer, "native_x_renderer.fill_screen", "true");
        ApplyRegistryText(layer, "native_x_renderer.aspect", "3.5556");
      } else if (mode == "4:3") {
        ApplyRegistryText(layer, "native_x_renderer.fill_screen", "true");
        ApplyRegistryText(layer, "native_x_renderer.aspect", "1.3333");
      } else {
        ApplyRegistryText(layer, "native_x_renderer.fill_screen", "false");
        ApplyRegistryText(layer, "native_x_renderer.aspect", "0");
      }
    }
  } else {
    ApplyRegistryText(layer, "gpu.xenos.present_letterbox", "true");
    ApplyRegistryText(layer, "gpu.xenos.present_aspect", "");
    ApplyRegistryText(layer, "ui.aspect_ratio", "stretch");
    if (include_native_startup) {
      ApplyRegistryText(layer, "native_x_renderer.fill_screen", "false");
      ApplyRegistryText(layer, "native_x_renderer.aspect", "0");
    }
  }
}

void ApplyPerfProfileSettings(std::string_view profile, rex::SettingLayer layer,
                              bool include_init_only) {
  if (profile == "accurate") {
    if (include_init_only) {
      ApplyRegistryText(layer, "gpu.d3d12.render_target_path", "");
    }
    ApplyRegistryText(layer, "gpu.d3d12.queue_priority", "1");
    ApplyRegistryText(layer, "gpu.xenos.readback_memexport", "true");
    ApplyRegistryText(layer, "gpu.xenos.native_2x_msaa", "true");
    ApplyRegistryText(layer, "gpu.xenos.clear_memory_page_state", "true");
    ApplyRegistryText(layer, "gpu.xenos.render_target_draw_clears", "false");
  } else if (profile == "balanced") {
    if (include_init_only) {
      ApplyRegistryText(layer, "gpu.d3d12.render_target_path", "rtv");
    }
    ApplyRegistryText(layer, "gpu.d3d12.queue_priority", "1");
    ApplyRegistryText(layer, "gpu.xenos.readback_memexport", "false");
    ApplyRegistryText(layer, "gpu.xenos.native_2x_msaa", "true");
    ApplyRegistryText(layer, "gpu.xenos.clear_memory_page_state", "true");
    ApplyRegistryText(layer, "gpu.xenos.render_target_draw_clears", "false");
  } else {

    if (include_init_only) {
      ApplyRegistryText(layer, "gpu.d3d12.render_target_path", "rtv");
    }
    ApplyRegistryText(layer, "gpu.d3d12.queue_priority", "2");
    ApplyRegistryText(layer, "gpu.xenos.readback_memexport", "false");
    ApplyRegistryText(layer, "gpu.xenos.native_2x_msaa", "false");
    ApplyRegistryText(layer, "gpu.xenos.clear_memory_page_state", "false");
    ApplyRegistryText(layer, "gpu.xenos.render_target_draw_clears", "true");
  }
}

void ApplyAudioInitSettings(std::string_view output_device, std::string_view channels,
                            std::string_view audio_mode, rex::SettingLayer layer) {
  ApplyRegistryText(layer, "apu.output_device", output_device);
  const bool stereo_fold = (channels == "stereo" || channels == "mono");
  const std::string_view chan_mode =
      (channels == "stereo" || channels == "mono") ? channels : "auto";
  ApplyRegistryText(layer, "apu.channels", chan_mode);
  ApplyRegistryText(layer, "apu.force_stereo", stereo_fold ? "true" : "false");

  ApplyRegistryText(layer, "apu.thread_priority", "true");
  ApplyRegistryText(layer, "apu.keep_time", "true");
  ApplyRegistryText(layer, "apu.keep_time_device_gaps", "true");

  if (audio_mode == "low_latency") {
    ApplyRegistryText(layer, "apu.wasapi_exclusive", "true");
    ApplyRegistryText(layer, "apu.max_queued_frames", "6");
    ApplyRegistryText(layer, "apu.callback_min_interval_us", "2000");
  } else if (audio_mode == "balanced") {
    ApplyRegistryText(layer, "apu.wasapi_exclusive", "false");
    ApplyRegistryText(layer, "apu.max_queued_frames", "8");
    ApplyRegistryText(layer, "apu.callback_min_interval_us", "2500");
  } else {

    ApplyRegistryText(layer, "apu.wasapi_exclusive", "false");
    ApplyRegistryText(layer, "apu.max_queued_frames", "12");
    ApplyRegistryText(layer, "apu.callback_min_interval_us", "2500");
  }
}

applehead::gfx::YetiBlurMode ParseYetiBlurMode(std::string_view text) {
  if (text == "no_postfx" || text == "off") {
    return applehead::gfx::YetiBlurMode::kOff;
  }
  if (text == "reduced") {
    return applehead::gfx::YetiBlurMode::kReduced;
  }
  return applehead::gfx::YetiBlurMode::kOriginal;
}

applehead::gfx::YetiParticleMode ParseYetiParticleMode(std::string_view text) {
  if (text == "off") {
    return applehead::gfx::YetiParticleMode::kOff;
  }
  if (text == "reduced") {
    return applehead::gfx::YetiParticleMode::kReduced;
  }
  if (text == "ultra") {
    return applehead::gfx::YetiParticleMode::kUltra;
  }
  return applehead::gfx::YetiParticleMode::kNormal;
}

void ApplyHdrInitSettings(std::string_view hdr_mode, rex::SettingLayer layer) {
  if (hdr_mode == "auto_hdr") {
    ApplyRegistryText(layer, "native_x_renderer.nvidia_present_method", "dxgi");
  } else {
    ApplyRegistryText(layer, "native_x_renderer.nvidia_present_method", "");
  }
}

std::string_view TrimAscii(std::string_view sv) {
  while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) {
    sv.remove_prefix(1);
  }
  while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) {
    sv.remove_suffix(1);
  }
  return sv;
}

std::string ReadSavedSectionSetting(const std::filesystem::path& config_path,
                                    std::string_view target_section, std::string_view target_key,
                                    std::string_view fallback) {
  std::error_code ec;
  if (config_path.empty() || !std::filesystem::exists(config_path, ec)) {
    return std::string(fallback);
  }
  std::ifstream in(config_path);
  if (!in.is_open()) {
    return std::string(fallback);
  }
  bool in_section = false;
  std::string line;
  while (std::getline(in, line)) {
    const std::string_view trimmed = TrimAscii(line);
    if (trimmed.empty() || trimmed.front() == '#') {
      continue;
    }
    if (trimmed.front() == '[') {
      const auto close = trimmed.find(']');
      const std::string_view sec =
          (close != std::string_view::npos) ? TrimAscii(trimmed.substr(1, close - 1)) : "";
      in_section = (sec == target_section);
      continue;
    }
    if (!in_section) {
      continue;
    }
    const size_t eq = trimmed.find('=');
    if (eq == std::string_view::npos) {
      continue;
    }
    if (TrimAscii(trimmed.substr(0, eq)) != target_key) {
      continue;
    }
    std::string_view val = TrimAscii(trimmed.substr(eq + 1));
    if (val.size() >= 2 &&
        ((val.front() == '\'' && val.back() == '\'') ||
         (val.front() == '"' && val.back() == '"'))) {
      return std::string(val.substr(1, val.size() - 2));
    }
    const size_t hash = val.find('#');
    if (hash != std::string_view::npos) {
      val = TrimAscii(val.substr(0, hash));
    }
    return std::string(val);
  }
  return std::string(fallback);
}

std::string ReadSavedAppleheadSetting(const std::filesystem::path& config_path,
                                      std::string_view target_key, std::string_view fallback) {
  return ReadSavedSectionSetting(config_path, "applehead", target_key, fallback);
}

std::filesystem::path GetExecutableDir() {
#ifdef _WIN32
  wchar_t exe_buf[MAX_PATH] = {};
  const DWORD len = GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
  if (len > 0 && len < MAX_PATH) {
    return std::filesystem::path(exe_buf).parent_path().lexically_normal();
  }
#elif defined(__APPLE__)
  uint32_t sz = 0;
  _NSGetExecutablePath(nullptr, &sz);
  if (sz > 0) {
    std::string buf(sz, '\0');
    if (_NSGetExecutablePath(buf.data(), &sz) == 0) {
      std::error_code ec;
      return std::filesystem::weakly_canonical(std::filesystem::path(buf.c_str()), ec)
          .parent_path()
          .lexically_normal();
    }
  }
#elif defined(__linux__)
  std::error_code ec;
  const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (!ec && !exe.empty()) {
    return exe.parent_path().lexically_normal();
  }
#endif
  std::error_code ec;
  return std::filesystem::current_path(ec).lexically_normal();
}

std::filesystem::path RecompLauncherDataDir() {
#ifdef _WIN32
  for (const char* var : {"RECOMPLAUNCHER_DATA", "QUIVER_DATA"}) {
    char* env = nullptr;
    size_t len = 0;
    if (_dupenv_s(&env, &len, var) == 0 && env != nullptr) {
      const bool non_empty = (*env != '\0');
      std::filesystem::path out = non_empty ? std::filesystem::path(env) : std::filesystem::path();
      std::free(env);
      if (non_empty) {
        return out;
      }
    }
  }
  return GetExecutableDir() / "data";
#else
  for (const char* var : {"RECOMPLAUNCHER_DATA", "QUIVER_DATA"}) {
    if (const char* env = std::getenv(var); env && *env) {
      return std::filesystem::path(env);
    }
  }
  return GetExecutableDir() / "data";
#endif
}

std::filesystem::path GetUserDataRoot() {
  const auto exe_dir = GetExecutableDir();
  std::error_code ec;
  if (!exe_dir.empty() && std::filesystem::exists(exe_dir / "portable.txt", ec)) {
    return exe_dir;
  }
  if (applehead::updater::IsManagedByRecompLauncher()) {
    const auto data_dir = RecompLauncherDataDir();
    if (!data_dir.empty()) {
      return data_dir;
    }
  }
  return exe_dir;
}

void EnsureCustomTexturesFolderAndGuide(const std::filesystem::path& docs_root,
                                        const std::filesystem::path& data_root) {
  if (data_root.empty()) {
    return;
  }
  std::error_code ec;
  const auto tex_dir = data_root / "textures";
  std::filesystem::create_directories(tex_dir, ec);
  const auto dst = tex_dir / "LEEME-TEXTURAS.txt";
  const auto src = docs_root / "docs" / "LEEME-TEXTURAS.txt";
  if (!std::filesystem::exists(dst, ec) && std::filesystem::is_regular_file(src, ec)) {
    std::filesystem::copy_file(src, dst, ec);
  }
}

void ApplyMonochromeIceTheme(rex::ui::IUISystem& ui) {
  auto& d = ui.GetStyle().dialog;
  d.background = rex::ui::Color::FromRGB8(0x0B0F17, 0.90f);
  d.raised = rex::ui::Color::FromRGB8(0x16202F);
  d.hover = rex::ui::Color::FromRGB8(0x223045);
  d.border = rex::ui::Color::FromRGB8(0xD8ECFF, 0.16f);
  d.text = rex::ui::Color::FromRGB8(0xF5F9FD);
  d.muted = rex::ui::Color::FromRGB8(0xB4C8DE);
  d.dim = rex::ui::Color::FromRGB8(0x7E96B2);
  d.accent = rex::ui::Color::FromRGB8(0xCDE7FF);
  d.on_accent = rex::ui::Color::FromRGB8(0x0B1522);
  d.success = rex::ui::Color::FromRGB8(0xBCE3FF);
  ui.GetStyle().toast.title = rex::ui::Color::FromRGB8(0xCDE7FF);
}

#ifdef _WIN32
std::string WideToUtf8(const wchar_t* wide) {
  if (!wide || !*wide) {
    return {};
  }
  const int needed = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
  if (needed <= 1) {
    return {};
  }
  std::string out(static_cast<size_t>(needed - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), needed, nullptr, nullptr);
  return out;
}

std::vector<std::string> ListWindowsAudioPlaybackDevices() {
  std::vector<std::string> names;
  const HRESULT hr_co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool need_uninit = (hr_co == S_OK || hr_co == S_FALSE);

  IMMDeviceEnumerator* enumerator = nullptr;
  if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                 IID_PPV_ARGS(&enumerator))) &&
      enumerator) {
    IMMDeviceCollection* collection = nullptr;
    if (SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection)) &&
        collection) {
      UINT count = 0;
      if (SUCCEEDED(collection->GetCount(&count))) {
        for (UINT i = 0; i < count; ++i) {
          IMMDevice* dev = nullptr;
          if (SUCCEEDED(collection->Item(i, &dev)) && dev) {
            IPropertyStore* props = nullptr;
            if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
              PROPVARIANT pv;
              PropVariantInit(&pv);
              if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) &&
                  pv.vt == VT_LPWSTR && pv.pwszVal) {
                std::string friendly = WideToUtf8(pv.pwszVal);
                if (!friendly.empty() &&
                    std::find(names.begin(), names.end(), friendly) == names.end()) {
                  names.push_back(std::move(friendly));
                }
              }
              PropVariantClear(&pv);
              props->Release();
            }
            dev->Release();
          }
        }
      }
      collection->Release();
    }
    enumerator->Release();
  }

  if (need_uninit) {
    CoUninitialize();
  }
  return names;
}

void OpenFolderInExplorer(const std::filesystem::path& path) {
  std::error_code ec;
  std::filesystem::create_directories(path, ec);
  ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
#else
std::vector<std::string> ListWindowsAudioPlaybackDevices() {
  return {};
}

void OpenFolderInExplorer(const std::filesystem::path& path) {
  std::error_code ec;
  std::filesystem::create_directories(path, ec);
  const std::string p = rex::string::PathToUTF8(path);
  if (p.empty()) {
    return;
  }
  std::thread([p]() {
    const pid_t pid = fork();
    if (pid == 0) {
#ifdef __APPLE__
      const char* exe = "open";
#else
      const char* exe = "xdg-open";
#endif
      char* const argv[] = {const_cast<char*>(exe), const_cast<char*>(p.c_str()), nullptr};
      execvp(exe, argv);
      _exit(127);
    }
    if (pid > 0) {
      int st = 0;
      waitpid(pid, &st, 0);
    }
  }).detach();
}
#endif

applehead::nui::SensorModePreference ParseSensorModePreference(std::string_view mode) {
  if (mode == "kinect_v2") {
    return applehead::nui::SensorModePreference::kKinectV2;
  }
  if (mode == "webcam") {
    return applehead::nui::SensorModePreference::kWebcam;
  }
  if (mode == "virtual") {
    return applehead::nui::SensorModePreference::kVirtual;
  }
  return applehead::nui::SensorModePreference::kKinectV1;
}

bool HasDefaultXex(const std::filesystem::path& dir) {
  std::error_code ec;
  return !dir.empty() && std::filesystem::is_regular_file(dir / "Default.xex", ec);
}

std::filesystem::path FindDefaultGameRoot() {
  std::vector<std::filesystem::path> bases;
  if (const auto exe_dir = GetExecutableDir(); !exe_dir.empty()) {
    bases.push_back(exe_dir);
  }
  std::error_code ec;
  const auto cwd = std::filesystem::current_path(ec);
  if (!cwd.empty()) {
    bases.push_back(cwd);
  }

  for (const auto& base : bases) {
    if (HasDefaultXex(base / "assets")) {
      return (base / "assets").lexically_normal();
    }
    if (HasDefaultXex(base)) {
      return base.lexically_normal();
    }
    auto cur = base;
    for (int depth = 0; depth < 5; ++depth) {
      const auto parent = cur.parent_path();
      if (parent.empty() || parent == cur) {
        break;
      }
      if (HasDefaultXex(parent / "assets")) {
        return (parent / "assets").lexically_normal();
      }
      cur = parent;
    }
  }
  return {};
}

std::string NormalizeResPreset(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  for (char c : value) {
    const unsigned char uc = static_cast<unsigned char>(c);
    if (!std::isspace(uc)) {
      out.push_back(static_cast<char>(std::tolower(uc)));
    }
  }
  return out;
}

rex::i32 ParseIntOr(std::string_view text, rex::i32 fallback) {
  rex::i32 out = fallback;
  const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
  if (ec != std::errc{} || ptr != text.data() + text.size()) {
    return fallback;
  }
  return out;
}

double ParseDoubleOr(std::string_view text, double fallback) {
  double out = fallback;
  const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
  if (ec != std::errc{} || ptr != text.data() + text.size()) {
    return fallback;
  }
  return out;
}

std::string GetRegistryTextOr(std::string_view key, std::string_view fallback) {
  if (auto found = REX_SETTINGS().Find(key); found && *found) {
    return (*found)->GetText();
  }
  return std::string(fallback);
}

bool GetRegistryBoolOr(std::string_view key, bool fallback) {
  if (auto found = REX_SETTINGS().Find(key); found && *found) {
    return (*found)->GetText() != "false";
  }
  return fallback;
}

template <size_t N>
rex::i32 FindStringIndex(const std::array<const char*, N>& items, std::string_view val,
                         rex::i32 fallback = 0) {
  for (size_t i = 0; i < N; ++i) {
    if (val == items[i]) {
      return static_cast<rex::i32>(i);
    }
  }
  return fallback;
}

enum class HudIconKind {
  kSettings,
  kKinect,
  kPause,
  kSkip,
};

bool DrawHudIconButton(const char* id, HudIconKind kind, float btn_sz, float scale,
                       bool has_status_dot, ImU32 status_dot_col, const char* tooltip,
                       ImFont* ui_font, bool& out_hovered, ImVec2& out_tip_anchor,
                       const char*& out_tip_text) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p0 = ImGui::GetCursorScreenPos();
  const ImVec2 p1(p0.x + btn_sz, p0.y + btn_sz);
  const bool clicked = ImGui::InvisibleButton(id, ImVec2(btn_sz, btn_sz));
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();
  out_hovered = out_hovered || hovered;

  const ImU32 bg = active ? IM_COL32(52, 78, 114, 245)
                          : (hovered ? IM_COL32(34, 52, 78, 235) : IM_COL32(20, 29, 44, 185));
  const ImU32 stroke = hovered ? IM_COL32(215, 236, 255, 220) : IM_COL32(175, 210, 242, 48);
  const ImU32 icon_col = hovered ? IM_COL32(246, 251, 255, 255) : IM_COL32(212, 230, 248, 235);
  const float rnd = 8.0f * scale;
  dl->AddRectFilled(p0, p1, bg, rnd);
  dl->AddRect(p0, p1, stroke, rnd, 0, hovered ? 1.4f : 1.0f);

  const ImVec2 c(p0.x + btn_sz * 0.5f, p0.y + btn_sz * 0.5f);
  if (kind == HudIconKind::kSettings) {
    const float r_ring = 5.4f * scale;
    const float r_in = 6.2f * scale;
    const float r_out = 8.6f * scale;
    for (int i = 0; i < 8; ++i) {
      const float a = static_cast<float>(i) * (3.14159265f * 0.25f);
      const float ca = std::cos(a);
      const float sa = std::sin(a);
      dl->AddLine(ImVec2(c.x + ca * r_in, c.y + sa * r_in),
                  ImVec2(c.x + ca * r_out, c.y + sa * r_out), icon_col, 2.3f * scale);
    }
    dl->AddCircle(c, r_ring, icon_col, 20, 2.0f * scale);
    dl->AddCircleFilled(c, 2.1f * scale, IM_COL32(16, 24, 36, 240), 12);
  } else if (kind == HudIconKind::kKinect) {
    const float bw = 9.4f * scale;
    const float bh = 2.6f * scale;
    const float bar_y = c.y - 2.6f * scale;
    dl->AddRectFilled(ImVec2(c.x - bw, bar_y - bh), ImVec2(c.x + bw, bar_y + bh), icon_col,
                      2.3f * scale);
    dl->AddRectFilled(ImVec2(c.x - 1.3f * scale, bar_y + bh - 0.5f),
                      ImVec2(c.x + 1.3f * scale, bar_y + bh + 3.2f * scale), icon_col, 0.5f);
    dl->AddRectFilled(ImVec2(c.x - 5.2f * scale, c.y + 3.8f * scale),
                      ImVec2(c.x + 5.2f * scale, c.y + 5.8f * scale), icon_col, 1.2f * scale);
    const ImU32 dark_lens = IM_COL32(16, 24, 38, 255);
    dl->AddCircleFilled(ImVec2(c.x - 4.8f * scale, bar_y), 1.3f * scale, dark_lens, 10);
    dl->AddCircleFilled(ImVec2(c.x + 0.5f * scale, bar_y), 1.8f * scale, dark_lens, 12);
    dl->AddCircleFilled(ImVec2(c.x + 5.1f * scale, bar_y), 1.2f * scale, dark_lens, 10);
    if (has_status_dot) {
      dl->AddCircleFilled(ImVec2(p1.x - 4.5f * scale, p0.y + 4.5f * scale), 2.7f * scale,
                          status_dot_col, 12);
    }
  } else if (kind == HudIconKind::kPause) {
    const float bar_w = 3.0f * scale;
    const float bar_h = 6.2f * scale;
    const float gap = 2.6f * scale;
    dl->AddRectFilled(ImVec2(c.x - gap - bar_w, c.y - bar_h),
                      ImVec2(c.x - gap, c.y + bar_h), icon_col, 1.2f * scale);
    dl->AddRectFilled(ImVec2(c.x + gap, c.y - bar_h),
                      ImVec2(c.x + gap + bar_w, c.y + bar_h), icon_col, 1.2f * scale);
  } else if (kind == HudIconKind::kSkip) {
    const float th = 5.4f * scale;
    const float x0 = c.x - 7.4f * scale;
    const float x1 = c.x - 1.6f * scale;
    const float x2 = c.x + 4.2f * scale;
    dl->AddTriangleFilled(ImVec2(x0, c.y - th), ImVec2(x0, c.y + th), ImVec2(x1, c.y), icon_col);
    dl->AddTriangleFilled(ImVec2(x1, c.y - th), ImVec2(x1, c.y + th), ImVec2(x2, c.y), icon_col);
    dl->AddRectFilled(ImVec2(x2 + 1.0f * scale, c.y - th),
                      ImVec2(x2 + 3.2f * scale, c.y + th), icon_col, 1.0f * scale);
  }

  if (hovered && tooltip && *tooltip) {
    out_tip_anchor = ImVec2(p0.x, p1.y + 6.0f * scale);
    out_tip_text = tooltip;
  }
  (void)ui_font;
  return clicked;
}

class VirtualKinectHudDialog final : public rex::ui::DialogBase {
 public:
  void Bind(rex::ui::IUISystem* ui, rex::gpu::IGraphicsSystem* graphics,
            rex::hid::IInputSystem* input, AppleheadSettings* settings,
            applehead::overlays::AppleheadModalOverlays* modal_overlays,
            std::function<bool()> is_spanish) {
    ui_ = ui;
    graphics_ = graphics;
    input_ = input;
    settings_ = settings;
    modal_overlays_ = modal_overlays;
    is_spanish_fn_ = std::move(is_spanish);
  }

  void SetSuppressed(bool suppressed) { suppressed_ = suppressed; }

  void RequestImGuiTextureReset() {
    reset_imgui_textures_pending_.store(true, std::memory_order_release);
  }

  void EnqueueUiAction(std::function<void()> fn) {
    std::lock_guard<std::mutex> lock(pending_mtx_);
    pending_actions_.push_back(std::move(fn));
  }

  void Clear() {
    rumble_.Stop(input_);
    applehead::nui::SetHudPointerCaptured(false);
    suppressed_ = false;
    reset_imgui_textures_pending_.store(false, std::memory_order_relaxed);
    main_menu_seen_ever_ = false;
    ui_ = nullptr;
    graphics_ = nullptr;
    input_ = nullptr;
    settings_ = nullptr;
    modal_overlays_ = nullptr;
    is_spanish_fn_ = {};
    std::lock_guard<std::mutex> lock(pending_mtx_);
    pending_actions_.clear();
  }

  bool NeedsContinuousPaint() const override { return true; }

  bool Draw(ImGuiIO& io) override {
    if (reset_imgui_textures_pending_.exchange(false, std::memory_order_acq_rel)) {
      if (ImGui::GetCurrentContext()) {
        for (ImTextureData* tex : ImGui::GetPlatformIO().Textures) {
          if (tex && tex->Status == ImTextureStatus_OK) {
            tex->SetTexID(ImTextureID_Invalid);
            tex->SetStatus(ImTextureStatus_WantCreate);
          }
        }
      }
    }
    {
      std::vector<std::function<void()>> actions;
      {
        std::lock_guard<std::mutex> lock(pending_mtx_);
        actions.swap(pending_actions_);
      }
      for (auto& fn : actions) {
        if (fn) fn();
      }
    }
    applehead::achievements::TickFrame(ui_);
    if (suppressed_ || !ui_ || !settings_) {
      rumble_.Stop(input_);
      applehead::nui::SetHudPointerCaptured(false);
      return true;
    }

    if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f) {
      applehead::nui::SetHudPointerCaptured(false);
      return true;
    }

#ifndef _WIN32
    {
      applehead::nui::HostInputSnapshot snap{};
      snap.focused = true;
      snap.f2_down = ImGui::IsKeyDown(ImGuiKey_F2);
      snap.y_down = ImGui::IsKeyDown(ImGuiKey_Y);
      snap.p_down = ImGui::IsKeyDown(ImGuiKey_P);
      snap.space_down = ImGui::IsKeyDown(ImGuiKey_Space);
      snap.enter_down =
          ImGui::IsKeyDown(ImGuiKey_Enter) || ImGui::IsKeyDown(ImGuiKey_KeypadEnter);
      snap.w_down = ImGui::IsKeyDown(ImGuiKey_W);
      snap.left_mouse_down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
      snap.left_down = ImGui::IsKeyDown(ImGuiKey_LeftArrow);
      snap.right_down = ImGui::IsKeyDown(ImGuiKey_RightArrow);
      snap.up_down = ImGui::IsKeyDown(ImGuiKey_UpArrow);
      snap.down_down = ImGui::IsKeyDown(ImGuiKey_DownArrow);
      snap.a_down = ImGui::IsKeyDown(ImGuiKey_A);
      snap.d_down = ImGui::IsKeyDown(ImGuiKey_D);
      snap.k1_down = ImGui::IsKeyDown(ImGuiKey_1);
      snap.k2_down = ImGui::IsKeyDown(ImGuiKey_2);
      snap.k3_down = ImGui::IsKeyDown(ImGuiKey_3);
      snap.k4_down = ImGui::IsKeyDown(ImGuiKey_4);
      snap.q_down = ImGui::IsKeyDown(ImGuiKey_Q);
      snap.e_down = ImGui::IsKeyDown(ImGuiKey_E);
      if (io.MousePos.x >= 0.0f && io.MousePos.y >= 0.0f) {
        snap.has_cursor = true;
        snap.cursor_nx = std::clamp(io.MousePos.x / io.DisplaySize.x, 0.0f, 1.0f);
        snap.cursor_ny = std::clamp(io.MousePos.y / io.DisplaySize.y, 0.0f, 1.0f);
      }
      applehead::nui::UpdateHostInputSnapshot(snap);
    }
#endif

    if (modal_overlays_ && modal_overlays_->IsAnyOpen()) {
      rumble_.Stop(input_);
      applehead::nui::SetHudPointerCaptured(true);
      applehead::shape360::UpdateDirectMenuInput({.overlay_open = true});
      modal_overlays_->Draw(io);
      return true;
    }

    if (ui_->IsAnyOverlayVisible() || ui_->IsSettingsMenuOpen() || ui_->IsGameMenuOpen()) {
      rumble_.Stop(input_);
      applehead::nui::SetHudPointerCaptured(false);
      applehead::shape360::UpdateDirectMenuInput({.overlay_open = true});
      return true;
    }

    const auto hud = applehead::nui::GetVirtualHudState();
    const bool carousel_open = applehead::shape360::IsOptionsCarouselActive();
    if (hud.on_main_menu || hud.has_menu_buttons || carousel_open) {
      main_menu_seen_ever_ = true;
    }
    if (native_x_renderer::Renders()) {
      native_x_renderer::SetMainActivity(!hud.has_menu_buttons && !hud.on_main_menu &&
                                         !carousel_open);
    }

    rex::u16 pad_buttons = 0;
    rex::u16 pad_just_pressed = 0;
    rex::hid::PadState pad_state{};
    const bool pad_ok =
        applehead::pad::PollMergedPadForUI(input_, pad_state, &active_pad_slot_);
    if (pad_ok) {
      pad_buttons = pad_state.buttons;
      pad_just_pressed = static_cast<rex::u16>(pad_buttons & ~prev_pad_buttons_);
    }
    prev_pad_buttons_ = pad_buttons;

    const double now_s = ImGui::GetTime();
    rumble_.Tick(input_, now_s);
    const float dz = applehead::nui::GetStickDeadzone();
    const float lx_cur = static_cast<float>(pad_state.thumb_lx) / 32767.0f;
    const float ly_cur = static_cast<float>(pad_state.thumb_ly) / 32767.0f;
    const float rx_cur = static_cast<float>(pad_state.thumb_rx) / 32767.0f;
    const float ry_cur = static_cast<float>(pad_state.thumb_ry) / 32767.0f;
    const bool pad_active_now =
        pad_ok && ((pad_buttons != 0u) || (pad_state.left_trigger > 25u) ||
                   (pad_state.right_trigger > 25u) || (std::hypot(lx_cur, ly_cur) > dz) ||
                   (std::hypot(rx_cur, ry_cur) > dz));

    if (settings_->controller_glyphs.Get() == "auto") {
      if (pad_active_now) {
        rex::hid::PadInfo pad_info{};
        if (applehead::pad::GetCachedPadInfo(active_pad_slot_, pad_info) ||
            applehead::pad::FindFirstConnectedPadInfo(input_, pad_info)) {
          applehead::nui::SetControllerGlyphFamily(applehead::pad::DetectPadFamilyFromInfo(pad_info));
        }
      } else if (!pad_active_now &&
                 (ImGui::IsKeyPressed(ImGuiKey_UpArrow, false) ||
                  ImGui::IsKeyPressed(ImGuiKey_DownArrow, false) ||
                  ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false) ||
                  ImGui::IsKeyPressed(ImGuiKey_RightArrow, false) ||
                  ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                  ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
        applehead::nui::SetControllerGlyphFamily(applehead::nui::ControllerGlyphFamily::kKeyboard);
      }
    }

    const auto glyph_fam = applehead::nui::GetControllerGlyphFamily();
    const bool is_nintendo_pad =
        (glyph_fam == applehead::nui::ControllerGlyphFamily::kNintendo);
    const bool swap_ab = is_nintendo_pad && applehead::nui::GetNintendoSwapAB();
    applehead::nui::UpdateGamepadSnapshot(lx_cur, ly_cur, rx_cur, ry_cur, pad_state.left_trigger,
                                          pad_state.right_trigger, pad_buttons, is_nintendo_pad);

    const bool l3_r3_chord =
        ((pad_buttons & (rex::hid::kPadLeftThumb | rex::hid::kPadRightThumb)) ==
         (rex::hid::kPadLeftThumb | rex::hid::kPadRightThumb));
    const bool l3_r3_just = l3_r3_chord && !prev_l3_r3_;
    prev_l3_r3_ = l3_r3_chord;

    if (ImGui::IsKeyPressed(ImGuiKey_F8, false) || l3_r3_just) {
      const bool next_fc = !applehead::gfx::IsFreeCameraEnabled();
      applehead::gfx::SetFreeCameraEnabled(next_fc);
      if (next_fc) {
        applehead::gfx::ResetFreeCamera();
      }
    }

    bool dm_up = false;
    bool dm_down = false;
    bool dm_left = false;
    bool dm_right = false;
    bool dm_confirm = false;
    bool dm_back = false;
    bool dm_page_prev = false;
    bool dm_page_next = false;
    bool pad_nav_any = false;

    if (applehead::gfx::IsFreeCameraEnabled()) {
      applehead::shape360::UpdateDirectMenuInput({.freecam_active = true});
      const float dt = std::clamp(io.DeltaTime, 0.001f, 0.10f);
      const float speed_mult = io.KeyShift ? 2.6f : (io.KeyCtrl ? 0.30f : 1.0f);
      const float move_speed = 320.0f * speed_mult * dt;
      const float look_speed = 95.0f * dt;

      float fwd = 0.0f;
      float rgt = 0.0f;
      float up = 0.0f;
      float yaw_d = 0.0f;
      float pitch_d = 0.0f;
      float roll_d = 0.0f;
      float fov_d = 0.0f;

      if (ImGui::IsKeyDown(ImGuiKey_W)) fwd += move_speed;
      if (ImGui::IsKeyDown(ImGuiKey_S)) fwd -= move_speed;
      if (ImGui::IsKeyDown(ImGuiKey_D)) rgt += move_speed;
      if (ImGui::IsKeyDown(ImGuiKey_A)) rgt -= move_speed;
      if (ImGui::IsKeyDown(ImGuiKey_E)) up += move_speed;
      if (ImGui::IsKeyDown(ImGuiKey_Q)) up -= move_speed;

      if (ImGui::IsKeyDown(ImGuiKey_L) || ImGui::IsKeyDown(ImGuiKey_RightArrow)) yaw_d += look_speed;
      if (ImGui::IsKeyDown(ImGuiKey_J) || ImGui::IsKeyDown(ImGuiKey_LeftArrow)) yaw_d -= look_speed;
      if (ImGui::IsKeyDown(ImGuiKey_I) || ImGui::IsKeyDown(ImGuiKey_UpArrow)) pitch_d += look_speed;
      if (ImGui::IsKeyDown(ImGuiKey_K) || ImGui::IsKeyDown(ImGuiKey_DownArrow)) pitch_d -= look_speed;
      if (ImGui::IsKeyDown(ImGuiKey_C)) roll_d += 65.0f * dt;
      if (ImGui::IsKeyDown(ImGuiKey_Z)) roll_d -= 65.0f * dt;

      if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        yaw_d += io.MouseDelta.x * 0.20f;
        pitch_d -= io.MouseDelta.y * 0.20f;
      }
      if (std::fabs(io.MouseWheel) > 0.01f) {
        fov_d -= io.MouseWheel * 0.07f;
      }
      if (ImGui::IsKeyDown(ImGuiKey_Equal) || ImGui::IsKeyDown(ImGuiKey_KeypadAdd)) {
        fov_d -= 0.65f * dt;
      }
      if (ImGui::IsKeyDown(ImGuiKey_Minus) || ImGui::IsKeyDown(ImGuiKey_KeypadSubtract)) {
        fov_d += 0.65f * dt;
      }

      const float fc_dz = std::max(0.12f, dz * 0.75f);
      auto stick_norm = [fc_dz](rex::i16 v) -> float {
        const float f = static_cast<float>(v) / 32767.0f;
        return (std::fabs(f) > fc_dz) ? f : 0.0f;
      };
      fwd += stick_norm(pad_state.thumb_ly) * move_speed;
      rgt += stick_norm(pad_state.thumb_lx) * move_speed;
      up += (static_cast<float>(pad_state.right_trigger) -
             static_cast<float>(pad_state.left_trigger)) /
            255.0f * move_speed;
      yaw_d += stick_norm(pad_state.thumb_rx) * look_speed;
      pitch_d += stick_norm(pad_state.thumb_ry) * look_speed;
      if ((pad_buttons & rex::hid::kPadDPadUp) != 0) fov_d -= 0.60f * dt;
      if ((pad_buttons & rex::hid::kPadDPadDown) != 0) fov_d += 0.60f * dt;

      applehead::gfx::StepFreeCamera(fwd, rgt, up, yaw_d, pitch_d, roll_d, fov_d);

      if (ImGui::IsKeyPressed(ImGuiKey_H, false) ||
          (pad_just_pressed & rex::hid::kPadDPadLeft) != 0) {
        applehead::gfx::SetFreeCameraHideHud(!applehead::gfx::IsFreeCameraHideHud());
      }
      if (ImGui::IsKeyPressed(ImGuiKey_R, false) ||
          (pad_just_pressed & rex::hid::kPadDPadRight) != 0) {
        applehead::gfx::ResetFreeCamera();
      }

      if (applehead::gfx::IsFreeCameraHideHud()) {
        applehead::nui::SetHudPointerCaptured(true);
        return true;
      }
    } else {
      auto sample_pad_dir = [&](int slot, bool held_now) -> bool {
        if (!held_now) {
          pad_next_repeat_s_[slot] = 0.0;
          return false;
        }
        if (pad_next_repeat_s_[slot] <= 0.0) {
          pad_next_repeat_s_[slot] = now_s + 0.36;
          return true;
        }
        if (now_s >= pad_next_repeat_s_[slot]) {
          pad_next_repeat_s_[slot] = now_s + 0.095;
          return true;
        }
        return false;
      };

      const float nav_thresh = std::max(0.45f, dz + 0.18f);
      const bool dir_u = (pad_buttons & rex::hid::kPadDPadUp) != 0 || ly_cur > nav_thresh;
      const bool dir_d = (pad_buttons & rex::hid::kPadDPadDown) != 0 || ly_cur < -nav_thresh;
      const bool dir_l = (pad_buttons & rex::hid::kPadDPadLeft) != 0 || lx_cur < -nav_thresh;
      const bool dir_r = (pad_buttons & rex::hid::kPadDPadRight) != 0 || lx_cur > nav_thresh;
      const bool pad_up_trig = sample_pad_dir(0, dir_u);
      const bool pad_dn_trig = sample_pad_dir(1, dir_d);
      const bool pad_lt_trig = sample_pad_dir(2, dir_l);
      const bool pad_rt_trig = sample_pad_dir(3, dir_r);

      const rex::u16 confirm_mask = swap_ab ? rex::hid::kPadB : rex::hid::kPadA;
      const rex::u16 back_mask = swap_ab ? rex::hid::kPadA : rex::hid::kPadB;
      const rex::u16 tuner_mask =
          swap_ab ? (rex::hid::kPadX | rex::hid::kPadY) : rex::hid::kPadY;

      const bool pad_confirm_trig = (pad_just_pressed & confirm_mask) != 0;
      const bool pad_back_trig = (pad_just_pressed & back_mask) != 0;
      const bool pad_lb_trig = (pad_just_pressed & rex::hid::kPadLeftShoulder) != 0;
      const bool pad_rb_trig = (pad_just_pressed & rex::hid::kPadRightShoulder) != 0;
      const bool pad_start_trig = (pad_just_pressed & rex::hid::kPadStart) != 0;
      const bool key_confirm_trig =
          ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
          ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
          ImGui::IsKeyPressed(ImGuiKey_Space, false);
      const bool key_back_trig =
          ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
          ImGui::IsKeyPressed(ImGuiKey_Backspace, false);

      const bool allow_wasd = hud.has_menu_buttons || carousel_open;
      dm_up = ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) ||
              (allow_wasd && ImGui::IsKeyPressed(ImGuiKey_W, true)) || pad_up_trig;
      dm_down = ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) ||
                (allow_wasd && ImGui::IsKeyPressed(ImGuiKey_S, true)) || pad_dn_trig;
      dm_left = ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true) ||
                (allow_wasd && ImGui::IsKeyPressed(ImGuiKey_A, true)) || pad_lt_trig;
      dm_right = ImGui::IsKeyPressed(ImGuiKey_RightArrow, true) ||
                 (allow_wasd && ImGui::IsKeyPressed(ImGuiKey_D, true)) || pad_rt_trig;
      dm_confirm = key_confirm_trig || pad_confirm_trig;
      dm_back = key_back_trig || pad_back_trig;
      dm_page_prev = pad_lb_trig;
      dm_page_next = pad_rb_trig;
      pad_nav_any = pad_ok && (pad_up_trig || pad_dn_trig || pad_lt_trig || pad_rt_trig ||
                               pad_confirm_trig || pad_back_trig || pad_lb_trig || pad_rb_trig);

      if (!hud.has_menu_buttons && !carousel_open &&
          (key_confirm_trig || pad_confirm_trig || (!main_menu_seen_ever_ && pad_start_trig))) {
        applehead::nui::TriggerVirtualWaveNow();
      } else if (pad_start_trig) {
        if (carousel_open) {
          applehead::shape360::RequestOptionsCarouselConfirm();
        } else if (hud.on_main_menu) {
          ui_->OpenSettingsMenu(0u);
        } else if (!hud.has_menu_buttons) {
          applehead::nui::TriggerGuidePauseNow();
        }
      }
      if ((pad_just_pressed & tuner_mask) != 0 && !carousel_open && modal_overlays_) {
        modal_overlays_->OpenKinectTuner(false);
      }
    }
    const float w = io.DisplaySize.x;
    const float h = io.DisplaySize.y;
    const float scale = std::clamp(h / 720.0f, 0.80f, 2.0f);
    const bool es = is_spanish_fn_ ? is_spanish_fn_() : true;
    ImFont* ui_font = ui_->GetDialogFont(rex::ui::DialogFont::kSemiBold);
    bool toolbar_hovered = false;
    ImVec2 tip_anchor{};
    const char* tip_text = nullptr;

    if (settings_->show_virtual_hud.Get()) {
      ImGui::SetNextWindowPos(ImVec2(14.0f * scale, 14.0f * scale), ImGuiCond_Always,
                              ImVec2(0.0f, 0.0f));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 11.0f * scale);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.1f);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f * scale, 5.0f * scale));
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(5.0f * scale, 0.0f));

      ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.04f, 0.06f, 0.10f, 0.80f));
      ImGui::PushStyleColor(ImGuiCol_Border,
                            hud.hovered ? ImVec4(0.84f, 0.93f, 1.00f, 0.82f)
                                        : ImVec4(0.75f, 0.87f, 0.98f, 0.34f));

      if (ui_font) {
        ImGui::PushFont(ui_font);
      }

      constexpr ImGuiWindowFlags kBarFlags =
          ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
          ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
          ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;

      if (ImGui::Begin("##AppleheadHudBar", nullptr, kBarFlags)) {
        const float btn_sz = 30.0f * scale;
        bool icon_hov = false;
        const ImU32 kinect_dot =
            !hud.active_virtual
                ? ((hud.real_tracked_count > 0) ? IM_COL32(102, 224, 158, 255)
                                                : IM_COL32(250, 200, 110, 255))
                : IM_COL32(166, 216, 255, 235);

        if (DrawHudIconButton("##hud_icon_cfg", HudIconKind::kSettings, btn_sz, scale, false, 0,
                              es ? "Ajustes (F2)" : "Settings (F2)", ui_font, icon_hov,
                              tip_anchor, tip_text)) {
          ui_->OpenSettingsMenu(0u);
        }
        ImGui::SameLine();
        if (DrawHudIconButton("##hud_icon_kinect", HudIconKind::kKinect, btn_sz, scale, true,
                              kinect_dot,
                              es ? "Configurador de Kinect (Y)" : "Kinect Configurator (Y)",
                              ui_font, icon_hov, tip_anchor, tip_text)) {
          if (modal_overlays_) {
            modal_overlays_->OpenKinectTuner();
          }
        }
        ImGui::SameLine();
        if (DrawHudIconButton("##hud_icon_pause", HudIconKind::kPause, btn_sz, scale, false, 0,
                              es ? "Pausar / Guia (Esc)" : "Pause / Guide (Esc)", ui_font,
                              icon_hov, tip_anchor, tip_text)) {
          applehead::nui::TriggerGuidePauseNow();
        }
        if (!hud.has_menu_buttons) {
          ImGui::SameLine();
          if (DrawHudIconButton("##hud_icon_skip", HudIconKind::kSkip, btn_sz, scale, false, 0,
                                es ? "Empezar / Saltar intro (Enter)"
                                   : "Start / Skip Intro (Enter)",
                                ui_font, icon_hov, tip_anchor, tip_text)) {
            applehead::nui::TriggerVirtualWaveNow();
          }
        }

        const double fps = graphics_ ? graphics_->GetFrameStats().fps : 0.0;
        char fps_txt[24];
        std::snprintf(fps_txt, sizeof(fps_txt), "%.0f FPS", fps);
        ImGui::SameLine(0.0f, 7.0f * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImVec4(0.80f, 0.90f, 0.98f, 0.92f), "%s", fps_txt);

        toolbar_hovered =
            icon_hov ||
            ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) ||
            ImGui::IsAnyItemHovered() || ImGui::IsAnyItemActive();
      }
      ImGui::End();

      if (ui_font) {
        ImGui::PopFont();
      }
      ImGui::PopStyleColor(2);
      ImGui::PopStyleVar(4);

      if (tip_text && *tip_text) {
        if (ImDrawList* tdl = ImGui::GetForegroundDrawList()) {
          const float fpx = 12.5f * scale;
          const ImVec2 tsz = ui_font ? ui_font->CalcTextSizeA(fpx, FLT_MAX, 0.0f, tip_text)
                                     : ImGui::CalcTextSize(tip_text);
          const ImVec2 pmin(tip_anchor.x, tip_anchor.y);
          const ImVec2 pmax(pmin.x + tsz.x + 14.0f * scale, pmin.y + tsz.y + 8.0f * scale);
          tdl->AddRectFilled(pmin, pmax, IM_COL32(10, 16, 26, 240), 6.0f * scale);
          tdl->AddRect(pmin, pmax, IM_COL32(205, 231, 255, 180), 6.0f * scale);
          const ImVec2 tpos(pmin.x + 7.0f * scale, pmin.y + 4.0f * scale);
          if (ui_font) {
            tdl->AddText(ui_font, fpx, tpos, IM_COL32(240, 248, 255, 255), tip_text);
          } else {
            tdl->AddText(tpos, IM_COL32(240, 248, 255, 255), tip_text);
          }
        }
      }
    }

    const float mnx = (w > 0.0f) ? (io.MousePos.x / w) : 0.0f;
    const float mny = (h > 0.0f) ? (io.MousePos.y / h) : 0.0f;
    const bool mouse_moved =
        (io.MousePos.x >= 0.0f && io.MousePos.y >= 0.0f) &&
        (prev_mouse_x_ < 0.0f || std::fabs(io.MousePos.x - prev_mouse_x_) > 1.5f ||
         std::fabs(io.MousePos.y - prev_mouse_y_) > 1.5f);
    prev_mouse_x_ = io.MousePos.x;
    prev_mouse_y_ = io.MousePos.y;
    const bool mouse_click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);

    applehead::nui::SetHudPointerCaptured(toolbar_hovered);

    if (!applehead::gfx::IsFreeCameraEnabled()) {
      applehead::shape360::DirectMenuInputFrame dm_in{};
      dm_in.move_up = dm_up;
      dm_in.move_down = dm_down;
      dm_in.move_left = dm_left;
      dm_in.move_right = dm_right;
      dm_in.confirm = dm_confirm;
      dm_in.back = dm_back;
      dm_in.page_prev = dm_page_prev;
      dm_in.page_next = dm_page_next;
      dm_in.mouse_moved = mouse_moved && !toolbar_hovered;
      dm_in.mouse_click = mouse_click && !toolbar_hovered;
      dm_in.mouse_nx = mnx;
      dm_in.mouse_ny = mny;
      dm_in.mouse_wheel = toolbar_hovered ? 0.0f : io.MouseWheel;
      dm_in.pointer_captured = toolbar_hovered;
      dm_in.overlay_open = false;
      dm_in.freecam_active = false;
      dm_in.on_main_menu = hud.on_main_menu;
      const auto dm_fb = applehead::shape360::UpdateDirectMenuInput(dm_in);

      if (pad_nav_any && (!input_ || input_->GetSettings().vibration.Get())) {
        if (dm_fb.confirmed) {
          rumble_.Trigger(input_, active_pad_slot_, 0x2200, 0x4500, now_s, 0.055);
        } else if (dm_fb.backed) {
          rumble_.Trigger(input_, active_pad_slot_, 0x2600, 0x1000, now_s, 0.048);
        } else if (dm_fb.focus_moved || dm_fb.scrolled) {
          rumble_.Trigger(input_, active_pad_slot_, 0x0000, 0x2200, now_s, 0.025);
        }
      }

      if (!hud.has_menu_buttons && !carousel_open && mouse_click && !toolbar_hovered &&
          !applehead::shape360::IsDirectMenuNavActive()) {
        applehead::nui::TriggerVirtualWaveNow();
      }
    }

    const auto focus_vis = applehead::shape360::GetDirectMenuFocusVisual();
    if (settings_->show_virtual_hud.Get() && !applehead::gfx::IsFreeCameraEnabled()) {
      ImDrawList* dl = ImGui::GetForegroundDrawList();
      if (dl && focus_vis.visible) {
        const ImVec2 fc(std::clamp(focus_vis.nx, 0.06f, 0.94f) * w,
                        std::clamp(focus_vis.ny, 0.08f, 0.92f) * h);
        const float box_w = focus_vis.is_carousel ? (140.0f * scale) : (108.0f * scale);
        const float box_h = focus_vis.is_carousel ? (32.0f * scale) : (26.0f * scale);
        const float len = 14.0f * scale;
        const ImU32 col_outer =
            focus_vis.has_native_glow ? IM_COL32(205, 231, 255, 130) : IM_COL32(205, 231, 255, 225);
        const ImU32 col_inner = IM_COL32(245, 249, 253, 255);
        const float x0 = fc.x - box_w;
        const float y0 = fc.y - box_h;
        const float x1 = fc.x + box_w;
        const float y1 = fc.y + box_h;
        dl->AddLine(ImVec2(x0, y0 + len), ImVec2(x0, y0), col_outer, 2.4f * scale);
        dl->AddLine(ImVec2(x0, y0), ImVec2(x0 + len, y0), col_outer, 2.4f * scale);
        dl->AddLine(ImVec2(x1 - len, y0), ImVec2(x1, y0), col_outer, 2.4f * scale);
        dl->AddLine(ImVec2(x1, y0), ImVec2(x1, y0 + len), col_outer, 2.4f * scale);
        dl->AddLine(ImVec2(x0, y1 - len), ImVec2(x0, y1), col_outer, 2.4f * scale);
        dl->AddLine(ImVec2(x0, y1), ImVec2(x0 + len, y1), col_outer, 2.4f * scale);
        dl->AddLine(ImVec2(x1 - len, y1), ImVec2(x1, y1), col_outer, 2.4f * scale);
        dl->AddLine(ImVec2(x1, y1 - len), ImVec2(x1, y1), col_outer, 2.4f * scale);
        if (!focus_vis.has_native_glow) {
          dl->AddCircleFilled(fc, 3.6f * scale, col_inner, 14);
          dl->AddCircle(fc, 8.5f * scale, col_outer, 20, 1.5f * scale);
        }
      }

      if (dl && (focus_vis.visible || hud.has_menu_buttons || carousel_open)) {
        const char* hint = nullptr;
        if (glyph_fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
          hint = focus_vis.is_carousel
                     ? (es ? "[Cruceta / L1-R1] Desplazar  -  [X] Elegir  -  [Circulo] Atras"
                           : "[D-Pad / L1-R1] Scroll  -  [X] Select  -  [Circle] Back")
                     : (es ? "[Cruceta] Mover  -  [X] Elegir  -  [Circulo] Atras  -  [Clic] Directo"
                           : "[D-Pad] Move  -  [X] Select  -  [Circle] Back  -  [Click] Direct");
        } else if (glyph_fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
          hint = focus_vis.is_carousel
                     ? (es ? (swap_ab ? "[Cruceta / L-R] Desplazar  -  [A] Elegir  -  [B] Atras"
                                      : "[Cruceta / L-R] Desplazar  -  [B] Elegir  -  [A] Atras")
                           : (swap_ab ? "[D-Pad / L-R] Scroll  -  [A] Select  -  [B] Back"
                                      : "[D-Pad / L-R] Scroll  -  [B] Select  -  [A] Back"))
                     : (es ? (swap_ab ? "[Cruceta] Mover  -  [A] Elegir  -  [B] Atras  -  [Clic] Directo"
                                      : "[Cruceta] Mover  -  [B] Elegir  -  [A] Atras  -  [Clic] Directo")
                           : (swap_ab ? "[D-Pad] Move  -  [A] Select  -  [B] Back  -  [Click] Direct"
                                      : "[D-Pad] Move  -  [B] Select  -  [A] Back  -  [Click] Direct"));
        } else if (glyph_fam == applehead::nui::ControllerGlyphFamily::kXbox ||
                   glyph_fam == applehead::nui::ControllerGlyphFamily::kGeneric) {
          hint = focus_vis.is_carousel
                     ? (es ? "[Cruceta / LB-RB] Desplazar  -  [A] Elegir  -  [B] Atras"
                           : "[D-Pad / LB-RB] Scroll  -  [A] Select  -  [B] Back")
                     : (es ? "[Cruceta] Mover  -  [A] Elegir  -  [B] Atras  -  [Clic] Directo"
                           : "[D-Pad] Move  -  [A] Select  -  [B] Back  -  [Click] Direct");
        } else {
          hint = es ? "[Flechas] Mover  -  [Enter / Clic] Elegir  -  [Esc] Atras"
                    : "[Arrows] Move  -  [Enter / Click] Select  -  [Esc] Back";
        }
        const float hpx = 12.5f * scale;
        const ImVec2 hsz = ui_font ? ui_font->CalcTextSizeA(hpx, FLT_MAX, 0.0f, hint)
                                   : ImGui::CalcTextSize(hint);
        const ImVec2 hp((w - hsz.x) * 0.5f, h - 32.0f * scale);
        dl->AddRectFilled(ImVec2(hp.x - 12.0f * scale, hp.y - 5.0f * scale),
                          ImVec2(hp.x + hsz.x + 12.0f * scale, hp.y + hsz.y + 5.0f * scale),
                          IM_COL32(11, 15, 23, 212), 8.0f * scale);
        dl->AddRect(ImVec2(hp.x - 12.0f * scale, hp.y - 5.0f * scale),
                    ImVec2(hp.x + hsz.x + 12.0f * scale, hp.y + hsz.y + 5.0f * scale),
                    IM_COL32(205, 231, 255, 72), 8.0f * scale);
        if (ui_font) {
          dl->AddText(ui_font, hpx, hp, IM_COL32(226, 240, 252, 245), hint);
        } else {
          dl->AddText(hp, IM_COL32(226, 240, 252, 245), hint);
        }
      } else if (dl && hud.active_virtual && !toolbar_hovered && hud.aiming) {
        const ImVec2 center(hud.cursor_nx * w, hud.cursor_ny * h);
        const float r = 13.0f * scale;
        dl->AddCircle(center, r, IM_COL32(180, 220, 255, 195), 24, 2.0f * scale);
        dl->AddCircleFilled(center, 3.0f * scale, IM_COL32(235, 246, 255, 235), 12);
      }
    }

    if (applehead::gfx::IsFreeCameraEnabled() && !applehead::gfx::IsFreeCameraHideHud()) {
      ImDrawList* fdl = ImGui::GetForegroundDrawList();
      if (fdl) {
        const auto fc = applehead::gfx::GetFreeCameraSnapshot();
        const std::string banner = std::format(
            "MODO FOTO [F8]  |  WASD/QE Mover  |  Clic Der/IJKL Girar  |  Rueda Zoom ({:.2f}x)  |  "
            "[H] Ocultar HUD  |  [R] Reset",
            fc.fov_scale);
        const float fpx = 13.0f * scale;
        const ImVec2 bsz = ui_font ? ui_font->CalcTextSizeA(fpx, FLT_MAX, 0.0f, banner.c_str())
                                   : ImGui::CalcTextSize(banner.c_str());
        const ImVec2 bp(w - bsz.x - 28.0f * scale, 16.0f * scale);
        fdl->AddRectFilled(ImVec2(bp.x - 10.0f * scale, bp.y - 6.0f * scale),
                           ImVec2(bp.x + bsz.x + 10.0f * scale, bp.y + bsz.y + 6.0f * scale),
                           IM_COL32(10, 16, 26, 232), 8.0f * scale);
        fdl->AddRect(ImVec2(bp.x - 10.0f * scale, bp.y - 6.0f * scale),
                     ImVec2(bp.x + bsz.x + 10.0f * scale, bp.y + bsz.y + 6.0f * scale),
                     IM_COL32(205, 231, 255, 160), 8.0f * scale);
        if (ui_font) {
          fdl->AddText(ui_font, fpx, bp, IM_COL32(235, 246, 255, 255), banner.c_str());
        } else {
          fdl->AddText(bp, IM_COL32(235, 246, 255, 255), banner.c_str());
        }
      }
    }

    return true;
  }

 private:
  bool suppressed_ = false;
  rex::ui::IUISystem* ui_ = nullptr;
  rex::gpu::IGraphicsSystem* graphics_ = nullptr;
  rex::hid::IInputSystem* input_ = nullptr;
  AppleheadSettings* settings_ = nullptr;
  applehead::overlays::AppleheadModalOverlays* modal_overlays_ = nullptr;
  rex::u32 active_pad_slot_ = 0u;
  rex::u16 prev_pad_buttons_ = 0;
  bool prev_l3_r3_ = false;
  double pad_next_repeat_s_[4] = {0.0, 0.0, 0.0, 0.0};
  applehead::pad::GamepadRumblePulse rumble_;
  std::atomic<bool> reset_imgui_textures_pending_{false};
  bool main_menu_seen_ever_ = false;
  float prev_mouse_x_ = -1.0f;
  float prev_mouse_y_ = -1.0f;
  std::function<bool()> is_spanish_fn_;
  std::mutex pending_mtx_;
  std::vector<std::function<void()>> pending_actions_;
};

}

class AppleheadreexperienceApp : public rex::app::TitleApp {
 public:
  AppleheadreexperienceApp() : TitleApp("AppleheadReExperience", kPPCImageConfig) {}

 protected:
  void OnRegisterModules(std::vector<rex::IModule*>& modules) override {
    TitleApp::OnRegisterModules(modules);
    native_x_renderer::RegisterModules(modules);
  }

  rex::AppSysRequirements GetRequirements() const override {
    if (native_x_renderer::ToolModeRequested()) {
      auto* self = const_cast<AppleheadreexperienceApp*>(this);
      (void)self->GetUI().GetSettings().driver.SetText(rex::SettingLayer::kLock, "none");
      (void)self->GetInput().GetSettings().drivers.SetText(rex::SettingLayer::kLock, "none");
      (void)self->GetAudio().GetSettings().driver.SetText(rex::SettingLayer::kLock, "none");
      (void)self->GetGraphics().GetSettings().driver.SetText(rex::SettingLayer::kLock, "none");
      return {};
    }
    if (native_x_renderer::Requested()) {
      auto* self = const_cast<AppleheadreexperienceApp*>(this);
      (void)self->GetGraphics().GetSettings().driver.SetText(rex::SettingLayer::kLock, "native");
    }
    return TitleApp::GetRequirements();
  }

  rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    REX_TRY_VOID(settings.Register(applehead_settings_));
    REX_TRY_VOID(native_x_renderer::RegisterSettings(settings));
    native_x_renderer::SetProfile(applehead::nxr::GetProfile());

    force_virtual_guard_ = applehead_settings_.force_virtual_kinect.Bind(
        [](const bool& value) { applehead::nui::SetForceVirtualKinect(value); });
    sensor_mode_guard_ = applehead_settings_.sensor_mode.Bind([](const std::string& value) {
      applehead::nui::SetSensorModePreference(ParseSensorModePreference(value));
    });
    webcam_index_guard_ = applehead_settings_.webcam_index.Bind([](const rex::i32& value) {
      applehead::nui::webcam::SetPreferredCameraIndex(std::max<int>(0, value));
    });
    auto_skip_guard_ = applehead_settings_.auto_skip_intro.Bind(
        [](const bool& value) { applehead::nui::SetAutoSkipIntro(value); });
    auto_start_guard_ = applehead_settings_.auto_start_title.Bind(
        [](const bool& value) { applehead::nui::SetAutoStartTitle(value); });
    mouse_cursor_guard_ = applehead_settings_.mouse_cursor_control.Bind(
        [](const bool& value) { applehead::nui::SetMouseCursorControl(value); });
    log_menu_buttons_guard_ = applehead_settings_.log_menu_buttons.Bind(
        [](const bool& value) { applehead::nui::SetLogMenuButtons(value); });
    test_camera_guard_ = applehead_settings_.test_camera_silhouette.Bind(
        [](const bool& value) { applehead::nui::SetTestCameraSilhouette(value); });
    yeti_blur_guard_ = applehead_settings_.yeti_blur_mode.Bind(
        [](const std::string& value) { applehead::gfx::SetYetiBlurMode(ParseYetiBlurMode(value)); });
    yeti_particles_guard_ = applehead_settings_.yeti_particles.Bind([](const std::string& value) {
      applehead::gfx::SetYetiParticleMode(ParseYetiParticleMode(value));
    });
    yeti_reflections_guard_ = applehead_settings_.yeti_reflections.Bind(
        [](const bool& value) { applehead::gfx::SetYetiReflectionsEnabled(value); });
    nintendo_swap_ab_guard_ = applehead_settings_.nintendo_swap_ab.Bind(
        [](const bool& value) { applehead::nui::SetNintendoSwapAB(value); });
    stick_deadzone_guard_ =
        applehead_settings_.stick_deadzone_pct.Bind([this](const rex::i32& pct) {
          const float dz = std::clamp(static_cast<float>(pct) / 100.0f, 0.05f, 0.65f);
          applehead::nui::SetStickDeadzone(dz);
          auto& hs = GetInput().GetSettings();
          ApplyRuntimeSetting(hs.left_stick_deadzone, static_cast<double>(dz));
          ApplyRuntimeSetting(hs.right_stick_deadzone, static_cast<double>(dz));
        });
    controller_glyphs_guard_ = applehead_settings_.controller_glyphs.Bind(
        [this](const std::string&) { RefreshPadGlyphFamilySync(); });

    if (const auto auto_game_root = FindDefaultGameRoot(); !auto_game_root.empty()) {
      REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "title.game_root",
                                    rex::string::PathToUTF8(auto_game_root)));
    }

    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "kernel.user_language", "0"));

    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "ui.title", APPLEHEAD_WINDOW_TITLE));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "ui.fullscreen", "false"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "ui.resolution", ""));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "ui.window_width", "1280"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "ui.window_height", "720"));

    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "gpu.vsync", "true"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "gpu.vblank_follows_display", "true"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "gpu.anisotropic_override", "2"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle,
                                  "gpu.xenos.allow_invalid_fetch_constants", "true"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "gpu.xenos.async_shader_compilation", "true"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "gpu.xenos.store_shaders", "true"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "gpu.xenos.swap_post_effect", "fxaa"));

    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.antialiasing", "smaa"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.resolution_scale", "1"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.scaling", "nis"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.sharpness", "0.5"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.present_mode", "vsync"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.record_thread", "true"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle,
                                  "native_x_renderer.display_queue_drain", "true"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.present_with_swaps", "true"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.ao", "off"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.ao_resolution", "half"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.ao_strength", "1"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.shadow_scale", "0"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.scene_scale", "0"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.texture_lod_bias", "0"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle,
                                  "native_x_renderer.unscaled_screen_fractions", "true"));
    REX_TRY_VOID(
        settings.SetText(rex::SettingLayer::kTitle, "native_x_renderer.texture_memory_mb", "0"));

    const auto cfg_path = root.Get() / "AppleheadReExperience.toml";
    const auto exe_dir = GetExecutableDir();
    const auto data_root = GetUserDataRoot();
    EnsureCustomTexturesFolderAndGuide(exe_dir, data_root);
    applehead::mods::EnsureModsFolderAndGuide(exe_dir, data_root);

    const auto initial_mods = applehead::mods::ScanMods(data_root);
    const std::string initial_overlays = applehead::mods::BuildGameOverlaysValue(initial_mods);
    if (!initial_overlays.empty()) {
      ApplyRegistryText(rex::SettingLayer::kTitle, "title.game_overlays", initial_overlays);
    }
    applehead::shape360::LoadMenuPatches(exe_dir, data_root);
    applehead::nui::webcam::SetDataRoot(data_root, exe_dir);
    applehead::prereqs::ConfigurePaths(data_root, exe_dir);

    const std::string initial_custom_tex =
        ReadSavedAppleheadSetting(cfg_path, "custom_textures", "true");
    const std::string initial_tex_dump =
        ReadSavedSectionSetting(cfg_path, "native_x_renderer", "texture_dump", "false");
    const std::string tex_dir_utf8 = rex::string::PathToUTF8(data_root / "textures");
    if (initial_custom_tex != "false" || initial_tex_dump == "true") {
      ApplyRegistryText(rex::SettingLayer::kTitle, "native_x_renderer.texture_replacements",
                        tex_dir_utf8);
    } else {
      ApplyRegistryText(rex::SettingLayer::kTitle, "native_x_renderer.texture_replacements", "");
    }

    const std::string initial_player_name =
        ReadSavedAppleheadSetting(cfg_path, "player_name", "");
    if (!initial_player_name.empty()) {
      ApplyRegistryText(rex::SettingLayer::kTitle, "kernel.profile_name", initial_player_name);
    }

    const std::string initial_hdr = ReadSavedAppleheadSetting(cfg_path, "hdr_mode", "off");
    ApplyHdrInitSettings(initial_hdr, rex::SettingLayer::kTitle);

    const std::string initial_sensor =
        ReadSavedAppleheadSetting(cfg_path, "sensor_mode", "__UNSET__");
    if (initial_sensor == "virtual") {
      ApplyRegistryText(rex::SettingLayer::kTitle, "applehead.force_virtual_kinect", "true");
    } else if (initial_sensor == "kinect_v1" || initial_sensor == "kinect_v2" ||
               initial_sensor == "webcam") {
      ApplyRegistryText(rex::SettingLayer::kTitle, "applehead.force_virtual_kinect", "false");
    }
    const std::string initial_webcam_idx =
        ReadSavedAppleheadSetting(cfg_path, "webcam_index", "-1");
    int parsed_widx = -1;
    const auto wres = std::from_chars(initial_webcam_idx.data(),
                                      initial_webcam_idx.data() + initial_webcam_idx.size(),
                                      parsed_widx);
    if (wres.ec == std::errc() && parsed_widx >= 0) {
      applehead::nui::webcam::SetPreferredCameraIndex(parsed_widx);
    }

    const std::string initial_backend =
        ReadSavedAppleheadSetting(cfg_path, "gpu_backend", "native");
    const bool initial_native = (initial_backend != "d3d12" && initial_backend != "vulkan");
    if (!initial_native) {
      ApplyRegistryText(rex::SettingLayer::kTitle, "native_x_renderer.enabled", "false");
      ApplyRegistryText(rex::SettingLayer::kTitle, "gpu.driver", initial_backend);
    } else {
      ApplyRegistryText(rex::SettingLayer::kTitle, "native_x_renderer.enabled", "true");
      ApplyRegistryText(rex::SettingLayer::kRuntime, "ui.resolution", "");
    }

    const std::string initial_aspect =
        ReadSavedAppleheadSetting(cfg_path, "aspect_mode", "auto");
    ApplyAspectMode(initial_aspect, rex::SettingLayer::kTitle, true, initial_native);

    const std::string initial_profile =
        ReadSavedAppleheadSetting(cfg_path, "perf_profile", "performance");
    ApplyPerfProfileSettings(initial_profile, rex::SettingLayer::kTitle,
                              true);

    const std::string saved_aa =
        ReadSavedSectionSetting(cfg_path, "native_x_renderer", "antialiasing", "smaa");
    if (IsTemporalUpscalerMode(saved_aa)) {
      ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.scene_scale", "0");
    } else if (ReadSavedSectionSetting(cfg_path, "native_x_renderer", "frame_generation", "false") ==
               "true") {
      ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.frame_generation", "false");
    }

    const std::string saved_blur =
        ReadSavedAppleheadSetting(cfg_path, "yeti_blur_mode", "original");
    if (saved_blur == "no_postfx") {
      ApplyRegistryText(rex::SettingLayer::kRuntime, "applehead.yeti_blur_mode", "off");
    }

    const std::string initial_audio_dev =
        ReadSavedAppleheadSetting(cfg_path, "audio_output_device", "");
    const std::string initial_audio_ch =
        ReadSavedAppleheadSetting(cfg_path, "audio_channels", "auto");
    std::string initial_audio_mode = ReadSavedAppleheadSetting(cfg_path, "audio_mode", "");
    if (initial_audio_mode.empty()) {
      const bool legacy_low_lat =
          ReadSavedAppleheadSetting(cfg_path, "audio_low_latency", "false") == "true";
      initial_audio_mode = legacy_low_lat ? "low_latency" : "stable";
    }
    ApplyAudioInitSettings(initial_audio_dev, initial_audio_ch, initial_audio_mode,
                           rex::SettingLayer::kTitle);

    const std::string saved_ah_mic =
        ReadSavedAppleheadSetting(cfg_path, "mic_device", "__UNSET__");
    const std::string saved_apu_mic =
        ReadSavedSectionSetting(cfg_path, "apu", "usb_microphone_1", "__UNSET__");
    std::string effective_mic = "default";
    if (saved_ah_mic != "__UNSET__") {
      effective_mic = (saved_ah_mic == "none") ? "" : saved_ah_mic;
    } else if (saved_apu_mic != "__UNSET__") {
      effective_mic = (saved_apu_mic == "none") ? "" : saved_apu_mic;
    }
    ApplyRegistryText(rex::SettingLayer::kTitle, "apu.usb_microphone_1", effective_mic);
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "hid.drivers", "sdl3,xinput"));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "hid.shared_pads", "true"));

    return TitleApp::OnConfigure(settings);
  }

  rex::Result<void> OnInit() override {
    REX_TRY_VOID(TitleApp::OnInit());
    REXLOG_INFO("{}", native_x_renderer::Describe());
    if (native_x_renderer::ToolModeRequested()) {
      const auto game_root = GetTitleRuntime().GetTitlePaths().game_root.Get();
      const auto cache_root = REX_PATHS().cache_root.Get();
      rex::app::RequestShutdown(
          native_x_renderer::RunToolMode(applehead::nxr::GetProfile(), game_root, cache_root));
      return rex::Ok();
    }

    ApplyMonochromeIceTheme(GetUI());

    const bool should_show_hub =
        !GetUI().IsHeadless() && !native_x_renderer::ToolModeRequested() &&
        !applehead_settings_.skip_launcher.Get() && !applehead_settings_.auto_start_title.Get();

    auto& game_root_setting = GetTitleRuntime().GetTitlePaths().game_root;
    std::filesystem::path current_root = game_root_setting.Get();
    auto cur_val = ValidateGamePathCached(current_root);
    if (cur_val.ok) {
      if (cur_val.resolved_mount_path != current_root) {
        ApplyRuntimeSetting(game_root_setting, cur_val.resolved_mount_path);
        SaveSettingsToDisk();
        current_root = cur_val.resolved_mount_path;
        ValidateGamePathCached(current_root);
      }
      REXLOG_INFO("Using verified game_root: '{}' (TitleID {:08X})",
                  rex::string::PathToUTF8(current_root), cur_val.title_id);
    } else {
      if (!current_root.empty()) {
        game_copy_error_ = (applehead_settings_.game_language.Get() == 1)
                               ? cur_val.reason_en
                               : cur_val.reason_es;
        REXLOG_WARN("Invalid configured game_root '{}': {}",
                    rex::string::PathToUTF8(current_root), cur_val.reason_en);
      }
      if (!should_show_hub && !GetUI().IsHeadless()) {
        auto picked = GetUI().ShowFileDialog({
            .mode = rex::ui::FileDialogConfig::Mode::kOpenFolder,
            .title = "Selecciona la carpeta del juego (Extraida o GOD, TitleID 55530851)",
        });
        if (picked && !picked->empty()) {
          TrySelectAndApplyGameCopy(picked->front(), false);
        }
      }
    }

    applehead::gfx::SetYetiBlurMode(ParseYetiBlurMode(applehead_settings_.yeti_blur_mode.Get()));
    applehead::gfx::SetYetiParticleMode(
        ParseYetiParticleMode(applehead_settings_.yeti_particles.Get()));
    applehead::gfx::SetYetiReflectionsEnabled(applehead_settings_.yeti_reflections.Get());

    SyncEffectiveSensorModeToBridge();
    applehead::nui::webcam::SetPreferredCameraIndex(
        std::max<int>(0, applehead_settings_.webcam_index.Get()));

    const bool active_native = (applehead_settings_.gpu_backend.Get() == "native");
    if (active_native) {
      ApplyRegistryText(rex::SettingLayer::kRuntime, "ui.resolution", "");
    }
    ApplyAspectMode(applehead_settings_.aspect_mode.Get(), rex::SettingLayer::kRuntime,
                     false, active_native);
    ApplyPerfProfileSettings(applehead_settings_.perf_profile.Get(), rex::SettingLayer::kRuntime,
                              false);

    if (GetRegistryTextOr("kernel.profile_name", "").empty() &&
        !applehead_settings_.player_name.Get().empty()) {
      ApplyRegistryText(rex::SettingLayer::kRuntime, "kernel.profile_name",
                        applehead_settings_.player_name.Get());
    }

    const rex::i32 saved_lang = applehead_settings_.game_language.Get();
    if (saved_lang > 0) {
      ApplyRegistryText(rex::SettingLayer::kRuntime, "kernel.user_language",
                        std::to_string(saved_lang));
      GetUI().SetOverlayLanguage(static_cast<rex::u32>(saved_lang));
    }
    SyncShape360Language(saved_lang);
    SyncEffectiveSensorModeToBridge();
    applehead::nui::webcam::SetPreferredCameraIndex(
        std::max<int>(0, applehead_settings_.webcam_index.Get()));
    applehead::prereqs::RefreshAll(IsSpanishLocalePreferred());

    {
      applehead::overlays::OverlayCallbacks ocb{};
      ocb.is_spanish = [this]() -> bool { return IsSpanishLocalePreferred(); };
      ocb.get_sensor_mode = [this]() -> std::string { return GetEffectiveSensorMode(); };
      ocb.set_sensor_mode = [this](const std::string& mode) { SetEffectiveSensorMode(mode); };
      ocb.open_advanced_settings = [this]() {
        if (auto* ui = FindUI()) {
          ui->OpenSettingsMenu(0u);
        }
      };
      ocb.continue_original_credits = []() {
        applehead::shape360::RequestOriginalCreditsContinue();
      };
      modal_overlays_.Bind(&GetUI(), &GetInput(), std::move(ocb));
    }

    hud_dialog_.Bind(&GetUI(), &GetGraphics(), &GetInput(), &applehead_settings_,
                     &modal_overlays_, [this]() { return IsSpanishLocalePreferred(); });
    hud_dialog_guard_ = GetUI().AddDialog(hud_dialog_);

    applehead::pad::RefreshPadInfoBlocking(&GetInput());
    RefreshPadGlyphFamilySync();
    {
      const float dz = std::clamp(
          static_cast<float>(applehead_settings_.stick_deadzone_pct.Get()) / 100.0f, 0.05f, 0.65f);
      applehead::nui::SetStickDeadzone(dz);
      auto& hs = GetInput().GetSettings();
      ApplyRuntimeSetting(hs.left_stick_deadzone, static_cast<double>(dz));
      ApplyRuntimeSetting(hs.right_stick_deadzone, static_cast<double>(dz));
    }
    {
      std::lock_guard<std::mutex> lk(pad_probe_mtx_);
      pad_probe_stop_ = false;
      pad_probe_pending_ = false;
    }
    pad_probe_thread_ = std::thread([this]() {
      for (;;) {
        std::unique_lock<std::mutex> lk(pad_probe_mtx_);
        pad_probe_cv_.wait(lk, [this]() { return pad_probe_stop_ || pad_probe_pending_; });
        if (pad_probe_stop_) {
          return;
        }
        pad_probe_pending_ = false;
        lk.unlock();
        applehead::pad::RefreshPadInfoBlocking(&GetInput());
        RefreshPadGlyphFamilySync();
      }
    });
    pad_conn_guard_ = GetInput().OnConnectionChange([this](rex::u32 user, bool) {
      if (user < rex::hid::IInputSystem::kMaxUsers) {
        applehead::pad::RequestInfoRefresh();
        {
          std::lock_guard<std::mutex> lk(pad_probe_mtx_);
          pad_probe_pending_ = true;
        }
        pad_probe_cv_.notify_one();
      }
    });

    rex::ui::GameMenuConfig cfg;
    cfg.button = rex::hid::kPadBack;
    cfg.hold_seconds = 0.0f;
    cfg.card_label = "Config";
    cfg.card_small = true;
    cfg.dim = 0.55f;
    cfg.build = [this](rex::u32 language) -> rex::ui::GameMenuPage {
      bool es = (language == 5u);
      if (language == 0u || language == 1u) {
        const rex::i32 lang_pref = applehead_settings_.game_language.Get();
        if (lang_pref == 5) {
          es = true;
        } else if (lang_pref == 0) {
          for (const auto& loc : GetUI().GetPreferredLocales()) {
            if (loc.language.rfind("es", 0) == 0) {
              es = true;
            }
            break;
          }
        }
      }

      rex::ui::GameMenuPage page;
      page.eyebrow = "APPLEHEAD RE-EXPERIENCE - " APPLEHEAD_VERSION_STR;
      page.title = es ? "Configuración" : "Settings";
      page.subtitle =
          es ? "Ajustes en vivo al instante - Los de inicio se aplican en tu próxima sesión"
             : "Live settings apply immediately - Startup options apply next launch";

      auto& ui_settings = GetUI().GetSettings();
      auto& gpu_settings = GetGraphics().GetSettings();
      auto& audio_settings = GetAudio().GetSettings();

      static const std::array<const char*, 9> kWindowResPresets = {
          "960x540",   "1280x720",  "1366x768",  "1600x900", "1920x1080",
          "2560x1080", "2560x1440", "3440x1440", "3840x2160",
      };
      static const std::array<int, 9> kWindowWidths = {
          960, 1280, 1366, 1600, 1920, 2560, 2560, 3440, 3840,
      };
      static const std::array<int, 9> kWindowHeights = {
          540, 720, 768, 900, 1080, 1080, 1440, 1440, 2160,
      };
      static const std::array<const char*, 7> kAspectModes = {
          "auto", "stretch", "16:9", "16:10", "21:9", "32:9", "4:3",
      };
      static const std::array<double, 6> kFrameLimits = {
          0.0, 30.0, 60.0, 75.0, 120.0, 144.0,
      };
      static const std::array<double, 4> kCursorTimeouts = {
          0.0, 2.0, 5.0, 10.0,
      };
      static const std::array<const char*, 3> kGpuBackends = {
          "native",
          "d3d12",
          "vulkan",
      };
      static const std::array<double, 5> kNxrResScales = {
          0.0, 1.0, 1.25, 1.5, 2.0,
      };
      static const std::array<const char*, 5> kNxrResScaleStrs = {
          "0", "1", "1.25", "1.5", "2",
      };
      static const std::array<const char*, 4> kSceneScales = {
          "0", "0.85", "0.75", "0.67",
      };
      static const std::array<const char*, 13> kNxrAA = {
          "smaa",
          "fxaa",
          "off",
          "fsr_native",
          "fsr_quality",
          "fsr_balanced",
          "fsr_performance",
          "fsr_ultra_performance",
          "dlaa",
          "dlss_quality",
          "dlss_balanced",
          "dlss_performance",
          "dlss_ultra_performance",
      };
      static const std::array<const char*, 2> kDlssModels = {
          "",
          "cnn",
      };
      static const std::array<const char*, 2> kHdrModes = {
          "off",
          "auto_hdr",
      };
      static const std::array<const char*, 3> kNxrScaling = {
          "nis",
          "fsr",
          "bilinear",
      };
      static const std::array<double, 5> kNxrSharpness = {
          0.0, 0.25, 0.5, 0.75, 1.0,
      };
      static const std::array<const char*, 5> kNxrSharpnessStrs = {
          "0", "0.25", "0.5", "0.75", "1",
      };
      static const std::array<const char*, 3> kNxrPresentModes = {
          "vsync",
          "mailbox",
          "immediate",
      };
      static const std::array<const char*, 3> kLodBiases = {
          "0",
          "-0.5",
          "-1",
      };
      static const std::array<const char*, 3> kYetiBlurModes = {
          "original",
          "reduced",
          "off",
      };
      static const std::array<const char*, 4> kYetiParticleModes = {
          "off",
          "reduced",
          "normal",
          "ultra",
      };
      static const std::array<const char*, 5> kAoQualities = {
          "off", "low", "medium", "high", "ultra",
      };
      static const std::array<const char*, 2> kAoResolutions = {
          "half",
          "full",
      };
      static const std::array<const char*, 4> kAoStrengths = {
          "0.6",
          "1",
          "1.4",
          "1.8",
      };
      static const std::array<const char*, 5> kShadowScales = {
          "0", "1.5", "2", "3", "4",
      };
      static const std::array<const char*, 5> kTexMemMbStrs = {
          "0", "512", "1024", "2048", "4096",
      };
      static const std::array<const char*, 3> kPerfProfiles = {
          "performance",
          "balanced",
          "accurate",
      };
      static const std::array<const char*, 3> kPostEffects = {
          "none",
          "fxaa",
          "fxaa_extreme",
      };
      static const std::array<int, 3> kResScales = {1, 2, 3};
      static const std::array<const char*, 4> kReadbackModes = {
          "none",
          "fast",
          "some",
          "full",
      };
      static const std::array<rex::i32, 8> kLanguageIds = {0, 5, 1, 4, 3, 6, 16, 11};
      static const std::array<const char*, 3> kAudioChannels = {
          "auto",
          "stereo",
          "mono",
      };
      static const std::array<const char*, 3> kAudioModes = {
          "stable",
          "balanced",
          "low_latency",
      };
      static const std::array<rex::i32, 13> kAudioVolumes = {
          0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 120, 150,
      };
      static const std::array<double, 5> kMicGains = {
          -12.0, -6.0, 0.0, 6.0, 12.0,
      };

      const auto active_player_name = [this]() -> std::string {
        const std::string kn = GetRegistryTextOr("kernel.profile_name", "");
        if (!kn.empty()) {
          return rex::xam::UserProfile::TitleName(kn);
        }
        const std::string pn = rex::xam::UserProfile::TitleName(applehead_settings_.player_name.Get());
        return pn.empty() ? std::string("User") : pn;
      }();

      const auto make_restart_row = [this, es]() -> rex::ui::GameMenuRow {
        return {
            .kind = rex::ui::GameMenuRow::Kind::kButton,
            .label = es ? "Reiniciar ahora (cambios pendientes)"
                        : "Restart Now (Pending Changes)",
            .hint = es ? "O sigue jugando: se aplicará automáticamente al próximo inicio"
                       : "Or keep playing: changes apply automatically next launch",
            .press =
                [this]() {
                  SaveSettingsToDisk();
                  RequestRestart();
                },
            .shown = [this]() -> bool { return pending_restart_; },
            .primary = true,
            .help = es ? "Solo hace falta reiniciar si quieres aplicar de inmediato los cambios "
                         "marcados 'al próximo inicio'."
                       : "Only needed if you want startup-only changes right away.",
        };
      };

      std::vector<std::string> monitor_labels;
      std::vector<rex::i32> monitor_indices;
      for (const auto& mon : GetUI().GetDisplays()) {
        if (mon.index < 0 || mon.index > 16) {
          continue;
        }
        const size_t disp_num = monitor_labels.size() + 1;
        const std::string clean_name =
            mon.name.empty() ? std::format("Monitor {}", disp_num) : mon.name;
        monitor_labels.push_back(std::format("{}: {} - {}x{} ({:.0f} Hz)", disp_num, clean_name,
                                             mon.width, mon.height, mon.refresh_rate));
        monitor_indices.push_back(mon.index);
      }
      if (monitor_labels.empty()) {
        monitor_labels.push_back(es ? "1: Monitor principal" : "1: Primary Display");
        monitor_indices.push_back(0);
      }

      std::vector<std::string> audio_out_labels = {
          es ? "Predeterminado de Windows" : "Windows Default",
      };
      std::vector<std::string> audio_out_values = {""};
      for (const auto& dev : ListWindowsAudioPlaybackDevices()) {
        audio_out_labels.push_back(dev);
        audio_out_values.push_back(dev);
      }
      const std::string saved_out_dev = applehead_settings_.audio_output_device.Get();
      if (!saved_out_dev.empty() && saved_out_dev != "default" &&
          std::find(audio_out_values.begin(), audio_out_values.end(), saved_out_dev) ==
              audio_out_values.end()) {
        audio_out_labels.push_back(saved_out_dev);
        audio_out_values.push_back(saved_out_dev);
      }

      std::vector<std::string> mic_labels = {
          es ? "Desactivado" : "Disabled",
          es ? "Predeterminado de Windows" : "Windows Default",
      };
      std::vector<std::string> mic_values = {"", "default"};
      for (const auto& dev : GetAudio().ListRecordingDevices()) {
        mic_labels.push_back(dev);
        mic_values.push_back(dev);
      }
      const std::string saved_mic = audio_settings.usb_microphone_1.Get();
      if (!saved_mic.empty() && saved_mic != "default" && saved_mic != "none" &&
          std::find(mic_values.begin(), mic_values.end(), saved_mic) == mic_values.end()) {
        mic_labels.push_back(saved_mic);
        mic_values.push_back(saved_mic);
      }

      const std::string when_next_launch =
          es ? "Aplica al próximo inicio" : "Applies on next launch";

      rex::ui::GameMenuSection general;
      general.title = "General";
      general.subtitle =
          es ? "Perfil de jugador, idioma, inicio del juego e interfaz."
             : "Player profile, in-game language, startup flow, and UI.";
      general.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "PERFIL DE JUGADOR" : "PLAYER PROFILE",
      });
      general.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kButton,
          .label = es ? std::format("Nombre del jugador: {}", active_player_name)
                      : std::format("Player Name: {}", active_player_name),
          .hint = es ? "Clic para editar tu gamertag (máx. 15 caracteres)"
                     : "Click to edit your gamertag (up to 15 chars)",
          .press =
              [this, es, active_player_name]() {
                GetUI().ShowPrompt(
                    {
                        .title = es ? "Nombre del jugador" : "Player Name",
                        .body = es ? "Se muestra en el menú y tabla de puntos (máx. 15 caracteres "
                                     "ASCII; vacío = User). Tus partidas guardadas no se pierden."
                                   : "Displayed in menus and leaderboards (up to 15 ASCII chars; "
                                     "empty = User). Existing save files stay untouched.",
                        .buttons = {es ? "Guardar" : "Save", es ? "Cancelar" : "Cancel"},
                        .text_input = true,
                        .default_text = (active_player_name == "User") ? "" : active_player_name,
                        .max_length = 15,
                    },
                    [this](const rex::ui::PromptResult& res) {
                      if (res.canceled || res.button != 0) {
                        return;
                      }
                      const std::string clean = rex::xam::UserProfile::TitleName(res.text);
                      if (clean != applehead_settings_.player_name.Get()) {
                        ApplyRuntimeSetting(applehead_settings_.player_name, clean);
                        ApplyRegistryText(rex::SettingLayer::kRuntime, "kernel.profile_name",
                                          clean);
                        pending_restart_ = true;
                        SaveSettingsToDisk();
                      }
                    });
              },
          .help = es ? "Reemplaza 'User' por tu gamertag personalizado sin cambiar la carpeta XUID "
                       "de tus partidas guardadas."
                     : "Replaces 'User' with your custom gamertag while keeping your XUID save "
                       "folder intact.",
          .when = when_next_launch,
      });
      general.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "IDIOMA" : "LANGUAGE",
      });
      general.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Idioma del juego" : "Game Language",
          .hint = es ? "Idioma de textos y menús internos de Xbox 360"
                     : "In-game Xbox 360 UI and subtitle language",
          .values = {es ? "Auto (Sistema)" : "Auto (System)", "Español", "English", "Français",
                     "Deutsch", "Italiano", "Nederlands", "Polski"},
          .get = [this]() -> rex::i32 {
            const rex::i32 cur = applehead_settings_.game_language.Get();
            for (size_t i = 0; i < kLanguageIds.size(); ++i) {
              if (cur == kLanguageIds[i]) {
                return static_cast<rex::i32>(i);
              }
            }
            return 0;
          },
          .set = [this](rex::i32 idx) {
            const rex::i32 lang = kLanguageIds[static_cast<size_t>(std::clamp(idx, 0, 7))];
            if (lang != applehead_settings_.game_language.Get()) {
              ApplyRuntimeSetting(applehead_settings_.game_language, lang);
              GetUI().SetOverlayLanguage(static_cast<rex::u32>(std::max(lang, 0)));
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "En 'Auto (Sistema)' sigue el idioma de Windows (Español)."
                     : "'Auto (System)' follows your Windows language automatically.",
          .when = when_next_launch,
      });
      general.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "INICIO E INTERFAZ" : "STARTUP & INTERFACE",
      });
      general.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Saltar Hub de inicio (entrar directo)" : "Skip Pre-Launch Hub",
          .hint = es ? "Omite el launcher visual al abrir y entra directo al juego"
                     : "Skips the pre-launch hub on startup and launches the title directly",
          .get = [this]() -> rex::i32 {
            return applehead_settings_.skip_launcher.Get() ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            ApplyRuntimeSetting(applehead_settings_.skip_launcher, v != 0);
          },
          .default_index = 0,
          .help = es ? "Si lo desactivas volverás a ver el Hub estilo launcher para elegir Kinect, "
                       "micrófono con medidor en vivo, perfil y mods antes de jugar."
                     : "Keep OFF to configure Kinect, live mic level, profile, and mods before playing.",
      });
      general.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Saltar videos de introducción" : "Skip Intro Videos",
          .hint = es ? "Saluda automáticamente al terminar la cinemática de apertura"
                     : "Automatically waves during the opening attract video",
          .get = [this]() -> rex::i32 {
            return applehead_settings_.auto_skip_intro.Get() ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            ApplyRuntimeSetting(applehead_settings_.auto_skip_intro, v != 0);
          },
          .default_index = 1,
          .help = es ? "Realiza un saludo virtual automático en el video introductorio al iniciar."
                     : "Performs an automatic virtual wave during the opening attract video.",
      });
      general.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Barra y botones en pantalla (HUD)" : "On-Screen Toolbar & Reticle (HUD)",
          .hint = es ? "Botones clicables (Configuración, Pausa, Saludar), FPS y mira HUD"
                     : "Clickable toolbar (Settings, Pause, Wave), live FPS, and reticle",
          .get = [this]() -> rex::i32 {
            return applehead_settings_.show_virtual_hud.Get() ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            ApplyRuntimeSetting(applehead_settings_.show_virtual_hud, v != 0);
          },
          .default_index = 1,
          .help = es ? "Muestra botones directos abajo a la izquierda, mira y FPS. Aunque lo "
                       "apagues, F2 o el Configurador Kinect del juego abren Configuración."
                     : "Shows bottom-left quick buttons, aiming reticle, and FPS. Even when OFF, "
                       "F2 or the in-game Kinect Tuner opens Settings.",
      });
      general.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Teclas de depuración (F3 / F4 / Consola)"
                     : "Debug Hotkeys (F3 / F4 / Console)",
          .hint = es ? "Activa FPS overlay (F3), ajustes avanzados (F4) y consola (`)"
                     : "Enables debug FPS overlay (F3), advanced settings (F4), and console (`)",
          .get = [&ui_settings]() -> rex::i32 { return ui_settings.debug_hotkeys.Get() ? 1 : 0; },
          .set = [&ui_settings](rex::i32 v) {
            ApplyRuntimeSetting(ui_settings.debug_hotkeys, v != 0);
          },
          .default_index = 1,
          .help = es ? "Permite abrir paneles técnicos del SDK con F3 y F4."
                     : "Enables SDK developer hotkeys F3, F4, and console key.",
      });
      general.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Notificaciones de logros" : "Achievement Notifications",
          .hint = es ? "Muestra tarjetas arriba cuando desbloqueas un logro"
                     : "Shows a card at the top of the screen on achievement unlock",
          .get = [&ui_settings]() -> rex::i32 {
            return ui_settings.achievement_toasts.GetText() != "false" ? 1 : 0;
          },
          .set = [this, &ui_settings](rex::i32 v) {
            const bool val = (v != 0);
            if (val != (ui_settings.achievement_toasts.GetText() != "false")) {
              ApplyRuntimeSetting(ui_settings.achievement_toasts, val);
              pending_restart_ = true;
            }
          },
          .default_index = 1,
          .help = es ? "Muestra avisos emergentes al desbloquear logros de Xbox 360 (la lista con "
                       "F7 sigue disponible)."
                     : "Shows toast notifications when unlocking achievements (F7 list stays "
                       "available).",
          .when = when_next_launch,
      });
      general.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Confirmar al salir" : "Quit Confirmation Prompt",
          .hint = es ? "Pregunta antes de cerrar el juego con Botón B / Atrás"
                     : "Prompts for confirmation before exiting the game",
          .get = [&ui_settings]() -> rex::i32 { return ui_settings.quit_prompt.Get() ? 1 : 0; },
          .set = [&ui_settings](rex::i32 v) {
            ApplyRuntimeSetting(ui_settings.quit_prompt, v != 0);
          },
          .default_index = 1,
          .help = es ? "Evita cierres accidentales mostrando un diálogo de confirmación."
                     : "Prevents accidental exits by asking for confirmation.",
      });
      general.rows.push_back(make_restart_row());

      rex::ui::GameMenuSection display;
      display.title = es ? "Pantalla" : "Display";
      display.subtitle =
          es ? "Monitor, ventana, resolución, panorámica Hor+ real y fluidez."
             : "Monitor, display mode, resolution, true Hor+ widescreen, and frame pacing.";
      display.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "MONITOR Y VENTANA" : "MONITOR & WINDOW",
      });
      display.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = "Monitor",
          .hint = es ? "Pantalla física en la que se abre el juego"
                     : "Physical display where the game window opens",
          .values = std::move(monitor_labels),
          .get = [&ui_settings, monitor_indices]() -> rex::i32 {
            const rex::i32 cur = ui_settings.monitor.Get();
            for (size_t i = 0; i < monitor_indices.size(); ++i) {
              if (monitor_indices[i] == cur) {
                return static_cast<rex::i32>(i);
              }
            }
            return 0;
          },
          .set = [&ui_settings, monitor_indices](rex::i32 idx) {
            if (monitor_indices.empty()) {
              return;
            }
            const size_t i = static_cast<size_t>(std::clamp<rex::i32>(
                idx, 0, static_cast<rex::i32>(monitor_indices.size()) - 1));
            ApplyRuntimeSetting(ui_settings.monitor, monitor_indices[i]);
          },
          .default_index = 0,
          .help = es ? "Elige en qué pantalla o televisor conectado se muestra el juego."
                     : "Selects which connected display or TV runs the game window.",
      });
      display.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Tipo de pantalla" : "Display Mode",
          .hint = es ? "Ventana, Pantalla completa sin bordes o Exclusiva"
                     : "Windowed, Borderless Fullscreen, or Exclusive Fullscreen",
          .values = {es ? "Ventana" : "Windowed",
                     es ? "Sin bordes (Pantalla completa)" : "Borderless Fullscreen",
                     es ? "Pantalla completa exclusiva" : "Exclusive Fullscreen"},
          .get = [&ui_settings]() -> rex::i32 {
            if (!ui_settings.fullscreen.Get()) {
              return 0;
            }
            return ui_settings.fullscreen_exclusive.Get() ? 2 : 1;
          },
          .set = [&ui_settings](rex::i32 idx) {
            const rex::i32 mode = std::clamp(idx, 0, 2);
            ApplyRuntimeSetting(ui_settings.fullscreen, mode != 0);
            ApplyRuntimeSetting(ui_settings.fullscreen_exclusive, mode == 2);
          },
          .default_index = 0,
          .help = es ? "'Sin bordes' rellena el monitor con Alt+Tab instantáneo; 'Exclusiva' toma "
                       "control directo del modo de pantalla."
                     : "'Borderless' fills the display with instant Alt+Tab; 'Exclusive' takes "
                       "direct display mode ownership.",
      });
      display.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Resolución" : "Resolution",
          .hint = es ? "9 presets desde 540p hasta 4K (1080p, UW y 1440p incluidos)"
                     : "9 presets from 540p up to 4K (1080p, UW & 1440p included)",
          .values = {"960x540 (540p)", "1280x720 (720p)", "1366x768 (768p)", "1600x900 (900p)",
                     "1920x1080 (1080p)", "2560x1080 (UW 1080p)", "2560x1440 (1440p 2K)",
                     "3440x1440 (UW 1440p)", "3840x2160 (4K)"},
          .get = [&ui_settings]() -> rex::i32 {
            const rex::i32 w = ui_settings.window_width.Get();
            const rex::i32 h = ui_settings.window_height.Get();
            for (size_t i = 0; i < kWindowWidths.size(); ++i) {
              if (w == kWindowWidths[i] && h == kWindowHeights[i]) {
                return static_cast<rex::i32>(i);
              }
            }
            const std::string res = NormalizeResPreset(ui_settings.resolution.Get());
            for (size_t i = 0; i < kWindowResPresets.size(); ++i) {
              if (res == kWindowResPresets[i]) {
                return static_cast<rex::i32>(i);
              }
            }
            return 1;
          },
          .set = [&ui_settings](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 8));
            ApplyRuntimeSetting(ui_settings.resolution, std::string(""));
            ApplyRuntimeSetting(ui_settings.window_width, kWindowWidths[i]);
            ApplyRuntimeSetting(ui_settings.window_height, kWindowHeights[i]);
          },
          .default_index = 1,
          .help = es ? "Cambia el tamaño real de la ventana al instante. Para ultrawide usa "
                       "2560x1080 o 3440x1440 junto con 'Panorámica / Llenar (Hor+)' abajo."
                     : "Resizes output immediately. For ultrawide, combine 2560x1080 or 3440x1440 "
                       "with 'Panorámica / Llenar (Hor+)' below.",
      });
      display.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Formato de imagen" : "Aspect Ratio",
          .hint = es ? "Panorámica Hor+ real (amplía cámara 3D sin franjas negras)"
                     : "True Hor+ widescreen (widens 3D camera without black bars)",
          .values = {es ? "Auto (16:9)" : "Auto (16:9)",
                     es ? "Panorámica / Llenar (Hor+)" : "Widescreen / Fill (Hor+)", "16:9",
                     "16:10 (Hor+)", "21:9 Ultrawide (Hor+)", "32:9 Super Ultrawide (Hor+)",
                     "4:3"},
          .get = [this]() -> rex::i32 {
            return FindStringIndex(kAspectModes, applehead_settings_.aspect_mode.Get(), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 6));
            const std::string mode = kAspectModes[i];
            if (mode != applehead_settings_.aspect_mode.Get()) {
              ApplyRuntimeSetting(applehead_settings_.aspect_mode, mode);
              const bool is_native = (applehead_settings_.gpu_backend.Get() == "native");
              ApplyAspectMode(mode, rex::SettingLayer::kRuntime, true, is_native);
              if (is_native) {
                pending_restart_ = true;
              }
            }
          },
          .default_index = 0,
          .help = es ? "'Panorámica / Llenar (Hor+)', '21:9' y '32:9' amplían el campo de visión "
                       "horizontal 3D para quitar franjas negras manteniendo personajes sin "
                       "estiramiento."
                     : "'Fill (Hor+)', '21:9', and '32:9' widen horizontal 3D FOV instead of "
                       "stretching or adding black bars.",
          .when = es ? "Hor+ en Vulkan aplica al próximo inicio" : "Hor+ in Vulkan applies next launch",
      });
      display.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "FLUIDEZ Y CURSOR" : "PACING & CURSOR",
      });
      display.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Frecuencia de imagen (Límite FPS)" : "Frame Rate Limit",
          .hint = es ? "Limita cuadros por segundo máximos o déjalo sin límite"
                     : "Caps maximum presents per second or leaves uncapped",
          .values = {es ? "Sin límite" : "Uncapped", "30 FPS", "60 FPS", "75 FPS", "120 FPS",
                     "144 FPS"},
          .get = [&gpu_settings]() -> rex::i32 {
            const double cur = gpu_settings.frame_limit.Get();
            for (size_t i = 0; i < kFrameLimits.size(); ++i) {
              if (std::fabs(cur - kFrameLimits[i]) < 0.5) {
                return static_cast<rex::i32>(i);
              }
            }
            return 0;
          },
          .set = [&gpu_settings](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 5));
            ApplyRuntimeSetting(gpu_settings.frame_limit, kFrameLimits[i]);
          },
          .default_index = 0,
          .help = es ? "En monitores de 120/144 Hz, fijar '60 FPS' ayuda a mantener ritmo estable."
                     : "On 120/144 Hz monitors, capping to 60 FPS can stabilize pacing.",
      });
      display.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = "V-Sync",
          .hint = es ? "Sincronización vertical para evitar tearing en video Bink"
                     : "Vertical sync to prevent screen tearing in Bink videos",
          .get = [&gpu_settings]() -> rex::i32 { return gpu_settings.vsync.Get() ? 1 : 0; },
          .set = [&gpu_settings](rex::i32 v) {
            const bool en = (v != 0);
            ApplyRuntimeSetting(gpu_settings.vsync, en);
            ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.present_mode",
                              en ? "vsync" : "immediate");
          },
          .default_index = 1,
          .help = es ? "Recomendado activado para mantener sincronía entre música, baile y video."
                     : "Recommended ON to keep music, choreography, and video synchronized.",
      });
      display.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Sincronizar con refresco del monitor" : "Follow Display VBlank",
          .hint = es ? "Alinea el pulso interno con tu monitor (evita micro-tirones)"
                     : "Locks guest vblank timing to the host monitor refresh",
          .get = [&gpu_settings]() -> rex::i32 {
            return gpu_settings.vblank_follows_display.Get() ? 1 : 0;
          },
          .set = [&gpu_settings](rex::i32 v) {
            ApplyRuntimeSetting(gpu_settings.vblank_follows_display, v != 0);
          },
          .default_index = 1,
          .help = es ? "Con V-Sync activo evita frames repetidos o saltados durante canciones."
                     : "When V-Sync is ON, avoids periodic frame drops/repeats on 60 Hz displays.",
      });
      display.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Ocultar cursor inactivo" : "Hide Idle Cursor",
          .hint = es ? "Oculta la flecha de Windows tras unos segundos sin moverla"
                     : "Hides the Windows cursor after inactivity",
          .values = {es ? "Nunca" : "Never", "2 s", "5 s", "10 s"},
          .get = [&ui_settings]() -> rex::i32 {
            const double cur = ui_settings.cursor_timeout.Get();
            for (size_t i = 0; i < kCursorTimeouts.size(); ++i) {
              if (std::fabs(cur - kCursorTimeouts[i]) < 0.25) {
                return static_cast<rex::i32>(i);
              }
            }
            return 0;
          },
          .set = [&ui_settings](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 3));
            ApplyRuntimeSetting(ui_settings.cursor_timeout, kCursorTimeouts[i]);
          },
          .default_index = 0,
          .help = es ? "Útil si juegas con Kinect físico o quieres ocultar el cursor en canciones."
                     : "Useful when playing with a physical Kinect sensor or during songs.",
      });
      display.rows.push_back(make_restart_row());

      rex::ui::GameMenuSection graphics;
      graphics.title = es ? "Gráficos" : "Graphics";
      graphics.subtitle =
          es ? "NativeXRenderer (Vulkan nativo), escala 3D, SMAA/FSR/NIS, fluidez y respaldo Xenos."
             : "NativeXRenderer (native Vulkan), 3D scale, SMAA/FSR/NIS, pacing & Xenos fallback.";
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kButton,
          .label = es ? "Optimizar 60 FPS (GPU integrada / Laptop)"
                      : "Optimize 60 FPS (Integrated GPU / Laptop)",
          .hint = es ? "Aplica 720p + SMAA + NIS 45% + XeGTAO Off + efectos ligeros para 60 FPS"
                     : "Sets 720p + SMAA + NIS 45% + XeGTAO Off + fast post-FX for locked 60 FPS",
          .press = [this]() { ApplyIntegrated60FpsPreset(); },
          .primary = true,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "RENDERIZADOR" : "RENDERER",
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Renderizador" : "Graphics Backend",
          .hint = es ? "NativeXRenderer (Vulkan nativo - 60 FPS) o respaldo Xenos D3D12/Vulkan"
                     : "NativeXRenderer (native Vulkan - 60 FPS) or Xenos D3D12/Vulkan fallback",
          .values = {es ? "NativeXRenderer (Vulkan - Recomendado)"
                        : "NativeXRenderer (Vulkan - Recommended)",
                     es ? "Direct3D 12 (Xenos - Respaldo)" : "Direct3D 12 (Xenos - Fallback)",
                     es ? "Vulkan (Xenos - Respaldo)" : "Vulkan (Xenos - Fallback)"},
          .get = [this]() -> rex::i32 {
            return FindStringIndex(kGpuBackends, applehead_settings_.gpu_backend.Get(), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            const std::string val = kGpuBackends[i];
            if (val != applehead_settings_.gpu_backend.Get()) {
              ApplyRuntimeSetting(applehead_settings_.gpu_backend, val);
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.enabled",
                                val == "native" ? "true" : "false");
              ApplyRegistryText(rex::SettingLayer::kRuntime, "gpu.driver", val);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "NativeXRenderer corre en Vulkan nativo vía DiligentCore con SMAA, NIS/FSR, "
                       "XeGTAO y texturas HD."
                     : "NativeXRenderer runs on native Vulkan via DiligentCore with SMAA, NIS/FSR, "
                       "XeGTAO, and custom HD texture packs.",
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "NATIVEXRENDERER (VULKAN)" : "NATIVEXRENDERER (VULKAN)",
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Escala de render" : "Render Scale",
          .hint = es ? "1.0x (720p + NIS) da 60 FPS en iGPU; 1.5x (1080p) renderiza nativo"
                     : "1.0x (720p + NIS) locks 60 FPS on iGPU; 1.5x renders native 1080p",
          .values = {es ? "Auto (Ventana)" : "Auto (Window)",
                     es ? "1.0x (720p - 60 FPS)" : "1.0x (720p - 60 FPS)", "1.25x (900p)",
                     es ? "1.5x (1080p Nativo)" : "1.5x (1080p Native)", "2.0x (1440p 2K)"},
          .get = []() -> rex::i32 {
            const double cur = ParseDoubleOr(
                GetRegistryTextOr("native_x_renderer.resolution_scale", "1"), 1.0);
            if (cur <= 0.05) {
              return 0;
            }
            for (size_t i = 1; i < kNxrResScales.size(); ++i) {
              if (std::fabs(cur - kNxrResScales[i]) < 0.08) {
                return static_cast<rex::i32>(i);
              }
            }
            return 1;
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 4));
            if (GetRegistryTextOr("native_x_renderer.resolution_scale", "1") !=
                kNxrResScaleStrs[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.resolution_scale",
                                kNxrResScaleStrs[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 1,
          .help = es ? "En gráficos integrados Radeon Vega/Iris, 1.0x con SMAA + NIS 50% logra "
                       "60 FPS muy nítidos."
                     : "On integrated GPUs, 1.0x with SMAA + 50% NIS achieves smooth 60 FPS.",
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Escala 3D (HUD nítido)" : "3D Scene Scale (Crisp HUD)",
          .hint = es ? "Reduce solo el pase 3D manteniendo menús, letras y HUD al 100 %"
                     : "Scales 3D rendering while keeping HUD & menus sharp at full resolution",
          .values = {es ? "100 % (Original)" : "100% (Native)",
                     es ? "85 % (Equilibrado)" : "85% (Balanced)", "75 % (+FPS)",
                     "67 % (Ultra FPS)"},
          .get = []() -> rex::i32 {
            return FindStringIndex(kSceneScales,
                                   GetRegistryTextOr("native_x_renderer.scene_scale", "0"), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 3));
            if (GetRegistryTextOr("native_x_renderer.scene_scale", "0") != kSceneScales[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.scene_scale",
                                kSceneScales[i]);
              if (i != 0 &&
                  IsTemporalUpscalerMode(GetRegistryTextOr("native_x_renderer.antialiasing", "smaa"))) {
                ApplyAntialiasingMode("smaa", rex::SettingLayer::kRuntime);
              }
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Útil si quieres jugar en 1080p/1440p manteniendo 60 FPS sólidos con HUD "
                       "totalmente nítido."
                     : "Lets you keep 1080p/1440p UI sharpness while lowering 3D fillrate load.",
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Antialiasing y Super-Resolución (FSR 3.1 / DLSS)"
                      : "Anti-Aliasing & Super-Resolution (FSR 3.1 / DLSS)",
          .hint = es ? "SMAA / FXAA, AMD FSR 3.1 (cualquier GPU) o NVIDIA DLAA / DLSS 3.10 (RTX)"
                     : "SMAA / FXAA, AMD FSR 3.1 (any GPU), or NVIDIA DLAA / DLSS 3.10 (RTX)",
          .values = {es ? "SMAA (Recomendado)" : "SMAA (Recommended)", "FXAA",
                     es ? "Desactivado" : "Off",
                     es ? "AMD FSR 3.1 - AA Nativo" : "AMD FSR 3.1 - Native AA",
                     es ? "AMD FSR 3.1 - Calidad" : "AMD FSR 3.1 - Quality",
                     es ? "AMD FSR 3.1 - Equilibrado" : "AMD FSR 3.1 - Balanced",
                     es ? "AMD FSR 3.1 - Rendimiento" : "AMD FSR 3.1 - Performance",
                     es ? "AMD FSR 3.1 - Ultra Rendimiento" : "AMD FSR 3.1 - Ultra Performance",
                     "NVIDIA DLAA (RTX)",
                     es ? "NVIDIA DLSS - Calidad (RTX)" : "NVIDIA DLSS - Quality (RTX)",
                     es ? "NVIDIA DLSS - Equilibrado (RTX)" : "NVIDIA DLSS - Balanced (RTX)",
                     es ? "NVIDIA DLSS - Rendimiento (RTX)" : "NVIDIA DLSS - Performance (RTX)",
                     es ? "NVIDIA DLSS - Ultra Rendimiento (RTX)"
                        : "NVIDIA DLSS - Ultra Performance (RTX)"},
          .get = []() -> rex::i32 {
            return FindStringIndex(
                kNxrAA, GetRegistryTextOr("native_x_renderer.antialiasing", "smaa"), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 12));
            if (GetRegistryTextOr("native_x_renderer.antialiasing", "smaa") != kNxrAA[i]) {
              ApplyAntialiasingMode(kNxrAA[i], rex::SettingLayer::kRuntime);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "FSR 3.1 funciona en tarjetas AMD, NVIDIA e Intel. DLSS y DLAA usan el "
                       "driver NGX en tarjetas NVIDIA RTX (si no está disponible, vuelve a SMAA)."
                     : "FSR 3.1 works across AMD, NVIDIA, and Intel GPUs. DLSS and DLAA run on "
                       "NVIDIA RTX cards (falling back to SMAA if unavailable).",
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Modelo NVIDIA DLSS" : "NVIDIA DLSS Model",
          .hint = es ? "Transformer (DLSS 310 más nítido) o CNN clásico"
                     : "Transformer (DLSS 310 sharper preset) or classic CNN",
          .values = {"Transformer (Preset K/M/L)", "CNN (Preset F)"},
          .get = []() -> rex::i32 {
            return FindStringIndex(
                kDlssModels, GetRegistryTextOr("native_x_renderer.dlss_model", ""), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 1));
            if (GetRegistryTextOr("native_x_renderer.dlss_model", "") != kDlssModels[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.dlss_model",
                                kDlssModels[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Generación de Fotogramas (AMD FSR 3.1 Frame Gen)"
                      : "Frame Generation (AMD FSR 3.1)",
          .hint = es ? "Interpola fotogramas intermedios en monitores de 120 Hz o más"
                     : "Generates intermediate frames on high-refresh displays (120 Hz+)",
          .get = []() -> rex::i32 {
            return GetRegistryBoolOr("native_x_renderer.frame_generation", false) ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            const bool val = (v != 0);
            if (val != GetRegistryBoolOr("native_x_renderer.frame_generation", false)) {
              ApplyRegistryText(rex::SettingLayer::kRuntime,
                                "native_x_renderer.frame_generation", val ? "true" : "false");
              if (val) {
                const std::string cur_aa =
                    GetRegistryTextOr("native_x_renderer.antialiasing", "smaa");
                if (cur_aa == "smaa" || cur_aa == "fxaa" || cur_aa == "off") {
                  ApplyRegistryText(rex::SettingLayer::kRuntime,
                                    "native_x_renderer.antialiasing", "fsr_native");
                }
              }
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Usa vectores de movimiento 3D + flujo óptico de FidelityFX (requiere "
                       "modo temporal FSR 3.1 o DLSS/DLAA; si tenías SMAA activa FSR 3.1 Nativo)."
                     : "Uses 3D motion vectors + FidelityFX optical flow (automatically enables "
                       "FSR 3.1 Native AA if SMAA/FXAA was active).",
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Rango Dinámico (HDR)" : "High Dynamic Range (HDR)",
          .hint = es ? "Activa presentación sobre Swapchain DXGI para Windows 11 Auto HDR / RTX HDR"
                     : "Presents Vulkan over DXGI Swapchain for Windows 11 Auto HDR / RTX HDR",
          .values = {es ? "SDR Estándar" : "Standard SDR",
                     "Windows 11 Auto HDR / NVIDIA RTX HDR (DXGI)"},
          .get = [this]() -> rex::i32 {
            return FindStringIndex(kHdrModes, applehead_settings_.hdr_mode.Get(), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 1));
            const std::string val = kHdrModes[i];
            if (val != applehead_settings_.hdr_mode.Get()) {
              ApplyRuntimeSetting(applehead_settings_.hdr_mode, val);
              ApplyHdrInitSettings(val, rex::SettingLayer::kRuntime);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Escalado de salida" : "Output Upscaling",
          .hint = es ? "Filtro al escalar a tu ventana/monitor (NIS y FSR 1.0 realzan bordes)"
                     : "Scaling filter to window/monitor (NIS and FSR 1.0 sharpen edges)",
          .values = {"NIS (NVIDIA Image Scaling)", "FSR 1.0 (AMD FidelityFX)",
                     es ? "Bilineal (+ AMD CAS)" : "Bilinear (+ AMD CAS)"},
          .get = []() -> rex::i32 {
            return FindStringIndex(
                kNxrScaling, GetRegistryTextOr("native_x_renderer.scaling", "nis"), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            if (GetRegistryTextOr("native_x_renderer.scaling", "nis") != kNxrScaling[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.scaling",
                                kNxrScaling[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "NIS y FSR 1.0 funcionan en cualquier GPU AMD, NVIDIA o Intel."
                     : "NIS and FSR 1.0 work across AMD, NVIDIA, and Intel GPUs.",
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Nitidez (Sharpness)" : "Sharpening",
          .hint = es ? "Controla la intensidad de NIS / FSR RCAS / AMD CAS (50 % recomendado)"
                     : "Controls NIS / FSR RCAS / AMD CAS sharpening strength (50% recommended)",
          .values = {es ? "Desactivada (0 %)" : "Off (0%)", es ? "Suave (25 %)" : "Low (25%)",
                     es ? "Media (50 % - Recomendado)" : "Medium (50% - Recommended)",
                     es ? "Alta (75 %)" : "High (75%)", es ? "Máxima (100 %)" : "Max (100%)"},
          .get = []() -> rex::i32 {
            const double cur =
                ParseDoubleOr(GetRegistryTextOr("native_x_renderer.sharpness", "0.5"), 0.5);
            if (cur < 0.0) {
              return 2;
            }
            for (size_t i = 0; i < kNxrSharpness.size(); ++i) {
              if (std::fabs(cur - kNxrSharpness[i]) < 0.08) {
                return static_cast<rex::i32>(i);
              }
            }
            return 2;
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 4));
            if (GetRegistryTextOr("native_x_renderer.sharpness", "0.5") != kNxrSharpnessStrs[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.sharpness",
                                kNxrSharpnessStrs[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 2,
          .help = es ? "Elimina el desenfoque del reescalado y da más detalle a ropa y rostros."
                     : "Removes scaling softness and sharpens characters and stage details.",
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Sincronización Vulkan" : "Vulkan Present Mode",
          .hint = es ? "V-Sync FIFO elimina tearing; Desactivado (Immediate) baja latencia o usa VRR"
                     : "FIFO V-Sync removes tearing; Off (Immediate) lowers latency / supports VRR",
          .values = {es ? "V-Sync (FIFO - Recomendado)" : "V-Sync (FIFO - Recommended)",
                     es ? "Mailbox (Sin tearing)" : "Mailbox (No Tearing)",
                     es ? "Desactivado / VRR (Immediate)" : "Off / VRR (Immediate)"},
          .get = []() -> rex::i32 {
            return FindStringIndex(
                kNxrPresentModes, GetRegistryTextOr("native_x_renderer.present_mode", "vsync"), 0);
          },
          .set = [&gpu_settings](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.present_mode",
                              kNxrPresentModes[i]);
            ApplyRuntimeSetting(gpu_settings.vsync, i == 0);
          },
          .default_index = 0,
          .help = es ? "Se aplica en vivo al instante: V-Sync FIFO evita cortes; Immediate "
                       "muestra cada cuadro de inmediato para G-Sync/FreeSync."
                     : "Applies live immediately: FIFO prevents tearing; Immediate pairs with "
                       "VRR displays.",
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Hilo de grabación Vulkan (Multi-hilo)" : "Vulkan Record Thread",
          .hint = es ? "Reduce 4x la carga de CPU del renderizador y mejora 1 % low FPS"
                     : "Cuts renderer CPU time 4x and boosts 1% low smoothness",
          .get = []() -> rex::i32 {
            return GetRegistryBoolOr("native_x_renderer.record_thread", true) ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            const bool val = (v != 0);
            if (val != GetRegistryBoolOr("native_x_renderer.record_thread", true)) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.record_thread",
                                val ? "true" : "false");
              pending_restart_ = true;
            }
          },
          .default_index = 1,
          .help = es ? "Graba comandos Vulkan en un hilo paralelo al preparador de escena."
                     : "Records Vulkan commands on a worker thread in parallel.",
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Filtrado anisotrópico" : "Anisotropic Filtering",
          .hint = es ? "Nitidez de escenarios y reflejos vistos en ángulo (2x recomendado)"
                     : "Texture clarity at oblique angles (2x recommended)",
          .values = {es ? "Juego" : "Game", es ? "Desactivado" : "Off", "1x", "2x", "4x", "8x",
                     "16x"},
          .get = [&gpu_settings]() -> rex::i32 {
            return std::clamp(gpu_settings.anisotropic_override.Get() + 1, 0, 6);
          },
          .set = [&gpu_settings](rex::i32 idx) {
            const rex::i32 val = std::clamp(idx, 0, 6) - 1;
            ApplyRuntimeSetting(gpu_settings.anisotropic_override, val);
          },
          .default_index = 3,
          .help = es ? "2x o 4x mantienen nítido el suelo reflejante con mínimo costo."
                     : "2x or 4x keep reflective dance floors sharp with minimal GPU load.",
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Nitidez de texturas 3D (LOD Bias)" : "3D Texture Sharpness (LOD Bias)",
          .hint = es ? "Pide mipmaps más definidos para vestuario y escenario 3D"
                     : "Biases mipmaps toward sharper detail on characters and stage",
          .values = {es ? "Original (0.0)" : "Original (0.0)",
                     es ? "Más nítidas (-0.5)" : "Sharper (-0.5)",
                     es ? "Máxima nitidez (-1.0)" : "Maximum (-1.0)"},
          .get = []() -> rex::i32 {
            const double cur =
                ParseDoubleOr(GetRegistryTextOr("native_x_renderer.texture_lod_bias", "0"), 0.0);
            if (cur <= -0.75) return 2;
            if (cur <= -0.25) return 1;
            return 0;
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            if (GetRegistryTextOr("native_x_renderer.texture_lod_bias", "0") != kLodBiases[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.texture_lod_bias",
                                kLodBiases[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Valores negativos como -0.5 realzan detalles finos sin perder FPS."
                     : "Negative values like -0.5 increase texture crispness nearly for free.",
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "RESPALDO XENOS (D3D12 / VULKAN)" : "XENOS FALLBACK (D3D12 / VULKAN)",
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Perfil GPU (Xenos)" : "GPU Profile (Xenos)",
          .hint = es ? "RTV evita caídas a 20 FPS si usas el respaldo D3D12/Vulkan"
                     : "RTV prevents 20 FPS drops when using Xenos D3D12/Vulkan fallback",
          .values = {es ? "Rendimiento 60 FPS (RTV)" : "Performance 60 FPS (RTV)",
                     es ? "Equilibrado (RTV + MSAA)" : "Balanced (RTV + MSAA)",
                     es ? "Precisión Xbox 360 (ROV)" : "Xbox 360 Accurate (ROV)"},
          .get = [this]() -> rex::i32 {
            return FindStringIndex(kPerfProfiles, applehead_settings_.perf_profile.Get(), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            const std::string profile = kPerfProfiles[i];
            if (profile != applehead_settings_.perf_profile.Get()) {
              ApplyRuntimeSetting(applehead_settings_.perf_profile, profile);
              ApplyPerfProfileSettings(profile, rex::SettingLayer::kRuntime, false);
              if (applehead_settings_.gpu_backend.Get() != "native") {
                pending_restart_ = true;
              }
            }
          },
          .default_index = 0,
          .help = es ? "Solo afecta cuando seleccionas Direct3D 12 o Vulkan (Xenos) arriba."
                     : "Applies when using Direct3D 12 or Vulkan (Xenos fallback) above.",
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "FXAA / Escala / Opciones Xenos" : "Xenos FXAA",
          .hint = es ? "Suavizado Xenos si no usas NativeXRenderer"
                     : "Swapchain FXAA for Xenos fallback backend",
          .values = {es ? "Desactivado" : "Off", "FXAA (Ideal 1080p)", "FXAA Extremo"},
          .get = []() -> rex::i32 {
            return FindStringIndex(
                kPostEffects, GetRegistryTextOr("gpu.xenos.swap_post_effect", "fxaa"), 1);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            if (GetRegistryTextOr("gpu.xenos.swap_post_effect", "fxaa") != kPostEffects[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "gpu.xenos.swap_post_effect",
                                kPostEffects[i]);
              if (applehead_settings_.gpu_backend.Get() != "native") {
                pending_restart_ = true;
              }
            }
          },
          .default_index = 1,
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Escala 3D (Solo Xenos)" : "Xenos 3D Scale",
          .hint = es ? "Múltiplos enteros EDRAM (1x=720p, 2x=1440p, 3x=4K)"
                     : "Integer Xenos EDRAM multipliers (1x=720p, 2x=1440p, 3x=4K)",
          .values = {"1x (720p)", "2x (1440p)", "3x (2160p 4K)"},
          .get = [&gpu_settings]() -> rex::i32 {
            const rex::i32 sx = ParseIntOr(gpu_settings.resolution_scale_x.GetText(), 1);
            if (sx >= 3) return 2;
            if (sx == 2) return 1;
            return 0;
          },
          .set = [this, &gpu_settings](rex::i32 idx) {
            const rex::i32 scale = kResScales[static_cast<size_t>(std::clamp(idx, 0, 2))];
            if (scale != ParseIntOr(gpu_settings.resolution_scale_x.GetText(), 1)) {
              ApplyRuntimeSetting(gpu_settings.resolution_scale_x, scale);
              ApplyRuntimeSetting(gpu_settings.resolution_scale_y, scale);
              if (applehead_settings_.gpu_backend.Get() != "native") {
                pending_restart_ = true;
              }
            }
          },
          .default_index = 0,
          .when = when_next_launch,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Readback CPU (Xenos)" : "CPU Resolve Readback (Xenos)",
          .values = {es ? "Desactivado (Más FPS)" : "Off (Fastest)", es ? "Rápido" : "Fast",
                     es ? "Parcial" : "Some", es ? "Completo" : "Full"},
          .get = []() -> rex::i32 {
            return FindStringIndex(
                kReadbackModes, GetRegistryTextOr("gpu.xenos.readback_resolve", "none"), 0);
          },
          .set = [](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 3));
            ApplyRegistryText(rex::SettingLayer::kRuntime, "gpu.xenos.readback_resolve",
                              kReadbackModes[i]);
          },
          .default_index = 0,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Compilación asíncrona (Xenos)" : "Async Shader Compilation (Xenos)",
          .get = []() -> rex::i32 {
            return GetRegistryBoolOr("gpu.xenos.async_shader_compilation", true) ? 1 : 0;
          },
          .set = [](rex::i32 v) {
            ApplyRegistryText(rex::SettingLayer::kRuntime, "gpu.xenos.async_shader_compilation",
                              v ? "true" : "false");
          },
          .default_index = 1,
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Guardar caché de shaders (Xenos)" : "Persistent Shader Cache (Xenos)",
          .get = []() -> rex::i32 {
            return GetRegistryBoolOr("gpu.xenos.store_shaders", true) ? 1 : 0;
          },
          .set = [](rex::i32 v) {
            ApplyRegistryText(rex::SettingLayer::kRuntime, "gpu.xenos.store_shaders",
                              v ? "true" : "false");
          },
          .default_index = 1,
      });
      graphics.rows.push_back(make_restart_row());

      rex::ui::GameMenuSection effects;
      effects.title = es ? "Efectos" : "Effects";
      effects.subtitle =
          es ? "Desenfoque / bloom en vivo, reflejos, sombras HD y Oclusión Ambiental XeGTAO."
             : "Live Yeti blur/bloom, planar reflections, HD shadows & modern XeGTAO.";
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "POST-PROCESO Y REFLEJOS (EN VIVO)" : "POST-PROCESS & REFLECTIONS (LIVE)",
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Post-procesado y Desenfoque (Yeti)" : "Post-Processing & Blur (Yeti)",
          .hint = es ? "Cambia al instante sin reiniciar para ganar nitidez o rendimiento"
                     : "Changes live without restart for extra sharpness and FPS",
          .values = {es ? "Original (Juego)" : "Original (Game)",
                     es ? "Reducido (Más nítido)" : "Reduced (Sharper)",
                     es ? "Sin Blur / Bloom (+FPS)" : "Blur & Bloom Off (+FPS)"},
          .get = [this]() -> rex::i32 {
            std::string val = applehead_settings_.yeti_blur_mode.Get();
            if (val == "no_postfx") val = "off";
            return FindStringIndex(kYetiBlurModes, val, 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            ApplyRuntimeSetting(applehead_settings_.yeti_blur_mode, std::string(kYetiBlurModes[i]));
          },
          .default_index = 0,
          .help = es ? "'Reducido' quita iteraciones extra de blur; 'Sin Blur / Bloom' apaga el "
                       "resplandor del motor Yeti conservando intacta la escena."
                     : "'Reduced' trims extra blur iterations; 'Blur & Bloom Off' disables Yeti "
                       "bloom safely while keeping the full scene intact.",
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Densidad de partículas y efectos (Yeti)"
                      : "Stage Particle & VFX Density (Yeti)",
          .hint = es ? "Controla chispas, humo, polvo mágico y refracción en vivo"
                     : "Controls stage sparks, fog, magic dust, and refraction live",
          .values = {es ? "Apagadas (+Máx FPS)" : "Off (+Max FPS)",
                     es ? "Reducidas 50 % (+FPS)" : "Reduced 50% (+FPS)",
                     es ? "Normales (Consola)" : "Normal (Console)",
                     es ? "Ultra (Precisión completa)" : "Ultra (Full Precision)"},
          .get = [this]() -> rex::i32 {
            return FindStringIndex(kYetiParticleModes, applehead_settings_.yeti_particles.Get(), 2);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 3));
            ApplyRuntimeSetting(applehead_settings_.yeti_particles,
                                std::string(kYetiParticleModes[i]));
          },
          .default_index = 2,
          .help = es ? "Bájalo a 'Reducidas' o 'Apagadas' en escenarios pesados como Ghosts o "
                       "Earth Song para eliminar caídas de FPS al instante."
                     : "Lower to 'Reduced' or 'Off' on heavy particle stages like Ghosts for "
                       "an immediate FPS boost.",
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Reflejos del escenario (Yeti)" : "Stage Planar Reflections (Yeti)",
          .hint = es ? "Activa o desactiva en vivo el pase de reflejos en piso para ganar FPS"
                     : "Live toggle for the planar floor reflection render pass",
          .get = [this]() -> rex::i32 {
            return applehead_settings_.yeti_reflections.Get() ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            ApplyRuntimeSetting(applehead_settings_.yeti_reflections, v != 0);
          },
          .default_index = 1,
          .help = es ? "Desactívalo en GPU lentas para ahorrar una pasada de escena completa en "
                       "canciones con piso reflejante como Bad o Ghosts."
                     : "Turn OFF on slower GPUs to save a full reflection pass on shiny stages.",
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "MODO FOTO Y CAMARA LIBRE 3D" : "PHOTO MODE & 3D FREE CAMERA",
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Modo Foto / Cámara Libre (F8 o L3+R3)"
                      : "Photo Mode / Free Camera (F8 or L3+R3)",
          .hint = es ? "WASD/QE mover, Clic Der/IJKL girar, Rueda zoom, H ocultar HUD, R reset"
                     : "WASD/QE move, Right-Drag/IJKL look, Wheel zoom, H hide HUD, R reset",
          .get = []() -> rex::i32 { return applehead::gfx::IsFreeCameraEnabled() ? 1 : 0; },
          .set = [](rex::i32 v) {
            const bool en = (v != 0);
            applehead::gfx::SetFreeCameraEnabled(en);
            if (en) applehead::gfx::ResetFreeCamera();
          },
          .default_index = 0,
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "OCLUSIÓN AMBIENTAL MODERNA (XEGTAO)" : "MODERN AMBIENT OCCLUSION (XEGTAO)",
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Oclusión Ambiental (XeGTAO)" : "Ambient Occlusion (XeGTAO)",
          .hint = es ? "Sombras de contacto Intel XeGTAO sobre geometría y personajes"
                     : "Intel XeGTAO contact & crevice shadows on characters and stages",
          .values = {es ? "Desactivada" : "Off", es ? "Baja" : "Low",
                     es ? "Media (Recomendada)" : "Medium (Recommended)", es ? "Alta" : "High",
                     "Ultra"},
          .get = []() -> rex::i32 {
            return FindStringIndex(kAoQualities, GetRegistryTextOr("native_x_renderer.ao", "off"),
                                   0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 4));
            if (GetRegistryTextOr("native_x_renderer.ao", "off") != kAoQualities[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.ao",
                                kAoQualities[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Reemplaza la falta de profundidad con oclusión ambiental moderna de Intel "
                       "en NativeXRenderer."
                     : "Adds modern screen-space ambient occlusion at the end of the 3D pass.",
          .when = when_next_launch,
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Resolución de XeGTAO" : "XeGTAO Resolution",
          .hint = es ? "Media ahorra 75 % del costo en gráficos integrados"
                     : "Half resolution cuts XeGTAO GPU cost by ~75% on integrated GPUs",
          .values = {es ? "Media (Recomendada iGPU)" : "Half (Recommended iGPU)",
                     es ? "Completa (Más detalle)" : "Full (Higher Detail)"},
          .get = []() -> rex::i32 {
            return FindStringIndex(
                kAoResolutions, GetRegistryTextOr("native_x_renderer.ao_resolution", "half"), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 1));
            if (GetRegistryTextOr("native_x_renderer.ao_resolution", "half") !=
                kAoResolutions[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.ao_resolution",
                                kAoResolutions[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Media: la oclusión se calcula a mitad de resolución (casi igual de bien, "
                       "mucho más barata). Completa: detalle fino en esquinas y ropa, solo si te "
                       "sobran FPS."
                     : "Half: AO computed at half resolution (nearly identical look, far cheaper). "
                       "Full: fine crevice detail, only if you have spare FPS.",
          .when = when_next_launch,
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Intensidad de XeGTAO" : "XeGTAO Strength",
          .values = {es ? "Suave (0.6x)" : "Subtle (0.6x)", "Normal (1.0x)",
                     es ? "Marcada (1.4x)" : "Strong (1.4x)", es ? "Fuerte (1.8x)" : "Heavy (1.8x)"},
          .get = []() -> rex::i32 {
            const double cur =
                ParseDoubleOr(GetRegistryTextOr("native_x_renderer.ao_strength", "1"), 1.0);
            if (cur < 0.8) return 0;
            if (cur < 1.2) return 1;
            if (cur < 1.6) return 2;
            return 3;
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 3));
            if (GetRegistryTextOr("native_x_renderer.ao_strength", "1") != kAoStrengths[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.ao_strength",
                                kAoStrengths[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 1,
          .help = es ? "Qué tan oscuras se ven las sombras de contacto. Normal (1.0x) es el "
                       "balance correcto; sube solo si la escena se ve lavada."
                     : "How dark contact shadows look. Normal (1.0x) is the sweet spot; raise "
                       "only if the scene looks washed out.",
          .when = when_next_launch,
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "SOMBRAS Y POST-PROCESO VULKAN" : "SHADOWS & VULKAN POST-PROCESS",
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Resolución de mapas de sombra" : "Shadow Map Resolution",
          .hint = es ? "Multiplica la nitidez de sombras proyectadas en escenario y bailarines"
                     : "Multiplies projected shadow map resolution independently",
          .values = {es ? "Auto (Igual al juego)" : "Auto (Match Game)", "1.5x",
                     es ? "2.0x (Nítidas)" : "2.0x (Sharp)", "3.0x", "4.0x (Ultra)"},
          .get = []() -> rex::i32 {
            const double cur =
                ParseDoubleOr(GetRegistryTextOr("native_x_renderer.shadow_scale", "0"), 0.0);
            if (cur <= 0.1) return 0;
            if (cur < 1.75) return 1;
            if (cur < 2.5) return 2;
            if (cur < 3.5) return 3;
            return 4;
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 4));
            if (GetRegistryTextOr("native_x_renderer.shadow_scale", "0") != kShadowScales[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.shadow_scale",
                                kShadowScales[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "2.0x mejora bordes de sombras sin tener que subir toda la escala de render."
                     : "2.0x sharpens shadows without multiplying the whole framebuffer.",
          .when = when_next_launch,
      });
      effects.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Post-proceso a resolución base (D127)" : "Base-Res Post Buffers (D127)",
          .hint = es ? "Mantiene buffers 640x360 y 320x180 a 1x (evita rejilla y gana GPU en >1x)"
                     : "Keeps 640x360/320x180 blur targets at 1x (no bloom grid & faster GPU)",
          .get = []() -> rex::i32 {
            return GetRegistryBoolOr("native_x_renderer.unscaled_screen_fractions", true) ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            const bool val = (v != 0);
            if (val != GetRegistryBoolOr("native_x_renderer.unscaled_screen_fractions", true)) {
              ApplyRegistryText(rex::SettingLayer::kRuntime,
                                "native_x_renderer.unscaled_screen_fractions",
                                val ? "true" : "false");
              pending_restart_ = true;
            }
          },
          .default_index = 1,
          .help = es ? "Recomendado activado al subir Escala de render a 1.25x, 1.5x o 2.0x."
                     : "Recommended ON when raising Render Scale above 1.0x.",
          .when = when_next_launch,
      });
      effects.rows.push_back(make_restart_row());

      rex::ui::GameMenuSection textures;
      textures.title = es ? "Texturas (Mods)" : "Textures (Mods)";
      textures.subtitle =
          es ? "Packs de texturas HD externas en textures/ y volcado DDS para creadores."
             : "External HD texture packs in textures/ and DDS dumping for creators.";
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "PACKS EXTERNOS (TEXTURES/)" : "EXTERNAL PACKS (TEXTURES/)",
      });
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Cargar texturas personalizadas" : "Load Custom Textures (textures/)",
          .hint = es ? "Lee imágenes .png/.dds/.jpg/.tga nombradas por hash dentro de textures/"
                     : "Loads hash-named .png/.dds/.jpg/.tga replacements from textures/",
          .get = [this]() -> rex::i32 {
            return applehead_settings_.custom_textures.Get() ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            const bool val = (v != 0);
            if (val != applehead_settings_.custom_textures.Get()) {
              ApplyRuntimeSetting(applehead_settings_.custom_textures, val);
              const std::string tex_dir_utf8 =
                  rex::string::PathToUTF8(GetUserDataRoot() / "textures");
              ApplyRegistryText(rex::SettingLayer::kRuntime,
                                "native_x_renderer.texture_replacements",
                                val ? tex_dir_utf8 : "");
              pending_restart_ = true;
            }
          },
          .default_index = 1,
          .help = es ? "Acepta packs externos o tus propias texturas reescaladas a 2x/4x en la "
                       "carpeta textures/ junto al ejecutable (soporta subcarpetas)."
                     : "Loads custom or AI-upscaled textures inside textures/ next to the exe.",
          .when = when_next_launch,
      });
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Recarga en vivo al editar" : "Live Hot-Reload Textures",
          .hint = es ? "Vuelve a cargar imágenes modificadas cada 0.5 s mientras juegas"
                     : "Watches textures/ twice per second and reloads edited files live",
          .get = []() -> rex::i32 {
            return GetRegistryBoolOr("native_x_renderer.texture_reload", false) ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            const bool val = (v != 0);
            if (val != GetRegistryBoolOr("native_x_renderer.texture_reload", false)) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.texture_reload",
                                val ? "true" : "false");
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Ideal si estás creando o probando texturas HD en Photoshop/GIMP sin cerrar "
                       "el juego."
                     : "Great while authoring custom textures in real time.",
          .when = when_next_launch,
      });
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Memoria VRAM para packs" : "Texture Pack VRAM Budget",
          .hint = es ? "Límite de memoria GPU para texturas HD externas"
                     : "GPU memory budget dedicated to external texture packs",
          .values = {es ? "Auto (Recomendado)" : "Auto (Recommended)", "512 MB", "1024 MB",
                     "2048 MB", "4096 MB"},
          .get = []() -> rex::i32 {
            return FindStringIndex(
                kTexMemMbStrs, GetRegistryTextOr("native_x_renderer.texture_memory_mb", "0"), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 4));
            if (GetRegistryTextOr("native_x_renderer.texture_memory_mb", "0") != kTexMemMbStrs[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime,
                                "native_x_renderer.texture_memory_mb", kTexMemMbStrs[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Techo de memoria GPU para tus packs HD. Auto deja que el renderizador "
                       "decida; baja el límite si otro juego/programa también usa la GPU."
                     : "GPU memory ceiling for your HD packs. Auto lets the renderer decide; "
                       "lower it if other apps also need VRAM.",
          .when = when_next_launch,
      });
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "VOLCADO PARA CREADORES (DDS / HASHES)" : "CREATOR TOOLS (DDS DUMP / HASHES)",
      });
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Volcar texturas del juego a DDS" : "Dump Game Textures to DDS",
          .hint = es ? "Extrae las texturas originales a texture_dump/ con su hash de 16 dígitos"
                     : "Writes untiled base DDS textures into texture_dump/ named by 16-hex hash",
          .get = []() -> rex::i32 {
            return GetRegistryBoolOr("native_x_renderer.texture_dump", false) ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            const bool val = (v != 0);
            if (val != GetRegistryBoolOr("native_x_renderer.texture_dump", false)) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.texture_dump",
                                val ? "true" : "false");
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Actívalo solo cuando quieras extraer texturas para reescalar; desactívalo "
                       "después para ahorrar espacio y escritura en disco."
                     : "Enable temporarily to dump textures for upscaling, then turn off once done.",
          .when = when_next_launch,
      });
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Registrar hashes de texturas en log" : "Log Loaded Texture Hashes",
          .hint = es ? "Anota hash, formato y tamaño de cada textura en los registros"
                     : "Logs each texture's 16-hex hash, format and dimensions",
          .get = []() -> rex::i32 {
            return GetRegistryBoolOr("native_x_renderer.texture_log", false) ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            const bool val = (v != 0);
            if (val != GetRegistryBoolOr("native_x_renderer.texture_log", false)) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.texture_log",
                                val ? "true" : "false");
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Registra en logs/ el hash de 16 dígitos de cada textura cargada. "
                       "Necesario solo si vas a crear packs: con el hash sabes qué archivo "
                       "poner en textures/ para reemplazar esa textura."
                     : "Logs the 16-hex hash of every loaded texture. Only needed when "
                       "authoring packs: the hash tells you which file to drop in textures/.",
          .when = when_next_launch,
      });
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "CARPETAS DE TEXTURAS" : "TEXTURE FOLDERS",
      });
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kButton,
          .label = es ? "Abrir carpeta de mods Yeti (mods/)" : "Open Yeti Mods Folder (mods/)",
          .hint = es ? "Mods de Scripts, PostureRecording, Bink, Audio o menús .LIN"
                     : "VFS overlay mods for Scripts, PostureRecording, Bink, Audio, or .LIN",
          .press = []() {
            const auto exe_dir = GetExecutableDir();
            const auto data_root = GetUserDataRoot();
            applehead::mods::EnsureModsFolderAndGuide(exe_dir, data_root);
            OpenFolderInExplorer(data_root / "mods");
          },
      });
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kButton,
          .label = es ? "Abrir carpeta de texturas (textures/)" : "Open Custom Textures Folder",
          .hint = es ? "Abre textures/ e incluye LEEME-TEXTURAS.txt con instrucciones"
                     : "Opens textures/ containing LEEME-TEXTURAS.txt instructions",
          .press = []() {
            const auto exe_dir = GetExecutableDir();
            const auto data_root = GetUserDataRoot();
            EnsureCustomTexturesFolderAndGuide(exe_dir, data_root);
            OpenFolderInExplorer(data_root / "textures");
          },
      });
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kButton,
          .label = es ? "Abrir carpeta de volcado (texture_dump/)" : "Open Texture Dump Folder",
          .hint = es ? "Abre texture_dump/ donde se guardan los archivos .dds extraídos"
                     : "Opens texture_dump/ where dumped DDS assets are written",
          .press = []() { OpenFolderInExplorer(GetExecutableDir() / "texture_dump"); },
      });
      textures.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kNote,
          .label = es ? "Formato: coloca archivos .png, .dds, .jpg o .tga en textures/ empezando "
                        "por su hash de 16 dígitos hexadecimales (ej. A1B2C3D4E5F60708_MJ.png)."
                      : "Format: place .png, .dds, .jpg or .tga files under textures/ starting "
                        "with their 16-hex hash (e.g. A1B2C3D4E5F60708_MJ.png).",
      });
      textures.rows.push_back(make_restart_row());

      rex::ui::GameMenuSection audio;
      audio.title = "Audio";
      audio.subtitle =
          es ? "Salida WASAPI, estabilidad anti-cortes, volumen, sincronía y micrófono USB."
             : "WASAPI output, anti-stutter timing, volume, sync & USB singing microphone.";
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "SALIDA Y ESTABILIDAD" : "OUTPUT & STABILITY",
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Salida de audio" : "Audio Output Device",
          .hint = es ? "Altavoces, audífonos o TV por donde suena el juego"
                     : "Speakers, headphones, or TV used for audio playback",
          .values = std::move(audio_out_labels),
          .get = [this, audio_out_values]() -> rex::i32 {
            const std::string cur = applehead_settings_.audio_output_device.Get();
            for (size_t i = 0; i < audio_out_values.size(); ++i) {
              if (cur == audio_out_values[i]) {
                return static_cast<rex::i32>(i);
              }
            }
            return 0;
          },
          .set = [this, audio_out_values](rex::i32 idx) {
            if (audio_out_values.empty()) {
              return;
            }
            const size_t i = static_cast<size_t>(std::clamp<rex::i32>(
                idx, 0, static_cast<rex::i32>(audio_out_values.size()) - 1));
            if (audio_out_values[i] != applehead_settings_.audio_output_device.Get()) {
              ApplyRuntimeSetting(applehead_settings_.audio_output_device, audio_out_values[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .when = when_next_launch,
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Estabilidad y sincronía de audio" : "Audio Timing & Stability",
          .hint = es ? "'Sin cortes' espacia callbacks y activa prioridad Pro Audio en Windows"
                     : "'Stable' paces audio callbacks and enables Pro Audio thread priority",
          .values = {es ? "Sin cortes (Recomendado)" : "Stable (Recommended)",
                     es ? "Equilibrado" : "Balanced",
                     es ? "Baja latencia (WASAPI exclusivo)" : "Low Latency (WASAPI Exclusive)"},
          .get = [this]() -> rex::i32 {
            return FindStringIndex(kAudioModes, applehead_settings_.audio_mode.Get(), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            const std::string mode = kAudioModes[i];
            if (mode != applehead_settings_.audio_mode.Get()) {
              ApplyRuntimeSetting(applehead_settings_.audio_mode, mode);
              ApplyRuntimeSetting(applehead_settings_.audio_low_latency, mode == "low_latency");
              ApplyAudioInitSettings(applehead_settings_.audio_output_device.Get(),
                                     applehead_settings_.audio_channels.Get(), mode,
                                     rex::SettingLayer::kRuntime);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Evita micro-cortes o chasquidos en la música usando un búfer de 12 "
                       "cuadros, prioridad Pro Audio e intervalo uniforme de callbacks."
                     : "Eliminates audio pops and mix holes using Pro Audio priority, 12-frame "
                       "queue, and evenly paced callbacks.",
          .when = when_next_launch,
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Canales" : "Channels",
          .hint = es ? "Automático (5.1 si tu equipo lo soporta), Estéreo o Mono"
                     : "Auto (5.1 on surround devices), Force Stereo, or Mono",
          .values = {es ? "Automático" : "Auto", es ? "Estéreo" : "Stereo", "Mono"},
          .get = [this]() -> rex::i32 {
            return FindStringIndex(kAudioChannels, applehead_settings_.audio_channels.Get(), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            const std::string ch = kAudioChannels[i];
            if (ch != applehead_settings_.audio_channels.Get()) {
              ApplyRuntimeSetting(applehead_settings_.audio_channels, ch);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .when = when_next_launch,
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "VOLUMEN Y TIEMPO REAL" : "VOLUME & REAL-TIME SYNC",
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Volumen" : "Volume",
          .hint = es ? "Nivel maestro de salida de 0 % a 150 %"
                     : "Master audio output level from 0% to 150%",
          .values = {"0 %", "10 %", "20 %", "30 %", "40 %", "50 %", "60 %", "70 %", "80 %", "90 %",
                     "100 %", "120 %", "150 %"},
          .get = [&audio_settings]() -> rex::i32 {
            const rex::i32 cur = audio_settings.volume.Get();
            rex::i32 best_idx = 10;
            rex::i32 best_diff = 1000;
            for (size_t i = 0; i < kAudioVolumes.size(); ++i) {
              const rex::i32 diff = std::abs(cur - kAudioVolumes[i]);
              if (diff < best_diff) {
                best_diff = diff;
                best_idx = static_cast<rex::i32>(i);
              }
            }
            return best_idx;
          },
          .set = [&audio_settings](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 12));
            ApplyRuntimeSetting(audio_settings.volume, kAudioVolumes[i]);
          },
          .default_index = 10,
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Silenciar audio" : "Mute Audio",
          .get = [&audio_settings]() -> rex::i32 { return audio_settings.mute.Get() ? 1 : 0; },
          .set = [&audio_settings](rex::i32 v) { ApplyRuntimeSetting(audio_settings.mute, v != 0); },
          .default_index = 0,
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Silenciar en segundo plano" : "Mute When Unfocused",
          .get = [&audio_settings]() -> rex::i32 {
            return audio_settings.mute_unfocused.Get() ? 1 : 0;
          },
          .set = [&audio_settings](rex::i32 v) {
            ApplyRuntimeSetting(audio_settings.mute_unfocused, v != 0);
          },
          .default_index = 0,
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Mantener sincronía musical" : "Keep Real-Time Sync",
          .hint = es ? "Recupera atrasos de audio para no desfasar las canciones"
                     : "Drops stale queued audio frames if playback falls behind",
          .get = [&audio_settings]() -> rex::i32 {
            return audio_settings.keep_time.Get() ? 1 : 0;
          },
          .set = [&audio_settings](rex::i32 v) {
            ApplyRuntimeSetting(audio_settings.keep_time, v != 0);
          },
          .default_index = 1,
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "MICRÓFONO USB (CANTO)" : "USB MICROPHONE (SINGING)",
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Micrófono para cantar" : "Singing Microphone",
          .hint = es ? "Dispositivo de grabación usado como Micrófono USB de Xbox 360 "
                      "(micrófono de la laptop, USB, etc.). Se aplica al próximo inicio."
                     : "Windows recording device mapped to Xbox 360 USB Microphone 1 "
                       "(laptop/USB mic). Applies on next launch.",
          .values = std::move(mic_labels),
          .get = [&audio_settings, mic_values]() -> rex::i32 {
            const std::string cur = audio_settings.usb_microphone_1.Get();
            if (cur.empty() || cur == "none") {
              return 0;
            }
            for (size_t i = 0; i < mic_values.size(); ++i) {
              if (cur == mic_values[i]) {
                return static_cast<rex::i32>(i);
              }
            }
            return 0;
          },
          .set = [this, &audio_settings, mic_values](rex::i32 idx) {
            if (mic_values.empty()) {
              return;
            }
            const size_t i = static_cast<size_t>(
                std::clamp<rex::i32>(idx, 0, static_cast<rex::i32>(mic_values.size()) - 1));
            if (mic_values[i] != audio_settings.usb_microphone_1.Get()) {
              ApplyRuntimeSetting(audio_settings.usb_microphone_1, mic_values[i]);
              ApplyRuntimeSetting(applehead_settings_.mic_device, mic_values[i]);
              if (!in_hub_) {
                pending_restart_ = true;
              }
            }
          },
          .default_index = 1,
          .help = es ? "El juego solo ve un micrófono USB de Xbox 360: este selector elige qué "
                       "dispositivo real de Windows se mapea a él (el de tu laptop, uno USB o "
                       "el arreglo del Kinect). 'Predeterminado' sigue al de Windows. El cambio "
                       "se aplica al reiniciar (botón 'Reiniciar ahora')."
                     : "The game only sees one Xbox 360 USB microphone: this picks which real "
                       "Windows device maps to it (laptop, USB, or the Kinect array). 'Windows "
                       "Default' follows your OS default. Applies after restart.",
          .when = when_next_launch,
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Ganancia del micrófono" : "Microphone Gain",
          .values = {"-12 dB", "-6 dB", "0 dB", "+6 dB", "+12 dB"},
          .get = [&audio_settings]() -> rex::i32 {
            const double cur = audio_settings.usb_microphone_1_gain.Get();
            rex::i32 best_idx = 2;
            double best_diff = 100.0;
            for (size_t i = 0; i < kMicGains.size(); ++i) {
              const double diff = std::fabs(cur - kMicGains[i]);
              if (diff < best_diff) {
                best_diff = diff;
                best_idx = static_cast<rex::i32>(i);
              }
            }
            return best_idx;
          },
          .set = [this, &audio_settings](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 4));
            if (kMicGains[i] != audio_settings.usb_microphone_1_gain.Get()) {
              ApplyRuntimeSetting(audio_settings.usb_microphone_1_gain, kMicGains[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 2,
          .help = es ? "Ajuste digital en decibeles sobre tu micrófono. Si el juego apenas te "
                       "escucha, sube a +6/+12 dB; si satura o distorsiona, baja a -6/-12 dB. "
                       "Se aplica al reiniciar."
                     : "Digital gain in decibels over your microphone. If the game barely "
                       "hears you, raise to +6/+12 dB; if it clips, lower to -6/-12 dB. "
                       "Applies after restart.",
          .when = when_next_launch,
      });
      audio.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Audio puro sin filtros de Windows" : "Raw Unprocessed Mic Input",
          .get = [&audio_settings]() -> rex::i32 {
            return audio_settings.usb_microphone_raw.Get() ? 1 : 0;
          },
          .set = [this, &audio_settings](rex::i32 v) {
            if ((v != 0) != audio_settings.usb_microphone_raw.Get()) {
              ApplyRuntimeSetting(audio_settings.usb_microphone_raw, v != 0);
              pending_restart_ = true;
            }
          },
          .default_index = 1,
          .help = es ? "Sin filtros: la voz llega cruda al juego (útil para afinar la "
                       "puntuación de canto). Con filtros, Windows aplica reducción de ruido/"
                       "AGC que puede suavizar tu voz. Se aplica al reiniciar."
                     : "Unfiltered: your voice reaches the game raw (helps singing pitch "
                       "scoring). With filters, Windows noise reduction/AGC may soften it. "
                       "Applies after restart.",
          .when = when_next_launch,
      });
      audio.rows.push_back(make_restart_row());

      rex::ui::GameMenuSection kinect;
      kinect.title = es ? "Kinect y Controles" : "Kinect & Controls";
      kinect.subtitle = es ? "Kinect v1 (Xbox 360), Kinect v2 (Xbox One), Webcam (IA / Legacy) y Virtual."
                           : "Kinect v1 (Xbox 360), Kinect v2 (Xbox One), Webcam (AI / Legacy), and Virtual.";
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "SENSOR Y MIRA VIRTUAL" : "SENSOR & VIRTUAL AIM",
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kButton,
          .label = es ? "Abrir Configurador de Kinect y Vista Previa (Tecla Y)"
                      : "Open Kinect Configurator & Camera Preview (Y Key)",
          .hint = es ? "Previsualiza lo que ve el sensor, distancia, iluminación y modos (Kinect / Virtual / Webcam)"
                     : "Preview live camera/skeleton feed, distance, lighting tips, and sensor modes",
          .press = [this]() {
            GetUI().CloseSettingsMenu();
            modal_overlays_.OpenKinectTuner();
          },
          .primary = true,
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Sensor de movimiento" : "Motion Sensor",
          .hint = es ? "Cambia entre Kinect v1 (SDK 1.8), Kinect v2 (SDK 2.0), Webcam (MoveNet / Legacy) o Virtual"
                     : "Switch between Kinect v1 (SDK 1.8), Kinect v2 (SDK 2.0), Webcam (MoveNet / Legacy), or Virtual",
          .values = {es ? "Kinect v1 (Xbox 360)" : "Kinect v1 (Xbox 360)",
                     es ? "Kinect v2 (Xbox One)" : "Kinect v2 (Xbox One)",
                     es ? "Webcam (IA / Legacy)" : "Webcam (AI / Legacy)",
                     es ? "Kinect Virtual (Mouse/Mando)" : "Virtual Kinect (Mouse/Pad)"},
          .get = [this]() -> rex::i32 {
            const std::string sm = GetEffectiveSensorMode();
            if (sm == "kinect_v2") return 1;
            if (sm == "webcam") return 2;
            if (sm == "virtual") return 3;
            return 0;
          },
          .set = [this](rex::i32 idx) {
            static constexpr std::array<const char*, 4> kModes = {
                "kinect_v1", "kinect_v2", "webcam", "virtual"};
            const size_t i = static_cast<size_t>(std::clamp<rex::i32>(idx, 0, 3));
            SetEffectiveSensorMode(kModes[i]);
          },
          .default_index = 0,
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Forzar Virtual Kinect" : "Force Virtual Kinect",
          .hint = es ? "Usa mouse/teclado incluso si hay un sensor fisico conectado"
                     : "Use mouse/keyboard even if a physical sensor is connected",
          .get = [this]() -> rex::i32 {
            return GetEffectiveSensorMode() == "virtual" ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            SetEffectiveSensorMode(v != 0 ? "virtual" : "kinect_v1");
          },
          .default_index = 0,
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Control de mano con Mouse" : "Mouse Hand Control",
          .hint = es ? "Clic directo sin mantener pulsado en menús y navegación fluida"
                     : "Single-click menu activation and smooth hover navigation",
          .get = [this]() -> rex::i32 {
            return applehead_settings_.mouse_cursor_control.Get() ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            ApplyRuntimeSetting(applehead_settings_.mouse_cursor_control, v != 0);
          },
          .default_index = 1,
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Confirmar con A / Volver con B en Nintendo"
                      : "Nintendo A Confirm / B Back Layout",
          .hint = es ? "Respeta la posición física de Switch Pro y Joy-Con en menús y Launcher"
                     : "Matches physical Switch Pro / Joy-Con A & B layout in menus and Hub",
          .get = [this]() -> rex::i32 {
            return applehead_settings_.nintendo_swap_ab.Get() ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            ApplyRuntimeSetting(applehead_settings_.nintendo_swap_ab, v != 0);
          },
          .default_index = 1,
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Estilo de iconos de mando" : "Controller Button Prompts",
          .hint = es ? "Fuerza iconos Xbox, PlayStation, Nintendo o detección automática"
                     : "Force Xbox, PlayStation, Nintendo, Keyboard or Auto-detect icons",
          .values = {es ? "Automático" : "Auto", "Xbox", "PlayStation", "Nintendo Switch",
                     es ? "Teclado" : "Keyboard"},
          .get = [this]() -> rex::i32 {
            static constexpr std::array<const char*, 5> kGlyphs = {
                "auto", "xbox", "playstation", "nintendo", "keyboard"};
            return FindStringIndex(kGlyphs, applehead_settings_.controller_glyphs.Get(), 0);
          },
          .set = [this](rex::i32 idx) {
            static constexpr std::array<const char*, 5> kGlyphs = {
                "auto", "xbox", "playstation", "nintendo", "keyboard"};
            const size_t i = static_cast<size_t>(std::clamp<rex::i32>(idx, 0, 4));
            ApplyRuntimeSetting(applehead_settings_.controller_glyphs, std::string(kGlyphs[i]));
          },
          .default_index = 0,
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Zona muerta de joysticks" : "Analog Stick Deadzone",
          .hint = es ? "Ajusta el umbral para evitar movimientos fantasma en menús y cámara libre"
                     : "Prevents thumbstick drift in menus and free-camera mode",
          .values = {"15 %", "22 %", "30 %", "38 %"},
          .get = [this]() -> rex::i32 {
            static constexpr std::array<int, 4> kDz = {15, 22, 30, 38};
            const int cur = applehead_settings_.stick_deadzone_pct.Get();
            int best = 1;
            int diff = 1000;
            for (int i = 0; i < 4; ++i) {
              const int d = std::abs(cur - kDz[static_cast<size_t>(i)]);
              if (d < diff) {
                diff = d;
                best = i;
              }
            }
            return best;
          },
          .set = [this](rex::i32 idx) {
            static constexpr std::array<int, 4> kDz = {15, 22, 30, 38};
            const size_t i = static_cast<size_t>(std::clamp<rex::i32>(idx, 0, 3));
            ApplyRuntimeSetting(applehead_settings_.stick_deadzone_pct,
                                static_cast<rex::i32>(kDz[i]));
          },
          .default_index = 1,
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Vibración táctil en menús" : "Tactile Menu Vibration",
          .hint = es ? "Activa o silencia pulsos de vibración del control"
                     : "Enable or mute controller haptic vibration feedback",
          .get = [this]() -> rex::i32 { return GetInput().GetSettings().vibration.Get() ? 1 : 0; },
          .set = [this](rex::i32 v) {
            ApplyRuntimeSetting(GetInput().GetSettings().vibration, v != 0);
          },
          .default_index = 1,
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "GUÍA RÁPIDA DE CONTROLES" : "QUICK CONTROLS GUIDE",
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kNote,
          .label = es ? "Barra de íconos (arriba izquierda): Ajustes, Kinect, Pausa y Saltar "
                        "intro con un clic."
                      : "Top-left icon bar: 1-click Settings, Kinect, Pause, and Skip Intro.",
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kNote,
          .label = es ? "Listas y menús (1, 2 o 3 barras): mueve el mouse de arriba a abajo para "
                        "recorrer Práctica / Bailar / Actuar y mantén el puntero un instante."
                      : "Radial menus (1, 2, or 3 bars): move mouse smoothly top to bottom to "
                        "select Practice / Dance / Perform and hold briefly to trigger.",
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kNote,
          .label = es ? "Teclado opcional: Flechas (mover mano), Espacio / Enter / W (saludar), "
                        "Esc / Clic Derecho (pausa), F2 (Configuración), 1-4 / Q / E (poses)."
                      : "Optional keys: Arrows (aim), Space / Enter / W (wave), Esc / Right-Click "
                        "(pause), F2 (Settings), 1-4 / Q / E (dance poses).",
      });

      rex::ui::GameMenuSection saves;
      saves.title = es ? "Partidas y Carpetas" : "Saves & Folders";
      saves.subtitle =
          es ? "Acceso directo a tus partidas guardadas, registros, caché de shaders y juego."
             : "Quick access to save files, logs, shader cache, and game folder.";
      saves.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "ARCHIVOS Y PARTIDAS" : "FILES & SAVES",
      });
      saves.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kButton,
          .label = es ? "Abrir carpeta de partidas guardadas" : "Open Save Data Folder",
          .hint = es ? "Abre user/ en el Explorador (donde se guarda tu progreso y estrellas)"
                     : "Opens user/ in Explorer (contains profiles and save data)",
          .press = [this]() { OpenFolderInExplorer(GetAppDataRoot() / "user"); },
      });
      saves.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kButton,
          .label = es ? "Abrir carpeta de registros (logs)" : "Open Logs Folder",
          .hint = es ? "Abre logs/ para diagnóstico y soporte" : "Opens logs/ for diagnostics",
          .press = [this]() { OpenFolderInExplorer(GetAppDataRoot() / "logs"); },
      });
      saves.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kButton,
          .label = es ? "Cambiar carpeta del juego (Extraida / GOD)" : "Change Game Folder (Extracted / GOD)",
          .hint = !game_copy_error_.empty()
                      ? game_copy_error_
                      : (es ? "Selecciona carpeta extraida con Default.xex o paquete GOD (55530851/00007000)"
                            : "Pick extracted folder with Default.xex or GOD package (55530851/00007000)"),
          .press =
              [this]() {
                auto picked = GetUI().ShowFileDialog({
                    .mode = rex::ui::FileDialogConfig::Mode::kOpenFolder,
                    .title = "Selecciona la carpeta del juego (Extraida o GOD, TitleID 55530851)",
                });
                if (picked && !picked->empty()) {
                  TrySelectAndApplyGameCopy(picked->front(), true);
                }
              },
          .when = game_root_changed_
                      ? (es ? "Copia verificada - aplica al proximo inicio"
                            : "Verified copy - applies next launch")
                      : when_next_launch,
      });
      saves.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kButton,
          .label = es ? "Seleccionar archivo de copia (.iso / GOD)" : "Select Game Copy File (.iso / GOD)",
          .hint = !game_copy_error_.empty()
                      ? game_copy_error_
                      : (es ? "Selecciona una imagen .iso de Xbox 360, archivo GOD o Default.xex"
                            : "Pick an Xbox 360 .iso image, GOD header file, or Default.xex"),
          .press =
              [this]() {
                auto picked = GetUI().ShowFileDialog({
                    .mode = rex::ui::FileDialogConfig::Mode::kOpenFile,
                    .title = "Selecciona tu .iso, Default.xex o paquete GOD (55530851)",
                    .filters = {
                        {.name = "Xbox 360 ISO / XEX", .pattern = "iso;xex"},
                        {.name = "All files (GOD)", .pattern = "*"},
                    },
                });
                if (picked && !picked->empty()) {
                  TrySelectAndApplyGameCopy(picked->front(), true);
                }
              },
          .when = game_root_changed_
                      ? (es ? "Copia verificada - aplica al proximo inicio"
                            : "Verified copy - applies next launch")
                      : when_next_launch,
      });
      saves.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kButton,
          .label = es ? "Limpiar caché de shaders" : "Clear Shader Cache",
          .hint = shader_cache_cleared_
                      ? (es ? "Caché eliminada (tus partidas están intactas)"
                            : "Cache cleared (save data untouched)")
                      : (es ? "Borra únicamente user/cache/shaders (no toca tus partidas)"
                            : "Removes only user/cache/shaders (preserves all save data)"),
          .press =
              [this]() {
                const auto cache_root = GetAppDataRoot() / "user" / "cache";
                for (const char* sub : {"shaders", "native_x_renderer"}) {
                  const auto dir = cache_root / sub;
                  std::error_code ec;
                  if (std::filesystem::is_directory(dir, ec)) {
                    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                      std::filesystem::remove_all(entry.path(), ec);
                    }
                  }
                }
                shader_cache_cleared_ = true;
                REXLOG_INFO("Cleared shader & NativeXRenderer caches under '{}'",
                            rex::string::PathToUTF8(cache_root));
              },
      });
      saves.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "INFORMACIÓN" : "INFO",
      });
      saves.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kNote,
          .label = es ? "Applehead Re-Experience - " APPLEHEAD_VERSION_STR
                        " - Compilación local (sin conexión)"
                      : "Applehead Re-Experience - " APPLEHEAD_VERSION_STR " - Local build",
      });
      saves.rows.push_back(make_restart_row());

      page.sections.push_back(std::move(general));
      page.sections.push_back(std::move(display));
      page.sections.push_back(std::move(graphics));
      page.sections.push_back(std::move(effects));
      page.sections.push_back(std::move(textures));
      page.sections.push_back(std::move(audio));
      page.sections.push_back(std::move(kinect));
      page.sections.push_back(std::move(saves));
      return page;
    };
    cfg.closed = [this]() { SaveSettingsToDisk(); };

    GetUI().SetSettingsMenu(std::move(cfg));

    applehead::nui::SetOpenSettingsCallback([this]() {
      if (auto* ui = FindUI()) {
        ui->OpenSettingsMenu(0u);
      }
    });
    applehead::nui::SetOpenKinectTunerCallback([this](bool from_guide) {
      hud_dialog_.EnqueueUiAction([this, from_guide]() {
        modal_overlays_.OpenKinectTuner(from_guide);
      });
    });
    applehead::nui::SetOverlayOpenQuery([this]() -> bool {
      auto* ui = FindUI();
      return modal_overlays_.IsAnyOpen() ||
             (ui && (ui->IsAnyOverlayVisible() || ui->IsSettingsMenuOpen() ||
                     ui->IsGameMenuOpen()));
    });

    {
      static const std::array<const char*, 9> kNativeResPresets = {
          "960x540",   "1280x720",  "1366x768",  "1600x900", "1920x1080",
          "2560x1080", "2560x1440", "3440x1440", "3840x2160",
      };
      static const std::array<rex::i32, 9> kNativeResW = {
          960, 1280, 1366, 1600, 1920, 2560, 2560, 3440, 3840,
      };
      static const std::array<rex::i32, 9> kNativeResH = {
          540, 720, 768, 900, 1080, 1080, 1440, 1440, 2160,
      };
      static const std::array<const char*, 7> kQuickUpscalers = {
          "smaa", "fsr_native", "fsr_quality", "fsr_performance",
          "dlaa", "dlss_quality", "off",
      };
      static const std::array<const char*, 7> kQuickUpscalerLabels = {
          "SMAA", "FSR 3.1 NATIVO", "FSR 3.1 CALIDAD", "FSR 3.1 RENDIMIENTO",
          "DLAA (RTX)", "DLSS CALIDAD (RTX)", "APAGADO",
      };
      static const std::array<const char*, 3> kQuickPostFx = {
          "original", "reduced", "off",
      };
      static const std::array<const char*, 3> kQuickPostFxLabels = {
          "ORIGINAL", "NITIDO", "SIN BLUR (+FPS)",
      };
      static const std::array<const char*, 4> kQuickParticles = {
          "normal", "reduced", "off", "ultra",
      };
      static const std::array<const char*, 4> kQuickParticleLabels = {
          "NORMAL", "REDUCIDAS (+FPS)", "APAGADAS (+FPS)", "ULTRA",
      };
      applehead::shape360::NativeOptionsCallbacks ncb{};
      ncb.get_player_name = [this]() -> std::string {
        const std::string pn = rex::xam::UserProfile::TitleName(applehead_settings_.player_name.Get());
        return pn.empty() ? "User" : pn;
      };
      ncb.edit_player_name = [this]() {
        hud_dialog_.EnqueueUiAction([this]() { PromptPlayerNameEdit(); });
      };
      ncb.get_fullscreen = [this]() {
        const int ov = native_fs_pending_.load(std::memory_order_acquire);
        return ov >= 0 ? (ov != 0) : GetUI().GetSettings().fullscreen.Get();
      };
      ncb.set_fullscreen = [this](bool v) {
        native_fs_pending_.store(v ? 1 : 0, std::memory_order_release);
        hud_dialog_.EnqueueUiAction([this, v]() {
          auto& u = GetUI().GetSettings();
          ApplyRuntimeSetting(u.fullscreen_exclusive, false);
          ApplyRuntimeSetting(u.fullscreen, v);
          native_fs_pending_.store(-1, std::memory_order_release);
          SaveSettingsToDisk();
        });
      };
      ncb.get_resolution_label = [this]() -> std::string {
        const int ov = native_res_pending_.load(std::memory_order_acquire);
        if (ov >= 0 && ov < static_cast<int>(kNativeResPresets.size())) {
          return std::string(kNativeResPresets[static_cast<size_t>(ov)]);
        }
        auto& u = GetUI().GetSettings();
        const std::string r = NormalizeResPreset(u.resolution.Get());
        if (!r.empty()) return r;
        return std::format("{}x{}", u.window_width.Get(), u.window_height.Get());
      };
      ncb.step_resolution = [this](int delta) {
        int idx = native_res_pending_.load(std::memory_order_acquire);
        if (idx < 0) {
          auto& u = GetUI().GetSettings();
          const std::string cur = NormalizeResPreset(u.resolution.Get());
          idx = 1;
          for (size_t i = 0; i < kNativeResPresets.size(); ++i) {
            if (cur == kNativeResPresets[i] ||
                (u.window_width.Get() == kNativeResW[i] &&
                 u.window_height.Get() == kNativeResH[i])) {
              idx = static_cast<int>(i);
              break;
            }
          }
        }
        const int n = static_cast<int>(kNativeResPresets.size());
        const int next = (idx + delta + n) % n;
        native_res_pending_.store(next, std::memory_order_release);
        hud_dialog_.EnqueueUiAction([this, next]() {
          auto& u = GetUI().GetSettings();
          const size_t i = static_cast<size_t>(next);
          ApplyRuntimeSetting(u.resolution, std::string(""));
          ApplyRuntimeSetting(u.window_width, kNativeResW[i]);
          ApplyRuntimeSetting(u.window_height, kNativeResH[i]);
          native_res_pending_.store(-1, std::memory_order_release);
          SaveSettingsToDisk();
        });
      };
      ncb.get_vsync = [this]() { return GetGraphics().GetSettings().vsync.Get(); };
      ncb.set_vsync = [this](bool v) {
        ApplyRuntimeSetting(GetGraphics().GetSettings().vsync, v);
        ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.present_mode",
                          v ? "vsync" : "immediate");
        hud_dialog_.EnqueueUiAction([this]() { SaveSettingsToDisk(); });
      };
      ncb.get_upscaler_label = []() -> std::string {
        const std::string cur = GetRegistryTextOr("native_x_renderer.antialiasing", "smaa");
        const int idx = FindStringIndex(kQuickUpscalers, cur, -1);
        return (idx >= 0) ? std::string(kQuickUpscalerLabels[static_cast<size_t>(idx)]) : cur;
      };
      ncb.step_upscaler = [this](int delta) {
        const std::string cur = GetRegistryTextOr("native_x_renderer.antialiasing", "smaa");
        const int idx = FindStringIndex(kQuickUpscalers, cur, 0);
        const int n = static_cast<int>(kQuickUpscalers.size());
        const size_t next = static_cast<size_t>((idx + delta + n) % n);
        ApplyAntialiasingMode(kQuickUpscalers[next], rex::SettingLayer::kRuntime);
        pending_restart_ = true;
        hud_dialog_.EnqueueUiAction([this]() { SaveSettingsToDisk(); });
      };
      ncb.get_postfx_label = [this]() -> std::string {
        std::string cur = applehead_settings_.yeti_blur_mode.Get();
        if (cur == "no_postfx") cur = "off";
        const int idx = FindStringIndex(kQuickPostFx, cur, 0);
        return std::string(kQuickPostFxLabels[static_cast<size_t>(idx)]);
      };
      ncb.step_postfx = [this](int delta) {
        std::string cur = applehead_settings_.yeti_blur_mode.Get();
        if (cur == "no_postfx") cur = "off";
        const int idx = FindStringIndex(kQuickPostFx, cur, 0);
        const size_t next = static_cast<size_t>((idx + delta + 3) % 3);
        ApplyRuntimeSetting(applehead_settings_.yeti_blur_mode, std::string(kQuickPostFx[next]));
        hud_dialog_.EnqueueUiAction([this]() { SaveSettingsToDisk(); });
      };
      ncb.get_particles_label = [this]() -> std::string {
        const int idx =
            FindStringIndex(kQuickParticles, applehead_settings_.yeti_particles.Get(), 0);
        return std::string(kQuickParticleLabels[static_cast<size_t>(idx)]);
      };
      ncb.step_particles = [this](int delta) {
        const int idx =
            FindStringIndex(kQuickParticles, applehead_settings_.yeti_particles.Get(), 0);
        const size_t next = static_cast<size_t>((idx + delta + 4) % 4);
        ApplyRuntimeSetting(applehead_settings_.yeti_particles, std::string(kQuickParticles[next]));
        hud_dialog_.EnqueueUiAction([this]() { SaveSettingsToDisk(); });
      };
      ncb.get_photo_mode = []() { return applehead::gfx::IsFreeCameraEnabled(); };
      ncb.set_photo_mode = [](bool v) {
        applehead::gfx::SetFreeCameraEnabled(v);
        if (v) applehead::gfx::ResetFreeCamera();
      };
      ncb.open_kinect_tuner = [this]() {
        hud_dialog_.EnqueueUiAction([this]() { modal_overlays_.OpenKinectTuner(false); });
      };
      ncb.get_mic_enabled = [this]() {
        const std::string m = applehead_settings_.mic_device.Get();
        return !m.empty() && m != "none";
      };
      ncb.set_mic_enabled = [this](bool enabled) {
        const std::string val = enabled ? std::string("default") : std::string();
        ApplyRuntimeSetting(applehead_settings_.mic_device, val);
        ApplyRuntimeSetting(GetAudio().GetSettings().usb_microphone_1, val);
        hud_dialog_.EnqueueUiAction([this]() { SaveSettingsToDisk(); });
      };
      ncb.open_advanced_settings = [this]() {
        hud_dialog_.EnqueueUiAction([this]() {
          if (auto* ui = FindUI()) {
            ui->OpenSettingsMenu(0u);
          }
        });
      };
      ncb.open_recomp_credits = [this]() {
        hud_dialog_.EnqueueUiAction([this]() { modal_overlays_.OpenRecompCredits(); });
      };
      ncb.open_native_options = []() { applehead::nui::TriggerGuidePauseNow(); };
      ncb.request_exit_game = [this]() {
        hud_dialog_.EnqueueUiAction([this]() {
          SaveSettingsToDisk();
          rex::app::RequestShutdown(0);
        });
      };
      ncb.request_quit_prompt = [this]() {
        hud_dialog_.EnqueueUiAction([this]() { ShowQuitConfirmPrompt(); });
      };
      applehead::shape360::SetNativeOptionsCallbacks(std::move(ncb));
    }

    if (should_show_hub) {
      StartLauncherHub();
    }

    applehead::pad::StartAsyncHost(&GetInput());

    return rex::Ok();
  }

  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    REX_TRY_VOID(TitleApp::OnTitleLaunch(title));
    applehead::achievements::InitForTitle(title, FindUI());
    return rex::Ok();
  }

  void OnStop() override {
    pad_conn_guard_.Reset();
    {
      std::lock_guard<std::mutex> lk(pad_probe_mtx_);
      pad_probe_stop_ = true;
    }
    pad_probe_cv_.notify_all();
    if (pad_probe_thread_.joinable()) {
      pad_probe_thread_.join();
    }
    hub_dialog_guard_.Reset();
    launcher_hub_.Clear();
    in_hub_ = false;
    hud_dialog_guard_.Reset();
    hud_dialog_.Clear();
    modal_overlays_.Clear();
    applehead::pad::StopAsyncHost();
    applehead::shape360::SetNativeOptionsCallbacks({});
    applehead::nui::SetOpenSettingsCallback({});
    applehead::nui::SetOpenKinectTunerCallback({});
    applehead::nui::SetOverlayOpenQuery({});
    applehead::nui::StopTicker();
    applehead::nui::Shutdown();
    applehead::prereqs::Shutdown();
    applehead::achievements::Shutdown();
    TitleApp::OnStop();
  }

 public:
  bool InLauncherHub() const {
    return in_hub_ && launcher_hub_.GetAction() == applehead::hub::HubAction::kStillOpen;
  }

  bool FinishLauncherHub() {
    if (!in_hub_) {
      return true;
    }
    const auto action = launcher_hub_.GetAction();
    const auto chosen_mods = launcher_hub_.GetMods();
    launcher_hub_.ReleasePreviewMic();
    hub_dialog_guard_.Reset();
    launcher_hub_.Clear();
    hud_dialog_.RequestImGuiTextureReset();
    in_hub_ = false;
    hud_dialog_.SetSuppressed(false);

    if (action == applehead::hub::HubAction::kRestart) {
      SyncHubSettingsBeforeLaunch(chosen_mods);
      SaveSettingsToDisk();
      RequestRestart();
      return false;
    }
    if (action != applehead::hub::HubAction::kPlay) {
      return false;
    }

    SyncHubSettingsBeforeLaunch(chosen_mods);
    SaveSettingsToDisk();
    RefreshPadGlyphFamilySync();
    REXLOG_INFO("Launcher Hub -> launching title (profile='{}', virtual={}, mic='{}')",
                GetRegistryTextOr("kernel.profile_name", "User"),
                applehead_settings_.force_virtual_kinect.Get(),
                GetAudio().GetSettings().usb_microphone_1.Get());
    return true;
  }

 private:
  void SyncHubSettingsBeforeLaunch(const std::vector<applehead::mods::ModEntry>& mods) {

    auto& audio_settings = GetAudio().GetSettings();
    std::string mic = audio_settings.usb_microphone_1.Get();
    if (mic == "none") {
      mic.clear();
      ApplyRuntimeSetting(audio_settings.usb_microphone_1, mic);
    }
    ApplyRuntimeSetting(applehead_settings_.mic_device, mic);

    const std::string pname = rex::xam::UserProfile::TitleName(applehead_settings_.player_name.Get());
    ApplyRegistryText(rex::SettingLayer::kRuntime, "kernel.profile_name", pname);

    const rex::i32 lang = applehead_settings_.game_language.Get();
    ApplyRegistryText(rex::SettingLayer::kRuntime, "kernel.user_language",
                      std::to_string(std::max(lang, 0)));
    GetUI().SetOverlayLanguage(static_cast<rex::u32>(std::max(lang, 0)));
    SyncShape360Language(lang);

    applehead::gfx::SetYetiBlurMode(ParseYetiBlurMode(applehead_settings_.yeti_blur_mode.Get()));
    applehead::gfx::SetYetiParticleMode(
        ParseYetiParticleMode(applehead_settings_.yeti_particles.Get()));
    applehead::gfx::SetYetiReflectionsEnabled(applehead_settings_.yeti_reflections.Get());

    SyncEffectiveSensorModeToBridge();
    applehead::nui::webcam::SetPreferredCameraIndex(
        std::max<int>(0, applehead_settings_.webcam_index.Get()));

    const std::string overlays = applehead::mods::BuildGameOverlaysValue(mods);
    ApplyRegistryText(rex::SettingLayer::kRuntime, "title.game_overlays", overlays);
    applehead::shape360::LoadMenuPatches(GetExecutableDir(), GetUserDataRoot());
    if (!overlays.empty()) {
      REXLOG_INFO("Active Yeti VFS mod overlays: '{}'", overlays);
    }
  }

  void StartLauncherHub() {
    in_hub_ = true;
    hud_dialog_.SetSuppressed(true);

    static const std::array<const char*, 9> kResPresets = {
        "960x540",   "1280x720",  "1366x768",  "1600x900", "1920x1080",
        "2560x1080", "2560x1440", "3440x1440", "3840x2160",
    };
    static const std::array<int, 9> kResW = {960, 1280, 1366, 1600, 1920, 2560, 2560, 3440, 3840};
    static const std::array<int, 9> kResH = {540, 720, 768, 900, 1080, 1080, 1440, 1440, 2160};
    static const std::array<const char*, 7> kAspects = {
        "auto", "stretch", "16:9", "16:10", "21:9", "32:9", "4:3",
    };
    static const std::array<double, 6> kFrameLimits = {0.0, 30.0, 60.0, 75.0, 120.0, 144.0};
    static const std::array<const char*, 3> kBackends = {"native", "d3d12", "vulkan"};
    static const std::array<double, 5> kScalesD = {0.0, 1.0, 1.25, 1.5, 2.0};
    static const std::array<const char*, 5> kScales = {"0", "1", "1.25", "1.5", "2"};
    static const std::array<const char*, 3> kScalings = {"nis", "fsr", "bilinear"};
    static const std::array<const char*, 4> kSceneScales = {"0", "0.85", "0.75", "0.67"};
    static const std::array<double, 5> kSharpnessesD = {0.0, 0.25, 0.5, 0.75, 1.0};
    static const std::array<const char*, 5> kSharpnesses = {"0", "0.25", "0.5", "0.75", "1"};
    static const std::array<const char*, 9> kAAs = {
        "smaa",        "fxaa",            "off",        "fsr_native",       "fsr_quality",
        "fsr_performance", "dlaa",        "dlss_quality", "dlss_performance",
    };
    static const std::array<const char*, 3> kPresentModes = {"vsync", "mailbox", "immediate"};
    static const std::array<const char*, 5> kShadowScales = {"0", "1.5", "2", "3", "4"};
    static const std::array<const char*, 3> kLodBiases = {"0", "-0.5", "-1"};
    static const std::array<const char*, 2> kHdrs = {"off", "auto_hdr"};
    static const std::array<const char*, 5> kAOs = {"off", "low", "medium", "high", "ultra"};
    static const std::array<const char*, 3> kBlurs = {"original", "reduced", "off"};
    static const std::array<const char*, 4> kParticles = {"off", "reduced", "normal", "ultra"};
    static const std::array<const char*, 3> kAudioModes = {"stable", "balanced", "low_latency"};
    static const std::array<const char*, 3> kAudioChans = {"auto", "stereo", "mono"};
    static const std::array<rex::i32, 13> kVols = {
        0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 120, 150,
    };

    applehead::hub::HubCallbacks cb{};
    cb.is_spanish = [this]() -> bool { return IsSpanishLocalePreferred(); };
    cb.get_game_language = [this]() { return applehead_settings_.game_language.Get(); };
    cb.set_game_language = [this](rex::i32 lang) {
      if (lang != applehead_settings_.game_language.Get()) {
        ApplyRuntimeSetting(applehead_settings_.game_language, lang);
        ApplyRegistryText(rex::SettingLayer::kRuntime, "kernel.user_language",
                          std::to_string(std::max(lang, 0)));
        GetUI().SetOverlayLanguage(static_cast<rex::u32>(std::max(lang, 0)));
        SyncShape360Language(lang);
        SaveSettingsToDisk();
      }
    };
    cb.get_player_name = [this]() -> std::string {
      const std::string n = rex::xam::UserProfile::TitleName(applehead_settings_.player_name.Get());
      return n.empty() ? "User" : n;
    };
    cb.set_player_name = [this](const std::string& name) {
      const std::string clean = rex::xam::UserProfile::TitleName(name);
      ApplyRuntimeSetting(applehead_settings_.player_name, clean);
      ApplyRegistryText(rex::SettingLayer::kRuntime, "kernel.profile_name", clean);
      SaveSettingsToDisk();
    };
    cb.get_game_root = [this]() { return GetTitleRuntime().GetTitlePaths().game_root.Get(); };
    cb.has_valid_game_root = [this]() -> bool {
      return ValidateGamePathCached(GetTitleRuntime().GetTitlePaths().game_root.Get()).ok;
    };
    cb.pick_game_root = [this]() -> bool {
      auto picked = GetUI().ShowFileDialog({
          .mode = rex::ui::FileDialogConfig::Mode::kOpenFolder,
          .title = "Selecciona la carpeta del juego (Extraida o GOD, TitleID 55530851)",
      });
      if (picked && !picked->empty()) {
        return TrySelectAndApplyGameCopy(picked->front(), !in_hub_);
      }
      return false;
    };
    cb.pick_game_file = [this]() -> bool {
      auto picked = GetUI().ShowFileDialog({
          .mode = rex::ui::FileDialogConfig::Mode::kOpenFile,
          .title = "Selecciona tu .iso, Default.xex o paquete GOD (55530851)",
          .filters = {
              {.name = "Xbox 360 ISO / XEX", .pattern = "iso;xex"},
              {.name = "All files (GOD)", .pattern = "*"},
          },
      });
      if (picked && !picked->empty()) {
        return TrySelectAndApplyGameCopy(picked->front(), !in_hub_);
      }
      return false;
    };
    cb.get_game_copy_error = [this]() { return game_copy_error_; };
    cb.get_game_copy_badge = [this]() -> std::string {
      const auto v = ValidateGamePathCached(GetTitleRuntime().GetTitlePaths().game_root.Get());
      if (!v.ok) return {};
      const bool es = (applehead_settings_.game_language.Get() != 1);
      return std::string(applehead::copy::GameCopyFormatLabel(v.format, es)) +
             " - TitleID 55530851";
    };

    cb.get_force_virtual_kinect = [this]() { return applehead_settings_.force_virtual_kinect.Get(); };
    cb.set_force_virtual_kinect = [this](bool v) {
      SetEffectiveSensorMode(v ? "virtual" : "kinect_v1");
    };
    cb.get_sensor_mode = [this]() { return GetEffectiveSensorMode(); };
    cb.set_sensor_mode = [this](const std::string& mode) { SetEffectiveSensorMode(mode); };
    cb.get_webcam_index = [this]() { return applehead_settings_.webcam_index.Get(); };
    cb.set_webcam_index = [this](int idx) {
      const int clean = std::max(0, idx);
      ApplyRuntimeSetting(applehead_settings_.webcam_index, clean);
      applehead::nui::webcam::SetPreferredCameraIndex(clean);
      SaveSettingsToDisk();
    };
    cb.get_mouse_cursor_control = [this]() { return applehead_settings_.mouse_cursor_control.Get(); };
    cb.set_mouse_cursor_control = [this](bool v) {
      ApplyRuntimeSetting(applehead_settings_.mouse_cursor_control, v);
      SaveSettingsToDisk();
    };
    cb.get_show_virtual_hud = [this]() { return applehead_settings_.show_virtual_hud.Get(); };
    cb.set_show_virtual_hud = [this](bool v) {
      ApplyRuntimeSetting(applehead_settings_.show_virtual_hud, v);
      SaveSettingsToDisk();
    };
    cb.get_auto_skip_intro = [this]() { return applehead_settings_.auto_skip_intro.Get(); };
    cb.set_auto_skip_intro = [this](bool v) {
      ApplyRuntimeSetting(applehead_settings_.auto_skip_intro, v);
      SaveSettingsToDisk();
    };
    cb.get_skip_launcher = [this]() { return applehead_settings_.skip_launcher.Get(); };
    cb.set_skip_launcher = [this](bool v) {
      ApplyRuntimeSetting(applehead_settings_.skip_launcher, v);
      SaveSettingsToDisk();
    };
    cb.get_quit_prompt = [this]() { return GetUI().GetSettings().quit_prompt.Get(); };
    cb.set_quit_prompt = [this](bool v) {
      ApplyRuntimeSetting(GetUI().GetSettings().quit_prompt, v);
      SaveSettingsToDisk();
    };
    cb.get_achievement_toasts = [this]() {
      return GetUI().GetSettings().achievement_toasts.GetText() != "false";
    };
    cb.set_achievement_toasts = [this](bool v) {
      ApplyRuntimeSetting(GetUI().GetSettings().achievement_toasts, v);
      SaveSettingsToDisk();
    };
    cb.get_nintendo_swap_ab = [this]() { return applehead_settings_.nintendo_swap_ab.Get(); };
    cb.set_nintendo_swap_ab = [this](bool v) {
      ApplyRuntimeSetting(applehead_settings_.nintendo_swap_ab, v);
      SaveSettingsToDisk();
    };
    cb.get_controller_glyphs = [this]() { return applehead_settings_.controller_glyphs.Get(); };
    cb.set_controller_glyphs = [this](const std::string& g) {
      ApplyRuntimeSetting(applehead_settings_.controller_glyphs, g);
      SaveSettingsToDisk();
    };
    cb.get_stick_deadzone = [this]() { return applehead_settings_.stick_deadzone_pct.Get(); };
    cb.set_stick_deadzone = [this](int pct) {
      ApplyRuntimeSetting(applehead_settings_.stick_deadzone_pct,
                          std::clamp<rex::i32>(pct, 10, 50));
      SaveSettingsToDisk();
    };
    cb.get_vibration = [this]() { return GetInput().GetSettings().vibration.Get(); };
    cb.set_vibration = [this](bool v) {
      ApplyRuntimeSetting(GetInput().GetSettings().vibration, v);
      SaveSettingsToDisk();
    };

    cb.get_display_mode = [this]() {
      const auto& u = GetUI().GetSettings();
      if (!u.fullscreen.Get()) return 0;
      return u.fullscreen_exclusive.Get() ? 2 : 1;
    };
    cb.set_display_mode = [this](int mode) {
      const int m = std::clamp(mode, 0, 2);
      auto& u = GetUI().GetSettings();
      ApplyRuntimeSetting(u.fullscreen, m != 0);
      ApplyRuntimeSetting(u.fullscreen_exclusive, m == 2);
      SaveSettingsToDisk();
    };
    cb.get_resolution_index = [this]() {
      auto& u = GetUI().GetSettings();
      const rex::i32 w = u.window_width.Get();
      const rex::i32 h = u.window_height.Get();
      for (int i = 0; i < 9; ++i) {
        if (w == kResW[static_cast<size_t>(i)] && h == kResH[static_cast<size_t>(i)]) {
          return i;
        }
      }
      const std::string r = NormalizeResPreset(u.resolution.Get());
      for (int i = 0; i < 9; ++i) {
        if (r == kResPresets[static_cast<size_t>(i)]) return i;
      }
      return 1;
    };
    cb.set_resolution_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 8));
      auto& u = GetUI().GetSettings();
      ApplyRuntimeSetting(u.resolution, std::string(""));
      ApplyRuntimeSetting(u.window_width, kResW[i]);
      ApplyRuntimeSetting(u.window_height, kResH[i]);
      SaveSettingsToDisk();
    };
    cb.get_resolution_label = [this]() -> std::string {
      auto& u = GetUI().GetSettings();
      return std::format("{}x{}", u.window_width.Get(), u.window_height.Get());
    };
    cb.get_aspect_index = [this]() {
      return FindStringIndex(kAspects, applehead_settings_.aspect_mode.Get(), 0);
    };
    cb.set_aspect_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 6));
      const std::string mode = kAspects[i];
      if (mode != applehead_settings_.aspect_mode.Get()) {
        ApplyRuntimeSetting(applehead_settings_.aspect_mode, mode);
        const bool is_native = (applehead_settings_.gpu_backend.Get() == "native");
        ApplyAspectMode(mode, rex::SettingLayer::kRuntime, true, is_native);
        if (is_native) pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };
    cb.get_vsync = [this]() { return GetGraphics().GetSettings().vsync.Get(); };
    cb.set_vsync = [this](bool v) {
      ApplyRuntimeSetting(GetGraphics().GetSettings().vsync, v);
      ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.present_mode",
                        v ? "vsync" : "immediate");
      SaveSettingsToDisk();
    };
    cb.get_present_mode_index = []() {
      return FindStringIndex(kPresentModes,
                             GetRegistryTextOr("native_x_renderer.present_mode", "vsync"), 0);
    };
    cb.set_present_mode_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
      ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.present_mode",
                        kPresentModes[i]);
      ApplyRuntimeSetting(GetGraphics().GetSettings().vsync, i == 0);
      SaveSettingsToDisk();
    };
    cb.get_frame_limit_index = [this]() {
      const double cur = GetGraphics().GetSettings().frame_limit.Get();
      for (int i = 0; i < 6; ++i) {
        if (std::fabs(cur - kFrameLimits[static_cast<size_t>(i)]) < 0.5) return i;
      }
      return 0;
    };
    cb.set_frame_limit_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 5));
      ApplyRuntimeSetting(GetGraphics().GetSettings().frame_limit, kFrameLimits[i]);
      SaveSettingsToDisk();
    };
    cb.get_hdr_index = [this]() {
      return FindStringIndex(kHdrs, applehead_settings_.hdr_mode.Get(), 0);
    };
    cb.set_hdr_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 1));
      const std::string mode = kHdrs[i];
      if (mode != applehead_settings_.hdr_mode.Get()) {
        ApplyRuntimeSetting(applehead_settings_.hdr_mode, mode);
        ApplyHdrInitSettings(mode, rex::SettingLayer::kRuntime);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };

    cb.get_gpu_backend_index = [this]() {
      return FindStringIndex(kBackends, applehead_settings_.gpu_backend.Get(), 0);
    };
    cb.set_gpu_backend_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
      const std::string val = kBackends[i];
      if (val != applehead_settings_.gpu_backend.Get()) {
        ApplyRuntimeSetting(applehead_settings_.gpu_backend, val);
        ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.enabled",
                          val == "native" ? "true" : "false");
        ApplyRegistryText(rex::SettingLayer::kRuntime, "gpu.driver", val);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };
    cb.get_gpu_backend = [this]() { return applehead_settings_.gpu_backend.Get(); };
    cb.get_render_scale_index = []() {
      const double cur =
          ParseDoubleOr(GetRegistryTextOr("native_x_renderer.resolution_scale", "1"), 1.0);
      if (cur <= 0.05) return 0;
      for (int i = 1; i < 5; ++i) {
        if (std::fabs(cur - kScalesD[static_cast<size_t>(i)]) < 0.08) return i;
      }
      return 1;
    };
    cb.set_render_scale_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 4));
      if (GetRegistryTextOr("native_x_renderer.resolution_scale", "1") != kScales[i]) {
        ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.resolution_scale",
                          kScales[i]);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };
    cb.get_scaling_index = []() {
      return FindStringIndex(kScalings, GetRegistryTextOr("native_x_renderer.scaling", "nis"), 0);
    };
    cb.set_scaling_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
      if (GetRegistryTextOr("native_x_renderer.scaling", "nis") != kScalings[i]) {
        ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.scaling", kScalings[i]);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };
    cb.get_scene_scale_index = []() {
      return FindStringIndex(kSceneScales,
                             GetRegistryTextOr("native_x_renderer.scene_scale", "0"), 0);
    };
    cb.set_scene_scale_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 3));
      if (GetRegistryTextOr("native_x_renderer.scene_scale", "0") != kSceneScales[i]) {
        ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.scene_scale",
                          kSceneScales[i]);
        if (i != 0 &&
            IsTemporalUpscalerMode(GetRegistryTextOr("native_x_renderer.antialiasing", "smaa"))) {
          ApplyAntialiasingMode("smaa", rex::SettingLayer::kRuntime);
        }
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };
    cb.get_sharpness_index = []() {
      const double cur = ParseDoubleOr(GetRegistryTextOr("native_x_renderer.sharpness", "0.5"), 0.5);
      for (int i = 0; i < 5; ++i) {
        if (std::fabs(cur - kSharpnessesD[static_cast<size_t>(i)]) < 0.08) return i;
      }
      return 2;
    };
    cb.set_sharpness_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 4));
      if (GetRegistryTextOr("native_x_renderer.sharpness", "0.5") != kSharpnesses[i]) {
        ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.sharpness",
                          kSharpnesses[i]);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };
    cb.get_aa_index = []() {
      return FindStringIndex(kAAs, GetRegistryTextOr("native_x_renderer.antialiasing", "smaa"), 0);
    };
    cb.set_aa_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 8));
      if (GetRegistryTextOr("native_x_renderer.antialiasing", "smaa") != kAAs[i]) {
        ApplyAntialiasingMode(kAAs[i], rex::SettingLayer::kRuntime);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };
    cb.get_frame_gen = []() -> bool {
      return GetRegistryBoolOr("native_x_renderer.frame_generation", false);
    };
    cb.set_frame_gen = [this](bool v) {
      ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.frame_generation",
                        v ? "true" : "false");
      if (v) {
        const std::string cur_aa = GetRegistryTextOr("native_x_renderer.antialiasing", "smaa");
        if (!IsTemporalUpscalerMode(cur_aa)) {
          ApplyAntialiasingMode("fsr_native", rex::SettingLayer::kRuntime);
        }
      }
      pending_restart_ = true;
      SaveSettingsToDisk();
    };
    cb.get_anisotropic_index = [this]() {
      return std::clamp(GetGraphics().GetSettings().anisotropic_override.Get() + 1, 0, 6);
    };
    cb.set_anisotropic_index = [this](int idx) {
      const rex::i32 val = std::clamp(idx, 0, 6) - 1;
      ApplyRuntimeSetting(GetGraphics().GetSettings().anisotropic_override, val);
      SaveSettingsToDisk();
    };
    cb.get_shadow_scale_index = []() {
      const double cur = ParseDoubleOr(GetRegistryTextOr("native_x_renderer.shadow_scale", "0"), 0.0);
      if (cur <= 0.1) return 0;
      if (cur < 1.75) return 1;
      if (cur < 2.5) return 2;
      if (cur < 3.5) return 3;
      return 4;
    };
    cb.set_shadow_scale_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 4));
      if (GetRegistryTextOr("native_x_renderer.shadow_scale", "0") != kShadowScales[i]) {
        ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.shadow_scale",
                          kShadowScales[i]);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };
    cb.get_lod_bias_index = []() {
      const double cur =
          ParseDoubleOr(GetRegistryTextOr("native_x_renderer.texture_lod_bias", "0"), 0.0);
      if (cur <= -0.75) return 2;
      if (cur <= -0.25) return 1;
      return 0;
    };
    cb.set_lod_bias_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
      if (GetRegistryTextOr("native_x_renderer.texture_lod_bias", "0") != kLodBiases[i]) {
        ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.texture_lod_bias",
                          kLodBiases[i]);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };

    cb.get_yeti_blur_index = [this]() {
      std::string v = applehead_settings_.yeti_blur_mode.Get();
      if (v == "no_postfx") v = "off";
      return FindStringIndex(kBlurs, v, 0);
    };
    cb.set_yeti_blur_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
      ApplyRuntimeSetting(applehead_settings_.yeti_blur_mode, std::string(kBlurs[i]));
      SaveSettingsToDisk();
    };
    cb.get_yeti_particles_index = [this]() {
      return FindStringIndex(kParticles, applehead_settings_.yeti_particles.Get(), 2);
    };
    cb.set_yeti_particles_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 3));
      ApplyRuntimeSetting(applehead_settings_.yeti_particles, std::string(kParticles[i]));
      SaveSettingsToDisk();
    };
    cb.get_yeti_reflections = [this]() { return applehead_settings_.yeti_reflections.Get(); };
    cb.set_yeti_reflections = [this](bool v) {
      ApplyRuntimeSetting(applehead_settings_.yeti_reflections, v);
      SaveSettingsToDisk();
    };
    cb.get_ao_index = []() {
      return FindStringIndex(kAOs, GetRegistryTextOr("native_x_renderer.ao", "off"), 0);
    };
    cb.set_ao_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 4));
      if (GetRegistryTextOr("native_x_renderer.ao", "off") != kAOs[i]) {
        ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.ao", kAOs[i]);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };

    cb.get_custom_textures = [this]() { return applehead_settings_.custom_textures.Get(); };
    cb.set_custom_textures = [this](bool v) {
      ApplyRuntimeSetting(applehead_settings_.custom_textures, v);
      const std::string tex_dir_utf8 = rex::string::PathToUTF8(GetUserDataRoot() / "textures");
      ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.texture_replacements",
                        v ? tex_dir_utf8 : "");
      pending_restart_ = true;
      SaveSettingsToDisk();
    };
    cb.get_texture_dump = []() {
      return GetRegistryBoolOr("native_x_renderer.texture_dump", false);
    };
    cb.set_texture_dump = [this](bool v) {
      ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.texture_dump",
                        v ? "true" : "false");
      pending_restart_ = true;
      SaveSettingsToDisk();
    };

    cb.list_audio_output_devices = []() { return ListWindowsAudioPlaybackDevices(); };
    cb.get_audio_output_device = [this]() {
      return applehead_settings_.audio_output_device.Get();
    };
    cb.set_audio_output_device = [this](const std::string& dev) {
      if (dev != applehead_settings_.audio_output_device.Get()) {
        ApplyRuntimeSetting(applehead_settings_.audio_output_device, dev);
        ApplyAudioInitSettings(dev, applehead_settings_.audio_channels.Get(),
                               applehead_settings_.audio_mode.Get(), rex::SettingLayer::kRuntime);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };
    cb.get_audio_mode_index = [this]() {
      return FindStringIndex(kAudioModes, applehead_settings_.audio_mode.Get(), 0);
    };
    cb.set_audio_mode_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
      const std::string mode = kAudioModes[i];
      if (mode != applehead_settings_.audio_mode.Get()) {
        ApplyRuntimeSetting(applehead_settings_.audio_mode, mode);
        ApplyAudioInitSettings(applehead_settings_.audio_output_device.Get(),
                               applehead_settings_.audio_channels.Get(), mode,
                               rex::SettingLayer::kRuntime);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };
    cb.get_audio_channels_index = [this]() {
      return FindStringIndex(kAudioChans, applehead_settings_.audio_channels.Get(), 0);
    };
    cb.set_audio_channels_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
      const std::string ch = kAudioChans[i];
      if (ch != applehead_settings_.audio_channels.Get()) {
        ApplyRuntimeSetting(applehead_settings_.audio_channels, ch);
        ApplyAudioInitSettings(applehead_settings_.audio_output_device.Get(), ch,
                               applehead_settings_.audio_mode.Get(), rex::SettingLayer::kRuntime);
        pending_restart_ = true;
        SaveSettingsToDisk();
      }
    };
    cb.get_volume_index = [this]() {
      const rex::i32 cur = GetAudio().GetSettings().volume.Get();
      int best = 10;
      int diff = 1000;
      for (int i = 0; i < 13; ++i) {
        const int d = std::abs(cur - kVols[static_cast<size_t>(i)]);
        if (d < diff) {
          diff = d;
          best = i;
        }
      }
      return best;
    };
    cb.set_volume_index = [this](int idx) {
      const size_t i = static_cast<size_t>(std::clamp(idx, 0, 12));
      ApplyRuntimeSetting(GetAudio().GetSettings().volume, kVols[i]);
      SaveSettingsToDisk();
    };

    cb.has_pending_restart = [this]() { return pending_restart_; };
    cb.open_full_settings = [this]() { GetUI().OpenSettingsMenu(0u); };
    cb.apply_low_spec_60fps = [this]() { ApplyIntegrated60FpsPreset(); };
    cb.save_settings = [this]() {
      const std::string mic = GetAudio().GetSettings().usb_microphone_1.Get();
      ApplyRuntimeSetting(applehead_settings_.mic_device, mic == "none" ? std::string() : mic);
      SaveSettingsToDisk();
    };
    cb.open_mods_folder = []() {
      const auto exe_dir = GetExecutableDir();
      const auto data_root = GetUserDataRoot();
      applehead::mods::EnsureModsFolderAndGuide(exe_dir, data_root);
      OpenFolderInExplorer(data_root / "mods");
    };
    cb.open_textures_folder = []() {
      const auto exe_dir = GetExecutableDir();
      const auto data_root = GetUserDataRoot();
      EnsureCustomTexturesFolderAndGuide(exe_dir, data_root);
      OpenFolderInExplorer(data_root / "textures");
    };
    cb.open_saves_folder = [this]() { OpenFolderInExplorer(GetAppDataRoot() / "user"); };
    cb.open_logs_folder = [this]() { OpenFolderInExplorer(GetAppDataRoot() / "logs"); };
    cb.clear_shader_cache = [this]() {
      const auto cache_root = GetAppDataRoot() / "user" / "cache";
      for (const char* sub : {"shaders", "native_x_renderer"}) {
        const auto dir = cache_root / sub;
        std::error_code ec;
        if (std::filesystem::is_directory(dir, ec)) {
          for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            std::filesystem::remove_all(entry.path(), ec);
          }
        }
      }
      shader_cache_cleared_ = true;
    };
    cb.get_exe_dir = []() { return GetExecutableDir(); };
    cb.get_data_dir = []() { return GetUserDataRoot(); };

    launcher_hub_.Bind(&GetUI(), &GetAudio(), &GetInput(), std::move(cb));
    hub_dialog_guard_ = GetUI().AddDialog(launcher_hub_);
  }

  std::filesystem::path GetAppDataRoot() const {
    std::filesystem::path save_dir = root.Get();
    if (save_dir.empty()) {
      std::error_code ec;
      save_dir = std::filesystem::current_path(ec);
    }
    return save_dir;
  }

  void SaveSettingsToDisk() {
    const std::filesystem::path save_dir = GetAppDataRoot();
    if (!save_dir.empty()) {
      const auto cfg_path = save_dir / "AppleheadReExperience.toml";
      if (auto saved = REX_SETTINGS().Save(cfg_path); !saved) {
        REXLOG_WARN("Could not save settings to '{}': {}", cfg_path.string(),
                    saved.error().GetDescription());
      } else {
        REXLOG_INFO("Saved settings to '{}'", cfg_path.string());
      }
    }
  }

  AppleheadSettings applehead_settings_;
  applehead::hub::LauncherHubDialog launcher_hub_;
  rex::ScopeGuard hub_dialog_guard_;
  void SyncShape360Language(rex::i32 lang_id) {
    if (lang_id == 5) {
      applehead::shape360::SetMenuLanguageCode("es");
    } else if (lang_id == 3) {
      applehead::shape360::SetMenuLanguageCode("fr");
    } else if (lang_id == 4) {
      applehead::shape360::SetMenuLanguageCode("de");
    } else if (lang_id == 6) {
      applehead::shape360::SetMenuLanguageCode("it");
    } else if (lang_id == 7) {
      applehead::shape360::SetMenuLanguageCode("pt");
    } else if (lang_id == 1) {
      applehead::shape360::SetMenuLanguageCode("en");
    } else {
      std::string code = "en";
      for (const auto& loc : GetUI().GetPreferredLocales()) {
        if (loc.language.size() >= 2) {
          code = loc.language.substr(0, 2);
        }
        break;
      }
      applehead::shape360::SetMenuLanguageCode(code);
    }
  }

  bool IsSpanishLocalePreferred() {
    const rex::i32 pref = applehead_settings_.game_language.Get();
    if (pref == 5) return true;
    if (pref == 1) return false;
    for (const auto& loc : GetUI().GetPreferredLocales()) {
      return loc.language.rfind("es", 0) == 0;
    }
    return true;
  }

  std::string GetEffectiveSensorMode() const {
    const std::string sm = applehead_settings_.sensor_mode.Get();
    if (sm == "kinect_v2") return "kinect_v2";
    if (sm == "webcam") return "webcam";
    if (sm == "virtual" || applehead_settings_.force_virtual_kinect.Get()) return "virtual";
    return "kinect_v1";
  }

  void SyncEffectiveSensorModeToBridge() {
    applehead::nui::SetSensorModePreference(ParseSensorModePreference(GetEffectiveSensorMode()));
  }

  void SetEffectiveSensorMode(const std::string& mode) {
    const std::string clean =
        (mode == "kinect_v2" || mode == "webcam" || mode == "virtual")
            ? mode
            : std::string("kinect_v1");
    ApplyRuntimeSetting(applehead_settings_.force_virtual_kinect, clean == "virtual");
    ApplyRuntimeSetting(applehead_settings_.sensor_mode, clean);
    applehead::nui::SetSensorModePreference(ParseSensorModePreference(clean));
    SaveSettingsToDisk();
  }

  void PromptPlayerNameEdit() {
    const bool es = IsSpanishLocalePreferred();
    const std::string cur = rex::xam::UserProfile::TitleName(applehead_settings_.player_name.Get());
    GetUI().ShowPrompt(
        {
            .title = es ? "Nombre del jugador" : "Player Name",
            .body = es ? "Escribe tu gamertag (máx. 15 caracteres ASCII; vacío = User). "
                         "Tus partidas guardadas en user/ permanecen intactas."
                       : "Enter your gamertag (up to 15 ASCII chars; empty = User). "
                         "Your save files stay untouched.",
            .buttons = {es ? "Guardar" : "Save", es ? "Cancelar" : "Cancel"},
            .text_input = true,
            .default_text = cur,
            .max_length = 15,
        },
        [this](const rex::ui::PromptResult& res) {
          if (res.canceled || res.button != 0) return;
          const std::string clean = rex::xam::UserProfile::TitleName(res.text);
          ApplyRuntimeSetting(applehead_settings_.player_name, clean);
          ApplyRegistryText(rex::SettingLayer::kRuntime, "kernel.profile_name", clean);
          pending_restart_ = true;
          SaveSettingsToDisk();
        });
  }

  void ApplyIntegrated60FpsPreset() {
    ApplyRuntimeSetting(applehead_settings_.gpu_backend, std::string("native"));
    ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.enabled", "true");
    ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.resolution_scale", "1");
    ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.scene_scale", "0");
    ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.shadow_scale", "0");
    ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.ao", "off");
    ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.antialiasing", "smaa");
    ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.scaling", "nis");
    ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.sharpness", "0.45");
    ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.frame_generation", "false");
    ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.texture_dump", "false");
    ApplyRuntimeSetting(applehead_settings_.yeti_blur_mode, std::string("reduced"));
    ApplyRuntimeSetting(applehead_settings_.yeti_particles, std::string("normal"));
    ApplyRuntimeSetting(applehead_settings_.yeti_reflections, true);
    pending_restart_ = true;
    SaveSettingsToDisk();
  }

  void ShowQuitConfirmPrompt() {
    if (!GetUI().GetSettings().quit_prompt.Get()) {
      SaveSettingsToDisk();
      rex::app::RequestShutdown(0);
      return;
    }
    if (quit_prompt_open_) {
      return;
    }
    quit_prompt_open_ = true;
    const bool es = IsSpanishLocalePreferred();
    GetUI().ShowPrompt(
        {
            .title = es ? "Salir de Applehead Re-Experience" : "Exit Applehead Re-Experience",
            .body = es ? "Deseas cerrar el juego y guardar tus ajustes actuales?"
                       : "Exit the game and save your current settings?",
            .buttons = {es ? "Salir" : "Quit", es ? "Cancelar" : "Cancel"},
        },
        [this](const rex::ui::PromptResult& res) {
          quit_prompt_open_ = false;
          if (!res.canceled && res.button == 0) {
            SaveSettingsToDisk();
            rex::app::RequestShutdown(0);
          }
        });
  }

  void RefreshPadGlyphFamilySync() {
    const std::string pref = applehead_settings_.controller_glyphs.Get();
    if (pref == "xbox") {
      applehead::nui::SetControllerGlyphFamily(applehead::nui::ControllerGlyphFamily::kXbox);
      return;
    }
    if (pref == "playstation") {
      applehead::nui::SetControllerGlyphFamily(
          applehead::nui::ControllerGlyphFamily::kPlayStation);
      return;
    }
    if (pref == "nintendo") {
      applehead::nui::SetControllerGlyphFamily(applehead::nui::ControllerGlyphFamily::kNintendo);
      return;
    }
    if (pref == "keyboard") {
      applehead::nui::SetControllerGlyphFamily(applehead::nui::ControllerGlyphFamily::kKeyboard);
      return;
    }
    applehead::nui::ControllerGlyphFamily fam = applehead::nui::ControllerGlyphFamily::kKeyboard;
    rex::hid::PadInfo info{};
    if (applehead::pad::FindFirstConnectedPadInfo(&GetInput(), info)) {
      fam = applehead::pad::DetectPadFamilyFromInfo(info);
    }
    applehead::nui::SetControllerGlyphFamily(fam);
  }

  bool in_hub_ = false;
  applehead::overlays::AppleheadModalOverlays modal_overlays_;
  VirtualKinectHudDialog hud_dialog_;
  rex::ScopeGuard hud_dialog_guard_;
  rex::ScopeGuard pad_conn_guard_;
  std::thread pad_probe_thread_;
  std::mutex pad_probe_mtx_;
  std::condition_variable pad_probe_cv_;
  bool pad_probe_stop_ = false;
  bool pad_probe_pending_ = false;
  rex::ScopeGuard force_virtual_guard_;
  rex::ScopeGuard sensor_mode_guard_;
  rex::ScopeGuard webcam_index_guard_;
  rex::ScopeGuard auto_skip_guard_;
  rex::ScopeGuard auto_start_guard_;
  rex::ScopeGuard mouse_cursor_guard_;
  rex::ScopeGuard log_menu_buttons_guard_;
  rex::ScopeGuard test_camera_guard_;
  rex::ScopeGuard yeti_blur_guard_;
  rex::ScopeGuard yeti_particles_guard_;
  rex::ScopeGuard yeti_reflections_guard_;
  rex::ScopeGuard nintendo_swap_ab_guard_;
  rex::ScopeGuard stick_deadzone_guard_;
  rex::ScopeGuard controller_glyphs_guard_;
  bool quit_prompt_open_ = false;
  bool game_root_changed_ = false;
  bool shader_cache_cleared_ = false;
  bool pending_restart_ = false;
  std::atomic<int> native_fs_pending_{-1};
  std::atomic<int> native_res_pending_{-1};
  mutable std::string cached_val_key_;
  mutable applehead::copy::GameCopyValidation cached_val_;
  std::string game_copy_error_;

  applehead::copy::GameCopyValidation ValidateGamePathCached(
      const std::filesystem::path& p) const {
    const std::string key = rex::string::PathToUTF8(p);
    if (!key.empty() && key == cached_val_key_) {
      return cached_val_;
    }
    cached_val_key_ = key;
    cached_val_ = applehead::copy::ValidateAndResolveGameCopy(p);
    return cached_val_;
  }

  bool TrySelectAndApplyGameCopy(const std::filesystem::path& raw_path,
                                 bool mark_restart) {
    const auto val = applehead::copy::ValidateAndResolveGameCopy(raw_path);
    const bool es = (applehead_settings_.game_language.Get() != 1);
    if (!val.ok) {
      game_copy_error_ = es ? val.reason_es : val.reason_en;
      REXLOG_WARN("Rejected invalid game copy '{}': {}",
                  rex::string::PathToUTF8(raw_path), val.reason_en);
      return false;
    }
    game_copy_error_.clear();
    cached_val_key_ = rex::string::PathToUTF8(val.resolved_mount_path);
    cached_val_ = val;
    ApplyRuntimeSetting(GetTitleRuntime().GetTitlePaths().game_root, val.resolved_mount_path);
    SaveSettingsToDisk();
    if (mark_restart) {
      game_root_changed_ = true;
      pending_restart_ = true;
    }
    REXLOG_INFO("Verified game copy '{}' -> '{}' (TitleID {:08X})",
                rex::string::PathToUTF8(raw_path), cached_val_key_, val.title_id);
    return true;
  }
};

std::string TomlEscapeSingleQuoted(std::string_view value) {
  std::string out;
  for (const char c : value) {
    if (c == '\'') {
      out += "''";
    } else {
      out += c;
    }
  }
  return out;
}

int RunRecompLauncherPrepare(const rex::CLIArgList& args) {
  const auto game_opt = args.Get("game");
  if (!game_opt || game_opt->empty()) {
    std::printf("wrong-input game missing --game=<path to your copy>\n");
    return 2;
  }
  std::printf("progress 0.1 Checking your copy...\n");
  std::fflush(stdout);

  std::error_code ec;
  const std::filesystem::path game_path(*game_opt);
  const auto exe_dir = GetExecutableDir();
  const auto data_dir = RecompLauncherDataDir();
  const auto prepared_path = data_dir / "prepared.toml";

  const auto val = applehead::copy::ValidateAndResolveGameCopy(game_path);
  if (!val.ok) {
    std::printf("wrong-input game %s\n", val.reason_en.c_str());
    return 2;
  }

  const std::filesystem::path game_root = val.resolved_mount_path;
  if (val.format == applehead::copy::GameCopyFormat::kExtractedFolder) {
    const auto assets_dir = exe_dir / "assets";
    const auto assets_real = std::filesystem::weakly_canonical(assets_dir, ec);
    const auto game_real = std::filesystem::weakly_canonical(game_root, ec);
    if (assets_real != game_real && !std::filesystem::exists(assets_dir / "Default.xex", ec)) {
      std::filesystem::remove_all(assets_dir, ec);
      const std::wstring cmd = L"mklink /J \"" + assets_dir.wstring() + L"\" \"" +
                               game_real.wstring() + L"\" >nul 2>&1";
      if (_wsystem(cmd.c_str()) != 0) {
        std::printf("progress 0.5 Copying link skipped (assets not linked); game_root saved\n");
      }
    }
  }

  std::printf("progress 0.5 Preparing...\n");
  std::fflush(stdout);

  const std::string game_root_utf8 = rex::string::PathToUTF8(game_root);
  const char* fmt_tag = "extracted";
  if (val.format == applehead::copy::GameCopyFormat::kDiscImageIso) {
    fmt_tag = "iso";
  } else if (val.format == applehead::copy::GameCopyFormat::kGodPackage) {
    fmt_tag = "god";
  }
  std::filesystem::create_directories(data_dir, ec);
  std::ofstream out(prepared_path);
  if (!out.is_open()) {
    std::printf("wrong-input game could not write prepared.toml in the data folder\n");
    return 2;
  }
  out << "# Written by Applehead Re-Experience --prepare (RecompLauncher / Quiver)\n";
  out << "game_root = '" << TomlEscapeSingleQuoted(game_root_utf8) << "'\n";
  out << "title_id = '55530851'\n";
  out << "format = '" << fmt_tag << "'\n";
  out.close();

  std::printf("progress 1 Already built\n");
  std::fflush(stdout);
  return 0;
}

rex::CLIArgList RewriteRecompLauncherPlayArgs(const rex::CLIArgList& args) {
  const bool has_data_env = applehead::updater::IsManagedByRecompLauncher();
  const bool skip_hub = args.Has("play") || args.Has("from_launcher") ||
                        applehead::updater::ShouldSkipOwnLauncherByEnv();
  const bool rewrite = has_data_env || skip_hub;
  if (!rewrite) {
    return args;
  }
  std::vector<std::string> tokens;
  std::string game_value;
  bool has_game_root = false;
  bool has_app_root = false;
  const auto all = args.GetAll();
  for (size_t i = 0; i < all.size(); ++i) {
    const std::string& tok = all[i];
    if (tok == "--play" || tok == "--from_launcher") {
      continue;
    }
    if (tok == "--game" && i + 1 < all.size()) {
      game_value = all[++i];
      continue;
    }
    if (tok.starts_with("--game=")) {
      game_value = tok.substr(7);
      continue;
    }
    if (tok.starts_with("--title.game_root") || tok.starts_with("--game_data_root")) {
      has_game_root = true;
    }
    if (tok.starts_with("--app.root")) {
      has_app_root = true;
    }
    tokens.push_back(tok);
  }
  const auto data_dir = RecompLauncherDataDir();
  if (!has_app_root && has_data_env) {
    std::error_code ec;
    std::filesystem::create_directories(data_dir, ec);
    tokens.push_back("--app.root=" + rex::string::PathToUTF8(data_dir));
  }
  if (game_value.empty() && !has_game_root) {
    const auto prep_file = data_dir / "prepared.toml";
    std::ifstream pf(prep_file);
    std::string line;
    while (std::getline(pf, line)) {
      const auto sv = TrimAscii(line);
      if (sv.starts_with("game_root")) {
        const size_t eq = sv.find('=');
        if (eq != std::string_view::npos) {
          std::string_view v = TrimAscii(sv.substr(eq + 1));
          if (v.size() >= 2 && ((v.front() == '\'' && v.back() == '\'') ||
                                (v.front() == '"' && v.back() == '"'))) {
            v = v.substr(1, v.size() - 2);
          }
          game_value = std::string(v);
          break;
        }
      }
    }
  }
  if (!game_value.empty() && !has_game_root) {
    const auto val = applehead::copy::ValidateAndResolveGameCopy(game_value);
    const std::string resolved = val.ok ? rex::string::PathToUTF8(val.resolved_mount_path)
                                        : game_value;
    tokens.push_back("--title.game_root=" + resolved);
  }
  if (skip_hub) {
    tokens.push_back("--applehead.skip_launcher=true");
  }
  return rex::CLIArgList::Parse(std::span<const std::string>(tokens));
}

static int AppleheadEntry(AppleheadreexperienceApp& app, const rex::CLIArgList& args) {
  if (args.Has("prepare")) {
    return RunRecompLauncherPrepare(args);
  }
  const auto play_args = RewriteRecompLauncherPlayArgs(args);
  if (app.Init(play_args)) {
    while (app.InLauncherHub() && app.RunFrame()) {
    }
    if (app.FinishLauncherHub() && app.LaunchTitle()) {
      app.Run();
    }
  }
  return app.Shutdown();
}

REX_TITLE_APP_MAIN(AppleheadreexperienceApp, AppleheadEntry)
