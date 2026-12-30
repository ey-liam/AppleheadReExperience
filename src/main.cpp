// Applehead Re-Experience - ReXGlue Recompiled Project

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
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
#include "generated/default/AppleheadReExperience_init.h"
#include "kinect_nui_bridge.h"
#include "native_x_renderer_profile.h"
#include "version.h"

namespace {

class AppleheadSettings final : public rex::SettingOwner {
 public:
  AppleheadSettings() : SettingOwner("applehead") {}

  REX_SETTING(bool, force_virtual_kinect, false,
              "Use Virtual Kinect (mouse/keyboard) even if a Kinect v1 sensor is connected");
  REX_SETTING(bool, auto_skip_intro, true,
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
  REX_SETTING(std::string, yeti_blur_mode, "original",
              "Yeti blur/bloom post-processing mode: original, reduced, or off");
  REX_SETTING(bool, yeti_reflections, true,
              "Enable Yeti planar floor reflection pass");
  REX_SETTING(bool, log_menu_buttons, false,
              "Diagnostic logging of active radial menu widgets",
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

void ApplyAspectMode(std::string_view mode, rex::SettingLayer layer,
                     bool include_native_startup = true) {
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
    ApplyRegistryText(layer, "ui.aspect_ratio", mode == "32:9" ? "stretch" : mode);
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
    // "performance": fastest iGPU / 60 FPS path (RTV + zero CPU memexport stall + draw clears).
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

  // Always keep MMCSS Pro Audio thread priority & music sync active to prevent audio holes.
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
    // "stable": anti-stutter default (prevents 5 ms burst-callback mix holes in songs).
    ApplyRegistryText(layer, "apu.wasapi_exclusive", "false");
    ApplyRegistryText(layer, "apu.max_queued_frames", "12");
    ApplyRegistryText(layer, "apu.callback_min_interval_us", "2500");
  }
}

applehead::gfx::YetiBlurMode ParseYetiBlurMode(std::string_view text) {
  if (text == "off") {
    return applehead::gfx::YetiBlurMode::kOff;
  }
  if (text == "reduced") {
    return applehead::gfx::YetiBlurMode::kReduced;
  }
  return applehead::gfx::YetiBlurMode::kOriginal;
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
#endif
  std::error_code ec;
  return std::filesystem::current_path(ec).lexically_normal();
}

void EnsureCustomTexturesFolderAndGuide(const std::filesystem::path& exe_dir) {
  if (exe_dir.empty()) {
    return;
  }
  std::error_code ec;
  const auto tex_dir = exe_dir / "textures";
  std::filesystem::create_directories(tex_dir, ec);
  const auto readme_path = tex_dir / "LEEME-TEXTURAS.txt";
  if (!std::filesystem::exists(readme_path, ec)) {
    std::ofstream out(readme_path);
    if (out.is_open()) {
      out << "=====================================================================\n"
             "  Applehead Re-Experience — Guía de Packs de Texturas HD (Mods)\n"
             "=====================================================================\n\n"
             "CÓMO INSTALAR UN PACK DE TEXTURAS:\n"
             "1. Copia los archivos (.png, .dds, .jpg, .jpeg, .bmp o .tga) aquí dentro\n"
             "   de la carpeta 'textures\\' (también puedes organizarlos en subcarpetas).\n"
             "2. Cada textura debe comenzar con su hash hexadecimal de 16 dígitos,\n"
             "   por ejemplo: 0123456789ABCDEF.png o 0123456789ABCDEF_ropa_HD.dds.\n\n"
             "CÓMO CREAR TU PROPIO PACK EN ALTA RESOLUCIÓN:\n"
             "1. Abre el juego -> Configuración (F2) -> pestaña 'Texturas (Mods)'.\n"
             "2. Activa 'Volcar texturas del juego a DDS' (y opcionalmente\n"
             "   'Recarga en vivo al editar imágenes').\n"
             "3. Juega las pantallas o canciones que quieras modificar.\n"
             "4. Abre 'texture_dump\\' junto al ejecutable: cada archivo lleva su hash\n"
             "   de 16 dígitos (ej. 0123456789ABCDEF DXT5 512x512.dds).\n"
             "5. Escala o edita esa imagen (2x, 4x, etc.) manteniendo el hash al inicio\n"
             "   del nombre y guárdala aquí en 'textures\\'.\n"
             "6. Con 'Recarga en vivo' activa, verás los cambios en el juego al instante.\n";
    }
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
  (void)path;
}
#endif

bool HasDefaultXex(const std::filesystem::path& dir) {
  std::error_code ec;
  return !dir.empty() && std::filesystem::is_regular_file(dir / "Default.xex", ec);
}

std::filesystem::path FindDefaultGameRoot() {
  std::vector<std::filesystem::path> bases;
#ifdef _WIN32
  wchar_t exe_buf[MAX_PATH] = {};
  const DWORD len = GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
  if (len > 0 && len < MAX_PATH) {
    bases.push_back(std::filesystem::path(exe_buf).parent_path());
  }
#endif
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

class VirtualKinectHudDialog final : public rex::ui::DialogBase {
 public:
  void Bind(rex::ui::IUISystem* ui, rex::gpu::IGraphicsSystem* graphics,
            AppleheadSettings* settings) {
    ui_ = ui;
    graphics_ = graphics;
    settings_ = settings;
  }

  void Clear() {
    applehead::nui::SetHudPointerCaptured(false);
    ui_ = nullptr;
    graphics_ = nullptr;
    settings_ = nullptr;
  }

  bool NeedsContinuousPaint() const override { return true; }

  bool Draw(ImGuiIO& io) override {
    if (!ui_ || !settings_ || !settings_->show_virtual_hud.Get()) {
      applehead::nui::SetHudPointerCaptured(false);
      return true;
    }
    if (ui_->IsAnyOverlayVisible() || ui_->IsSettingsMenuOpen() || ui_->IsGameMenuOpen()) {
      applehead::nui::SetHudPointerCaptured(false);
      return true;
    }
    if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f) {
      applehead::nui::SetHudPointerCaptured(false);
      return true;
    }

    const auto hud = applehead::nui::GetVirtualHudState();
    const float w = io.DisplaySize.x;
    const float h = io.DisplaySize.y;
    const float scale = std::clamp(h / 720.0f, 0.80f, 2.0f);
    ImFont* ui_font = ui_->GetDialogFont(rex::ui::DialogFont::kSemiBold);

    // Compact clickable bottom-left toolbar (works with mouse only; zero keyboard shortcuts needed).
    ImGui::SetNextWindowPos(ImVec2(16.0f * scale, h - 16.0f * scale), ImGuiCond_Always,
                            ImVec2(0.0f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.2f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * scale, 6.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f * scale, 5.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(7.0f * scale, 4.0f * scale));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.05f, 0.07f, 0.11f, 0.86f));
    ImGui::PushStyleColor(ImGuiCol_Border,
                          hud.hovered ? ImVec4(0.84f, 0.93f, 1.00f, 0.90f)
                                      : ImVec4(0.72f, 0.85f, 0.98f, 0.42f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.16f, 0.23f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.26f, 0.36f, 0.50f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.36f, 0.49f, 0.66f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.96f, 0.98f, 1.00f, 1.00f));

    if (ui_font) {
      ImGui::PushFont(ui_font);
    }

    constexpr ImGuiWindowFlags kBarFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;

    bool toolbar_hovered = false;
    if (ImGui::Begin("##AppleheadHudBar", nullptr, kBarFlags)) {
      if (ImGui::Button("Configuración")) {
        ui_->OpenSettingsMenu(0u);
      }
      ImGui::SameLine();
      if (ImGui::Button("Pausa / Guía")) {
        applehead::nui::TriggerGuidePauseNow();
      }
      if (hud.active_virtual && !hud.has_menu_buttons) {
        ImGui::SameLine();
        if (ImGui::Button("Saludar")) {
          applehead::nui::TriggerVirtualWaveNow();
        }
      }

      const double fps = graphics_ ? graphics_->GetFrameStats().fps : 0.0;
      char info[64];
      if (!hud.active_virtual) {
        if (hud.real_tracked_count > 0) {
          std::snprintf(info, sizeof(info), "%.0f FPS · Kinect (%d jug.)", fps,
                        hud.real_tracked_count);
        } else if (hud.real_detected_count > 0) {
          std::snprintf(info, sizeof(info), "%.0f FPS · Kinect (detectado)", fps);
        } else {
          std::snprintf(info, sizeof(info), "%.0f FPS · Kinect (sin jugador)", fps);
        }
      } else if (hud.confirm_glove_ready) {
        std::snprintf(info, sizeof(info), "%.0f FPS · Clic/Baja", fps);
      } else if (hud.hovered) {
        std::snprintf(info, sizeof(info), "%.0f FPS · %s", fps,
                      hud.is_right_arm ? "Der *" : "Izq *");
      } else {
        std::snprintf(info, sizeof(info), "%.0f FPS · Virtual", fps);
      }
      ImGui::SameLine();
      ImGui::TextColored(
          hud.hovered ? ImVec4(0.86f, 0.95f, 1.00f, 1.00f) : ImVec4(0.74f, 0.84f, 0.94f, 0.92f),
          "%s", info);

      toolbar_hovered =
          ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) ||
          ImGui::IsAnyItemHovered() || ImGui::IsAnyItemActive();
    }
    ImGui::End();

    if (ui_font) {
      ImGui::PopFont();
    }
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(6);

    applehead::nui::SetHudPointerCaptured(toolbar_hovered);

    // "OPCIONES ◆" in the empty slot of the Main Menu (below ESCUELA MJ), styled like the
    // native menu entries. Main Menu signature in the Yeti radial telemetry: one active
    // left button (ESCUELA MJ) + two right buttons (UN JUGADOR / GRUPO). Works with mouse
    // (click) in both Virtual and real Kinect modes; a real hand can also just point there
    // and press Y via the native "LANZAR EL CONFIGURADOR" entry.
    const bool on_main_menu = hud.has_menu_buttons && hud.active_left_count == 1 &&
                              hud.active_right_count == 2;
    if (on_main_menu) {
      const bool es = settings_->game_language.Get() != 1;
      const char* label = es ? "OPCIONES" : "OPTIONS";
      ImGui::SetNextWindowPos(ImVec2(0.295f * w, 0.545f * h), ImGuiCond_Always,
                              ImVec2(0.5f, 0.5f));
      ImGui::SetNextWindowBgAlpha(0.0f);
      bool opciones_hovered = false;
      if (ImGui::Begin("##AppleheadOpcionesMainMenu", nullptr,
                       ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                           ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove |
                           ImGuiWindowFlags_NoBackground)) {
        if (ImGui::InvisibleButton("##OpcionesMainMenuBtn", ImVec2(250.0f * scale, 46.0f * scale))) {
          ui_->OpenSettingsMenu(0u);
        }
        opciones_hovered = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 btn_min = ImGui::GetItemRectMin();
        const ImVec2 btn_max = ImGui::GetItemRectMax();
        const float font_size = 30.0f * scale;
        const ImVec2 text_size =
            ui_font ? ui_font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, label)
                    : ImGui::CalcTextSize(label);
        const ImVec2 text_pos((btn_min.x + btn_max.x - text_size.x) * 0.5f,
                              (btn_min.y + btn_max.y - text_size.y) * 0.5f);
        const ImU32 col = opciones_hovered ? IM_COL32(255, 240, 190, 255)
                                           : IM_COL32(245, 249, 253, 235);
        const ImVec2 diamond_pos(text_pos.x + text_size.x + 10.0f * scale, text_pos.y);
        if (dl && ui_font) {
          dl->AddText(ui_font, font_size, ImVec2(text_pos.x + 1.5f, text_pos.y + 1.5f),
                      IM_COL32(10, 18, 30, 200), label);
          dl->AddText(ui_font, font_size, text_pos, col, label);
          dl->AddText(ui_font, font_size * 0.8f, diamond_pos, col, "◆");
        }
        if (opciones_hovered) {
          const float r = 4.0f * scale;
          dl->AddRect(btn_min, btn_max, IM_COL32(205, 231, 255, 160), r, 0, 1.5f);
        }
      }
      ImGui::End();
      if (opciones_hovered) {
        applehead::nui::SetHudPointerCaptured(true);
      }
    }

    // Virtual hand aiming reticle (only while pointer is on the game canvas, not over toolbar).
    if (hud.active_virtual && !toolbar_hovered && hud.aiming) {
      ImDrawList* dl = ImGui::GetForegroundDrawList();
      if (dl) {
        const ImVec2 center(hud.cursor_nx * w, hud.cursor_ny * h);
        const float r = (hud.hovered ? 18.0f : 13.0f) * scale;
        const ImU32 ring_col =
            hud.hovered ? IM_COL32(235, 246, 255, 240) : IM_COL32(180, 220, 255, 200);
        dl->AddCircle(center, r, ring_col, 24, 2.2f * scale);
        if (hud.hovered) {
          dl->AddCircle(center, r + 4.5f * scale, IM_COL32(205, 232, 255, 230), 24, 1.8f * scale);
        }
        dl->AddCircleFilled(center, 3.2f * scale, ring_col, 12);

        if (hud.has_menu_buttons && (hud.hovered || hud.confirm_glove_ready)) {
          const char* tag = hud.confirm_glove_ready
                                ? "MANTEN CLIC / BAJA"
                                : (hud.is_right_arm ? "MANO DER *" : "MANO IZQ *");
          const float font_px = 14.0f * scale;
          const ImVec2 tsz = ui_font ? ui_font->CalcTextSizeA(font_px, FLT_MAX, 0.0f, tag)
                                     : ImGui::CalcTextSize(tag);
          const ImVec2 tpos(std::min(center.x + r + 8.0f * scale, w - tsz.x - 16.0f),
                            std::max(8.0f, center.y - tsz.y * 0.5f));
          dl->AddRectFilled(ImVec2(tpos.x - 6.0f, tpos.y - 3.0f),
                            ImVec2(tpos.x + tsz.x + 6.0f, tpos.y + tsz.y + 3.0f),
                            IM_COL32(12, 18, 28, 225), 6.0f);
          if (ui_font) {
            dl->AddText(ui_font, font_px, tpos, IM_COL32(235, 246, 255, 255), tag);
          } else {
            dl->AddText(tpos, IM_COL32(235, 246, 255, 255), tag);
          }
        }
      }
    }

    return true;
  }

 private:
  rex::ui::IUISystem* ui_ = nullptr;
  rex::gpu::IGraphicsSystem* graphics_ = nullptr;
  AppleheadSettings* settings_ = nullptr;
};

}  // namespace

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
    auto_skip_guard_ = applehead_settings_.auto_skip_intro.Bind(
        [](const bool& value) { applehead::nui::SetAutoSkipIntro(value); });
    auto_start_guard_ = applehead_settings_.auto_start_title.Bind(
        [](const bool& value) { applehead::nui::SetAutoStartTitle(value); });
    mouse_cursor_guard_ = applehead_settings_.mouse_cursor_control.Bind(
        [](const bool& value) { applehead::nui::SetMouseCursorControl(value); });
    log_menu_buttons_guard_ = applehead_settings_.log_menu_buttons.Bind(
        [](const bool& value) { applehead::nui::SetLogMenuButtons(value); });
    yeti_blur_guard_ = applehead_settings_.yeti_blur_mode.Bind(
        [](const std::string& value) { applehead::gfx::SetYetiBlurMode(ParseYetiBlurMode(value)); });
    yeti_reflections_guard_ = applehead_settings_.yeti_reflections.Bind(
        [](const bool& value) { applehead::gfx::SetYetiReflectionsEnabled(value); });

    // Auto-detect extracted assets folder so double-clicking the .exe works with zero CLI args.
    if (const auto auto_game_root = FindDefaultGameRoot(); !auto_game_root.empty()) {
      REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "title.game_root",
                                    rex::string::PathToUTF8(auto_game_root)));
    }

    // Default to host OS language (Spanish on Spanish Windows) instead of English.
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "kernel.user_language", "0"));

    // Stable windowed defaults at kTitle layer.
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "ui.title", APPLEHEAD_WINDOW_TITLE));
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "ui.fullscreen", "false"));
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

    // NativeXRenderer smooth 60 FPS & quality defaults (record_thread + VSync FIFO + queue drain).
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

    // Read saved kInitOnly bridge preferences BEFORE TOML/module load freezes drivers.
    const auto cfg_path = root.Get() / "AppleheadReExperience.toml";
    const auto exe_dir = GetExecutableDir();
    EnsureCustomTexturesFolderAndGuide(exe_dir);

    const std::string initial_custom_tex =
        ReadSavedAppleheadSetting(cfg_path, "custom_textures", "true");
    const std::string initial_tex_dump =
        ReadSavedSectionSetting(cfg_path, "native_x_renderer", "texture_dump", "false");
    if (initial_custom_tex != "false" || initial_tex_dump == "true") {
      ApplyRegistryText(rex::SettingLayer::kTitle, "native_x_renderer.texture_replacements",
                        "textures");
    } else {
      ApplyRegistryText(rex::SettingLayer::kTitle, "native_x_renderer.texture_replacements", "");
    }

    const std::string initial_player_name =
        ReadSavedAppleheadSetting(cfg_path, "player_name", "");
    if (!initial_player_name.empty()) {
      ApplyRegistryText(rex::SettingLayer::kTitle, "kernel.profile_name", initial_player_name);
    }

    const std::string initial_aspect =
        ReadSavedAppleheadSetting(cfg_path, "aspect_mode", "auto");
    ApplyAspectMode(initial_aspect, rex::SettingLayer::kTitle);

    const std::string initial_profile =
        ReadSavedAppleheadSetting(cfg_path, "perf_profile", "performance");
    ApplyPerfProfileSettings(initial_profile, rex::SettingLayer::kTitle,
                             /*include_init_only=*/true);

    const std::string initial_backend =
        ReadSavedAppleheadSetting(cfg_path, "gpu_backend", "native");
    if (initial_backend == "d3d12" || initial_backend == "vulkan") {
      ApplyRegistryText(rex::SettingLayer::kTitle, "native_x_renderer.enabled", "false");
      ApplyRegistryText(rex::SettingLayer::kTitle, "gpu.driver", initial_backend);
    } else {
      ApplyRegistryText(rex::SettingLayer::kTitle, "native_x_renderer.enabled", "true");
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

    // USB singing microphone: the SDK default is "" (disabled), which left the game with
    // no mic at all. Default to the Windows recording device (laptop/USB mic) unless the
    // user explicitly saved "none" (Desactivado in Configuración → Audio).
    const std::string initial_mic =
        ReadSavedSectionSetting(cfg_path, "apu", "usb_microphone_1", "");
    if (initial_mic.empty()) {
      ApplyRegistryText(rex::SettingLayer::kTitle, "apu.usb_microphone_1", "default");
    } else if (initial_mic == "none") {
      ApplyRegistryText(rex::SettingLayer::kTitle, "apu.usb_microphone_1", "");
    } else {
      ApplyRegistryText(rex::SettingLayer::kTitle, "apu.usb_microphone_1", initial_mic);
    }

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

    // Apply monochrome white & very pale ice-blue UI palette before building menus/HUD.
    ApplyMonochromeIceTheme(GetUI());

    // Log detected game_root or prompt user once via folder picker if missing.
    auto& game_root_setting = GetTitleRuntime().GetTitlePaths().game_root;
    std::filesystem::path current_root = game_root_setting.Get();
    std::error_code root_ec;
    if (current_root.empty() || !std::filesystem::exists(current_root, root_ec)) {
      if (!GetUI().IsHeadless()) {
        auto picked = GetUI().ShowFileDialog({
            .mode = rex::ui::FileDialogConfig::Mode::kOpenFolder,
            .title = "Selecciona la carpeta del juego (con Default.xex)",
        });
        if (picked && !picked->empty()) {
          ApplyRuntimeSetting(game_root_setting, picked->front());
          SaveSettingsToDisk();
        }
      }
    } else {
      REXLOG_INFO("Using game_root: '{}'", rex::string::PathToUTF8(current_root));
    }

    // Sync live hooks and persisted startup-safe settings BEFORE LaunchTitle() locks them.
    applehead::gfx::SetYetiBlurMode(ParseYetiBlurMode(applehead_settings_.yeti_blur_mode.Get()));
    applehead::gfx::SetYetiReflectionsEnabled(applehead_settings_.yeti_reflections.Get());

    ApplyAspectMode(applehead_settings_.aspect_mode.Get(), rex::SettingLayer::kRuntime,
                    /*include_native_startup=*/false);
    ApplyPerfProfileSettings(applehead_settings_.perf_profile.Get(), rex::SettingLayer::kRuntime,
                             /*include_init_only=*/false);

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

    hud_dialog_.Bind(&GetUI(), &GetGraphics(), &applehead_settings_);
    hud_dialog_guard_ = GetUI().AddDialog(hud_dialog_);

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
      page.eyebrow = "APPLEHEAD RE-EXPERIENCE · " APPLEHEAD_VERSION_STR;
      page.title = es ? "Configuración" : "Settings";
      page.subtitle =
          es ? "Ajustes en vivo al instante · Los de inicio se aplican en tu próxima sesión"
             : "Live settings apply immediately · Startup options apply next launch";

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
      static const std::array<const char*, 3> kNxrAA = {
          "smaa",
          "fxaa",
          "off",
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
          "",
          "mailbox",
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

      // Snapshot monitors, audio outputs, and recording microphones once per menu open.
      std::vector<std::string> monitor_labels;
      std::vector<rex::i32> monitor_indices;
      for (const auto& mon : GetUI().GetDisplays()) {
        if (mon.index < 0 || mon.index > 16) {
          continue;
        }
        const size_t disp_num = monitor_labels.size() + 1;
        const std::string clean_name =
            mon.name.empty() ? std::format("Monitor {}", disp_num) : mon.name;
        monitor_labels.push_back(std::format("{}: {} — {}x{} ({:.0f} Hz)", disp_num, clean_name,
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
      // "none" is our explicit-disable sentinel: "" means unset, which OnConfigure turns
      // into "default" (Windows recording device) so the mic works out of the box.
      std::vector<std::string> mic_values = {"none", "default"};
      for (const auto& dev : GetAudio().ListRecordingDevices()) {
        mic_labels.push_back(dev);
        mic_values.push_back(dev);
      }
      const std::string saved_mic = audio_settings.usb_microphone_1.Get();
      if (!saved_mic.empty() && saved_mic != "default" &&
          std::find(mic_values.begin(), mic_values.end(), saved_mic) == mic_values.end()) {
        mic_labels.push_back(saved_mic);
        mic_values.push_back(saved_mic);
      }

      const std::string when_next_launch =
          es ? "Aplica al próximo inicio" : "Applies on next launch";

      // Section 1: General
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

      // Section 2: Pantalla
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
            const std::string res = NormalizeResPreset(ui_settings.resolution.Get());
            for (size_t i = 0; i < kWindowResPresets.size(); ++i) {
              if (res == kWindowResPresets[i]) {
                return static_cast<rex::i32>(i);
              }
            }
            const rex::i32 w = ui_settings.window_width.Get();
            const rex::i32 h = ui_settings.window_height.Get();
            for (size_t i = 0; i < kWindowWidths.size(); ++i) {
              if (w == kWindowWidths[i] && h == kWindowHeights[i]) {
                return static_cast<rex::i32>(i);
              }
            }
            return 1;
          },
          .set = [&ui_settings](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 8));
            ApplyRuntimeSetting(ui_settings.resolution, std::string(kWindowResPresets[i]));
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
              ApplyAspectMode(mode, rex::SettingLayer::kRuntime);
              if (applehead_settings_.gpu_backend.Get() == "native") {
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
          .set = [&gpu_settings](rex::i32 v) { ApplyRuntimeSetting(gpu_settings.vsync, v != 0); },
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

      // Section 3: Gráficos
      rex::ui::GameMenuSection graphics;
      graphics.title = es ? "Gráficos" : "Graphics";
      graphics.subtitle =
          es ? "NativeXRenderer (Vulkan nativo), escala 3D, SMAA/FSR/NIS, fluidez y respaldo Xenos."
             : "NativeXRenderer (native Vulkan), 3D scale, SMAA/FSR/NIS, pacing & Xenos fallback.";
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "RENDERIZADOR" : "RENDERER",
      });
      graphics.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kChoice,
          .label = es ? "Renderizador" : "Graphics Backend",
          .hint = es ? "NativeXRenderer (Vulkan nativo · 60 FPS) o respaldo Xenos D3D12/Vulkan"
                     : "NativeXRenderer (native Vulkan · 60 FPS) or Xenos D3D12/Vulkan fallback",
          .values = {es ? "NativeXRenderer (Vulkan · Recomendado)"
                        : "NativeXRenderer (Vulkan · Recommended)",
                     es ? "Direct3D 12 (Xenos · Respaldo)" : "Direct3D 12 (Xenos · Fallback)",
                     es ? "Vulkan (Xenos · Respaldo)" : "Vulkan (Xenos · Fallback)"},
          .get = [this]() -> rex::i32 {
            return FindStringIndex(kGpuBackends, applehead_settings_.gpu_backend.Get(), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            const std::string val = kGpuBackends[i];
            if (val != applehead_settings_.gpu_backend.Get()) {
              ApplyRuntimeSetting(applehead_settings_.gpu_backend, val);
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
                     es ? "1.0x (720p · 60 FPS)" : "1.0x (720p · 60 FPS)", "1.25x (900p)",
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
          .label = es ? "Antialiasing (NativeXRenderer)" : "Anti-Aliasing (NativeXRenderer)",
          .hint = es ? "SMAA suaviza bordes 3D sin emborronar textos ni HUD"
                     : "SMAA smooths 3D geometry cleanly before HUD overlays",
          .values = {es ? "SMAA (Recomendado)" : "SMAA (Recommended)", "FXAA",
                     es ? "Desactivado" : "Off"},
          .get = []() -> rex::i32 {
            return FindStringIndex(
                kNxrAA, GetRegistryTextOr("native_x_renderer.antialiasing", "smaa"), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            if (GetRegistryTextOr("native_x_renderer.antialiasing", "smaa") != kNxrAA[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.antialiasing",
                                kNxrAA[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Aplica SMAA o FXAA justo antes del post-proceso y el HUD."
                     : "Applies SMAA or FXAA right at the 3D scene resolve before HUD draws.",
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
                     es ? "Media (50 % · Recomendado)" : "Medium (50% · Recommended)",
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
          .hint = es ? "V-Sync FIFO elimina tearing y tirones en 60 Hz (Recomendado)"
                     : "FIFO V-Sync eliminates tearing & pacing judder at 60 Hz (Recommended)",
          .values = {es ? "V-Sync (FIFO · Recomendado)" : "V-Sync (FIFO · Recommended)",
                     es ? "Automático (Baja latencia)" : "Auto (Low Latency)",
                     es ? "Mailbox (Sin tearing)" : "Mailbox (No Tearing)"},
          .get = []() -> rex::i32 {
            return FindStringIndex(
                kNxrPresentModes, GetRegistryTextOr("native_x_renderer.present_mode", "vsync"), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            if (GetRegistryTextOr("native_x_renderer.present_mode", "vsync") !=
                kNxrPresentModes[i]) {
              ApplyRegistryText(rex::SettingLayer::kRuntime, "native_x_renderer.present_mode",
                                kNxrPresentModes[i]);
              pending_restart_ = true;
            }
          },
          .default_index = 0,
          .help = es ? "Mantiene el ritmo uniforme de 16.67 ms en pantallas 60 Hz sin cortes."
                     : "Locks steady 16.67 ms scanout on 60 Hz displays without tearing.",
          .when = when_next_launch,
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

      // Section 4: Efectos (Blur, Reflejos, Sombras, XeGTAO)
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
          .label = es ? "Desenfoque / Bloom (Yeti)" : "Blur / Bloom (Yeti)",
          .hint = es ? "Cambia al instante sin reiniciar para obtener una imagen más nítida"
                     : "Changes live without restart for a sharper picture and extra FPS",
          .values = {es ? "Original (Juego)" : "Original (Game)",
                     es ? "Reducido (Más nítido)" : "Reduced (Sharper)",
                     es ? "Desactivado (+FPS / Ultra nítido)" : "Off (+FPS / Ultra Sharp)"},
          .get = [this]() -> rex::i32 {
            return FindStringIndex(kYetiBlurModes, applehead_settings_.yeti_blur_mode.Get(), 0);
          },
          .set = [this](rex::i32 idx) {
            const size_t i = static_cast<size_t>(std::clamp(idx, 0, 2));
            ApplyRuntimeSetting(applehead_settings_.yeti_blur_mode, std::string(kYetiBlurModes[i]));
          },
          .default_index = 0,
          .help = es ? "'Reducido' salta las pasadas extra de blur manteniendo el tono original; "
                       "'Desactivado' elimina todo el desenfoque/bloom del motor Yeti al instante."
                     : "'Reduced' skips multi-pass blur iterations; 'Off' disables Yeti's "
                       "fullscreen blur/bloom pass live.",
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

      // Section 5: Texturas (Mods)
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
              ApplyRegistryText(rex::SettingLayer::kRuntime,
                                "native_x_renderer.texture_replacements", val ? "textures" : "");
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
          .label = es ? "Abrir carpeta de texturas (textures/)" : "Open Custom Textures Folder",
          .hint = es ? "Abre textures/ e incluye LEEME-TEXTURAS.txt con instrucciones"
                     : "Opens textures/ containing LEEME-TEXTURAS.txt instructions",
          .press = []() {
            const auto exe_dir = GetExecutableDir();
            EnsureCustomTexturesFolderAndGuide(exe_dir);
            OpenFolderInExplorer(exe_dir / "textures");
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

      // Section 6: Audio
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
            if (cur.empty()) {
              return 1;  // unset behaves as Windows Default (see OnConfigure)
            }
            for (size_t i = 0; i < mic_values.size(); ++i) {
              if (cur == mic_values[i]) {
                return static_cast<rex::i32>(i);
              }
            }
            return 1;
          },
          .set = [this, &audio_settings, mic_values](rex::i32 idx) {
            if (mic_values.empty()) {
              return;
            }
            const size_t i = static_cast<size_t>(
                std::clamp<rex::i32>(idx, 0, static_cast<rex::i32>(mic_values.size()) - 1));
            if (mic_values[i] != audio_settings.usb_microphone_1.Get()) {
              ApplyRuntimeSetting(audio_settings.usb_microphone_1, mic_values[i]);
              pending_restart_ = true;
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

      // Section 7: Kinect y Controles
      rex::ui::GameMenuSection kinect;
      kinect.title = es ? "Kinect y Controles" : "Kinect & Controls";
      kinect.subtitle = es ? "Puente Kinect v1 (Kinect10.dll), Virtual Kinect y guía rápida."
                           : "Kinect v1 bridge (Kinect10.dll), Virtual Kinect, and quick guide.";
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "SENSOR Y MIRA VIRTUAL" : "SENSOR & VIRTUAL AIM",
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kNote,
          .label = applehead::nui::IsUsingVirtualKinect()
                       ? (es ? "Estado: Virtual Kinect (mouse/teclado — conecta tu Kinect v1 en "
                               "cualquier momento para cambiar automáticamente)"
                             : "Status: Virtual Kinect (mouse/keyboard — plug in Kinect v1 anytime "
                               "to switch automatically)")
                       : (es ? "Estado: Sensor Kinect v1 (Kinect10.dll) conectado y activo"
                             : "Status: Physical Kinect v1 (Kinect10.dll) connected and active"),
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Forzar Virtual Kinect" : "Force Virtual Kinect",
          .hint = es ? "Usa mouse/teclado incluso si hay un Kinect v1 conectado"
                     : "Use mouse/keyboard even if Kinect v1 is connected",
          .get = [this]() -> rex::i32 {
            return applehead_settings_.force_virtual_kinect.Get() ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            ApplyRuntimeSetting(applehead_settings_.force_virtual_kinect, v != 0);
          },
          .default_index = 0,
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kSwitch,
          .label = es ? "Control de mano con Mouse" : "Mouse Hand Control",
          .hint = es ? "Barrido libre en cualquier menú (arriba, en medio y abajo)"
                     : "Free vertical/horizontal cursor aiming across 1-, 2-, and 3-bar menus",
          .get = [this]() -> rex::i32 {
            return applehead_settings_.mouse_cursor_control.Get() ? 1 : 0;
          },
          .set = [this](rex::i32 v) {
            ApplyRuntimeSetting(applehead_settings_.mouse_cursor_control, v != 0);
          },
          .default_index = 1,
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kGroup,
          .label = es ? "GUÍA RÁPIDA DE CONTROLES" : "QUICK CONTROLS GUIDE",
      });
      kinect.rows.push_back({
          .kind = rex::ui::GameMenuRow::Kind::kNote,
          .label = es ? "Botones en pantalla (abajo izquierda): Configuración, Pausa / Guía y "
                        "Saludar con un clic."
                      : "Bottom-left HUD bar: 1-click Settings, Pause / Guide, and Wave.",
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

      // Section 8: Partidas y Carpetas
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
          .label = es ? "Cambiar carpeta del juego (assets)" : "Change Game Assets Folder",
          .hint = es ? "Selecciona otra carpeta que contenga Default.xex"
                     : "Pick another extracted game folder containing Default.xex",
          .press =
              [this]() {
                auto picked = GetUI().ShowFileDialog({
                    .mode = rex::ui::FileDialogConfig::Mode::kOpenFolder,
                    .title = "Selecciona la carpeta del juego (con Default.xex)",
                });
                if (picked && !picked->empty()) {
                  ApplyRuntimeSetting(GetTitleRuntime().GetTitlePaths().game_root,
                                      picked->front());
                  SaveSettingsToDisk();
                  game_root_changed_ = true;
                  pending_restart_ = true;
                }
              },
          .when = game_root_changed_
                      ? (es ? "Ruta actualizada — aplica al próximo inicio"
                            : "Path updated — applies next launch")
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
          .label = es ? "Applehead Re-Experience · " APPLEHEAD_VERSION_STR
                        " · Compilación local (sin conexión)"
                      : "Applehead Re-Experience · " APPLEHEAD_VERSION_STR " · Local build",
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
    applehead::nui::SetOverlayOpenQuery([this]() -> bool {
      auto* ui = FindUI();
      return ui && (ui->IsAnyOverlayVisible() || ui->IsSettingsMenuOpen() || ui->IsGameMenuOpen());
    });

    return rex::Ok();
  }

  void OnStop() override {
    hud_dialog_guard_.Reset();
    hud_dialog_.Clear();
    applehead::nui::SetOpenSettingsCallback({});
    applehead::nui::SetOverlayOpenQuery({});
    applehead::nui::StopTicker();
    TitleApp::OnStop();
  }

 private:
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
  VirtualKinectHudDialog hud_dialog_;
  rex::ScopeGuard hud_dialog_guard_;
  rex::ScopeGuard force_virtual_guard_;
  rex::ScopeGuard auto_skip_guard_;
  rex::ScopeGuard auto_start_guard_;
  rex::ScopeGuard mouse_cursor_guard_;
  rex::ScopeGuard log_menu_buttons_guard_;
  rex::ScopeGuard yeti_blur_guard_;
  rex::ScopeGuard yeti_reflections_guard_;
  bool game_root_changed_ = false;
  bool shader_cache_cleared_ = false;
  bool pending_restart_ = false;
};

// ---- RecompLauncher headless modes (--prepare / --play) -------------------------------
// RecompLauncher calls `<exe> --prepare --game={input:game}` once (no window) and then
// `<exe> --play --game={input:game}`. --prepare validates the user's own copy and writes
// {data}/prepared.toml; --play forwards the copy as title.game_root. Stdout progress lines
// are the contract: `progress <0..1> <text>` and `wrong-input game <reason>` on bad input.

std::filesystem::path RecompLauncherDataDir() {
  if (const char* env = std::getenv("RECOMPLAUNCHER_DATA"); env && *env) {
    return std::filesystem::path(env);
  }
  return GetExecutableDir() / "data";
}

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

  std::filesystem::path game_root;
  if (std::filesystem::is_directory(game_path, ec)) {
    if (std::filesystem::exists(game_path / "Default.xex", ec)) {
      game_root = game_path;
      // Point {install}/assets at the extracted folder (junction, no 5 GB copy).
      const auto assets_dir = exe_dir / "assets";
      const auto assets_real = std::filesystem::weakly_canonical(assets_dir, ec);
      const auto game_real = std::filesystem::weakly_canonical(game_path, ec);
      if (assets_real != game_real && !std::filesystem::exists(assets_dir / "Default.xex", ec)) {
        std::filesystem::remove_all(assets_dir, ec);
        const std::wstring cmd = L"mklink /J \"" + assets_dir.wstring() + L"\" \"" +
                                 game_real.wstring() + L"\" >nul 2>&1";
        if (_wsystem(cmd.c_str()) != 0) {
          std::printf("progress 0.5 Copying link skipped (assets not linked); game_root saved\n");
        }
      }
    } else if (std::filesystem::is_directory(game_path / "55530851" / "00007000", ec)) {
      game_root = game_path;  // GOD/SVOD package root; ReXGlue mounts it directly.
    } else {
      std::printf("wrong-input game folder has no Default.xex; pick the extracted game folder\n");
      return 2;
    }
  } else if (std::filesystem::is_regular_file(game_path, ec)) {
    std::string ext = game_path.extension().string();
    for (char& c : ext) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (ext != ".iso") {
      std::printf("wrong-input game expected a disc image (.iso) or an extracted folder\n");
      return 2;
    }
    game_root = game_path;  // ReXGlue mounts GDFX images directly.
  } else {
    std::printf("wrong-input game path does not exist\n");
    return 2;
  }

  std::printf("progress 0.5 Preparing...\n");
  std::fflush(stdout);

  const std::string game_root_utf8 = rex::string::PathToUTF8(game_root);
  std::filesystem::create_directories(data_dir, ec);
  std::ofstream out(prepared_path);
  if (!out.is_open()) {
    std::printf("wrong-input game could not write prepared.toml in the data folder\n");
    return 2;
  }
  out << "# Written by Applehead Re-Experience --prepare (RecompLauncher)\n";
  out << "game_root = '" << TomlEscapeSingleQuoted(game_root_utf8) << "'\n";
  out << "title_id = '55530851'\n";
  out.close();

  std::printf("progress 1 Already built\n");
  std::fflush(stdout);
  return 0;
}

rex::CLIArgList RewriteRecompLauncherPlayArgs(const rex::CLIArgList& args) {
  if (!args.Has("play")) {
    return args;
  }
  std::vector<std::string> tokens;
  std::string game_value;
  bool has_game_root = false;
  const auto all = args.GetAll();
  for (size_t i = 0; i < all.size(); ++i) {
    const std::string& tok = all[i];
    if (tok == "--play") {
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
    if (tok.starts_with("--title.game_root")) {
      has_game_root = true;
    }
    tokens.push_back(tok);
  }
  if (!game_value.empty() && !has_game_root) {
    tokens.push_back("--title.game_root=" + game_value);
  }
  return rex::CLIArgList::Parse(std::span<const std::string>(tokens));
}

static int AppleheadEntry(AppleheadreexperienceApp& app, const rex::CLIArgList& args) {
  if (args.Has("prepare")) {
    return RunRecompLauncherPrepare(args);
  }
  const auto play_args = RewriteRecompLauncherPlayArgs(args);
  if (app.Init(play_args) && app.LaunchTitle()) {
    app.Run();
  }
  return app.Shutdown();
}

REX_TITLE_APP_MAIN(AppleheadreexperienceApp, AppleheadEntry)
