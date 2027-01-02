#include "launcher_hub.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>

#include <imgui.h>

#include <rex/logging/log_category.h>
#include <rex/setting.h>
#include <rex/string/text.h>
#include <rex/ui/style.h>

#include "kinect_nui_bridge.h"
#include "runtime_prereqs.h"
#include "version.h"
#include "webcam_tracker.h"

namespace applehead::hub {

namespace {

constexpr ImU32 kBgTop = IM_COL32(8, 12, 20, 255);
constexpr ImU32 kBgBottom = IM_COL32(13, 21, 35, 255);
constexpr ImU32 kGlassCard = IM_COL32(18, 27, 42, 224);
constexpr ImU32 kGlassCardActive = IM_COL32(28, 43, 66, 240);
constexpr ImU32 kGlassSectionActive = IM_COL32(30, 48, 72, 232);
constexpr ImU32 kBorderSoft = IM_COL32(205, 231, 255, 40);
constexpr ImU32 kBorderAccent = IM_COL32(205, 231, 255, 195);
constexpr ImU32 kBorderFocus = IM_COL32(245, 249, 253, 255);
constexpr ImU32 kAccentFill = IM_COL32(205, 231, 255, 255);
constexpr ImU32 kAccentHover = IM_COL32(230, 244, 255, 255);
constexpr ImU32 kOnAccent = IM_COL32(11, 21, 34, 255);
constexpr ImU32 kTextPrimary = IM_COL32(245, 249, 253, 255);
constexpr ImU32 kTextMuted = IM_COL32(174, 196, 220, 235);
constexpr ImU32 kTextDim = IM_COL32(126, 150, 178, 220);
constexpr ImU32 kBadgeBg = IM_COL32(58, 92, 134, 245);
constexpr ImU32 kBadgeText = IM_COL32(242, 248, 255, 255);
constexpr ImU32 kTagBorder = IM_COL32(205, 231, 255, 65);
constexpr ImU32 kStatusGreen = IM_COL32(102, 224, 158, 255);
constexpr ImU32 kStatusIce = IM_COL32(166, 216, 255, 255);
constexpr ImU32 kStatusWarn = IM_COL32(250, 200, 110, 255);

constexpr std::array<double, 5> kMicGains = {-12.0, -6.0, 0.0, 6.0, 12.0};
constexpr std::array<const char*, 5> kMicGainLabels = {"-12 dB", "-6 dB", "0 dB", "+6 dB", "+12 dB"};

struct OptionMeta {
  std::string label;
  bool recommended = false;
  bool is_default = false;
};

struct SettingsRowModel {
  bool is_group = false;
  std::string id;
  std::string label;
  std::string group_note;
  std::string eyebrow;
  std::string depends_on_label;
  std::string help;
  std::string value_text;
  bool is_dependent = false;
  bool is_recommended = false;
  bool is_modified = false;
  bool is_action = false;
  bool disabled = false;
  int current_opt = 0;
  int default_opt = 0;
  std::vector<OptionMeta> options;
  std::function<void(int delta)> on_step;
  std::function<void(int opt_idx)> on_set_opt;
  std::function<void()> on_reset;
  std::function<void()> on_press;
};

std::string TruncateLabel(const std::string& src, size_t max_chars) {
  if (src.size() <= max_chars || max_chars < 4) return src;
  return src.substr(0, max_chars - 3) + "...";
}

void DrawBadgePill(ImDrawList* dl, ImVec2 top_right_or_left, bool align_right, const char* text,
                   ImU32 bg_col, ImU32 txt_col, ImU32 border_col, ImFont* font, float px,
                   float scale, float* out_width = nullptr) {
  const ImVec2 tsz =
      font ? font->CalcTextSizeA(px, FLT_MAX, 0.0f, text) : ImGui::CalcTextSize(text);
  const float pw = tsz.x + 12.0f * scale;
  const float ph = tsz.y + 5.0f * scale;
  const float x0 = align_right ? (top_right_or_left.x - pw) : top_right_or_left.x;
  const float y0 = top_right_or_left.y - ph * 0.5f;
  dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + pw, y0 + ph), bg_col, 4.0f * scale);
  if (border_col != 0) {
    dl->AddRect(ImVec2(x0, y0), ImVec2(x0 + pw, y0 + ph), border_col, 4.0f * scale, 0, 1.0f);
  }
  const ImVec2 tp(x0 + 6.0f * scale, y0 + 2.5f * scale);
  if (font) {
    dl->AddText(font, px, tp, txt_col, text);
  } else {
    dl->AddText(tp, txt_col, text);
  }
  if (out_width) *out_width = pw;
}

void DrawSectionVectorIcon(ImDrawList* dl, int section_idx, ImVec2 center, float r, ImU32 col,
                           float scale) {
  const float lw = std::max(1.2f, 1.5f * scale);
  switch (section_idx) {
    case 0: {
      const float x0 = center.x - r;
      const float x1 = center.x + r;
      const std::array<float, 3> ys = {center.y - r * 0.55f, center.y, center.y + r * 0.55f};
      const std::array<float, 3> kx = {center.x - r * 0.25f, center.x + r * 0.35f,
                                       center.x - r * 0.10f};
      for (size_t i = 0; i < 3; ++i) {
        dl->AddLine(ImVec2(x0, ys[i]), ImVec2(x1, ys[i]), col, lw);
        dl->AddCircleFilled(ImVec2(kx[i], ys[i]), r * 0.22f, col, 12);
      }
      break;
    }
    case 1: {
      dl->AddRect(ImVec2(center.x - r, center.y - r * 0.72f),
                  ImVec2(center.x + r, center.y + r * 0.48f), col, 2.0f * scale, 0, lw);
      dl->AddLine(ImVec2(center.x, center.y + r * 0.48f),
                  ImVec2(center.x, center.y + r * 0.85f), col, lw);
      dl->AddLine(ImVec2(center.x - r * 0.48f, center.y + r * 0.85f),
                  ImVec2(center.x + r * 0.48f, center.y + r * 0.85f), col, lw);
      break;
    }
    case 2: {
      dl->AddRect(ImVec2(center.x - r, center.y - r * 0.75f),
                  ImVec2(center.x + r, center.y + r * 0.75f), col, 2.0f * scale, 0, lw);
      dl->AddCircleFilled(ImVec2(center.x - r * 0.40f, center.y - r * 0.25f), r * 0.16f, col, 10);
      dl->AddLine(ImVec2(center.x - r * 0.78f, center.y + r * 0.55f),
                  ImVec2(center.x - r * 0.10f, center.y - r * 0.05f), col, lw);
      dl->AddLine(ImVec2(center.x - r * 0.10f, center.y - r * 0.05f),
                  ImVec2(center.x + r * 0.22f, center.y + r * 0.30f), col, lw);
      dl->AddLine(ImVec2(center.x + r * 0.22f, center.y + r * 0.30f),
                  ImVec2(center.x + r * 0.52f, center.y - r * 0.18f), col, lw);
      dl->AddLine(ImVec2(center.x + r * 0.52f, center.y - r * 0.18f),
                  ImVec2(center.x + r * 0.82f, center.y + r * 0.55f), col, lw);
      break;
    }
    case 3: {
      const float s = r * 0.92f;
      const float m = r * 0.26f;
      const std::array<ImVec2, 8> pts = {
          ImVec2(center.x, center.y - s),
          ImVec2(center.x + m, center.y - m),
          ImVec2(center.x + s, center.y),
          ImVec2(center.x + m, center.y + m),
          ImVec2(center.x, center.y + s),
          ImVec2(center.x - m, center.y + m),
          ImVec2(center.x - s, center.y),
          ImVec2(center.x - m, center.y - m),
      };
      dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), col, ImDrawFlags_Closed, lw);
      break;
    }
    case 4: {
      const std::array<ImVec2, 6> spk = {
          ImVec2(center.x - r * 0.85f, center.y - r * 0.30f),
          ImVec2(center.x - r * 0.42f, center.y - r * 0.30f),
          ImVec2(center.x + r * 0.05f, center.y - r * 0.72f),
          ImVec2(center.x + r * 0.05f, center.y + r * 0.72f),
          ImVec2(center.x - r * 0.42f, center.y + r * 0.30f),
          ImVec2(center.x - r * 0.85f, center.y + r * 0.30f),
      };
      dl->AddPolyline(spk.data(), static_cast<int>(spk.size()), col, ImDrawFlags_Closed, lw);
      dl->PathArcTo(ImVec2(center.x + r * 0.15f, center.y), r * 0.48f, -0.78f, 0.78f, 10);
      dl->PathStroke(col, ImDrawFlags_None, lw);
      dl->PathArcTo(ImVec2(center.x + r * 0.15f, center.y), r * 0.82f, -0.78f, 0.78f, 12);
      dl->PathStroke(col, ImDrawFlags_None, lw);
      break;
    }
    case 5: {
      const std::array<ImVec2, 6> fld = {
          ImVec2(center.x - r * 0.90f, center.y - r * 0.65f),
          ImVec2(center.x - r * 0.25f, center.y - r * 0.65f),
          ImVec2(center.x - r * 0.05f, center.y - r * 0.40f),
          ImVec2(center.x + r * 0.90f, center.y - r * 0.40f),
          ImVec2(center.x + r * 0.90f, center.y + r * 0.70f),
          ImVec2(center.x - r * 0.90f, center.y + r * 0.70f),
      };
      dl->AddPolyline(fld.data(), static_cast<int>(fld.size()), col, ImDrawFlags_Closed, lw);
      break;
    }
    case 6: {
      dl->AddLine(ImVec2(center.x, center.y - r * 0.78f),
                  ImVec2(center.x, center.y + r * 0.36f), col, lw);
      dl->AddLine(ImVec2(center.x - r * 0.42f, center.y - r * 0.04f),
                  ImVec2(center.x, center.y + r * 0.38f), col, lw);
      dl->AddLine(ImVec2(center.x + r * 0.42f, center.y - r * 0.04f),
                  ImVec2(center.x, center.y + r * 0.38f), col, lw);
      dl->AddLine(ImVec2(center.x - r * 0.75f, center.y + r * 0.75f),
                  ImVec2(center.x + r * 0.75f, center.y + r * 0.75f), col, lw);
      break;
    }
    default: {
      const std::array<ImVec2, 5> sh = {
          ImVec2(center.x, center.y - r * 0.85f),
          ImVec2(center.x + r * 0.72f, center.y - r * 0.48f),
          ImVec2(center.x + r * 0.56f, center.y + r * 0.35f),
          ImVec2(center.x, center.y + r * 0.88f),
          ImVec2(center.x - r * 0.72f, center.y - r * 0.48f),
      };
      dl->AddPolyline(sh.data(), static_cast<int>(sh.size()), col, ImDrawFlags_Closed, lw);
      dl->AddLine(ImVec2(center.x - r * 0.28f, center.y + r * 0.04f),
                  ImVec2(center.x - r * 0.06f, center.y + r * 0.28f), col, lw);
      dl->AddLine(ImVec2(center.x - r * 0.06f, center.y + r * 0.28f),
                  ImVec2(center.x + r * 0.34f, center.y - r * 0.22f), col, lw);
      break;
    }
  }
}

bool DrawPillButton(const char* id, const char* label, const ImVec2& size, bool primary,
                    bool focused, ImFont* font, float font_px, float rounding,
                    bool play_icon = false) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  const bool clicked = ImGui::InvisibleButton(id, size);
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();

  ImU32 bg = primary ? (active ? kAccentFill : ((hovered || focused) ? kAccentHover : kAccentFill))
                     : (active ? IM_COL32(42, 62, 92, 245)
                               : ((hovered || focused) ? IM_COL32(34, 52, 78, 240) : kGlassCard));
  ImU32 border = focused ? kBorderFocus
                         : (primary ? IM_COL32(255, 255, 255, hovered ? 255 : 185)
                                    : (hovered ? kBorderAccent : kBorderSoft));
  ImU32 txt_col = primary ? kOnAccent : kTextPrimary;

  const ImVec2 pmax(pos.x + size.x, pos.y + size.y);
  dl->AddRectFilled(pos, pmax, bg, rounding);
  dl->AddRect(pos, pmax, border, rounding, 0, focused ? 2.2f : (primary && hovered ? 2.0f : 1.2f));

  const ImVec2 tsz =
      font ? font->CalcTextSizeA(font_px, FLT_MAX, 0.0f, label) : ImGui::CalcTextSize(label);
  const float icon_w = play_icon ? (font_px * 0.95f) : 0.0f;
  const float total_w = icon_w + tsz.x;
  const float start_x = pos.x + (size.x - total_w) * 0.5f;
  if (play_icon) {
    const float r = font_px * 0.34f;
    const float cy = pos.y + size.y * 0.5f;
    const float cx = start_x + r * 0.7f;
    dl->AddTriangleFilled(ImVec2(cx - r * 0.55f, cy - r), ImVec2(cx - r * 0.55f, cy + r),
                          ImVec2(cx + r * 1.05f, cy), txt_col);
  }
  const ImVec2 tpos(start_x + icon_w, pos.y + (size.y - tsz.y) * 0.5f);
  if (font) {
    dl->AddText(font, font_px, tpos, txt_col, label);
  } else {
    dl->AddText(tpos, txt_col, label);
  }
  return clicked;
}

bool DrawStepperRow(const char* id, const char* label, const char* value, const char* hint,
                    float width, float scale, ImFont* bold, ImFont* regular, int& out_delta,
                    bool focused = false, bool* out_hovered = nullptr) {
  out_delta = 0;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float h = (hint && *hint) ? (56.0f * scale) : (44.0f * scale);
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  const ImVec2 pmax(pos.x + width, pos.y + h);

  ImGui::PushID(id);
  const bool row_clicked = ImGui::InvisibleButton("##row", ImVec2(width, h));
  const bool hovered = ImGui::IsItemHovered();
  if (out_hovered) {
    *out_hovered = hovered;
  }

  dl->AddRectFilled(pos, pmax, (hovered || focused) ? kGlassCardActive : kGlassCard,
                    10.0f * scale);
  dl->AddRect(pos, pmax, focused ? kBorderFocus : (hovered ? kBorderAccent : kBorderSoft),
              10.0f * scale, 0, focused ? 1.8f : (hovered ? 1.4f : 1.0f));

  const float label_px = 15.0f * scale;
  const float hint_px = 12.0f * scale;
  const float pad_x = 16.0f * scale;
  const float text_y =
      (hint && *hint) ? (pos.y + 9.0f * scale) : (pos.y + (h - label_px) * 0.5f);
  if (bold) {
    dl->AddText(bold, label_px, ImVec2(pos.x + pad_x, text_y), kTextPrimary, label);
  }
  if (hint && *hint && regular) {
    dl->AddText(regular, hint_px, ImVec2(pos.x + pad_x, text_y + 20.0f * scale), kTextDim, hint);
  }

  const std::string val_str = std::format("<  {}  >", value ? value : "");
  const ImVec2 vsz = bold ? bold->CalcTextSizeA(14.5f * scale, FLT_MAX, 0.0f, val_str.c_str())
                          : ImGui::CalcTextSize(val_str.c_str());
  const float vx = pmax.x - pad_x - vsz.x;
  const float vy = pos.y + (h - vsz.y) * 0.5f;
  if (bold) {
    dl->AddText(bold, 14.5f * scale, ImVec2(vx, vy),
                (hovered || focused) ? kAccentHover : kAccentFill, val_str.c_str());
  }

  if (row_clicked) {
    const float mx = ImGui::GetIO().MousePos.x;
    if (mx >= vx && mx < vx + vsz.x * 0.38f) {
      out_delta = -1;
    } else {
      out_delta = 1;
    }
  } else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
    out_delta = -1;
  }

  ImGui::PopID();
  ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
  return out_delta != 0;
}

bool DrawSwitchRow(const char* id, const char* label, bool value, const char* hint, float width,
                   float scale, ImFont* bold, ImFont* regular, bool es, bool focused = false,
                   bool* out_hovered = nullptr) {
  int delta = 0;
  const char* vtext = value ? (es ? "Activado" : "On") : (es ? "Desactivado" : "Off");
  return DrawStepperRow(id, label, vtext, hint, width, scale, bold, regular, delta, focused,
                        out_hovered);
}

void DrawKeyCap(ImDrawList* dl, ImVec2 pos, float h, const char* label, ImFont* mono, float px,
                float scale, float* out_w = nullptr) {
  const ImVec2 tsz =
      mono ? mono->CalcTextSizeA(px, FLT_MAX, 0.0f, label) : ImGui::CalcTextSize(label);
  const float w = std::max(h, tsz.x + 12.0f * scale);
  dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), IM_COL32(20, 30, 48, 220), 5.0f * scale);
  dl->AddRect(pos, ImVec2(pos.x + w, pos.y + h), kTagBorder, 5.0f * scale, 0, 1.0f);
  const ImVec2 tp(pos.x + (w - tsz.x) * 0.5f, pos.y + (h - tsz.y) * 0.5f);
  if (mono) {
    dl->AddText(mono, px, tp, kTextPrimary, label);
  } else {
    dl->AddText(tp, kTextPrimary, label);
  }
  if (out_w) *out_w = w;
}

}

void LauncherHubDialog::Bind(rex::ui::IUISystem* ui, rex::apu::IAudioSystem* audio,
                             rex::hid::IInputSystem* input, HubCallbacks callbacks) {
  ui_ = ui;
  audio_ = audio;
  input_ = input;
  cb_ = std::move(callbacks);
  action_ = HubAction::kStillOpen;
  active_tab_ = 0;
  home_focus_ = 0;
  onboarding_focus_ = 0;
  selected_device_ = 0;
  controls_pane_ = 0;
  controls_row_ = 0;
  mods_row_ = 0;
  settings_section_ = 2;
  settings_pane_ = 1;
  settings_row_ = 0;
  scroll_focus_into_view_ = false;
  cache_cleared_feedback_ = false;
  prev_pad_buttons_ = 0;
  prev_lt_down_ = false;
  prev_rt_down_ = false;
  for (double& t : pad_next_repeat_s_) t = 0.0;
  RefreshDevices();
  updater_.StartBackgroundCheck();
}

void LauncherHubDialog::ReleasePreviewMic() {
  preview_mic_.reset();
  preview_mic_device_.clear();
  preview_mic_error_.clear();
  mic_level_smooth_ = 0.0f;
  mic_level_dbfs_ = -90.0f;
}

void LauncherHubDialog::Clear() {
  rumble_.Stop(input_);
  ReleasePreviewMic();
  ui_ = nullptr;
  audio_ = nullptr;
  input_ = nullptr;
  cb_ = {};
}

void LauncherHubDialog::RefreshDevices() {
  applehead::pad::RequestInfoRefresh();
  kinect_count_ = applehead::nui::ProbePhysicalKinectCount();
  kinect_v2_count_ = applehead::nui::ProbePhysicalKinectV2Count();
  webcam_devices_ = applehead::nui::webcam::ListCameras();
  webcam_count_ = static_cast<int>(webcam_devices_.size());
  rec_devices_.clear();
  if (audio_) {
    rec_devices_ = audio_->ListRecordingDevices();
  }
  if (cb_.list_audio_output_devices) {
    playback_devices_ = cb_.list_audio_output_devices();
  }
  std::filesystem::path data_dir;
  if (cb_.get_data_dir) {
    data_dir = cb_.get_data_dir();
  } else if (cb_.get_exe_dir) {
    data_dir = cb_.get_exe_dir();
  }
  const std::filesystem::path exe_dir =
      cb_.get_exe_dir ? cb_.get_exe_dir() : data_dir;
  if (!data_dir.empty()) {
    mods_ = mods::ScanMods(data_dir);
    applehead::prereqs::ConfigurePaths(data_dir, exe_dir);
  }
  applehead::prereqs::RefreshAll(true);
  last_hw_poll_ = std::chrono::steady_clock::now();
}

LauncherHubDialog::NavInput LauncherHubDialog::PollNavInput() {
  NavInput nav{};
  if (!ui_ || ui_->IsSettingsMenuOpen() || ui_->IsAnyOverlayVisible()) {
    return nav;
  }

  rex::hid::PadState pad{};
  rex::u16 pad_pressed = 0;
  bool lt_edge = false;
  bool rt_edge = false;
  if (applehead::pad::PollMergedPadForUI(input_, pad, &active_pad_slot_)) {
    pad_pressed = static_cast<rex::u16>(pad.buttons & ~prev_pad_buttons_);
    prev_pad_buttons_ = pad.buttons;
    const bool lt = (pad.left_trigger > 140);
    const bool rt = (pad.right_trigger > 140);
    lt_edge = lt && !prev_lt_down_;
    rt_edge = rt && !prev_rt_down_;
    prev_lt_down_ = lt;
    prev_rt_down_ = rt;
  } else {
    prev_pad_buttons_ = 0;
    prev_lt_down_ = false;
    prev_rt_down_ = false;
  }

  const auto fam = applehead::nui::GetControllerGlyphFamily();
  const bool is_nintendo = (fam == applehead::nui::ControllerGlyphFamily::kNintendo);
  const bool swap_ab =
      is_nintendo && cb_.get_nintendo_swap_ab && cb_.get_nintendo_swap_ab();
  const float lx = static_cast<float>(pad.thumb_lx) / 32767.0f;
  const float ly = static_cast<float>(pad.thumb_ly) / 32767.0f;
  const float rx = static_cast<float>(pad.thumb_rx) / 32767.0f;
  const float ry = static_cast<float>(pad.thumb_ry) / 32767.0f;
  applehead::nui::UpdateGamepadSnapshot(lx, ly, rx, ry, pad.left_trigger, pad.right_trigger,
                                        pad.buttons, is_nintendo);

  const double now_s = ImGui::GetTime();
  rumble_.Tick(input_, now_s);
  auto sample_pad_dir = [&](int slot, bool held) -> bool {
    if (!held) {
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

  const float nav_thresh = std::max(0.45f, applehead::nui::GetStickDeadzone() + 0.18f);
  const bool pad_u =
      sample_pad_dir(0, (pad.buttons & rex::hid::kPadDPadUp) != 0 || ly > nav_thresh);
  const bool pad_d =
      sample_pad_dir(1, (pad.buttons & rex::hid::kPadDPadDown) != 0 || ly < -nav_thresh);
  const bool pad_l =
      sample_pad_dir(2, (pad.buttons & rex::hid::kPadDPadLeft) != 0 || lx < -nav_thresh);
  const bool pad_r =
      sample_pad_dir(3, (pad.buttons & rex::hid::kPadDPadRight) != 0 || lx > nav_thresh);

  const rex::u16 confirm_mask = swap_ab ? rex::hid::kPadB : rex::hid::kPadA;
  const rex::u16 back_mask = swap_ab ? rex::hid::kPadA : rex::hid::kPadB;

  nav.up = ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) ||
           ImGui::IsKeyPressed(ImGuiKey_W, true) || pad_u;
  nav.down = ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) ||
             ImGui::IsKeyPressed(ImGuiKey_S, true) || pad_d;
  nav.left = ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true) ||
             ImGui::IsKeyPressed(ImGuiKey_A, true) || pad_l;
  nav.right = ImGui::IsKeyPressed(ImGuiKey_RightArrow, true) ||
              ImGui::IsKeyPressed(ImGuiKey_D, true) || pad_r;
  nav.confirm = ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
                ImGui::IsKeyPressed(ImGuiKey_Space, false) ||
                ((pad_pressed & confirm_mask) != 0);
  nav.back = ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
             ImGui::IsKeyPressed(ImGuiKey_Backspace, false) ||
             ((pad_pressed & back_mask) != 0);
  nav.reset = ImGui::IsKeyPressed(ImGuiKey_F, false) || ((pad_pressed & rex::hid::kPadX) != 0);
  nav.tab_prev =
      ImGui::IsKeyPressed(ImGuiKey_Q, false) || ((pad_pressed & rex::hid::kPadLeftShoulder) != 0);
  nav.tab_next =
      ImGui::IsKeyPressed(ImGuiKey_E, false) || ((pad_pressed & rex::hid::kPadRightShoulder) != 0);
  nav.sec_prev = ImGui::IsKeyPressed(ImGuiKey_Z, false) || lt_edge;
  nav.sec_next = ImGui::IsKeyPressed(ImGuiKey_C, false) || rt_edge;

  const bool vib_on = cb_.get_vibration ? cb_.get_vibration() : true;
  if (vib_on) {
    if ((pad_pressed & confirm_mask) != 0) {
      rumble_.Trigger(input_, active_pad_slot_, 0x2000, 0x4400, now_s, 0.055);
    } else if ((pad_pressed & back_mask) != 0) {
      rumble_.Trigger(input_, active_pad_slot_, 0x2600, 0x1000, now_s, 0.048);
    } else if (pad_u || pad_d || pad_l || pad_r ||
               (pad_pressed & (rex::hid::kPadLeftShoulder | rex::hid::kPadRightShoulder)) != 0 ||
               lt_edge || rt_edge) {
      rumble_.Trigger(input_, active_pad_slot_, 0x0000, 0x2200, now_s, 0.028);
    }
  }
  return nav;
}

void LauncherHubDialog::EnsureMicPreviewState(bool want_open) {
  if (!want_open || !audio_) {
    if (preview_mic_) {
      ReleasePreviewMic();
    }
    return;
  }
  const auto& as = audio_->GetSettings();
  const std::string dev = as.usb_microphone_1.Get();
  const bool raw = as.usb_microphone_raw.Get();
  if (dev.empty() || dev == "none") {
    ReleasePreviewMic();
    return;
  }
  if (preview_mic_ && preview_mic_device_ == dev && preview_mic_raw_ == raw) {
    return;
  }
  ReleasePreviewMic();
  preview_mic_device_ = dev;
  preview_mic_raw_ = raw;
  auto opened = audio_->OpenRecording({
      .device = dev,
      .rate = 48000,
      .raw = raw,
      .on_recorded = {},
  });
  if (opened) {
    preview_mic_ = std::move(*opened);
    preview_mic_error_.clear();
  } else {
    preview_mic_error_ = opened.error().GetDescription();
  }
}

void LauncherHubDialog::PollMicPreviewLevel() {
  if (!preview_mic_ || !audio_) {
    mic_level_smooth_ *= 0.85f;
    if (mic_level_smooth_ < 0.005f) {
      mic_level_smooth_ = 0.0f;
      mic_level_dbfs_ = -90.0f;
    }
    return;
  }
  const rex::u32 avail = preview_mic_->GetAvailableFrames();
  if (avail == 0) {
    mic_level_smooth_ *= 0.90f;
    return;
  }
  const rex::u32 ch = std::max<rex::u32>(1u, preview_mic_->GetChannels());
  const rex::u32 to_read = std::min<rex::u32>(avail, 2048u);
  std::vector<rex::i16> buf(static_cast<size_t>(to_read) * ch);
  const rex::u32 got = preview_mic_->Read(buf);
  if (got == 0) {
    return;
  }
  const auto& as = audio_->GetSettings();
  const float gain = static_cast<float>(std::pow(10.0, as.usb_microphone_1_gain.Get() / 20.0));
  const rex::u32 only = static_cast<rex::u32>(
      std::clamp<rex::i32>(as.usb_microphone_1_channel.Get(), 0, static_cast<rex::i32>(ch)));
  float peak = 0.0f;
  for (rex::u32 i = 0; i < got; ++i) {
    const rex::i16* frame = &buf[static_cast<size_t>(i) * ch];
    float s = 0.0f;
    if (only != 0u) {
      s = static_cast<float>(frame[only - 1u]);
    } else {
      for (rex::u32 c = 0; c < ch; ++c) {
        s += static_cast<float>(frame[c]);
      }
      s /= static_cast<float>(ch);
    }
    const float v = std::min(1.0f, std::fabs(s * gain) / 32768.0f);
    if (v > peak) {
      peak = v;
    }
  }
  const float dbfs = 20.0f * std::log10(std::max(peak, 0.00003f));
  mic_level_dbfs_ = dbfs;
  const float norm = std::clamp((dbfs + 60.0f) / 60.0f, 0.0f, 1.0f);
  mic_level_smooth_ = std::max(norm, mic_level_smooth_ * 0.82f);
}

void LauncherHubDialog::TriggerNameEdit(bool es) {
  if (!ui_ || !cb_.get_player_name || !cb_.set_player_name) {
    return;
  }
  ui_->ShowPrompt(
      {
          .title = es ? "Nombre del jugador" : "Player Name",
          .body = es ? "Se mostrará en el Menú Principal (hasta 15 caracteres ASCII). "
                       "Tus partidas guardadas en user/ quedan intactas."
                     : "Shown on the Main Menu (up to 15 ASCII chars). Your save files stay safe.",
          .buttons = {es ? "Guardar" : "Save", es ? "Cancelar" : "Cancel"},
          .text_input = true,
          .default_text = cb_.get_player_name(),
          .max_length = 15,
      },
      [this](const rex::ui::PromptResult& res) {
        if (!res.canceled && res.button == 0 && cb_.set_player_name) {
          cb_.set_player_name(res.text);
          if (cb_.save_settings) {
            cb_.save_settings();
          }
        }
      });
}

bool LauncherHubDialog::Draw(ImGuiIO& io) {
  if (!ui_ || action_ != HubAction::kStillOpen) {
    ReleasePreviewMic();
    return false;
  }
  if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f) {
    return true;
  }

  const bool es = cb_.is_spanish ? cb_.is_spanish() : true;
  const auto now = std::chrono::steady_clock::now();
  if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last_hw_poll_).count() >= 4000) {
    kinect_count_ = applehead::nui::ProbePhysicalKinectCount();
    kinect_v2_count_ = applehead::nui::ProbePhysicalKinectV2Count();
    webcam_devices_ = applehead::nui::webcam::ListCameras();
    webcam_count_ = static_cast<int>(webcam_devices_.size());
    if (audio_) {
      rec_devices_ = audio_->ListRecordingDevices();
    }
    if (cb_.list_audio_output_devices) {
      playback_devices_ = cb_.list_audio_output_devices();
    }
    applehead::prereqs::RefreshAll(es);
    last_hw_poll_ = now;
  }

  const bool has_game = cb_.has_valid_game_root ? cb_.has_valid_game_root() : true;

  const bool want_mic_preview = has_game && !ui_->IsSettingsMenuOpen() &&
                                (active_tab_ == 0 || (active_tab_ == 1 && selected_device_ == 5));
  EnsureMicPreviewState(want_mic_preview);
  PollMicPreviewLevel();

  const NavInput nav = PollNavInput();
  if (has_game) {
    if (nav.tab_prev) {
      active_tab_ = (active_tab_ + 3) % 4;
      scroll_focus_into_view_ = true;
    } else if (nav.tab_next) {
      active_tab_ = (active_tab_ + 1) % 4;
      scroll_focus_into_view_ = true;
    }
  }

  const float w = io.DisplaySize.x;
  const float h = io.DisplaySize.y;
  const float scale = std::clamp(h / 720.0f, 0.80f, 1.85f);

  ImFont* title_font = ui_->GetDialogFont(rex::ui::DialogFont::kTitle);
  ImFont* bold_font = ui_->GetDialogFont(rex::ui::DialogFont::kBold);
  ImFont* semi_font = ui_->GetDialogFont(rex::ui::DialogFont::kSemiBold);
  ImFont* reg_font = ui_->GetDialogFont(rex::ui::DialogFont::kRegular);
  ImFont* mono_font = ui_->GetDialogFont(rex::ui::DialogFont::kMono);

  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 6.0f * scale);
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 4.0f * scale);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.03f, 0.05f, 0.08f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.06f, 0.09f, 0.14f, 0.35f));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.75f, 0.88f, 1.00f, 0.32f));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.80f, 0.91f, 1.00f, 0.55f));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(0.85f, 0.94f, 1.00f, 0.78f));

  constexpr ImGuiWindowFlags kRootFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

  if (ImGui::Begin("##AppleheadLauncherHub", nullptr, kRootFlags)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(w, h), kBgTop, IM_COL32(12, 22, 38, 255),
                                kBgBottom, IM_COL32(7, 11, 18, 255));
    dl->AddCircleFilled(ImVec2(w * 0.78f, h * 0.28f), h * 0.52f, IM_COL32(150, 205, 255, 16), 48);
    dl->AddCircleFilled(ImVec2(w * 0.78f, h * 0.28f), h * 0.28f, IM_COL32(205, 232, 255, 18), 40);
    dl->AddLine(ImVec2(w * 0.42f, -40.0f), ImVec2(w * 1.05f, h + 40.0f),
                IM_COL32(205, 231, 255, 14), 90.0f * scale);
    dl->AddLine(ImVec2(w * 1.02f, -40.0f), ImVec2(w * 0.36f, h + 40.0f),
                IM_COL32(180, 220, 255, 12), 70.0f * scale);

    dl->AddLine(ImVec2(40.0f * scale, h - 54.0f * scale),
                ImVec2(w - 40.0f * scale, h - 54.0f * scale), IM_COL32(205, 231, 255, 32), 1.0f);

    if (!has_game) {
      DrawOnboarding(w, h, scale, es, title_font, bold_font, semi_font, reg_font, nav);
    } else {
      DrawTopBar(w, scale, es, bold_font, semi_font, mono_font);

      switch (active_tab_) {
        case 0:
          DrawHomeTab(w, h, scale, es, title_font, bold_font, semi_font, reg_font, mono_font, nav);
          break;
        case 1:
          DrawControlsTab(w, h, scale, es, title_font, bold_font, semi_font, reg_font, mono_font,
                          nav);
          break;
        case 2:
          DrawModsTab(w, h, scale, es, title_font, bold_font, semi_font, reg_font, mono_font, nav);
          break;
        case 3:
        default:
          DrawSettingsTab(w, h, scale, es, title_font, bold_font, semi_font, reg_font, mono_font,
                          nav);
          break;
      }

      DrawFooterBar(w, h, scale, es, semi_font, mono_font);
    }
    ImGui::SetCursorScreenPos(ImVec2(0.0f, 0.0f));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
  }
  ImGui::End();

  ImGui::PopStyleColor(5);
  ImGui::PopStyleVar(5);
  return action_ == HubAction::kStillOpen;
}

void LauncherHubDialog::DrawTopBar(float w, float scale, bool es, ImFont* bold, ImFont* semibold,
                                   ImFont* mono) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float top_y = 22.0f * scale;
  const float left_x = 44.0f * scale;
  const float pill_h = 40.0f * scale;

  const auto fam = applehead::nui::GetControllerGlyphFamily();
  const char* prev_key = (fam == applehead::nui::ControllerGlyphFamily::kPlayStation)
                             ? "L1"
                             : ((fam != applehead::nui::ControllerGlyphFamily::kKeyboard) ? "LB" : "Q");
  const char* next_key = (fam == applehead::nui::ControllerGlyphFamily::kPlayStation)
                             ? "R1"
                             : ((fam != applehead::nui::ControllerGlyphFamily::kKeyboard) ? "RB" : "E");

  const std::array<const char*, 4> tabs = {
      es ? "Inicio" : "Home",
      es ? "Controles" : "Controls",
      "Mods",
      es ? "Ajustes" : "Settings",
  };

  float cur_x = left_x + 44.0f * scale;
  std::array<float, 4> tab_w{};
  for (size_t i = 0; i < tabs.size(); ++i) {
    const ImVec2 tsz = semibold ? semibold->CalcTextSizeA(14.5f * scale, FLT_MAX, 0.0f, tabs[i])
                                : ImGui::CalcTextSize(tabs[i]);
    tab_w[i] = tsz.x + 30.0f * scale;
    cur_x += tab_w[i] + 4.0f * scale;
  }
  const float nav_total_w = (cur_x - left_x) + 42.0f * scale;

  dl->AddRectFilled(ImVec2(left_x, top_y), ImVec2(left_x + nav_total_w, top_y + pill_h),
                    IM_COL32(14, 21, 34, 224), pill_h * 0.5f);
  dl->AddRect(ImVec2(left_x, top_y), ImVec2(left_x + nav_total_w, top_y + pill_h), kBorderSoft,
              pill_h * 0.5f, 0, 1.2f);

  const float cap_h = 22.0f * scale;
  float cap_w = 24.0f * scale;
  DrawKeyCap(dl, ImVec2(left_x + 12.0f * scale, top_y + 9.0f * scale), cap_h, prev_key, mono,
             11.5f * scale, scale, &cap_w);

  float tx = left_x + 18.0f * scale + cap_w;
  for (int i = 0; i < 4; ++i) {
    const bool selected = (active_tab_ == i);
    ImGui::SetCursorScreenPos(ImVec2(tx, top_y + 4.0f * scale));
    const std::string bid = std::format("##navtab_{}", i);
    const bool clicked =
        ImGui::InvisibleButton(bid.c_str(), ImVec2(tab_w[i], pill_h - 8.0f * scale));
    const bool hovered = ImGui::IsItemHovered();
    if (clicked) {
      active_tab_ = i;
      scroll_focus_into_view_ = true;
    }
    if (selected) {
      dl->AddRectFilled(ImVec2(tx, top_y + 4.0f * scale),
                        ImVec2(tx + tab_w[i], top_y + pill_h - 4.0f * scale), kTextPrimary,
                        (pill_h - 8.0f * scale) * 0.5f);
    } else if (hovered) {
      dl->AddRectFilled(ImVec2(tx, top_y + 4.0f * scale),
                        ImVec2(tx + tab_w[i], top_y + pill_h - 4.0f * scale),
                        IM_COL32(205, 231, 255, 28), (pill_h - 8.0f * scale) * 0.5f);
    }
    const ImVec2 tsz = semibold ? semibold->CalcTextSizeA(14.5f * scale, FLT_MAX, 0.0f, tabs[i])
                                : ImGui::CalcTextSize(tabs[i]);
    if (semibold) {
      dl->AddText(semibold, 14.5f * scale,
                  ImVec2(tx + (tab_w[i] - tsz.x) * 0.5f, top_y + (pill_h - tsz.y) * 0.5f),
                  selected ? kOnAccent : (hovered ? kTextPrimary : kTextMuted), tabs[i]);
    }
    tx += tab_w[i] + 4.0f * scale;
  }

  const float ex = left_x + nav_total_w - 36.0f * scale;
  DrawKeyCap(dl, ImVec2(ex, top_y + 9.0f * scale), cap_h, next_key, mono, 11.5f * scale, scale);

  const std::string player_name = cb_.get_player_name ? cb_.get_player_name() : "User";
  const std::string profile_txt = player_name.empty() ? "User" : player_name;
  const ImVec2 prof_sz = bold ? bold->CalcTextSizeA(14.0f * scale, FLT_MAX, 0.0f, profile_txt.c_str())
                              : ImGui::CalcTextSize(profile_txt.c_str());
  const float prof_w = prof_sz.x + 48.0f * scale;
  const float prof_x = w - 44.0f * scale - prof_w;

  ImGui::SetCursorScreenPos(ImVec2(prof_x, top_y));
  const bool prof_click = ImGui::InvisibleButton("##profile_chip", ImVec2(prof_w, pill_h));
  const bool prof_hov = ImGui::IsItemHovered();
  dl->AddRectFilled(ImVec2(prof_x, top_y), ImVec2(prof_x + prof_w, top_y + pill_h),
                    prof_hov ? kGlassCardActive : kGlassCard, pill_h * 0.5f);
  dl->AddRect(ImVec2(prof_x, top_y), ImVec2(prof_x + prof_w, top_y + pill_h),
              prof_hov ? kBorderAccent : kBorderSoft, pill_h * 0.5f);

  const float av_r = 12.0f * scale;
  const ImVec2 av_c(prof_x + 20.0f * scale, top_y + pill_h * 0.5f);
  dl->AddCircleFilled(av_c, av_r, kAccentFill, 20);
  const char initial[2] = {
      static_cast<char>(std::toupper(static_cast<unsigned char>(profile_txt[0]))), 0};
  if (bold) {
    const ImVec2 isz = bold->CalcTextSizeA(13.0f * scale, FLT_MAX, 0.0f, initial);
    dl->AddText(bold, 13.0f * scale, ImVec2(av_c.x - isz.x * 0.5f, av_c.y - isz.y * 0.5f),
                kOnAccent, initial);
    dl->AddText(bold, 14.0f * scale,
                ImVec2(prof_x + 38.0f * scale, top_y + (pill_h - prof_sz.y) * 0.5f), kTextPrimary,
                profile_txt.c_str());
  }
  if (prof_click) {
    TriggerNameEdit(es);
  }

  const bool force_virt = cb_.get_force_virtual_kinect && cb_.get_force_virtual_kinect();
  const std::string sensor_mode =
      cb_.get_sensor_mode ? cb_.get_sensor_mode() : (force_virt ? "virtual" : "kinect_v1");
  const bool v1_active = (sensor_mode == "kinect_v1" && kinect_count_ > 0);
  const bool v2_active = (sensor_mode == "kinect_v2" && kinect_v2_count_ > 0);
  const bool legacy_active = applehead::nui::webcam::IsLegacySensorBridgeActive();
  const bool wc_active =
      (sensor_mode == "webcam" && (webcam_count_ > 0 || legacy_active));
  const bool real_active = v1_active || v2_active || wc_active;
  std::string dev_txt;
  if (v2_active) {
    dev_txt = es ? "Kinect v2 conectado" : "Kinect v2 Connected";
  } else if (v1_active) {
    dev_txt = es ? "Kinect v1 conectado" : "Kinect v1 Connected";
  } else if (wc_active) {
    dev_txt = legacy_active ? "Legacy Sensor activo"
                            : (applehead::nui::webcam::IsAiModelReady()
                                   ? (es ? "Webcam IA lista" : "Webcam AI Ready")
                                   : (es ? "Webcam lista" : "Webcam Ready"));
  } else if (fam == applehead::nui::ControllerGlyphFamily::kXbox) {
    dev_txt = es ? "Mando Xbox" : "Xbox Controller";
  } else if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
    dev_txt = es ? "Mando PlayStation" : "PlayStation Pad";
  } else if (fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
    dev_txt = es ? "Mando Nintendo" : "Nintendo Controller";
  } else if (fam == applehead::nui::ControllerGlyphFamily::kGeneric) {
    dev_txt = es ? "Mando generico" : "Generic Gamepad";
  } else {
    dev_txt = es ? "Teclado y raton" : "Keyboard & Mouse";
  }

  const ImVec2 dev_sz =
      semibold ? semibold->CalcTextSizeA(13.5f * scale, FLT_MAX, 0.0f, dev_txt.c_str())
               : ImGui::CalcTextSize(dev_txt.c_str());
  const float dev_w = dev_sz.x + 40.0f * scale;
  const float dev_x = prof_x - 10.0f * scale - dev_w;

  ImGui::SetCursorScreenPos(ImVec2(dev_x, top_y));
  const bool dev_click = ImGui::InvisibleButton("##sensor_chip", ImVec2(dev_w, pill_h));
  const bool dev_hov = ImGui::IsItemHovered();
  dl->AddRectFilled(ImVec2(dev_x, top_y), ImVec2(dev_x + dev_w, top_y + pill_h),
                    dev_hov ? kGlassCardActive : kGlassCard, pill_h * 0.5f);
  dl->AddRect(ImVec2(dev_x, top_y), ImVec2(dev_x + dev_w, top_y + pill_h),
              dev_hov ? kBorderAccent : kBorderSoft, pill_h * 0.5f);
  dl->AddCircleFilled(ImVec2(dev_x + 17.0f * scale, top_y + pill_h * 0.5f), 4.5f * scale,
                      real_active ? kStatusGreen : kStatusIce, 12);
  if (semibold) {
    dl->AddText(semibold, 13.5f * scale,
                ImVec2(dev_x + 29.0f * scale, top_y + (pill_h - dev_sz.y) * 0.5f), kTextPrimary,
                dev_txt.c_str());
  }
  if (dev_click) {
    rex::hid::PadInfo pad_info{};
    const bool has_pad = applehead::pad::FindFirstConnectedPadInfo(input_, pad_info);
    active_tab_ = 1;
    selected_device_ = v2_active ? 1 : (v1_active ? 0 : (wc_active ? 2 : (has_pad ? 4 : 3)));
  }
}

void LauncherHubDialog::DrawOnboarding(float w, float h, float scale, bool es, ImFont* title_font,
                                       ImFont* bold, ImFont* semibold, ImFont* regular,
                                       const NavInput& nav) {
  if (nav.left || nav.up) onboarding_focus_ = (onboarding_focus_ + 2) % 3;
  if (nav.right || nav.down) onboarding_focus_ = (onboarding_focus_ + 1) % 3;

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float lx = 72.0f * scale;
  float y = h * 0.14f;

  if (semibold) {
    dl->AddText(semibold, 13.0f * scale, ImVec2(lx, y), kAccentFill,
                es ? "PRIMER ARRANQUE - APPLEHEAD RE-EXPERIENCE"
                   : "FIRST LAUNCH - APPLEHEAD RE-EXPERIENCE");
  }
  y += 26.0f * scale;
  if (title_font) {
    dl->AddText(title_font, 46.0f * scale, ImVec2(lx, y), kTextPrimary,
                es ? "Bienvenido al\nescenario" : "Welcome to\nthe stage");
  }
  y += 120.0f * scale;
  if (regular) {
    dl->AddText(regular, 16.0f * scale, ImVec2(lx, y), kTextMuted,
                es ? "Antes de empezar necesitas señalar tu propia copia de Michael Jackson:\n"
                     "The Experience (Xbox 360). Solo tendrás que hacerlo una vez."
                   : "Before playing, point the launcher to your own Xbox 360 copy of\n"
                     "Michael Jackson: The Experience. You only need to do this once.");
  }
  y += 66.0f * scale;

  const float cw = std::min(680.0f * scale, w - lx * 2.0f);
  const float ch = 128.0f * scale;
  dl->AddRectFilled(ImVec2(lx, y), ImVec2(lx + cw, y + ch), kGlassCard, 12.0f * scale);
  dl->AddRect(ImVec2(lx, y), ImVec2(lx + cw, y + ch), kBorderSoft, 12.0f * scale);
  if (bold && regular) {
    dl->AddText(bold, 15.0f * scale, ImVec2(lx + 20.0f * scale, y + 18.0f * scale), kTextPrimary,
                es ? "Formatos verificados (TitleID 55530851)"
                   : "Verified formats (TitleID 55530851)");
    dl->AddText(regular, 13.5f * scale, ImVec2(lx + 20.0f * scale, y + 42.0f * scale), kTextMuted,
                es ? "Carpeta extraída con Default.xex, paquete GOD (55530851/00007000) o imagen .iso."
                   : "Extracted folder with Default.xex, GOD package (55530851/00007000), or .iso image.");
    dl->AddText(regular, 13.5f * scale, ImVec2(lx + 20.0f * scale, y + 66.0f * scale), kAccentFill,
                es ? "El launcher verifica que sea tu copia legítima de Xbox 360."
                   : "The launcher verifies the Xbox 360 TitleID and required files automatically.");
    dl->AddText(regular, 13.0f * scale, ImVec2(lx + 20.0f * scale, y + 92.0f * scale), kTextDim,
                es ? "Nota: archivos comprimidos (.zip, .rar, .7z) deben descomprimirse primero."
                   : "Note: compressed archives (.zip, .rar, .7z) must be extracted first.");
  }
  y += ch + 22.0f * scale;

  const std::string copy_err = cb_.get_game_copy_error ? cb_.get_game_copy_error() : std::string();
  if (!copy_err.empty()) {
    const float eh = 40.0f * scale;
    dl->AddRectFilled(ImVec2(lx, y), ImVec2(lx + cw, y + eh), IM_COL32(62, 18, 24, 225),
                      10.0f * scale);
    dl->AddRect(ImVec2(lx, y), ImVec2(lx + cw, y + eh), IM_COL32(255, 118, 128, 195),
                10.0f * scale);
    if (semibold) {
      dl->AddText(semibold, 13.5f * scale, ImVec2(lx + 16.0f * scale, y + 11.0f * scale),
                  IM_COL32(255, 200, 204, 255), copy_err.c_str());
    }
    y += eh + 16.0f * scale;
  }

  const std::string sensor_mode_home =
      cb_.get_sensor_mode ? cb_.get_sensor_mode() : "kinect_v1";
  std::string prereq_warn;
  if (applehead::prereqs::HasMissingRequiredForMode(sensor_mode_home, es, prereq_warn)) {
    const float bw = 540.0f * scale;
    const float bh = 36.0f * scale;
    ImGui::SetCursorScreenPos(ImVec2(lx, y));
    if (ImGui::InvisibleButton("##prereq_home_banner", ImVec2(bw, bh))) {
      active_tab_ = 3;
      settings_section_ = 7;
      settings_row_ = 0;
    }
    const bool phov = ImGui::IsItemHovered();
    dl->AddRectFilled(ImVec2(lx, y), ImVec2(lx + bw, y + bh),
                      phov ? IM_COL32(58, 46, 22, 240) : IM_COL32(45, 36, 18, 225),
                      10.0f * scale);
    dl->AddRect(ImVec2(lx, y), ImVec2(lx + bw, y + bh), kStatusWarn, 10.0f * scale);
    if (semibold) {
      const std::string ptxt =
          prereq_warn + (es ? " - Clic para instalar SDKs" : " - Click to install SDKs");
      dl->AddText(semibold, 13.0f * scale, ImVec2(lx + 14.0f * scale, y + 9.5f * scale),
                  kStatusWarn, ptxt.c_str());
    }
    y += bh + 10.0f * scale;
  }

  ImGui::SetCursorScreenPos(ImVec2(lx, y));
  const bool pick_dir_click = DrawPillButton(
      "##pick_game_btn",
      es ? "Seleccionar carpeta (Extraída / GOD)" : "Select Folder (Extracted / GOD)",
      ImVec2(290.0f * scale, 50.0f * scale), true, onboarding_focus_ == 0, bold, 15.0f * scale,
      25.0f * scale);
  ImGui::SameLine(0.0f, 12.0f * scale);
  const bool pick_file_click = DrawPillButton(
      "##pick_iso_btn",
      es ? "Seleccionar archivo (.iso / GOD)" : "Select File (.iso / GOD)",
      ImVec2(260.0f * scale, 50.0f * scale), false, onboarding_focus_ == 1, semibold,
      14.5f * scale, 25.0f * scale);
  ImGui::SameLine(0.0f, 12.0f * scale);
  const bool quit_click =
      DrawPillButton("##quit_onboard", es ? "Salir" : "Exit", ImVec2(105.0f * scale, 50.0f * scale),
                     false, onboarding_focus_ == 2, semibold, 14.5f * scale, 25.0f * scale);

  if (pick_dir_click || (nav.confirm && onboarding_focus_ == 0)) {
    if (cb_.pick_game_root && cb_.pick_game_root()) {
      RefreshDevices();
    }
  } else if (pick_file_click || (nav.confirm && onboarding_focus_ == 1)) {
    if (cb_.pick_game_file && cb_.pick_game_file()) {
      RefreshDevices();
    }
  } else if (quit_click || nav.back || (nav.confirm && onboarding_focus_ == 2)) {
    action_ = HubAction::kQuit;
  }
}

void LauncherHubDialog::DrawHomeTab(float w, float h, float scale, bool es, ImFont* title_font,
                                    ImFont* bold, ImFont* semibold, ImFont* regular, ImFont* mono,
                                    const NavInput& nav) {
  if (nav.back) {
    ReleasePreviewMic();
    action_ = HubAction::kQuit;
    return;
  }

  const bool need_relaunch = cb_.has_pending_restart && cb_.has_pending_restart();
  const int top_btn_count = need_relaunch ? 4 : 3;
  if (nav.down && home_focus_ < top_btn_count) {
    home_focus_ = top_btn_count + std::min(home_focus_, 2);
  } else if (nav.up && home_focus_ >= top_btn_count) {
    home_focus_ = std::min(home_focus_ - top_btn_count, top_btn_count - 1);
  } else if (nav.left) {
    if (home_focus_ < top_btn_count) {
      home_focus_ = (home_focus_ + top_btn_count - 1) % top_btn_count;
    } else {
      const int c = home_focus_ - top_btn_count;
      home_focus_ = top_btn_count + ((c + 2) % 3);
    }
  } else if (nav.right) {
    if (home_focus_ < top_btn_count) {
      home_focus_ = (home_focus_ + 1) % top_btn_count;
    } else {
      const int c = home_focus_ - top_btn_count;
      home_focus_ = top_btn_count + ((c + 1) % 3);
    }
  }

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float lx = 58.0f * scale;
  float y = 110.0f * scale;

  if (semibold) {
    dl->AddText(semibold, 13.0f * scale, ImVec2(lx, y), kAccentFill,
                "MICHAEL JACKSON - THE EXPERIENCE (XBOX 360)");
  }
  y += 24.0f * scale;
  if (title_font) {
    dl->AddText(title_font, 52.0f * scale, ImVec2(lx, y), kTextPrimary, "Applehead");
    dl->AddText(title_font, 46.0f * scale, ImVec2(lx, y + 54.0f * scale), kAccentFill,
                "Re-Experience");
  }
  y += 120.0f * scale;

  const std::string backend = cb_.get_gpu_backend ? cb_.get_gpu_backend() : "native";
  const char* backend_tag = (backend == "d3d12")
                                ? "DIRECT3D 12 - XENOS"
                                : ((backend == "vulkan") ? "VULKAN - XENOS"
                                                         : "NATIVEXRENDERER - VULKAN");
  const std::string meta = std::format("{}  -  {}", APPLEHEAD_VERSION_STR, backend_tag);
  if (mono) {
    dl->AddText(mono, 13.0f * scale, ImVec2(lx, y), kTextDim, meta.c_str());
  }
  y += 28.0f * scale;

  const auto up_snap = updater_.GetSnapshot();
  if (up_snap.phase == applehead::updater::UpdatePhase::kUpdateAvailable ||
      up_snap.phase == applehead::updater::UpdatePhase::kReadyToRestart) {
    const float bw = 540.0f * scale;
    const float bh = 38.0f * scale;
    const std::string sensor_mode_home =
      cb_.get_sensor_mode ? cb_.get_sensor_mode() : "kinect_v1";
  std::string prereq_warn;
  if (applehead::prereqs::HasMissingRequiredForMode(sensor_mode_home, es, prereq_warn)) {
    const float bw = 540.0f * scale;
    const float bh = 36.0f * scale;
    ImGui::SetCursorScreenPos(ImVec2(lx, y));
    if (ImGui::InvisibleButton("##prereq_home_banner", ImVec2(bw, bh))) {
      active_tab_ = 3;
      settings_section_ = 7;
      settings_row_ = 0;
    }
    const bool phov = ImGui::IsItemHovered();
    dl->AddRectFilled(ImVec2(lx, y), ImVec2(lx + bw, y + bh),
                      phov ? IM_COL32(58, 46, 22, 240) : IM_COL32(45, 36, 18, 225),
                      10.0f * scale);
    dl->AddRect(ImVec2(lx, y), ImVec2(lx + bw, y + bh), kStatusWarn, 10.0f * scale);
    if (semibold) {
      const std::string ptxt =
          prereq_warn + (es ? " - Clic para instalar SDKs" : " - Click to install SDKs");
      dl->AddText(semibold, 13.0f * scale, ImVec2(lx + 14.0f * scale, y + 9.5f * scale),
                  kStatusWarn, ptxt.c_str());
    }
    y += bh + 10.0f * scale;
  }

  ImGui::SetCursorScreenPos(ImVec2(lx, y));
    if (ImGui::InvisibleButton("##upd_home_banner", ImVec2(bw, bh))) {
      active_tab_ = 3;
      settings_section_ = 6;
      settings_row_ = 0;
    }
    const bool bhov = ImGui::IsItemHovered();
    dl->AddRectFilled(ImVec2(lx, y), ImVec2(lx + bw, y + bh),
                      bhov ? IM_COL32(28, 52, 78, 240) : IM_COL32(20, 38, 58, 228),
                      10.0f * scale);
    dl->AddRect(ImVec2(lx, y), ImVec2(lx + bw, y + bh), kBorderAccent, 10.0f * scale);
    if (semibold) {
      const std::string utxt =
          (up_snap.phase == applehead::updater::UpdatePhase::kReadyToRestart)
              ? (es ? "Actualización descargada y lista: clic aquí para reiniciar y aplicar."
                    : "Update downloaded and ready: click here to restart and apply.")
              : (es ? std::format("Nueva versión disponible ({}) - Clic para actualizar.",
                                  up_snap.latest_tag)
                    : std::format("New version available ({}) - Click to update.",
                                  up_snap.latest_tag));
      dl->AddText(semibold, 13.5f * scale, ImVec2(lx + 14.0f * scale, y + 10.0f * scale),
                  kAccentFill, utxt.c_str());
    }
    y += bh + 12.0f * scale;
  }

  if (need_relaunch) {
    const float bw = 540.0f * scale;
    const float bh = 40.0f * scale;
    dl->AddRectFilled(ImVec2(lx, y), ImVec2(lx + bw, y + bh), IM_COL32(45, 38, 20, 225),
                      10.0f * scale);
    dl->AddRect(ImVec2(lx, y), ImVec2(lx + bw, y + bh), kStatusWarn, 10.0f * scale);
    if (semibold) {
      dl->AddText(semibold, 13.5f * scale, ImVec2(lx + 14.0f * scale, y + 11.0f * scale),
                  kStatusWarn,
                  es ? "Cambiaste ajustes de inicio: pulsa 'Aplicar y relanzar'."
                     : "Startup engine setting changed: click 'Apply & Relaunch'.");
    }
    y += bh + 16.0f * scale;
  }

  const std::string sensor_mode_home =
      cb_.get_sensor_mode ? cb_.get_sensor_mode() : "kinect_v1";
  std::string prereq_warn;
  if (applehead::prereqs::HasMissingRequiredForMode(sensor_mode_home, es, prereq_warn)) {
    const float bw = 540.0f * scale;
    const float bh = 36.0f * scale;
    ImGui::SetCursorScreenPos(ImVec2(lx, y));
    if (ImGui::InvisibleButton("##prereq_home_banner", ImVec2(bw, bh))) {
      active_tab_ = 3;
      settings_section_ = 7;
      settings_row_ = 0;
    }
    const bool phov = ImGui::IsItemHovered();
    dl->AddRectFilled(ImVec2(lx, y), ImVec2(lx + bw, y + bh),
                      phov ? IM_COL32(58, 46, 22, 240) : IM_COL32(45, 36, 18, 225),
                      10.0f * scale);
    dl->AddRect(ImVec2(lx, y), ImVec2(lx + bw, y + bh), kStatusWarn, 10.0f * scale);
    if (semibold) {
      const std::string ptxt =
          prereq_warn + (es ? " - Clic para instalar SDKs" : " - Click to install SDKs");
      dl->AddText(semibold, 13.0f * scale, ImVec2(lx + 14.0f * scale, y + 9.5f * scale),
                  kStatusWarn, ptxt.c_str());
    }
    y += bh + 10.0f * scale;
  }

  ImGui::SetCursorScreenPos(ImVec2(lx, y));
  bool play_now_hit = false;
  bool relaunch_hit = false;
  bool controls_hit = false;
  bool quit_hit = false;

  if (need_relaunch) {
    relaunch_hit = DrawPillButton("##relaunch_btn", es ? "Aplicar y relanzar" : "Apply & Relaunch",
                                  ImVec2(230.0f * scale, 56.0f * scale), true, home_focus_ == 0,
                                  bold, 17.5f * scale, 28.0f * scale);
    ImGui::SameLine(0.0f, 12.0f * scale);
    play_now_hit = DrawPillButton("##play_btn_sec", es ? "Jugar ahora" : "Play Now",
                                  ImVec2(165.0f * scale, 56.0f * scale), false, home_focus_ == 1,
                                  bold, 16.0f * scale, 28.0f * scale);
    ImGui::SameLine(0.0f, 12.0f * scale);
    controls_hit = DrawPillButton("##home_controls_btn", es ? "Kinect y Micrófono" : "Kinect & Mic",
                                  ImVec2(185.0f * scale, 56.0f * scale), false, home_focus_ == 2,
                                  semibold, 15.0f * scale, 28.0f * scale);
    ImGui::SameLine(0.0f, 12.0f * scale);
    quit_hit = DrawPillButton("##home_quit_btn", es ? "Salir" : "Exit",
                              ImVec2(110.0f * scale, 56.0f * scale), false, home_focus_ == 3,
                              semibold, 15.0f * scale, 28.0f * scale);
  } else {
    play_now_hit = DrawPillButton("##play_btn", es ? "Jugar" : "Play",
                                  ImVec2(215.0f * scale, 58.0f * scale), true, home_focus_ == 0,
                                  bold, 19.0f * scale, 29.0f * scale, true);
    ImGui::SameLine(0.0f, 12.0f * scale);
    controls_hit = DrawPillButton("##home_controls_btn", es ? "Kinect y Micrófono" : "Kinect & Mic",
                                  ImVec2(185.0f * scale, 56.0f * scale), false, home_focus_ == 1,
                                  semibold, 15.0f * scale, 28.0f * scale);
    ImGui::SameLine(0.0f, 12.0f * scale);
    quit_hit = DrawPillButton("##home_quit_btn", es ? "Salir" : "Exit",
                              ImVec2(110.0f * scale, 56.0f * scale), false, home_focus_ == 2,
                              semibold, 15.0f * scale, 28.0f * scale);
  }

  if (nav.confirm) {
    if (need_relaunch) {
      if (home_focus_ == 0) relaunch_hit = true;
      else if (home_focus_ == 1) play_now_hit = true;
      else if (home_focus_ == 2) controls_hit = true;
      else if (home_focus_ == 3) quit_hit = true;
    } else {
      if (home_focus_ == 0) play_now_hit = true;
      else if (home_focus_ == 1) controls_hit = true;
      else if (home_focus_ == 2) quit_hit = true;
    }
  }

  if (relaunch_hit) {
    ReleasePreviewMic();
    if (cb_.save_settings) cb_.save_settings();
    action_ = HubAction::kRestart;
    return;
  }
  if (play_now_hit) {
    ReleasePreviewMic();
    if (cb_.save_settings) cb_.save_settings();
    action_ = HubAction::kPlay;
    return;
  }
  if (controls_hit) {
    active_tab_ = 1;
    return;
  }
  if (quit_hit) {
    ReleasePreviewMic();
    action_ = HubAction::kQuit;
    return;
  }

  const float card_h = 98.0f * scale;
  const float card_y = h - 76.0f * scale - card_h;
  const float gap = 16.0f * scale;
  const float total_w = w - lx * 2.0f;
  const float card_w = (total_w - gap * 2.0f) / 3.0f;

  const bool force_virt = cb_.get_force_virtual_kinect && cb_.get_force_virtual_kinect();
  const bool legacy_active = applehead::nui::webcam::IsLegacySensorBridgeActive();
  const bool ai_ready = applehead::nui::webcam::IsAiModelReady();
  const bool v1_active = (sensor_mode_home == "kinect_v1" && kinect_count_ > 0);
  const bool v2_active = (sensor_mode_home == "kinect_v2" && kinect_v2_count_ > 0);
  const bool wc_active = (sensor_mode_home == "webcam");
  const bool real_active = v1_active || v2_active || (wc_active && (webcam_count_ > 0 || legacy_active));
  const std::string mic_val = audio_ ? audio_->GetSettings().usb_microphone_1.Get() : "";
  const bool mic_on = !mic_val.empty() && mic_val != "none";
  const std::string mic_disp =
      !mic_on ? (es ? "Desactivado" : "Disabled")
              : (mic_val == "default"
                     ? (es ? "Predeterminado de Windows" : "Windows Default")
                     : mic_val);
  const std::string res_disp = cb_.get_resolution_label ? cb_.get_resolution_label() : "1280x720";
  const std::string pname = cb_.get_player_name ? cb_.get_player_name() : "User";

  auto draw_summary_card = [&](int idx, const char* eyebrow, const std::string& main_txt,
                               const std::string& sub_txt, ImU32 dot_col, int target_tab,
                               int target_dev, int target_sec, bool show_mic_bar) {
    const float cx = lx + static_cast<float>(idx) * (card_w + gap);
    const bool card_focused = (home_focus_ == top_btn_count + idx);
    ImGui::SetCursorScreenPos(ImVec2(cx, card_y));
    const std::string cid = std::format("##home_card_{}", idx);
    bool clicked = ImGui::InvisibleButton(cid.c_str(), ImVec2(card_w, card_h));
    const bool hov = ImGui::IsItemHovered();
    if (nav.confirm && card_focused) clicked = true;

    dl->AddRectFilled(ImVec2(cx, card_y), ImVec2(cx + card_w, card_y + card_h),
                      (hov || card_focused) ? kGlassCardActive : kGlassCard, 12.0f * scale);
    dl->AddRect(ImVec2(cx, card_y), ImVec2(cx + card_w, card_y + card_h),
                card_focused ? kBorderFocus : (hov ? kBorderAccent : kBorderSoft), 12.0f * scale, 0,
                card_focused ? 1.8f : (hov ? 1.4f : 1.0f));

    dl->AddCircleFilled(ImVec2(cx + 18.0f * scale, card_y + 22.0f * scale), 4.5f * scale, dot_col,
                        12);
    if (mono) {
      dl->AddText(mono, 11.5f * scale, ImVec2(cx + 30.0f * scale, card_y + 15.0f * scale),
                  kTextDim, eyebrow);
    }
    if (bold) {
      std::string trunc = TruncateLabel(main_txt, 28);
      dl->AddText(bold, 16.5f * scale, ImVec2(cx + 16.0f * scale, card_y + 38.0f * scale),
                  kTextPrimary, trunc.c_str());
    }
    if (show_mic_bar && mic_on) {
      const float bx = cx + 16.0f * scale;
      const float by = card_y + 70.0f * scale;
      const float bw = card_w - 32.0f * scale;
      const float bh = 7.0f * scale;
      dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + bh), IM_COL32(30, 42, 60, 255),
                        3.5f * scale);
      const float fill = bw * std::clamp(mic_level_smooth_, 0.0f, 1.0f);
      if (fill > 1.0f) {
        const ImU32 mcol = (mic_level_smooth_ > 0.85f) ? IM_COL32(245, 110, 100, 255)
                           : (mic_level_smooth_ > 0.65f) ? kStatusWarn
                                                         : kStatusGreen;
        dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + fill, by + bh), mcol, 3.5f * scale);
      }
    } else if (regular) {
      dl->AddText(regular, 13.0f * scale, ImVec2(cx + 16.0f * scale, card_y + 66.0f * scale),
                  kTextMuted, sub_txt.c_str());
    }
    if (clicked) {
      active_tab_ = target_tab;
      if (target_dev >= 0) selected_device_ = target_dev;
      if (target_sec >= 0) {
        settings_section_ = target_sec;
        settings_row_ = 0;
      }
    }
  };

  std::string sensor_main = "Virtual Kinect";
  std::string sensor_sub = es ? "Mouse / Mando / Teclado activos" : "Mouse / Pad / Keyboard active";
  int sensor_target_dev = 3;
  if (v2_active) {
    sensor_main = "Kinect v2 (Xbox One)";
    sensor_sub = es ? "SDK v2.0 + 25->20 art. listas" : "SDK v2.0 + 25->20 joints ready";
    sensor_target_dev = 1;
  } else if (v1_active) {
    sensor_main = "Kinect v1 (Real)";
    sensor_sub = es ? "Camara + silueta 3D listas" : "Camera + 3D silhouette ready";
    sensor_target_dev = 0;
  } else if (wc_active) {
    sensor_target_dev = 2;
    if (legacy_active) {
      sensor_main = "Legacy Sensor";
      sensor_sub = es ? "Puente compartido activo" : "Shared webcam bridge active";
    } else if (webcam_count_ > 0) {
      sensor_main = ai_ready ? (es ? "Webcam IA (MoveNet)" : "Webcam AI (MoveNet)")
                             : (es ? "Webcam (Basico)" : "Webcam (Basic)");
      sensor_sub = ai_ready ? (es ? "Camara + 20 articulaciones IA" : "Camera + 20-joint AI pose")
                            : (es ? "Clic para instalar Motor IA" : "Click to install AI engine");
    } else {
      sensor_main = es ? "Webcam (Sin camara)" : "Webcam (No camera)";
      sensor_sub = es ? "Conecta webcam o usa Virtual" : "Plug webcam or switch Virtual";
    }
  } else if (!force_virt && (kinect_count_ > 0 || kinect_v2_count_ > 0)) {
    sensor_main = (kinect_v2_count_ > 0) ? "Kinect v2 detectado" : "Kinect v1 detectado";
    sensor_sub = es ? "Clic para cambiar sensor" : "Click to switch sensor mode";
    sensor_target_dev = (kinect_v2_count_ > 0) ? 1 : 0;
  }

  draw_summary_card(0, es ? "SENSOR DE MOVIMIENTO" : "MOTION SENSOR", sensor_main, sensor_sub,
                    real_active ? kStatusGreen : kStatusIce, 1, sensor_target_dev, -1, false);

  draw_summary_card(
      1, es ? "MICRÓFONO (CANTO)" : "MICROPHONE (SINGING)", mic_disp,
      es ? "Elige Kinect, USB GH/RB, laptop o headset" : "Pick Kinect, USB GH/RB, laptop or headset",
      mic_on ? kStatusGreen : kTextDim, 1, 5, -1, true);

  const int active_mods = static_cast<int>(
      std::count_if(mods_.begin(), mods_.end(), [](const mods::ModEntry& m) { return m.enabled; }));
  draw_summary_card(
      2, es ? "PANTALLA - PERFIL - MODS" : "DISPLAY - PROFILE - MODS",
      std::format("{} - {}", res_disp, pname.empty() ? "User" : pname),
      es ? std::format("60 FPS - {} mod(s) activos - Abrir Ajustes", active_mods)
         : std::format("60 FPS - {} active mod(s) - Open Settings", active_mods),
      kStatusIce, 3, -1, 2, false);
}

void LauncherHubDialog::DrawControlsTab(float w, float h, float scale, bool es, ImFont* title_font,
                                        ImFont* bold, ImFont* semibold, ImFont* regular,
                                        ImFont* mono, const NavInput& nav) {
  if (nav.sec_prev) {
    selected_device_ = (selected_device_ + 5) % 6;
    controls_row_ = 0;
  } else if (nav.sec_next) {
    selected_device_ = (selected_device_ + 1) % 6;
    controls_row_ = 0;
  }

  const int max_rows = (selected_device_ == 0) ? 3
                       : ((selected_device_ == 1) ? 1
                       : ((selected_device_ == 2) ? 2
                       : ((selected_device_ == 3) ? 3 : 4)));

  if (controls_pane_ == 0) {
    if (nav.back) {
      active_tab_ = 0;
      return;
    }
    if (nav.up) {
      selected_device_ = (selected_device_ + 5) % 6;
      controls_row_ = 0;
    } else if (nav.down) {
      selected_device_ = (selected_device_ + 1) % 6;
      controls_row_ = 0;
    } else if (nav.right || nav.confirm) {
      controls_pane_ = 1;
      controls_row_ = 0;
      scroll_focus_into_view_ = true;
    }
  } else {
    if (nav.back) {
      controls_pane_ = 0;
    } else if (nav.up) {
      controls_row_ = (controls_row_ + max_rows - 1) % max_rows;
      scroll_focus_into_view_ = true;
    } else if (nav.down) {
      controls_row_ = (controls_row_ + 1) % max_rows;
      scroll_focus_into_view_ = true;
    }
  }

  const int key_delta = (controls_pane_ == 1 && (nav.right || nav.confirm))
                            ? 1
                            : ((controls_pane_ == 1 && nav.left) ? -1 : 0);

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float top_y = 84.0f * scale;
  const float pad = 44.0f * scale;
  const float body_h = h - top_y - 70.0f * scale;

  const float left_w = 240.0f * scale;
  const float right_w = 295.0f * scale;
  const float mid_w = std::max(320.0f * scale, w - pad * 2.0f - left_w - right_w - 32.0f * scale);
  const float left_x = pad;
  const float mid_x = left_x + left_w + 16.0f * scale;
  const float right_x = mid_x + mid_w + 16.0f * scale;

  dl->AddRectFilled(ImVec2(left_x, top_y), ImVec2(left_x + left_w, top_y + body_h),
                    IM_COL32(13, 19, 31, 210), 14.0f * scale);
  dl->AddRect(ImVec2(left_x, top_y), ImVec2(left_x + left_w, top_y + body_h), kBorderSoft,
              14.0f * scale);
  if (mono) {
    dl->AddText(mono, 11.5f * scale, ImVec2(left_x + 16.0f * scale, top_y + 16.0f * scale),
                kTextDim, es ? "[Z] DISPOSITIVOS [C]" : "[Z] DEVICES [C]");
  }

  const bool force_virt = cb_.get_force_virtual_kinect && cb_.get_force_virtual_kinect();
  const std::string cur_mic = audio_ ? audio_->GetSettings().usb_microphone_1.Get() : "";
  const bool mic_active = !cur_mic.empty() && cur_mic != "none";
  const std::string sensor_mode =
      cb_.get_sensor_mode ? cb_.get_sensor_mode() : (force_virt ? "virtual" : "kinect_v1");
  const bool legacy_active = applehead::nui::webcam::IsLegacySensorBridgeActive();
  const bool ai_ready = applehead::nui::webcam::IsAiModelReady();

  rex::hid::PadInfo conn_pad_info{};
  rex::u32 conn_pad_slot = 0u;
  const bool pad_connected =
      applehead::pad::FindFirstConnectedPadInfo(input_, conn_pad_info, &conn_pad_slot);
  const auto pad_family_disp =
      pad_connected ? applehead::pad::DetectPadFamilyFromInfo(conn_pad_info)
                    : applehead::nui::ControllerGlyphFamily::kKeyboard;

  auto draw_dev_tile = [&](int idx, const char* title, const std::string& sub, bool active_dot) {
    const float ty = top_y + 42.0f * scale + static_cast<float>(idx) * 58.0f * scale;
    const float tx = left_x + 12.0f * scale;
    const float tw = left_w - 24.0f * scale;
    const float th = 51.0f * scale;
    ImGui::SetCursorScreenPos(ImVec2(tx, ty));
    const std::string bid = std::format("##devtile_{}", idx);
    if (ImGui::InvisibleButton(bid.c_str(), ImVec2(tw, th))) {
      selected_device_ = idx;
      controls_pane_ = 0;
      controls_row_ = 0;
    }
    const bool sel = (selected_device_ == idx);
    const bool foc = sel && (controls_pane_ == 0);
    const bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(ImVec2(tx, ty), ImVec2(tx + tw, ty + th),
                      sel ? kGlassCardActive : (hov ? IM_COL32(22, 34, 52, 220) : kGlassCard),
                      10.0f * scale);
    dl->AddRect(ImVec2(tx, ty), ImVec2(tx + tw, ty + th),
                foc ? kBorderFocus : (sel ? kBorderAccent : kBorderSoft), 10.0f * scale, 0,
                foc ? 2.0f : (sel ? 1.6f : 1.0f));
    if (bold) {
      dl->AddText(bold, 14.0f * scale, ImVec2(tx + 14.0f * scale, ty + 8.0f * scale),
                  kTextPrimary, title);
    }
    if (regular) {
      std::string trunc = TruncateLabel(sub, 25);
      dl->AddText(regular, 11.8f * scale, ImVec2(tx + 14.0f * scale, ty + 27.0f * scale),
                  sel ? kAccentFill : kTextDim, trunc.c_str());
    }
    if (active_dot) {
      dl->AddCircleFilled(ImVec2(tx + tw - 16.0f * scale, ty + th * 0.5f), 4.5f * scale,
                          kStatusGreen, 12);
    }
  };

  draw_dev_tile(0, "Kinect v1 (Xbox 360)",
                kinect_count_ > 0 ? (sensor_mode != "kinect_v1"
                                         ? (es ? "Conectado (en pausa)" : "Connected (paused)")
                                         : (es ? "Conectado y activo" : "Connected & active"))
                                  : (es ? "No detectado" : "Not detected"),
                kinect_count_ > 0 && sensor_mode == "kinect_v1");
  draw_dev_tile(1, "Kinect v2 (Xbox One)",
                kinect_v2_count_ > 0 ? (sensor_mode != "kinect_v2"
                                            ? (es ? "Conectado (en pausa)" : "Connected (paused)")
                                            : (es ? "Conectado y activo" : "Connected & active"))
                                     : (es ? "No detectado" : "Not detected"),
                kinect_v2_count_ > 0 && sensor_mode == "kinect_v2");
  draw_dev_tile(2, es ? "Webcam (Cuerpo)" : "Webcam (Full Body)",
                legacy_active ? "Legacy Sensor activo"
                              : (webcam_count_ > 0
                                     ? (ai_ready ? (es ? "MoveNet IA lista" : "MoveNet AI ready")
                                                 : (es ? "Camara lista (Basico)"
                                                       : "Camera ready (Basic)"))
                                     : (es ? "Sin camara detectada" : "No camera detected")),
                sensor_mode == "webcam" && (webcam_count_ > 0 || legacy_active));
  draw_dev_tile(3, es ? "Kinect Virtual" : "Virtual Kinect",
                sensor_mode == "virtual"
                    ? (es ? "Activo (Mouse/Mando/Teclas)" : "Active (Mouse/Pad/Keys)")
                    : (es ? "Respaldo automatico" : "Auto fallback"),
                sensor_mode == "virtual" ||
                    (sensor_mode == "kinect_v1" && kinect_count_ == 0) ||
                    (sensor_mode == "kinect_v2" && kinect_v2_count_ == 0));
  std::string pad_tile_sub = es ? "Sin mando conectado" : "No controller connected";
  if (pad_connected) {
    pad_tile_sub = applehead::pad::DescribePadFromInfo(conn_pad_info, es);
  }
  draw_dev_tile(4, es ? "Mando / Control" : "Gamepad / Controller", pad_tile_sub, pad_connected);
  draw_dev_tile(5, es ? "Microfono" : "Microphone",
                !mic_active ? (es ? "Desactivado" : "Disabled")
                            : (cur_mic == "default" ? (es ? "Predeterminado" : "Windows Default")
                                                    : cur_mic),
                mic_active);

  ImGui::SetCursorScreenPos(ImVec2(left_x + 14.0f * scale, top_y + body_h - 50.0f * scale));
  if (DrawPillButton("##refresh_hw", es ? "Actualizar dispositivos" : "Refresh Devices",
                     ImVec2(left_w - 28.0f * scale, 36.0f * scale), false, false, semibold,
                     13.0f * scale, 9.0f * scale)) {
    RefreshDevices();
  }

  ImGui::SetCursorScreenPos(ImVec2(mid_x, top_y));
  ImGui::BeginChild("##ControlsMid", ImVec2(mid_w, body_h), false, ImGuiWindowFlags_NoBackground);
  ImDrawList* mdl = ImGui::GetWindowDrawList();

  auto draw_mid_header = [&](const char* eyebrow, const char* heading, const char* sub) {
    const ImVec2 hp = ImGui::GetCursorScreenPos();
    if (mono) mdl->AddText(mono, 11.5f * scale, hp, kAccentFill, eyebrow);
    if (title_font) {
      mdl->AddText(title_font, 30.0f * scale, ImVec2(hp.x, hp.y + 18.0f * scale), kTextPrimary,
                   heading);
    }
    mdl->AddCircleFilled(ImVec2(hp.x + 5.0f * scale, hp.y + 66.5f * scale), 3.8f * scale,
                         kStatusGreen, 10);
    if (regular) {
      mdl->AddText(regular, 13.5f * scale, ImVec2(hp.x + 15.0f * scale, hp.y + 59.0f * scale),
                   kStatusGreen, sub);
    }
    ImGui::Dummy(ImVec2(mid_w, 86.0f * scale));
  };

  auto check_scroll_row = [&](int r_idx) {
    if (controls_pane_ == 1 && controls_row_ == r_idx && scroll_focus_into_view_) {
      ImGui::SetScrollHereY(0.5f);
      scroll_focus_into_view_ = false;
    }
  };

  std::string help_title;
  std::string help_body;
  std::vector<std::pair<std::string, bool>> right_options;

  auto draw_prereq_box = [&](applehead::prereqs::PrereqId pid, const char* id_tag) {
    const auto pr = applehead::prereqs::GetStatus(pid, es);
    const ImVec2 pp = ImGui::GetCursorScreenPos();
    const float ph = 94.0f * scale;
    const bool is_ok = (pr.state == applehead::prereqs::PrereqState::kInstalled);
    const bool is_busy = (pr.state == applehead::prereqs::PrereqState::kDownloading ||
                          pr.state == applehead::prereqs::PrereqState::kInstalling);
    const ImU32 sc = is_ok ? kStatusGreen : (is_busy ? kStatusIce : kStatusWarn);
    mdl->AddRectFilled(pp, ImVec2(pp.x + mid_w, pp.y + ph), kGlassCard, 10.0f * scale);
    mdl->AddRect(pp, ImVec2(pp.x + mid_w, pp.y + ph), is_ok ? kBorderSoft : kStatusWarn,
                 10.0f * scale);
    mdl->AddCircleFilled(ImVec2(pp.x + 18.0f * scale, pp.y + 20.0f * scale), 4.2f * scale, sc,
                         12);
    if (bold && regular) {
      std::string st_lbl = is_ok ? (es ? "Instalado y detectado" : "Installed & detected")
                                 : (es ? "No instalado en este equipo" : "Not installed yet");
      if (pr.state == applehead::prereqs::PrereqState::kDownloading) {
        st_lbl = std::format("{} {} % ({})", es ? "Descargando" : "Downloading", pr.progress_pct,
                             pr.detail_msg);
      } else if (pr.state == applehead::prereqs::PrereqState::kInstalling) {
        st_lbl = es ? "Ejecutando instalador oficial..." : "Running official installer...";
      } else if (pr.state == applehead::prereqs::PrereqState::kNotApplicable) {
        st_lbl = es ? "Solo Windows" : "Windows only";
      } else if (pr.state == applehead::prereqs::PrereqState::kError) {
        st_lbl = "Error: " + pr.detail_msg;
      }
      mdl->AddText(bold, 14.0f * scale, ImVec2(pp.x + 30.0f * scale, pp.y + 12.0f * scale), sc,
                   std::format("{} - {}", pr.name, st_lbl).c_str());
      mdl->AddText(regular, 12.2f * scale, ImVec2(pp.x + 16.0f * scale, pp.y + 33.0f * scale),
                   kTextMuted, pr.required_note.c_str());
    }
    ImGui::SetCursorScreenPos(ImVec2(pp.x + 16.0f * scale, pp.y + 54.0f * scale));
    if (pr.can_auto_install && pr.state != applehead::prereqs::PrereqState::kNotApplicable) {
      const std::string dl_id = std::format("##dl_{}", id_tag);
      const char* dl_lbl = is_busy ? (es ? "Trabajando..." : "Working...")
                                   : (is_ok ? (es ? "Reinstalar SDK / Motor" : "Reinstall SDK / Engine")
                                            : (es ? "Descargar e instalar" : "Download & Install"));
      if (DrawPillButton(dl_id.c_str(), dl_lbl, ImVec2(195.0f * scale, 30.0f * scale), !is_ok,
                         false, semibold, 12.5f * scale, 8.0f * scale) &&
          !is_busy) {
        applehead::prereqs::StartInstallOrDownload(pid);
      }
      ImGui::SameLine(0.0f, 10.0f * scale);
    }
    const std::string web_id = std::format("##web_{}", id_tag);
    if (DrawPillButton(web_id.c_str(), es ? "Abrir pagina oficial" : "Open Official Page",
                       ImVec2(175.0f * scale, 30.0f * scale), false, false, semibold, 12.5f * scale,
                       8.0f * scale)) {
      applehead::prereqs::OpenOfficialPage(pid);
    }
    ImGui::SetCursorScreenPos(ImVec2(pp.x, pp.y + ph + 8.0f * scale));
  };

  if (selected_device_ == 0) {
    draw_mid_header(es ? "SENSOR FISICO - KINECT10.DLL (SDK 1.8)"
                       : "PHYSICAL SENSOR - KINECT10.DLL (SDK 1.8)",
                    "Kinect v1 (Xbox 360)",
                    es ? "Requiere Microsoft Kinect for Windows SDK v1.8"
                       : "Requires Microsoft Kinect for Windows SDK v1.8");

    int delta = 0;
    const char* mode_val = (sensor_mode == "kinect_v1")
                               ? (es ? "Activo (Usar Kinect v1)" : "Active (Use Kinect v1)")
                               : (es ? "Desactivado / Otro sensor" : "Inactive / Other mode");
    check_scroll_row(0);
    const bool foc0 = (controls_pane_ == 1 && controls_row_ == 0);
    if (DrawStepperRow("kinect_mode", es ? "Modo de sensor al jugar" : "Preferred Sensor Mode",
                       mode_val,
                       es ? "Activa Kinect v1 como sensor principal o alterna a Virtual"
                          : "Enable Kinect v1 as primary sensor or switch to Virtual",
                       mid_w, scale, bold, regular, delta, foc0) ||
        (foc0 && key_delta != 0)) {
      if (cb_.set_sensor_mode) {
        cb_.set_sensor_mode((sensor_mode == "kinect_v1") ? "virtual" : "kinect_v1");
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const bool auto_skip = cb_.get_auto_skip_intro && cb_.get_auto_skip_intro();
    check_scroll_row(1);
    const bool foc1 = (controls_pane_ == 1 && controls_row_ == 1);
    if (DrawSwitchRow("kinect_skip", es ? "Salto automatico de intro" : "Auto-Skip Intro Video",
                      auto_skip,
                      es ? "Avanza automaticamente del video inicial a la pantalla de titulo"
                         : "Automatically waves past the opening attract video",
                      mid_w, scale, bold, regular, es, foc1) ||
        (foc1 && key_delta != 0)) {
      if (cb_.set_auto_skip_intro) {
        cb_.set_auto_skip_intro(!auto_skip);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const bool show_hud = cb_.get_show_virtual_hud && cb_.get_show_virtual_hud();
    check_scroll_row(2);
    const bool foc2 = (controls_pane_ == 1 && controls_row_ == 2);
    if (DrawSwitchRow("kinect_hud", es ? "Barra HUD y boton OPCIONES" : "HUD Bar & OPTIONS",
                      show_hud,
                      es ? "Muestra accesos en pantalla y el boton OPCIONES manejable con mano o clic"
                         : "Shows on-screen bar and OPTIONS button on Main Menu",
                      mid_w, scale, bold, regular, es, foc2) ||
        (foc2 && key_delta != 0)) {
      if (cb_.set_show_virtual_hud) {
        cb_.set_show_virtual_hud(!show_hud);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    draw_prereq_box(applehead::prereqs::PrereqId::kKinectSdk18, "v1sdk");

    help_title = es ? "Kinect v1 en PC" : "Kinect v1 on PC";
    help_body = es ? "Conecta tu Kinect de Xbox 360 con adaptador USB e instala Microsoft Kinect SDK v1.8.\n\n"
                     "En los menus tambien puedes usar mando, teclado o clic directo con mouse."
                   : "Plug in Xbox 360 Kinect with USB adapter and install Microsoft Kinect SDK v1.8.";
    right_options = {
        {es ? "Usar Kinect v1 (Auto)" : "Use Kinect v1 (Auto)", sensor_mode == "kinect_v1"},
        {es ? "Usar Virtual Kinect" : "Use Virtual Kinect", sensor_mode == "virtual"},
    };
  } else if (selected_device_ == 1) {
    draw_mid_header(es ? "SENSOR FISICO - KINECT20.DLL (SDK 2.0)"
                       : "PHYSICAL SENSOR - KINECT20.DLL (SDK 2.0)",
                    "Kinect v2 (Xbox One)",
                    es ? "Remapeo nativo de 25 a 20 articulaciones + BodyIndex"
                       : "Native 25->20 joint COM bridge + BodyIndex mask");

    const bool v2_sel = (sensor_mode == "kinect_v2");
    check_scroll_row(0);
    const bool foc0 = (controls_pane_ == 1 && controls_row_ == 0);
    if (DrawSwitchRow("k2_mode", es ? "Activar modo Kinect v2" : "Enable Kinect v2 Mode", v2_sel,
                      es ? "Usa tu Kinect de Xbox One con adaptador USB 3.0 en Windows"
                         : "Use Xbox One Kinect via USB 3.0 adapter on Windows",
                      mid_w, scale, bold, regular, es, foc0) ||
        (foc0 && key_delta != 0)) {
      if (cb_.set_sensor_mode) {
        cb_.set_sensor_mode(v2_sel ? "kinect_v1" : "kinect_v2");
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const ImVec2 dp = ImGui::GetCursorScreenPos();
    const float dh = 76.0f * scale;
    mdl->AddRectFilled(dp, ImVec2(dp.x + mid_w, dp.y + dh), kGlassCard, 10.0f * scale);
    mdl->AddRect(dp, ImVec2(dp.x + mid_w, dp.y + dh), kBorderSoft, 10.0f * scale);
    mdl->AddCircleFilled(ImVec2(dp.x + 18.0f * scale, dp.y + 20.0f * scale), 4.5f * scale,
                         kinect_v2_count_ > 0 ? kStatusGreen : kStatusWarn, 12);
    if (bold && regular) {
      mdl->AddText(bold, 14.5f * scale, ImVec2(dp.x + 30.0f * scale, dp.y + 12.0f * scale),
                   kinect_v2_count_ > 0 ? kStatusGreen : kStatusWarn,
                   kinect_v2_count_ > 0
                       ? (es ? "Kinect v2 detectado y disponible" : "Kinect v2 detected & available")
                       : (es ? "Kinect v2 no detectado por USB 3.0" : "Kinect v2 not detected on USB 3.0"));
      mdl->AddText(regular, 12.5f * scale, ImVec2(dp.x + 16.0f * scale, dp.y + 38.0f * scale),
                   kTextMuted,
                   es ? "Convierte Color 1080p -> 640x480 y Profundidad + BodyIndex 512x424 -> 320x240."
                      : "Converts 1080p Color -> 640x480 & 512x424 Depth+BodyIndex -> 320x240.");
    }
    ImGui::Dummy(ImVec2(mid_w, dh + 8.0f * scale));

    draw_prereq_box(applehead::prereqs::PrereqId::kKinectSdk20, "v2sdk");

    help_title = es ? "Kinect v2 en PC" : "Kinect v2 on PC";
    help_body = es ? "Conecta tu Kinect de Xbox One mediante el adaptador USB 3.0 oficial e instala "
                     "Microsoft Kinect for Windows SDK v2.0 (1409) desde el boton de abajo."
                   : "Plug in Xbox One Kinect via USB 3.0 adapter and install Microsoft Kinect SDK v2.0.";
    right_options = {
        {es ? "Activar Kinect v2" : "Enable Kinect v2", v2_sel},
        {es ? "Usar Kinect v1 / Virtual" : "Use Kinect v1 / Virtual", !v2_sel},
    };
  } else if (selected_device_ == 2) {
    draw_mid_header(es ? "RASTREO POR CAMARA WEB - MOVENET / LEGACY SENSOR"
                       : "WEBCAM TRACKING - MOVENET / LEGACY SENSOR",
                    es ? "Webcam (Cuerpo Completo)" : "Webcam (Full-Body Tracking)",
                    legacy_active
                        ? (es ? "Legacy Sensor conectado automaticamente por memoria compartida"
                              : "Legacy Sensor connected automatically via shared memory")
                        : (ai_ready ? (es ? "Motor IA MoveNet activo (20 articulaciones y silueta)"
                                          : "MoveNet AI active (20 joints & live silhouette)")
                                    : (es ? "Camara lista - Instala Motor IA para baile completo"
                                          : "Camera ready - Install AI Engine for full dance tracking")));

    const bool webcam_sel = (sensor_mode == "webcam");
    check_scroll_row(0);
    const bool foc0 = (controls_pane_ == 1 && controls_row_ == 0);
    if (DrawSwitchRow("webcam_sel_row",
                      es ? "Activar modo Webcam" : "Enable Webcam Mode",
                      webcam_sel,
                      es ? "Usa tu webcam nativa (MoveNet IA / basico) o Legacy Sensor abierto en paralelo"
                         : "Use built-in webcam tracker (MoveNet AI / basic) or Legacy Sensor bridge",
                      mid_w, scale, bold, regular, es, foc0) ||
        (foc0 && key_delta != 0)) {
      if (cb_.set_sensor_mode) {
        cb_.set_sensor_mode(webcam_sel ? "virtual" : "webcam");
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    int cam_idx = cb_.get_webcam_index ? cb_.get_webcam_index() : 0;
    const int n_cams = static_cast<int>(webcam_devices_.size());
    const std::string cam_lbl =
        (n_cams > 0) ? webcam_devices_[static_cast<size_t>(std::clamp(cam_idx, 0, n_cams - 1))]
                     : (es ? "Ninguna camara detectada" : "No webcam detected");
    int cdelta = 0;
    check_scroll_row(1);
    const bool foc1 = (controls_pane_ == 1 && controls_row_ == 1);
    const bool cam_chg = DrawStepperRow(
        "webcam_dev", es ? "Camara web del sistema" : "System Webcam",
        TruncateLabel(cam_lbl, 28).c_str(),
        es ? "Camara USB o integrada usada cuando no esta Legacy Sensor activo"
           : "USB or built-in webcam used when Legacy Sensor bridge is inactive",
        mid_w, scale, bold, regular, cdelta, foc1);
    if ((cam_chg || (foc1 && key_delta != 0)) && n_cams > 0) {
      const int step = cam_chg ? cdelta : key_delta;
      const int next_c = (cam_idx + step + n_cams) % n_cams;
      if (cb_.set_webcam_index) {
        cb_.set_webcam_index(next_c);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    draw_prereq_box(applehead::prereqs::PrereqId::kWebcamAiPack, "wc_ai");
    draw_prereq_box(applehead::prereqs::PrereqId::kLegacySensorBridge, "wc_leg");

    help_title = es ? "Webcam y Legacy Sensor" : "Webcam & Legacy Sensor";
    help_body = es ? "Dos formas de jugar solo con camara web:\n\n"
                     "1) Motor IA integrado (ONNX Runtime + MoveNet): descargalo aqui con 1 clic.\n"
                     "2) Legacy Sensor Open Source (ItsVexor): si lo ejecutas, Applehead lo detecta solo.\n\n"
                     "Nota: la inferencia por webcam consume mas CPU/GPU que Kinect fisico o Virtual."
                   : "Play with a standard webcam via built-in MoveNet ONNX AI or Legacy Sensor bridge.";
    right_options = {
        {es ? "Activar Webcam" : "Enable Webcam", webcam_sel},
        {es ? "Usar Kinect Virtual" : "Use Virtual Kinect", !webcam_sel},
    };
  } else if (selected_device_ == 3) {
    draw_mid_header(
        es ? "EMULACIÓN LIGERA - SIN CÁMARA FÍSICA" : "LIGHTWEIGHT EMULATION - NO CAMERA NEEDED",
        es ? "Kinect Virtual" : "Virtual Kinect",
        es ? "Juega menús y canciones con Mouse, Mando o Teclado"
           : "Play menus and songs with Mouse, Gamepad or Keyboard");

    check_scroll_row(0);
    const bool foc0 = (controls_pane_ == 1 && controls_row_ == 0);
    if (DrawSwitchRow("vk_force_row",
                      es ? "Usar siempre Kinect Virtual" : "Always Use Virtual Kinect",
                      force_virt,
                      es ? "Ignora sensores Kinect v1/v2 o webcam incluso si están conectados"
                         : "Forces Virtual Kinect even when a physical sensor is connected",
                      mid_w, scale, bold, regular, es, foc0) ||
        (foc0 && key_delta != 0)) {
      if (cb_.set_force_virtual_kinect) {
        cb_.set_force_virtual_kinect(!force_virt);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const bool mouse_ctrl = cb_.get_mouse_cursor_control ? cb_.get_mouse_cursor_control() : true;
    check_scroll_row(1);
    const bool foc1 = (controls_pane_ == 1 && controls_row_ == 1);
    if (DrawSwitchRow("vk_mouse_row",
                      es ? "Control de mano con Mouse" : "Mouse Hand Control",
                      mouse_ctrl,
                      es ? "Permite apuntar y confirmar botones con clic directo sin mantener pulsado"
                         : "Point and click radial menus directly without holding buttons",
                      mid_w, scale, bold, regular, es, foc1) ||
        (foc1 && key_delta != 0)) {
      if (cb_.set_mouse_cursor_control) {
        cb_.set_mouse_cursor_control(!mouse_ctrl);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const bool hud_on = cb_.get_show_virtual_hud ? cb_.get_show_virtual_hud() : true;
    check_scroll_row(2);
    const bool foc2 = (controls_pane_ == 1 && controls_row_ == 2);
    if (DrawSwitchRow("vk_hud_row",
                      es ? "Barra de íconos y guía en pantalla" : "Floating HUD & Key Prompts",
                      hud_on,
                      es ? "Muestra íconos de Ajustes/Kinect/Pausa, foco de mando y botones activos"
                         : "Shows top-left Settings/Kinect/Pause icons and controller prompt hints",
                      mid_w, scale, bold, regular, es, foc2) ||
        (foc2 && key_delta != 0)) {
      if (cb_.set_show_virtual_hud) {
        cb_.set_show_virtual_hud(!hud_on);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    help_title = es ? "Controles de Kinect Virtual" : "Virtual Kinect Controls";
    help_body = es ? "Dentro del juego:\n"
                     "- Menús: Cruceta/Stick izq, Flechas o Clic directo; A/Enter confirma, B/Esc vuelve.\n"
                     "- Bailando con Mando: Stick Izquierdo mueve brazo izquierdo, Stick Derecho mueve brazo derecho, A/B/X/Y/LB/RB/LT/RT activan poses MJ.\n"
                     "- Cámara libre (Modo Foto): F8 o L3+R3."
                   : "In-game:\n"
                     "- Menus: D-Pad/Left Stick, Arrows or Mouse click; A/Enter confirms, B/Esc backs out.\n"
                     "- Dancing on Gamepad: Left Stick steers left arm, Right Stick steers right arm, face/bumpers/triggers perform MJ poses.\n"
                     "- Free Camera: F8 or L3+R3.";
    right_options = {
        {es ? "Kinect Virtual activo" : "Virtual Kinect Active", sensor_mode == "virtual" || force_virt},
        {es ? "Control directo con Mouse" : "Direct Mouse Control", mouse_ctrl},
        {es ? "HUD y guía en pantalla" : "On-screen HUD & Hints", hud_on},
    };
  } else if (selected_device_ == 4) {
    draw_mid_header(
        es ? "SDL3 + XINPUT - COMPATIBILIDAD MULTI-MANDO"
           : "SDL3 + XINPUT - MULTI-CONTROLLER SUPPORT",
        es ? "Mando / Control" : "Gamepad / Controller",
        es ? "Compatible con Xbox, PlayStation DualSense/DS4, Nintendo Switch Pro y Genéricos"
           : "Supports Xbox, PlayStation DualSense/DS4, Nintendo Switch Pro & Generic pads");

    static constexpr std::array<const char*, 5> kGlyphModes = {
        "auto", "xbox", "playstation", "nintendo", "keyboard"};
    const std::string cur_glyph = cb_.get_controller_glyphs ? cb_.get_controller_glyphs() : "auto";
    int g_idx = 0;
    for (int i = 0; i < 5; ++i) {
      if (cur_glyph == kGlyphModes[static_cast<size_t>(i)]) {
        g_idx = i;
        break;
      }
    }
    const std::array<const char*, 5> glyph_labels = {
        es ? "Automático (USB/Bluetooth)" : "Auto (Detect Connected)",
        "Xbox (A / B / X / Y)",
        "PlayStation (X / O / [] / /\\)",
        "Nintendo Switch (A / B / X / Y)",
        es ? "Teclado y Ratón" : "Keyboard & Mouse",
    };
    int delta = 0;
    check_scroll_row(0);
    const bool foc0 = (controls_pane_ == 1 && controls_row_ == 0);
    if (DrawStepperRow("pad_glyphs_row",
                       es ? "Estilo de iconos de botones" : "Button Prompt Style",
                       glyph_labels[static_cast<size_t>(g_idx)],
                       es ? "Personaliza los símbolos mostrados en el Hub, Configurador Kinect y menús"
                          : "Choose button icons shown across Hub, Kinect Tuner and game menus",
                       mid_w, scale, bold, regular, delta, foc0) ||
        (foc0 && key_delta != 0)) {
      const int step = (delta != 0) ? delta : key_delta;
      const int next_g = (g_idx + step + 5) % 5;
      if (cb_.set_controller_glyphs) {
        cb_.set_controller_glyphs(kGlyphModes[static_cast<size_t>(next_g)]);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const bool nint_swap = cb_.get_nintendo_swap_ab ? cb_.get_nintendo_swap_ab() : true;
    check_scroll_row(1);
    const bool foc1 = (controls_pane_ == 1 && controls_row_ == 1);
    if (DrawSwitchRow("pad_nintendo_row",
                      es ? "Confirmar con A / Volver con B en Nintendo"
                         : "Nintendo A Confirm / B Back Layout",
                      nint_swap,
                      es ? "Respeta el botón derecho (A) para confirmar en Switch Pro y Joy-Con"
                         : "Matches Nintendo Switch physical right-A confirm and bottom-B back",
                      mid_w, scale, bold, regular, es, foc1) ||
        (foc1 && key_delta != 0)) {
      if (cb_.set_nintendo_swap_ab) {
        cb_.set_nintendo_swap_ab(!nint_swap);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    static constexpr std::array<int, 4> kDzPcts = {15, 22, 30, 38};
    static constexpr std::array<const char*, 4> kDzLabels = {"15 %", "22 %", "30 %", "38 %"};
    const int cur_dz = cb_.get_stick_deadzone ? cb_.get_stick_deadzone() : 22;
    int dz_idx = 1;
    int best_dz_diff = 1000;
    for (int i = 0; i < 4; ++i) {
      const int d = std::abs(cur_dz - kDzPcts[static_cast<size_t>(i)]);
      if (d < best_dz_diff) {
        best_dz_diff = d;
        dz_idx = i;
      }
    }
    int dz_delta = 0;
    check_scroll_row(2);
    const bool foc2 = (controls_pane_ == 1 && controls_row_ == 2);
    if (DrawStepperRow("pad_dz_row",
                       es ? "Zona muerta de joysticks" : "Analog Stick Deadzone",
                       kDzLabels[static_cast<size_t>(dz_idx)],
                       es ? "Sube a 30-38 % si tu stick tiene drift en menús o cámara libre"
                          : "Raise to 30-38 % if your thumbsticks drift in menus or free-cam",
                       mid_w, scale, bold, regular, dz_delta, foc2) ||
        (foc2 && key_delta != 0)) {
      const int step = (dz_delta != 0) ? dz_delta : key_delta;
      const int next_dz = std::clamp(dz_idx + step, 0, 3);
      if (cb_.set_stick_deadzone) {
        cb_.set_stick_deadzone(kDzPcts[static_cast<size_t>(next_dz)]);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const bool vib_enabled = cb_.get_vibration ? cb_.get_vibration() : true;
    check_scroll_row(3);
    const bool foc3 = (controls_pane_ == 1 && controls_row_ == 3);
    if (DrawSwitchRow("pad_vib_row",
                      es ? "Vibración táctil en menús" : "Tactile Menu Rumble",
                      vib_enabled,
                      es ? "Pulso suave al desplazarte, confirmar o volver con el control"
                         : "Subtle haptic pulse when navigating, confirming or going back",
                      mid_w, scale, bold, regular, es, foc3) ||
        (foc3 && key_delta != 0)) {
      if (cb_.set_vibration) {
        cb_.set_vibration(!vib_enabled);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    rex::hid::PadState live_pad{};
    rex::u32 live_slot = active_pad_slot_;
    const bool live_ok = applehead::pad::PollMergedPadForUI(input_, live_pad, &live_slot);
    const float dz_frac = std::clamp(static_cast<float>(cur_dz) / 100.0f, 0.05f, 0.65f);

    const ImVec2 tp = ImGui::GetCursorScreenPos();
    const float th = 148.0f * scale;
    mdl->AddRectFilled(tp, ImVec2(tp.x + mid_w, tp.y + th), kGlassCard, 10.0f * scale);
    mdl->AddRect(tp, ImVec2(tp.x + mid_w, tp.y + th),
                 live_ok ? kBorderAccent : kBorderSoft, 10.0f * scale);

    if (bold) {
      mdl->AddText(bold, 14.0f * scale, ImVec2(tp.x + 16.0f * scale, tp.y + 12.0f * scale),
                   kTextPrimary,
                   live_ok ? std::format("{} (Slot #{})", pad_tile_sub, live_slot).c_str()
                           : (es ? "Probador en vivo - Conecta un mando USB o Bluetooth"
                                 : "Live Tester - Connect a USB or Bluetooth gamepad"));
    }

    ImGui::SetCursorScreenPos(ImVec2(tp.x + mid_w - 166.0f * scale, tp.y + 9.0f * scale));
    if (DrawPillButton("##test_rumble_btn", es ? "Probar vibración" : "Test Rumble",
                       ImVec2(150.0f * scale, 26.0f * scale), false, false, semibold,
                       11.5f * scale, 7.0f * scale) ||
        (nav.reset && live_ok)) {
      if (live_ok) {
        rumble_.Trigger(input_, live_slot, 0x5500, 0x7200, ImGui::GetTime(), 0.24);
      }
    }

    const float gauge_r = 28.0f * scale;
    const ImVec2 l_center(tp.x + 54.0f * scale, tp.y + 82.0f * scale);
    const ImVec2 r_center(tp.x + 132.0f * scale, tp.y + 82.0f * scale);
    auto draw_stick_gauge = [&](const ImVec2& c, float sx, float sy, const char* cap) {
      mdl->AddCircleFilled(c, gauge_r, IM_COL32(10, 16, 26, 235), 24);
      mdl->AddCircle(c, gauge_r, kBorderSoft, 24, 1.3f);
      mdl->AddCircle(c, gauge_r * dz_frac, IM_COL32(205, 231, 255, 70), 20, 1.0f);
      const float mag = std::hypot(sx, sy);
      const bool active = (mag > dz_frac);
      const ImVec2 dot(c.x + sx * (gauge_r - 5.0f * scale),
                       c.y - sy * (gauge_r - 5.0f * scale));
      mdl->AddLine(c, dot, active ? kAccentFill : kTextDim, 1.6f * scale);
      mdl->AddCircleFilled(dot, 4.5f * scale, active ? kStatusGreen : kAccentFill, 12);
      if (mono) {
        const ImVec2 csz = mono->CalcTextSizeA(10.5f * scale, FLT_MAX, 0.0f, cap);
        mdl->AddText(mono, 10.5f * scale,
                     ImVec2(c.x - csz.x * 0.5f, c.y + gauge_r + 6.0f * scale), kTextDim, cap);
      }
    };
    const float plx = static_cast<float>(live_pad.thumb_lx) / 32767.0f;
    const float ply = static_cast<float>(live_pad.thumb_ly) / 32767.0f;
    const float prx = static_cast<float>(live_pad.thumb_rx) / 32767.0f;
    const float pry = static_cast<float>(live_pad.thumb_ry) / 32767.0f;
    draw_stick_gauge(l_center, plx, ply, "LS");
    draw_stick_gauge(r_center, prx, pry, "RS");

    const float tr_x = tp.x + 186.0f * scale;
    const float tr_w = 78.0f * scale;
    auto draw_trig_bar = [&](float y, const char* lbl, rex::u8 val) {
      if (mono) mdl->AddText(mono, 10.5f * scale, ImVec2(tr_x, y), kTextDim, lbl);
      const float bx = tr_x + 24.0f * scale;
      const float bw = tr_w - 24.0f * scale;
      const float bh = 10.0f * scale;
      mdl->AddRectFilled(ImVec2(bx, y + 2.0f * scale), ImVec2(bx + bw, y + 2.0f * scale + bh),
                         IM_COL32(18, 28, 44, 240), 4.0f * scale);
      const float f = bw * (static_cast<float>(val) / 255.0f);
      if (f > 1.0f) {
        mdl->AddRectFilled(ImVec2(bx, y + 2.0f * scale), ImVec2(bx + f, y + 2.0f * scale + bh),
                           (val > 110) ? kStatusGreen : kAccentFill, 4.0f * scale);
      }
    };
    draw_trig_bar(tp.y + 60.0f * scale, "LT", live_pad.left_trigger);
    draw_trig_bar(tp.y + 82.0f * scale, "RT", live_pad.right_trigger);

    struct PadBtnDef {
      rex::u16 mask;
      const char* lbl;
    };
    const std::array<PadBtnDef, 12> kBtnDefs = {{
        {rex::hid::kPadA, "A"},
        {rex::hid::kPadB, "B"},
        {rex::hid::kPadX, "X"},
        {rex::hid::kPadY, "Y"},
        {rex::hid::kPadLeftShoulder, "LB"},
        {rex::hid::kPadRightShoulder, "RB"},
        {rex::hid::kPadStart, "START"},
        {rex::hid::kPadBack, "BACK"},
        {rex::hid::kPadDPadUp, "UP"},
        {rex::hid::kPadDPadDown, "DN"},
        {rex::hid::kPadDPadLeft, "LF"},
        {rex::hid::kPadDPadRight, "RT"},
    }};
    float pill_x = tp.x + 282.0f * scale;
    float pill_y = tp.y + 52.0f * scale;
    for (size_t i = 0; i < kBtnDefs.size(); ++i) {
      const bool down = (live_pad.buttons & kBtnDefs[i].mask) != 0;
      const float pw = (std::strlen(kBtnDefs[i].lbl) > 2) ? (44.0f * scale) : (26.0f * scale);
      if (pill_x + pw > tp.x + mid_w - 14.0f * scale) {
        pill_x = tp.x + 282.0f * scale;
        pill_y += 28.0f * scale;
      }
      mdl->AddRectFilled(ImVec2(pill_x, pill_y), ImVec2(pill_x + pw, pill_y + 22.0f * scale),
                         down ? kAccentFill : IM_COL32(20, 30, 46, 220), 6.0f * scale);
      mdl->AddRect(ImVec2(pill_x, pill_y), ImVec2(pill_x + pw, pill_y + 22.0f * scale),
                   down ? kBorderFocus : kBorderSoft, 6.0f * scale);
      if (mono) {
        const ImVec2 bsz = mono->CalcTextSizeA(10.0f * scale, FLT_MAX, 0.0f, kBtnDefs[i].lbl);
        mdl->AddText(mono, 10.0f * scale,
                     ImVec2(pill_x + (pw - bsz.x) * 0.5f,
                            pill_y + (22.0f * scale - bsz.y) * 0.5f),
                     down ? kOnAccent : kTextDim, kBtnDefs[i].lbl);
      }
      pill_x += pw + 5.0f * scale;
    }

    ImGui::SetCursorScreenPos(tp);
    ImGui::Dummy(ImVec2(mid_w, th + 6.0f * scale));

    help_title = es ? "Mandos soportados" : "Supported Controllers";
    help_body = es ? "Soporte multi-slot automático vía SDL3 y XInput. Pulsa cualquier botón o mueve los joysticks para probar tu mando en tiempo real."
                   : "Automatic multi-slot SDL3 + XInput support. Press buttons or move sticks to test your controller live.";
    right_options = {
        {es ? "Detección automática (SDL3/XInput)" : "Auto Detection (SDL3/XInput)", cur_glyph == "auto"},
        {"Xbox (360 / One / Series)",
         pad_family_disp == applehead::nui::ControllerGlyphFamily::kXbox},
        {"PlayStation (DualShock 4 / DualSense)",
         pad_family_disp == applehead::nui::ControllerGlyphFamily::kPlayStation},
        {"Nintendo Switch (Pro / Joy-Con)",
         pad_family_disp == applehead::nui::ControllerGlyphFamily::kNintendo},
    };
  } else if (selected_device_ == 5) {
    draw_mid_header(
        es ? "ASIGNACIÓN - CANTO USB XBOX 360" : "ASSIGNMENT - XBOX 360 USB SINGING",
        es ? "Micrófono" : "Microphone",
        es ? "Se aplica directo al pulsar Jugar" : "Applies directly when you click Play");

    if (audio_) {
      auto& as = audio_->GetSettings();
      std::vector<std::string> mic_values = {"", "default"};
      std::vector<std::string> mic_labels = {
          es ? "Desactivado" : "Disabled",
          es ? "Predeterminado de Windows" : "Windows Default",
      };
      for (const auto& d : rec_devices_) {
        mic_values.push_back(d);
        mic_labels.push_back(d);
      }
      const std::string cur = as.usb_microphone_1.Get();
      int cur_idx = 0;
      if (cur == "default") {
        cur_idx = 1;
      } else if (!cur.empty() && cur != "none") {
        auto it = std::find(mic_values.begin(), mic_values.end(), cur);
        if (it != mic_values.end()) {
          cur_idx = static_cast<int>(std::distance(mic_values.begin(), it));
        } else {
          mic_values.push_back(cur);
          mic_labels.push_back(cur);
          cur_idx = static_cast<int>(mic_values.size()) - 1;
        }
      }

      int delta = 0;
      check_scroll_row(0);
      const bool foc0 = (controls_pane_ == 1 && controls_row_ == 0);
      std::string disp_mic = TruncateLabel(mic_labels[static_cast<size_t>(cur_idx)], 30);
      const bool d_chg = DrawStepperRow("mic_dev", es ? "Dispositivo" : "Device", disp_mic.c_str(),
                                        es ? "Kinect integrado, USB GH/RB, laptop o headset"
                                           : "Kinect array, USB GH/RB mic, laptop or headset",
                                        mid_w, scale, bold, regular, delta, foc0);
      if (d_chg || (foc0 && key_delta != 0)) {
        const int n = static_cast<int>(mic_values.size());
        const int step = d_chg ? delta : key_delta;
        const int next = (cur_idx + step + n) % n;
        (void)as.usb_microphone_1.Set(rex::SettingLayer::kRuntime,
                                      mic_values[static_cast<size_t>(next)]);
        if (cb_.save_settings) cb_.save_settings();
        cur_idx = next;
      }

      const rex::i32 cur_ch = std::clamp<rex::i32>(as.usb_microphone_1_channel.Get(), 0, 4);
      const std::array<const char*, 5> ch_labels = {
          es ? "Todos los canales" : "All Channels", es ? "Canal 1" : "Channel 1",
          es ? "Canal 2" : "Channel 2",             es ? "Canal 3" : "Channel 3",
          es ? "Canal 4" : "Channel 4",
      };
      check_scroll_row(1);
      const bool foc1 = (controls_pane_ == 1 && controls_row_ == 1);
      const bool c_chg =
          DrawStepperRow("mic_ch", es ? "Canal" : "Channel", ch_labels[static_cast<size_t>(cur_ch)],
                         es ? "Útil para el array de 4 micrófonos del Kinect"
                            : "Helpful for Kinect 4-mic array",
                         mid_w, scale, bold, regular, delta, foc1);
      if (c_chg || (foc1 && key_delta != 0)) {
        const int step = c_chg ? delta : key_delta;
        const rex::i32 next_ch = (cur_ch + step + 5) % 5;
        (void)as.usb_microphone_1_channel.Set(rex::SettingLayer::kRuntime, next_ch);
        if (cb_.save_settings) cb_.save_settings();
      }

      const double cur_gain = as.usb_microphone_1_gain.Get();
      int g_idx = 2;
      double best_d = 100.0;
      for (int i = 0; i < 5; ++i) {
        if (std::fabs(cur_gain - kMicGains[static_cast<size_t>(i)]) < best_d) {
          best_d = std::fabs(cur_gain - kMicGains[static_cast<size_t>(i)]);
          g_idx = i;
        }
      }
      check_scroll_row(2);
      const bool foc2 = (controls_pane_ == 1 && controls_row_ == 2);
      const bool g_chg = DrawStepperRow("mic_gain", es ? "Ganancia" : "Gain",
                                        kMicGainLabels[static_cast<size_t>(g_idx)],
                                        es ? "Sube a +6/+12 dB si se oye bajo"
                                           : "Raise to +6/+12 dB if quiet",
                                        mid_w, scale, bold, regular, delta, foc2);
      if (g_chg || (foc2 && key_delta != 0)) {
        const int step = g_chg ? delta : key_delta;
        const int next_g = std::clamp(g_idx + step, 0, 4);
        (void)as.usb_microphone_1_gain.Set(rex::SettingLayer::kRuntime,
                                           kMicGains[static_cast<size_t>(next_g)]);
        if (cb_.save_settings) cb_.save_settings();
      }

      const bool cur_raw = as.usb_microphone_raw.Get();
      check_scroll_row(3);
      const bool foc3 = (controls_pane_ == 1 && controls_row_ == 3);
      if (DrawSwitchRow("mic_raw", es ? "Audio puro sin filtros" : "Raw Unprocessed Audio", cur_raw,
                        es ? "Evita cancelación de ruido de Windows"
                           : "Bypasses Windows noise suppression",
                        mid_w, scale, bold, regular, es, foc3) ||
          (foc3 && key_delta != 0)) {
        (void)as.usb_microphone_raw.Set(rex::SettingLayer::kRuntime, !cur_raw);
        if (cb_.save_settings) cb_.save_settings();
      }

      const ImVec2 mp = ImGui::GetCursorScreenPos();
      const float mh = 62.0f * scale;
      mdl->AddRectFilled(mp, ImVec2(mp.x + mid_w, mp.y + mh), kGlassCard, 10.0f * scale);
      mdl->AddRect(mp, ImVec2(mp.x + mid_w, mp.y + mh), kBorderSoft, 10.0f * scale);
      if (bold) {
        mdl->AddText(bold, 14.5f * scale, ImVec2(mp.x + 16.0f * scale, mp.y + 12.0f * scale),
                     kTextPrimary, es ? "Nivel en vivo" : "Live Input Level");
      }
      const std::string db_txt =
          !mic_active ? (es ? "Micrófono desactivado" : "Mic disabled")
                      : (!preview_mic_error_.empty() ? preview_mic_error_
                                                     : std::format("{:.1f} dBFS", mic_level_dbfs_));
      if (mono) {
        const ImVec2 dsz = mono->CalcTextSizeA(12.5f * scale, FLT_MAX, 0.0f, db_txt.c_str());
        mdl->AddText(mono, 12.5f * scale,
                     ImVec2(mp.x + mid_w - 16.0f * scale - dsz.x, mp.y + 13.0f * scale),
                     mic_active ? kAccentFill : kTextDim, db_txt.c_str());
      }
      const float bx = mp.x + 16.0f * scale;
      const float by = mp.y + 39.0f * scale;
      const float bw = mid_w - 32.0f * scale;
      const float bh = 10.0f * scale;
      mdl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw * 0.70f, by + bh),
                         IM_COL32(28, 62, 46, 170), 4.0f * scale);
      mdl->AddRectFilled(ImVec2(bx + bw * 0.70f, by), ImVec2(bx + bw * 0.88f, by + bh),
                         IM_COL32(72, 58, 24, 170), 0.0f);
      mdl->AddRectFilled(ImVec2(bx + bw * 0.88f, by), ImVec2(bx + bw, by + bh),
                         IM_COL32(76, 28, 28, 170), 4.0f * scale);
      if (mic_active && mic_level_smooth_ > 0.01f) {
        const float fill = bw * std::clamp(mic_level_smooth_, 0.0f, 1.0f);
        mdl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + std::min(fill, bw * 0.70f), by + bh),
                           kStatusGreen, 4.0f * scale);
        if (fill > bw * 0.70f) {
          mdl->AddRectFilled(ImVec2(bx + bw * 0.70f, by),
                             ImVec2(bx + std::min(fill, bw * 0.88f), by + bh), kStatusWarn, 0.0f);
        }
        if (fill > bw * 0.88f) {
          mdl->AddRectFilled(ImVec2(bx + bw * 0.88f, by), ImVec2(bx + fill, by + bh),
                             IM_COL32(245, 92, 92, 255), 4.0f * scale);
        }
      }
      ImGui::Dummy(ImVec2(mid_w, mh + 6.0f * scale));

      help_title = es ? "Dispositivo de canto" : "Singing Device";
      help_body = es ? "Habla frente al micrófono para probar la barra antes de cantar."
                     : "Speak into your mic to test the live meter before playing.";
      for (size_t i = 0; i < mic_labels.size(); ++i) {
        right_options.push_back({mic_labels[i], static_cast<int>(i) == cur_idx});
      }
    }
  }
  ImGui::Dummy(ImVec2(0.0f, 0.0f));
  ImGui::EndChild();

  dl->AddRectFilled(ImVec2(right_x, top_y), ImVec2(right_x + right_w, top_y + body_h),
                    IM_COL32(13, 19, 31, 215), 14.0f * scale);
  dl->AddRect(ImVec2(right_x, top_y), ImVec2(right_x + right_w, top_y + body_h), kBorderSoft,
              14.0f * scale);

  ImGui::SetCursorScreenPos(ImVec2(right_x + 18.0f * scale, top_y + 18.0f * scale));
  ImGui::BeginChild("##ControlsRight", ImVec2(right_w - 36.0f * scale, body_h - 36.0f * scale),
                    false, ImGuiWindowFlags_NoBackground);
  if (mono) {
    ImGui::PushFont(mono);
    ImGui::TextColored(ImVec4(0.80f, 0.90f, 1.0f, 0.90f), "%s", es ? "INFORMACIÓN" : "DETAILS");
    ImGui::PopFont();
  }
  ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
  if (bold) {
    ImGui::PushFont(bold);
    ImGui::SetWindowFontScale(1.25f);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.96f, 0.98f, 1.0f, 1.0f));
    ImGui::TextWrapped("%s", help_title.c_str());
    ImGui::PopStyleColor();
    ImGui::SetWindowFontScale(1.0f);
    ImGui::PopFont();
  }
  ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
  if (regular) {
    ImGui::PushFont(regular);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.75f, 0.84f, 0.93f, 0.95f));
    ImGui::TextWrapped("%s", help_body.c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();
  }
  if (!right_options.empty()) {
    ImGui::Dummy(ImVec2(0.0f, 12.0f * scale));
    if (mono) {
      ImGui::PushFont(mono);
      ImGui::TextColored(ImVec4(0.55f, 0.68f, 0.82f, 0.9f), "%s",
                         es ? "OPCIONES DETECTADAS" : "AVAILABLE OPTIONS");
      ImGui::PopFont();
    }
    ImGui::Dummy(ImVec2(0.0f, 4.0f * scale));
    ImDrawList* rdl = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < right_options.size(); ++i) {
      const auto& [opt_name, is_sel] = right_options[i];
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float rw = right_w - 38.0f * scale;
      const float rh = 28.0f * scale;
      if (selected_device_ == 5 && audio_) {
        const std::string oid = std::format("##mic_opt_{}", i);
        if (ImGui::InvisibleButton(oid.c_str(), ImVec2(rw, rh))) {
          auto& as = audio_->GetSettings();
          std::vector<std::string> vals = {"", "default"};
          for (const auto& d : rec_devices_) vals.push_back(d);
          if (i < vals.size()) {
            (void)as.usb_microphone_1.Set(rex::SettingLayer::kRuntime, vals[i]);
            if (cb_.save_settings) cb_.save_settings();
          }
        }
      } else if (selected_device_ == 0 && cb_.set_force_virtual_kinect) {
        const std::string oid = std::format("##kinect_opt_{}", i);
        if (ImGui::InvisibleButton(oid.c_str(), ImVec2(rw, rh))) {
          cb_.set_force_virtual_kinect(i == 1);
          if (cb_.save_settings) cb_.save_settings();
        }
      } else {
        ImGui::Dummy(ImVec2(rw, rh));
      }
      rdl->AddCircle(ImVec2(p.x + 8.0f * scale, p.y + rh * 0.5f), 5.5f * scale,
                     is_sel ? kAccentFill : kTextDim, 14, 1.5f);
      if (is_sel) {
        rdl->AddCircleFilled(ImVec2(p.x + 8.0f * scale, p.y + rh * 0.5f), 2.8f * scale,
                             kAccentFill, 10);
      }
      if (semibold) {
        std::string trunc = TruncateLabel(opt_name, 26);
        rdl->AddText(semibold, 13.0f * scale, ImVec2(p.x + 22.0f * scale, p.y + 6.0f * scale),
                     is_sel ? kTextPrimary : kTextMuted, trunc.c_str());
      }
    }
  }
  ImGui::Dummy(ImVec2(0.0f, 0.0f));
  ImGui::EndChild();
}

void LauncherHubDialog::DrawModsTab(float w, float h, float scale, bool es, ImFont* title_font,
                                    ImFont* bold, ImFont* semibold, ImFont* regular, ImFont* mono,
                                    const NavInput& nav) {
  if (nav.back) {
    active_tab_ = 0;
    return;
  }

  const int total_rows = 5 + static_cast<int>(mods_.size());
  if (nav.up) {
    mods_row_ = (mods_row_ + total_rows - 1) % total_rows;
    scroll_focus_into_view_ = true;
  } else if (nav.down) {
    mods_row_ = (mods_row_ + 1) % total_rows;
    scroll_focus_into_view_ = true;
  }

  const float top_y = 86.0f * scale;
  const float pad = 54.0f * scale;
  const float content_w = std::min(840.0f * scale, w - pad * 2.0f);
  const float content_h = h - top_y - 72.0f * scale;

  ImGui::SetCursorScreenPos(ImVec2(pad, top_y));
  ImGui::BeginChild("##ModsTab", ImVec2(content_w, content_h), false, ImGuiWindowFlags_NoBackground);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  {
    const ImVec2 hp = ImGui::GetCursorScreenPos();
    if (title_font) {
      dl->AddText(title_font, 30.0f * scale, hp, kTextPrimary,
                  es ? "Mods y Texturas HD" : "Mods & HD Textures");
    }
    if (regular) {
      dl->AddText(
          regular, 14.0f * scale, ImVec2(hp.x, hp.y + 40.0f * scale), kTextMuted,
          es ? "Carga mods de archivos del motor Yeti (mods/) sin alterar assets/ y packs HD (textures/)."
             : "Load Yeti file overlay mods (mods/) without touching assets/, plus HD texture packs.");
    }
    ImGui::Dummy(ImVec2(content_w, 72.0f * scale));
  }

  auto check_scroll = [&](int r) {
    if (mods_row_ == r && scroll_focus_into_view_) {
      ImGui::SetScrollHereY(0.5f);
      scroll_focus_into_view_ = false;
    }
  };

  const bool trig_action = nav.confirm || nav.left || nav.right;

  check_scroll(0);
  const bool ctex = cb_.get_custom_textures && cb_.get_custom_textures();
  if (DrawSwitchRow("m_tex",
                    es ? "Packs de texturas HD externos (textures/)" : "External HD Texture Packs",
                    ctex,
                    es ? "Reemplaza texturas por hash de 16 dígitos (.png/.dds/.jpg)"
                       : "Replaces textures by 16-hex-digit hash (.png/.dds/.jpg)",
                    content_w, scale, bold, regular, es, mods_row_ == 0) ||
      (mods_row_ == 0 && trig_action)) {
    if (cb_.set_custom_textures) cb_.set_custom_textures(!ctex);
  }

  check_scroll(1);
  const bool tdump = cb_.get_texture_dump && cb_.get_texture_dump();
  if (DrawSwitchRow("m_dump",
                    es ? "Volcar texturas del juego a DDS (texture_dump/)" : "Dump Game Textures to DDS",
                    tdump,
                    es ? "Actívalo solo cuando vayas a extraer texturas para crear un pack HD"
                       : "Enable only when extracting textures to author an HD pack",
                    content_w, scale, bold, regular, es, mods_row_ == 1) ||
      (mods_row_ == 1 && trig_action)) {
    if (cb_.set_texture_dump) cb_.set_texture_dump(!tdump);
  }

  ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
  check_scroll(2);
  if (DrawPillButton("##open_mods_dir", es ? "Abrir carpeta mods/" : "Open mods/ Folder",
                     ImVec2(190.0f * scale, 38.0f * scale), false, mods_row_ == 2, semibold,
                     13.5f * scale, 9.0f * scale) ||
      (mods_row_ == 2 && nav.confirm)) {
    if (cb_.open_mods_folder) cb_.open_mods_folder();
  }
  ImGui::SameLine(0.0f, 10.0f * scale);
  check_scroll(3);
  if (DrawPillButton("##open_tex_dir", es ? "Abrir carpeta textures/" : "Open textures/ Folder",
                     ImVec2(210.0f * scale, 38.0f * scale), false, mods_row_ == 3, semibold,
                     13.5f * scale, 9.0f * scale) ||
      (mods_row_ == 3 && nav.confirm)) {
    if (cb_.open_textures_folder) cb_.open_textures_folder();
  }
  ImGui::SameLine(0.0f, 10.0f * scale);
  check_scroll(4);
  if (DrawPillButton("##rescan_mods", es ? "Reescanear mods" : "Rescan Mods",
                     ImVec2(160.0f * scale, 38.0f * scale), false, mods_row_ == 4, semibold,
                     13.5f * scale, 9.0f * scale) ||
      (mods_row_ == 4 && nav.confirm)) {
    RefreshDevices();
  }

  ImGui::Dummy(ImVec2(0.0f, 14.0f * scale));
  if (mods_.empty()) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float eh = 112.0f * scale;
    dl->AddRectFilled(p, ImVec2(p.x + content_w, p.y + eh), kGlassCard, 12.0f * scale);
    dl->AddRect(p, ImVec2(p.x + content_w, p.y + eh), kBorderSoft, 12.0f * scale);
    if (bold && regular) {
      dl->AddText(bold, 15.0f * scale, ImVec2(p.x + 18.0f * scale, p.y + 18.0f * scale),
                  kTextPrimary,
                  es ? "No hay mods instalados todavía en mods/" : "No mods installed in mods/ yet");
      dl->AddText(regular, 13.0f * scale, ImVec2(p.x + 18.0f * scale, p.y + 44.0f * scale),
                  kTextMuted,
                  es ? "Crea una subcarpeta en mods/ con archivos del juego (Scripts, Data/PostureRecording,\n"
                       "Bink, Audio o paquetes .LIN) y aparecerá aquí lista para activar antes de jugar."
                     : "Place any mod subfolder under mods/ with replacement Scripts, PostureRecording,\n"
                       "Bink videos, Dare audio, or .LIN menu packages and toggle it here before playing.");
    }
    ImGui::Dummy(ImVec2(content_w, eh + 4.0f * scale));
  } else {
    const std::filesystem::path mod_dir =
        cb_.get_data_dir
            ? cb_.get_data_dir()
            : (cb_.get_exe_dir ? cb_.get_exe_dir() : std::filesystem::path());
    for (size_t i = 0; i < mods_.size(); ++i) {
      const int row_i = 5 + static_cast<int>(i);
      check_scroll(row_i);
      auto& mod = mods_[i];
      const std::string sub =
          mod.description.empty()
              ? (mod.author.empty() ? mod.folder_name
                                    : std::format("{} - {}", mod.author, mod.version))
              : mod.description;
      const std::string row_id = std::format("mod_row_{}", i);
      if (DrawSwitchRow(row_id.c_str(), mod.display_name.c_str(), mod.enabled, sub.c_str(),
                        content_w, scale, bold, regular, es, mods_row_ == row_i) ||
          (mods_row_ == row_i && trig_action)) {
        mod.enabled = !mod.enabled;
        if (!mod_dir.empty()) {
          mods::SaveModsState(mod_dir, mods_);
        }
      }
    }
  }
  (void)mono;
  ImGui::Dummy(ImVec2(0.0f, 0.0f));
  ImGui::EndChild();
}

void LauncherHubDialog::DrawSettingsTab(float w, float h, float scale, bool es, ImFont* title_font,
                                        ImFont* bold, ImFont* semibold, ImFont* regular,
                                        ImFont* mono, const NavInput& nav) {
  if (nav.back) {
    active_tab_ = 0;
    return;
  }
  if (nav.sec_prev) {
    settings_section_ = (settings_section_ + 7) % 8;
    settings_row_ = 0;
    scroll_focus_into_view_ = true;
  } else if (nav.sec_next) {
    settings_section_ = (settings_section_ + 1) % 8;
    settings_row_ = 0;
    scroll_focus_into_view_ = true;
  }

  const std::array<const char*, 8> sec_names = {
      "General",
      es ? "Pantalla" : "Display",
      es ? "Gráficos" : "Graphics",
      es ? "Efectos" : "Effects",
      "Audio",
      es ? "Partidas" : "Saves",
      es ? "Actualizaciones" : "Updates",
      es ? "Requisitos" : "Prerequisites",
  };
  const std::array<const char*, 8> sec_subtitles = {
      es ? "Perfil de jugador, idioma, comportamiento del launcher e interfaz."
         : "Player gamertag, language, launcher behavior, and UI options.",
      es ? "Ventana, resolución, formato panorámico Hor+, sincronía y HDR."
         : "Window mode, resolution, true Hor+ aspect ratio, sync, and HDR.",
      es ? "Qué dibuja el juego, a qué tamaño y cómo se amplía a tu pantalla."
         : "What the game draws, internal resolution, upscaling, and sharp filtering.",
      es ? "Desenfoque, partículas y reflejos del motor Yeti más oclusión XeGTAO."
         : "Live Yeti engine blur, particles, reflections, and modern XeGTAO occlusion.",
      es ? "Dispositivo de salida, volumen, sincronía musical y canales."
         : "Output device, master volume, anti-stutter song pacing, and channels.",
      es ? "Acceso directo a tus partidas guardadas, mods, texturas HD y caché."
         : "Quick access to save files, Yeti mods, HD textures, and shader cache.",
      es ? "Comprueba e instala nuevas versiones de Applehead Re-Experience."
         : "Check and install new versions of Applehead Re-Experience.",
      es ? "Verifica e instala Kinect SDK 1.8 / 2.0, VC++ x64, Vulkan y Motor IA."
         : "Check & install Kinect SDK 1.8 / 2.0, VC++ x64, Vulkan, and Webcam AI.",
  };

  std::vector<SettingsRowModel> rows;
  auto add_group = [&](const std::string& label, const std::string& note = {}) {
    SettingsRowModel g{};
    g.is_group = true;
    g.label = label;
    g.group_note = note;
    rows.push_back(std::move(g));
  };
  auto make_bool_opts = [&](bool rec_on, bool def_on) -> std::vector<OptionMeta> {
    return {
        {es ? "Desactivado" : "Off", !rec_on, !def_on},
        {es ? "Activado" : "On", rec_on, def_on},
    };
  };
  auto add_switch = [&](std::string id, std::string label, std::string eyebrow, std::string help,
                        bool val, bool def_val, bool rec_badge, bool dep, std::string dep_lbl,
                        std::function<void(bool)> setter) {
    SettingsRowModel m{};
    m.id = std::move(id);
    m.label = std::move(label);
    m.eyebrow = std::move(eyebrow);
    m.help = std::move(help);
    m.is_dependent = dep;
    m.depends_on_label = std::move(dep_lbl);
    m.is_recommended = rec_badge;
    m.current_opt = val ? 1 : 0;
    m.default_opt = def_val ? 1 : 0;
    m.is_modified = (m.current_opt != m.default_opt);
    m.value_text = val ? (es ? "Activado" : "On") : (es ? "Desactivado" : "Off");
    m.options = make_bool_opts(rec_badge, def_val);
    m.on_step = [val, setter](int) {
      if (setter) setter(!val);
    };
    m.on_set_opt = [setter](int opt) {
      if (setter) setter(opt != 0);
    };
    m.on_reset = [def_val, setter]() {
      if (setter) setter(def_val);
    };
    rows.push_back(std::move(m));
  };
  auto add_choice = [&](std::string id, std::string label, std::string eyebrow, std::string help,
                        int cur_idx, int def_idx, bool rec_badge, bool dep, std::string dep_lbl,
                        bool disabled, std::vector<OptionMeta> opts,
                        std::function<void(int)> setter) {
    const int n = static_cast<int>(opts.size());
    const int clamped = (n > 0) ? std::clamp(cur_idx, 0, n - 1) : 0;
    SettingsRowModel m{};
    m.id = std::move(id);
    m.label = std::move(label);
    m.eyebrow = std::move(eyebrow);
    m.help = std::move(help);
    m.is_dependent = dep;
    m.depends_on_label = std::move(dep_lbl);
    m.disabled = disabled;
    m.is_recommended = rec_badge;
    m.current_opt = clamped;
    m.default_opt = std::clamp(def_idx, 0, std::max(0, n - 1));
    m.is_modified = (m.current_opt != m.default_opt);
    m.value_text = (n > 0) ? opts[static_cast<size_t>(clamped)].label : "";
    m.options = std::move(opts);
    m.on_step = [clamped, n, setter](int delta) {
      if (n <= 0 || !setter) return;
      setter((clamped + delta + n) % n);
    };
    m.on_set_opt = [n, setter](int opt) {
      if (n <= 0 || !setter) return;
      setter(std::clamp(opt, 0, n - 1));
    };
    m.on_reset = [def_idx, n, setter]() {
      if (n <= 0 || !setter) return;
      setter(std::clamp(def_idx, 0, n - 1));
    };
    rows.push_back(std::move(m));
  };
  auto add_action = [&](std::string id, std::string label, std::string eyebrow, std::string help,
                        std::string val_lbl, std::function<void()> on_press) {
    SettingsRowModel m{};
    m.id = std::move(id);
    m.label = std::move(label);
    m.eyebrow = std::move(eyebrow);
    m.help = std::move(help);
    m.value_text = std::move(val_lbl);
    m.is_action = true;
    m.on_press = std::move(on_press);
    rows.push_back(std::move(m));
  };

  if (settings_section_ == 0) {
    const std::string cur_name = cb_.get_player_name ? cb_.get_player_name() : "User";
    add_group(es ? "PERFIL E IDIOMA" : "PROFILE & LANGUAGE");
    add_action("s_name", es ? "Nombre del jugador" : "Player Name (Gamertag)", "GENERAL",
               es ? "Se muestra en el menú principal y marcadores sin cambiar la carpeta de tus "
                    "partidas guardadas."
                  : "Shown on menus and leaderboards without changing your XUID save folder.",
               cur_name, [this, es]() { TriggerNameEdit(es); });

    static constexpr std::array<rex::i32, 8> kLangIds = {0, 5, 1, 4, 3, 6, 16, 11};
    const rex::i32 cur_lang = cb_.get_game_language ? cb_.get_game_language() : 0;
    int lidx = 0;
    for (int i = 0; i < 8; ++i) {
      if (kLangIds[static_cast<size_t>(i)] == cur_lang) lidx = i;
    }
    add_choice("s_lang", es ? "Idioma del juego" : "Game Language", "GENERAL",
               es ? "Idioma de menús, letras y subtítulos internos de Xbox 360."
                  : "Xbox 360 in-game menus and subtitle language.",
               lidx, 0, false, false, {}, false,
               {
                   {"Auto (Sistema)", true, true},
                   {"Español", false, false},
                   {"English", false, false},
                   {"Français", false, false},
                   {"Deutsch", false, false},
                   {"Italiano", false, false},
                   {"Nederlands", false, false},
                   {"Polski", false, false},
               },
               [this](int idx) {
                 if (cb_.set_game_language) {
                   cb_.set_game_language(kLangIds[static_cast<size_t>(idx)]);
                 }
               });

    add_group(es ? "LAUNCHER Y CONTROLES" : "LAUNCHER & CONTROLS");
    add_switch("s_skip", es ? "Entrar directo (saltar Hub)" : "Skip Hub on Launch",
               "GENERAL",
               es ? "Omite este launcher visual al iniciar. Puedes volver a activarlo desde F2."
                  : "Skips this visual hub on launch. Can be re-enabled anytime from F2.",
               cb_.get_skip_launcher ? cb_.get_skip_launcher() : false, false, false, false, {},
               [this](bool v) {
                 if (cb_.set_skip_launcher) cb_.set_skip_launcher(v);
               });
    add_switch("s_intro", es ? "Saltar intro automáticamente" : "Auto-Skip Intro Videos",
               "GENERAL",
               es ? "Avanza automáticamente del video inicial a la pantalla de título."
                  : "Automatically waves past the attract intro video.",
               cb_.get_auto_skip_intro ? cb_.get_auto_skip_intro() : false, false, false, false,
               {}, [this](bool v) {
                 if (cb_.set_auto_skip_intro) cb_.set_auto_skip_intro(v);
               });
    add_switch("s_nswap", es ? "A confirmar / B volver (Nintendo)" : "Nintendo A Confirm / B Back",
               "GENERAL",
               es ? "Adapta A/B en mandos Nintendo Switch Pro y Joy-Con dentro de menús y Launcher."
                  : "Matches Nintendo Switch Pro and Joy-Con A/B labels in menus and Hub.",
               cb_.get_nintendo_swap_ab ? cb_.get_nintendo_swap_ab() : true, true, true, false, {},
               [this](bool v) {
                 if (cb_.set_nintendo_swap_ab) cb_.set_nintendo_swap_ab(v);
               });
    add_switch("s_hud", es ? "Barra HUD e indicador de foco" : "On-Screen HUD & Focus Guide",
               "GENERAL",
               es ? "Muestra accesos arriba a la izquierda, foco en menús y FPS en pantalla."
                  : "Shows top-left icon shortcuts, menu focus guide, and FPS readout.",
               cb_.get_show_virtual_hud ? cb_.get_show_virtual_hud() : true, true, true, false, {},
               [this](bool v) {
                 if (cb_.set_show_virtual_hud) cb_.set_show_virtual_hud(v);
               });
    add_switch("s_quitp", es ? "Confirmar antes de salir" : "Quit Confirmation Prompt",
               "GENERAL",
               es ? "Pregunta antes de cerrar al pulsar Esc o B en el Menú Principal."
                  : "Prompts for confirmation when pressing Esc or B on the Main Menu.",
               cb_.get_quit_prompt ? cb_.get_quit_prompt() : true, true, true, false, {},
               [this](bool v) {
                 if (cb_.set_quit_prompt) cb_.set_quit_prompt(v);
               });
    add_switch("s_toasts", es ? "Avisos de logros" : "Achievement Notifications",
               "GENERAL",
               es ? "Muestra tarjetas en pantalla al desbloquear logros de Xbox 360."
                  : "Shows unlock banners when Xbox 360 achievements trigger.",
               cb_.get_achievement_toasts ? cb_.get_achievement_toasts() : true, true, true, false,
               {}, [this](bool v) {
                 if (cb_.set_achievement_toasts) cb_.set_achievement_toasts(v);
               });
  } else if (settings_section_ == 1) {
    const int dmode = cb_.get_display_mode ? cb_.get_display_mode() : 0;
    add_group(es ? "VENTANA Y PANTALLA" : "WINDOW & DISPLAY");
    add_choice("d_mode", es ? "Modo de pantalla" : "Display Mode",
               es ? "PANTALLA" : "DISPLAY",
               es ? "Ventana permite redimensionar libremente; Sin bordes llena el monitor con Alt+Tab instantáneo."
                  : "Windowed allows custom sizing; Borderless fills the display with instant Alt+Tab.",
               dmode, 0, false, false, {}, false,
               {
                   {es ? "Ventana" : "Windowed", false, true},
                   {es ? "Sin bordes" : "Borderless", true, false},
                   {es ? "Exclusiva" : "Exclusive", false, false},
               },
               [this](int idx) {
                 if (cb_.set_display_mode) cb_.set_display_mode(idx);
               });
    add_choice("d_res", es ? "Resolución de ventana" : "Window Size",
               es ? "PANTALLA" : "DISPLAY",
               es ? "Tamaño de salida de la ventana en píxeles (540p hasta 4K)."
                  : "Window dimensions in pixels (540p to 4K).",
               cb_.get_resolution_index ? cb_.get_resolution_index() : 1, 1, false, true,
               es ? "DEPENDE DE MODO VENTANA" : "REQUIRES WINDOWED", dmode != 0,
               {
                   {"960 x 540", false, false},     {"1280 x 720", false, true},
                   {"1366 x 768", false, false},    {"1600 x 900", false, false},
                   {"1920 x 1080", true, false},    {"2560 x 1080 (UW)", false, false},
                   {"2560 x 1440", false, false},   {"3440 x 1440 (UW)", false, false},
                   {"3840 x 2160 (4K)", false, false},
               },
               [this](int idx) {
                 if (cb_.set_resolution_index) cb_.set_resolution_index(idx);
               });
    add_choice("d_asp", es ? "Relación de aspecto (Hor+)" : "Aspect Ratio (Hor+)",
               es ? "PANTALLA" : "DISPLAY",
               es ? "Amplía el campo de visión 3D horizontal para quitar franjas negras en pantallas panorámicas y ultrawide."
                  : "Widens the 3D horizontal field of view to eliminate black bars on widescreen displays.",
               cb_.get_aspect_index ? cb_.get_aspect_index() : 0, 0, false, false, {}, false,
               {
                   {"Auto (16:9)", false, true},
                   {es ? "Llenar (Hor+)" : "Fill (Hor+)", true, false},
                   {"16:9", false, false},
                   {"16:10 (Hor+)", false, false},
                   {"21:9 Ultrawide", false, false},
                   {"32:9 Super UW", false, false},
                   {"4:3", false, false},
               },
               [this](int idx) {
                 if (cb_.set_aspect_index) cb_.set_aspect_index(idx);
               });

    add_group(es ? "FLUIDEZ Y COLOR" : "PACING & COLOR");
    add_switch("d_vsync", "V-Sync", es ? "PANTALLA" : "DISPLAY",
               es ? "Evita cortes horizontales y mantiene el ritmo exacto con la música."
                  : "Eliminates screen tearing and keeps audio/choreography synchronized.",
               cb_.get_vsync ? cb_.get_vsync() : true, true, true, false, {},
               [this](bool v) {
                 if (cb_.set_vsync) cb_.set_vsync(v);
               });
    add_choice("d_pres", es ? "Sincronización Vulkan" : "Vulkan Present Mode",
               es ? "PANTALLA" : "DISPLAY",
               es ? "FIFO evita tearing; Immediate entrega cada cuadro al instante para pantallas VRR / FreeSync / G-Sync."
                  : "FIFO prevents tearing; Immediate delivers frames instantly for VRR / FreeSync / G-Sync.",
               cb_.get_present_mode_index ? cb_.get_present_mode_index() : 0, 0, false, false, {},
               false,
               {
                   {"V-Sync (FIFO)", true, true},
                   {"Mailbox", false, false},
                   {"Immediate (VRR)", false, false},
               },
               [this](int idx) {
                 if (cb_.set_present_mode_index) cb_.set_present_mode_index(idx);
               });
    add_choice("d_fps", es ? "Límite de FPS" : "Frame Rate Limit",
               es ? "PANTALLA" : "DISPLAY",
               es ? "Fija un tope máximo de cuadros por segundo (útil en monitores de 120/144 Hz)."
                  : "Caps maximum frame rate (helpful on 120/144 Hz monitors).",
               cb_.get_frame_limit_index ? cb_.get_frame_limit_index() : 0, 0, false, false, {},
               false,
               {
                   {es ? "Sin límite" : "Uncapped", false, true},
                   {"30 FPS", false, false},
                   {"60 FPS", false, false},
                   {"75 FPS", false, false},
                   {"120 FPS", false, false},
                   {"144 FPS", false, false},
               },
               [this](int idx) {
                 if (cb_.set_frame_limit_index) cb_.set_frame_limit_index(idx);
               });
    add_choice("d_hdr", "HDR", es ? "PANTALLA" : "DISPLAY",
               es ? "Presenta Vulkan sobre DXGI Swapchain compatible con Windows 11 Auto HDR y NVIDIA RTX HDR."
                  : "Presents Vulkan over DXGI Swapchain for Windows 11 Auto HDR and NVIDIA RTX HDR.",
               cb_.get_hdr_index ? cb_.get_hdr_index() : 0, 0, false, false, {}, false,
               {
                   {es ? "Desactivado (SDR)" : "Off (SDR)", false, true},
                   {"Auto HDR / RTX HDR", false, false},
               },
               [this](int idx) {
                 if (cb_.set_hdr_index) cb_.set_hdr_index(idx);
               });
  } else if (settings_section_ == 2) {
    const int be_idx = cb_.get_gpu_backend_index ? cb_.get_gpu_backend_index() : 0;
    const bool is_native = (be_idx == 0);
    const int scaling_idx = cb_.get_scaling_index ? cb_.get_scaling_index() : 0;
    const int aa_idx = cb_.get_aa_index ? cb_.get_aa_index() : 0;
    const bool is_temporal_aa = (aa_idx >= 3);

    add_choice("g_be", es ? "Renderizador" : "Renderer", es ? "GRÁFICOS" : "GRAPHICS",
               es ? "NativeXRenderer corre nativamente en Vulkan (60 FPS, FSR 3.1, DLSS, XeGTAO y packs HD)."
                  : "NativeXRenderer runs natively on Vulkan (60 FPS, FSR 3.1, DLSS, XeGTAO & HD packs).",
               be_idx, 0, true, false, {}, false,
               {
                   {"NativeXRenderer", true, true},
                   {"Direct3D 12 (Xenos)", false, false},
                   {"Vulkan (Xenos)", false, false},
               },
               [this](int idx) {
                 if (cb_.set_gpu_backend_index) cb_.set_gpu_backend_index(idx);
               });
    add_choice("g_scale", es ? "Resolución interna" : "Internal Resolution",
               es ? "GRÁFICOS" : "GRAPHICS",
               es ? "A qué tamaño dibuja NativeXRenderer el juego. 720p (1.0x) es la consola; 1080p/1440p exige más GPU."
                  : "Size NativeXRenderer draws the stage at. 720p (1.0x) is console native.",
               cb_.get_render_scale_index ? cb_.get_render_scale_index() : 1, 1, false, false, {},
               !is_native,
               {
                   {es ? "Automática" : "Automatic", false, false},
                   {"720p (1.0x)", true, true},
                   {"900p (1.25x)", false, false},
                   {"1080p (1.5x)", false, false},
                   {"1440p (2.0x)", false, false},
               },
               [this](int idx) {
                 if (cb_.set_render_scale_index) cb_.set_render_scale_index(idx);
               });

    add_group(es ? "ESCALADO" : "SCALING",
              es ? "Solo con NativeXRenderer" : "NativeXRenderer only");
    add_choice("g_scal", es ? "Escalado" : "Scaling",
               es ? "ESCALADO" : "SCALING",
               es ? "Filtro para ampliar la imagen a tu ventana o monitor. NIS y FSR 1.0 realzan bordes."
                  : "Scaling filter to fit your screen. NIS and FSR 1.0 sharpen edges cleanly.",
               scaling_idx, 0, false, false, {}, !is_native,
               {
                   {"NIS (NVIDIA)", true, true},
                   {"FSR 1.0 (AMD)", false, false},
                   {es ? "Bilineal" : "Bilinear", false, false},
               },
               [this](int idx) {
                 if (cb_.set_scaling_index) cb_.set_scaling_index(idx);
               });
    add_choice("g_scene", es ? "Resolución baja para" : "Lower Resolution For",
               es ? "ESCALADO" : "SCALING",
               es ? "El mundo y los personajes se dibujan más pequeños y se amplían; el HUD, menús y letras siguen nítidos a resolución completa."
                  : "3D world and dancers draw smaller while HUD, menus, and text stay crisp at full resolution.",
               cb_.get_scene_scale_index ? cb_.get_scene_scale_index() : 0, 0, true, true,
               es ? "DEPENDE DE ESCALADO" : "DEPENDS ON SCALING", !is_native || is_temporal_aa,
               {
                   {es ? "Solo la escena 3D (100 %)" : "Full Image (100%)", true, true},
                   {es ? "Escena 3D al 85 %" : "3D Scene 85%", false, false},
                   {es ? "Escena 3D al 75 %" : "3D Scene 75%", false, false},
                   {es ? "Escena 3D al 67 % (+FPS)" : "3D Scene 67% (+FPS)", false, false},
               },
               [this](int idx) {
                 if (cb_.set_scene_scale_index) cb_.set_scene_scale_index(idx);
               });
    add_choice("g_sharp", es ? "Nitidez" : "Sharpness",
               es ? "ESCALADO" : "SCALING",
               es ? "Intensidad del filtro NIS / FSR RCAS para quitar el desenfoque del reescalado."
                  : "Sharpening strength for NIS / FSR RCAS output scaling.",
               cb_.get_sharpness_index ? cb_.get_sharpness_index() : 2, 2, false, true,
               es ? "DEPENDE DE ESCALADO" : "DEPENDS ON SCALING", !is_native,
               {
                   {es ? "Apagada (0 %)" : "Off (0%)", false, false},
                   {es ? "Baja (25 %)" : "Low (25%)", false, false},
                   {es ? "Media (50 %)" : "Medium (50%)", true, true},
                   {es ? "Alta (75 %)" : "High (75%)", false, false},
                   {es ? "Máxima (100 %)" : "Max (100%)", false, false},
               },
               [this](int idx) {
                 if (cb_.set_sharpness_index) cb_.set_sharpness_index(idx);
               });

    add_group(es ? "IMAGEN" : "IMAGE");
    add_choice("g_aa", "Antialiasing", es ? "IMAGEN" : "IMAGE",
               es ? "SMAA suaviza bordes sin perder nitidez. FSR 3.1 funciona en cualquier GPU; DLAA/DLSS requieren NVIDIA RTX."
                  : "SMAA smooths edges crisply. FSR 3.1 works on any GPU; DLAA/DLSS need NVIDIA RTX.",
               aa_idx, 0, false, false, {}, !is_native,
               {
                   {"SMAA", true, true},
                   {"FXAA", false, false},
                   {es ? "Desactivado" : "Off", false, false},
                   {"FSR 3.1 Native AA", false, false},
                   {"FSR 3.1 Quality", false, false},
                   {"FSR 3.1 Performance", false, false},
                   {"DLAA (RTX)", false, false},
                   {"DLSS Quality (RTX)", false, false},
                   {"DLSS Performance (RTX)", false, false},
               },
               [this](int idx) {
                 if (cb_.set_aa_index) cb_.set_aa_index(idx);
               });
    add_switch("g_fg", "Frame Generation (FSR 3.1)", es ? "IMAGEN" : "IMAGE",
               es ? "Genera cuadros intermedios con vectores de movimiento 3D (activa FSR 3.1 o DLSS arriba)."
                  : "Generates interpolated frames on high-refresh monitors (uses FSR 3.1 or DLSS).",
               cb_.get_frame_gen ? cb_.get_frame_gen() : false, false, false, false, {},
               [this](bool v) {
                 if (cb_.set_frame_gen) cb_.set_frame_gen(v);
               });
    add_choice("g_aniso", es ? "Filtrado anisotrópico" : "Anisotropic Filtering",
               es ? "IMAGEN" : "IMAGE",
               es ? "Mantiene el suelo reflejante del escenario totalmente nítido visto en ángulo."
                  : "Keeps reflective stage floors sharp at shallow viewing angles.",
               cb_.get_anisotropic_index ? cb_.get_anisotropic_index() : 3, 3, false, false, {},
               false,
               {
                   {es ? "Juego" : "Game", false, false},
                   {es ? "Desactivado" : "Off", false, false},
                   {"1x", false, false},
                   {"2x", false, true},
                   {"4x", true, false},
                   {"8x", false, false},
                   {"16x", false, false},
               },
               [this](int idx) {
                 if (cb_.set_anisotropic_index) cb_.set_anisotropic_index(idx);
               });
    add_choice("g_shad", es ? "Calidad de las sombras" : "Shadow Quality",
               es ? "IMAGEN" : "IMAGE",
               es ? "Multiplica la nitidez de los mapas de sombras sobre bailarines y pista."
                  : "Scales projected shadow map resolution independently.",
               cb_.get_shadow_scale_index ? cb_.get_shadow_scale_index() : 0, 0, false, false, {},
               !is_native,
               {
                   {"Original", false, true},
                   {"1.5x", false, false},
                   {"2.0x", true, false},
                   {"3.0x", false, false},
                   {"4.0x (Ultra)", false, false},
               },
               [this](int idx) {
                 if (cb_.set_shadow_scale_index) cb_.set_shadow_scale_index(idx);
               });
    add_choice("g_lod", es ? "Nitidez de texturas (LOD Bias)" : "Texture Sharpness (LOD Bias)",
               es ? "IMAGEN" : "IMAGE",
               es ? "Pide mipmaps de mayor definición en trajes y escenario 3D."
                  : "Biases 3D mipmaps toward sharper character and stage detail.",
               cb_.get_lod_bias_index ? cb_.get_lod_bias_index() : 0, 0, false, false, {},
               !is_native,
               {
                   {"Original (0.0)", false, true},
                   {es ? "Más nítida (-0.5)" : "Sharper (-0.5)", true, false},
                   {es ? "Máxima (-1.0)" : "Maximum (-1.0)", false, false},
               },
               [this](int idx) {
                 if (cb_.set_lod_bias_index) cb_.set_lod_bias_index(idx);
               });
    add_action("g_opt60", es ? "Aplicar preset 60 FPS (iGPU / Laptop)" : "Optimize 60 FPS (iGPU)",
               es ? "OPTIMIZACIÓN" : "OPTIMIZATION",
               es ? "Configura 720p + SMAA + NIS + sombras base y post-FX ligero para 60 FPS estables."
                  : "Sets 720p + SMAA + NIS + fast post-FX for locked 60 FPS on laptops.",
               es ? "Aplicar ahora" : "Apply Now", [this]() {
                 if (cb_.apply_low_spec_60fps) cb_.apply_low_spec_60fps();
               });
  } else if (settings_section_ == 3) {
    add_group(es ? "POST-PROCESO Y PARTICULAS (EN VIVO)" : "POST-PROCESS & PARTICLES (LIVE)");
    add_choice("e_blur", es ? "Post-procesado y Blur" : "Post-Processing & Blur",
               es ? "EFECTOS YETI" : "YETI EFFECTS",
               es ? "Controla en vivo el bloom y desenfoque del motor Yeti sin afectar los elementos visibles ni causar pantalla blanca."
                  : "Adjusts Yeti engine bloom and blur safely live without blanking the scene.",
               cb_.get_yeti_blur_index ? cb_.get_yeti_blur_index() : 0, 0, false, false, {}, false,
               {
                   {"Original", false, true},
                   {es ? "Reducido (Más nítido)" : "Reduced (Sharper)", true, false},
                   {es ? "Sin Blur / Bloom (+FPS)" : "Blur & Bloom Off (+FPS)", false, false},
               },
               [this](int idx) {
                 if (cb_.set_yeti_blur_index) cb_.set_yeti_blur_index(idx);
               });
    add_choice("e_part", es ? "Partículas de escenario" : "Stage Particles",
               es ? "EFECTOS YETI" : "YETI EFFECTS",
               es ? "Reduce chispas, humo y efectos aditivos para estabilizar 60 FPS en temas pesados como Ghosts."
                  : "Controls sparks, smoke, and additive VFX to lock 60 FPS on heavy stages.",
               cb_.get_yeti_particles_index ? cb_.get_yeti_particles_index() : 2, 2, false, false,
               {}, false,
               {
                   {es ? "Apagadas (+Máx FPS)" : "Off (+Max FPS)", false, false},
                   {es ? "Reducidas 50 % (+FPS)" : "Reduced 50% (+FPS)", false, false},
                   {"Normal", true, true},
                   {"Ultra", false, false},
               },
               [this](int idx) {
                 if (cb_.set_yeti_particles_index) cb_.set_yeti_particles_index(idx);
               });
    add_switch("e_refl", es ? "Reflejos del suelo (Yeti)" : "Planar Floor Reflections",
               es ? "EFECTOS YETI" : "YETI EFFECTS",
               es ? "Activa o desactiva en vivo la pasada planar de reflejos en pista."
                  : "Live toggle for the planar stage floor reflection pass.",
               cb_.get_yeti_reflections ? cb_.get_yeti_reflections() : true, true, true, false, {},
               [this](bool v) {
                 if (cb_.set_yeti_reflections) cb_.set_yeti_reflections(v);
               });

    add_group(es ? "ILUMINACIÓN MODERNA (NATIVEXRENDERER)" : "MODERN LIGHTING (NATIVEXRENDERER)");
    add_choice("e_ao", es ? "Oclusión ambiental (XeGTAO)" : "Ambient Occlusion (XeGTAO)",
               es ? "OCLUSIÓN AMBIENTAL" : "AMBIENT OCCLUSION",
               es ? "Añade sombras de contacto Intel XeGTAO en pliegues y vestuario dentro de NativeXRenderer."
                  : "Adds modern Intel XeGTAO crevice & contact shadows in NativeXRenderer.",
               cb_.get_ao_index ? cb_.get_ao_index() : 0, 0, false, false, {}, false,
               {
                   {es ? "Desactivada" : "Off", false, true},
                   {es ? "Baja" : "Low", false, false},
                   {es ? "Media" : "Medium", true, false},
                   {es ? "Alta" : "High", false, false},
                   {"Ultra", false, false},
               },
               [this](int idx) {
                 if (cb_.set_ao_index) cb_.set_ao_index(idx);
               });
  } else if (settings_section_ == 4) {
    std::vector<std::string> out_vals = {""};
    std::vector<OptionMeta> out_opts = {
        {es ? "Predeterminado de Windows" : "Windows Default", true, true},
    };
    for (const auto& d : playback_devices_) {
      out_vals.push_back(d);
      out_opts.push_back({TruncateLabel(d, 28), false, false});
    }
    const std::string cur_out =
        cb_.get_audio_output_device ? cb_.get_audio_output_device() : "";
    int oidx = 0;
    for (size_t i = 0; i < out_vals.size(); ++i) {
      if (out_vals[i] == cur_out) {
        oidx = static_cast<int>(i);
        break;
      }
    }
    add_group(es ? "SALIDA Y ESTABILIDAD" : "OUTPUT & TIMING");
    add_choice("a_dev", es ? "Dispositivo de salida" : "Output Device", "AUDIO",
               es ? "Altavoces, audífonos o pantalla HDMI donde suena la música del juego."
                  : "Playback speakers, headphones, or HDMI display.",
               oidx, 0, false, false, {}, false, std::move(out_opts),
               [this, out_vals](int idx) {
                 if (cb_.set_audio_output_device && idx >= 0 &&
                     static_cast<size_t>(idx) < out_vals.size()) {
                   cb_.set_audio_output_device(out_vals[static_cast<size_t>(idx)]);
                 }
               });
    add_choice("a_vol", es ? "Volumen maestro" : "Master Volume", "AUDIO",
               es ? "Nivel general de salida (0 % a 150 %)." : "Master volume level (0% to 150%).",
               cb_.get_volume_index ? cb_.get_volume_index() : 10, 10, false, false, {}, false,
               {
                   {"0 %", false, false},   {"10 %", false, false},  {"20 %", false, false},
                   {"30 %", false, false},  {"40 %", false, false},  {"50 %", false, false},
                   {"60 %", false, false},  {"70 %", false, false},  {"80 %", false, false},
                   {"90 %", false, false},  {"100 %", true, true},   {"120 %", false, false},
                   {"150 %", false, false},
               },
               [this](int idx) {
                 if (cb_.set_volume_index) cb_.set_volume_index(idx);
               });
    add_choice("a_mode", es ? "Estabilidad y sincronía" : "Audio Stability", "AUDIO",
               es ? "'Sin cortes' activa prioridad Pro Audio y 12 frames para evitar chasquidos en canciones."
                  : "'Stable' enables Pro Audio priority and 12-frame buffering against music stutter.",
               cb_.get_audio_mode_index ? cb_.get_audio_mode_index() : 0, 0, true, false, {}, false,
               {
                   {es ? "Sin cortes" : "Stable", true, true},
                   {es ? "Equilibrado" : "Balanced", false, false},
                   {es ? "Baja latencia (WASAPI)" : "Low Latency", false, false},
               },
               [this](int idx) {
                 if (cb_.set_audio_mode_index) cb_.set_audio_mode_index(idx);
               });
    add_choice("a_ch", es ? "Canales de salida" : "Output Channels", "AUDIO",
               es ? "Automático (5.1 si tu equipo soporta), Estéreo o Mono."
                  : "Auto (5.1 on surround), Stereo, or Mono.",
               cb_.get_audio_channels_index ? cb_.get_audio_channels_index() : 0, 0, false, false,
               {}, false,
               {
                   {es ? "Automático" : "Auto", true, true},
                   {es ? "Estéreo" : "Stereo", false, false},
                   {"Mono", false, false},
               },
               [this](int idx) {
                 if (cb_.set_audio_channels_index) cb_.set_audio_channels_index(idx);
               });
    add_action("a_mic", es ? "Configurar micrófono de canto" : "Configure Singing Mic", "AUDIO",
               es ? "Salta a la pestaña Controles -> Micrófono con el medidor dBFS en vivo."
                  : "Jumps to Controls -> Microphone with live dBFS meter.",
               es ? "Ir ahora" : "Open", [this]() {
                 active_tab_ = 1;
                 selected_device_ = 5;
                 controls_pane_ = 1;
                 controls_row_ = 0;
               });
  } else if (settings_section_ == 5) {
    add_group(es ? "CARPETAS DE USUARIO" : "USER FOLDERS");
    add_action("f_saves", es ? "Carpeta de partidas guardadas" : "Save Data Folder",
               es ? "PARTIDAS" : "SAVES",
               es ? "Abre user/ donde se almacenan tus perfiles, puntuaciones y logros."
                  : "Opens user/ containing profiles, high scores, and achievements.",
               es ? "Abrir" : "Open", [this]() {
                 if (cb_.open_saves_folder) cb_.open_saves_folder();
               });
    add_action("f_logs", es ? "Carpeta de registros (logs)" : "Logs Folder",
               es ? "PARTIDAS" : "SAVES",
               es ? "Abre logs/ para revisar diagnósticos o adjuntar en reportes."
                  : "Opens logs/ for diagnostics and bug reports.",
               es ? "Abrir" : "Open", [this]() {
                 if (cb_.open_logs_folder) cb_.open_logs_folder();
               });
    add_action("f_mods", es ? "Carpeta de mods Yeti (mods/)" : "Yeti Mods Folder",
               es ? "PARTIDAS" : "SAVES",
               es ? "Abre mods/ para instalar modificaciones de pistas, videos o menú .LIN."
                  : "Opens mods/ to install stage, video, or .LIN menu mods.",
               es ? "Abrir" : "Open", [this]() {
                 if (cb_.open_mods_folder) cb_.open_mods_folder();
               });
    add_action("f_tex", es ? "Carpeta de texturas HD (textures/)" : "HD Textures Folder",
               es ? "PARTIDAS" : "SAVES",
               es ? "Abre textures/ para colocar packs HD nombrados por hash de 16 dígitos."
                  : "Opens textures/ for 16-hex-hash HD texture packs.",
               es ? "Abrir" : "Open", [this]() {
                 if (cb_.open_textures_folder) cb_.open_textures_folder();
               });
    add_group(es ? "COPIA Y MANTENIMIENTO" : "GAME COPY & MAINTENANCE");
    const auto groot = cb_.get_game_root ? cb_.get_game_root() : std::filesystem::path();
    const std::string copy_badge = cb_.get_game_copy_badge ? cb_.get_game_copy_badge() : std::string();
    const std::string copy_err = cb_.get_game_copy_error ? cb_.get_game_copy_error() : std::string();
    std::string copy_desc = es ? std::format("Actual: {}", rex::string::PathToUTF8(groot))
                               : std::format("Current: {}", rex::string::PathToUTF8(groot));
    if (!copy_err.empty()) {
      copy_desc = copy_err + "\n" + copy_desc;
    } else if (!copy_badge.empty()) {
      copy_desc = copy_badge + "\n" + copy_desc;
    }
    add_action("f_game", es ? "Cambiar carpeta del juego" : "Change Game Folder",
               es ? "PARTIDAS" : "SAVES", copy_desc, es ? "Carpeta" : "Folder", [this]() {
                 if (cb_.pick_game_root) cb_.pick_game_root();
               });
    add_action("f_iso",
               es ? "Seleccionar archivo de copia (.iso / GOD)"
                  : "Select Game Copy File (.iso / GOD)",
               es ? "PARTIDAS" : "SAVES",
               es ? "Admite imagenes .iso de Xbox 360, paquetes GOD/SVOD o Default.xex. Los archivos .zip/.rar deben descomprimirse primero."
                  : "Supports Xbox 360 .iso images, GOD/SVOD packages, or Default.xex. Extract .zip/.rar archives first.",
               es ? "Archivo" : "Browse", [this]() {
                 if (cb_.pick_game_file) cb_.pick_game_file();
               });
    add_action("f_cache", es ? "Limpiar caché de shaders" : "Clear Shader Cache",
               es ? "PARTIDAS" : "SAVES",
               es ? "Elimina solo user/cache/shaders y native_x_renderer sin tocar partidas."
                  : "Deletes only shader caches while preserving all save data.",
               cache_cleared_feedback_ ? (es ? "Listo" : "Cleared") : (es ? "Limpiar" : "Clear"),
               [this]() {
                 if (cb_.clear_shader_cache) {
                   cb_.clear_shader_cache();
                   cache_cleared_feedback_ = true;
                 }
               });
  } else if (settings_section_ == 6) {
    const auto up = updater_.GetSnapshot();
    add_group(es ? "ACTUALIZACIONES AUTOMATICAS" : "AUTO-UPDATES");
    if (up.phase == applehead::updater::UpdatePhase::kManagedByLauncher) {
      add_action("u_rl", "RecompLauncher / QuiverLauncher", es ? "ACTUALIZACIONES" : "UPDATES",
                 es ? "El launcher externo gestiona las descargas e integridad de esta instalación."
                    : "Your external launcher manages updates and integrity automatically.",
                 es ? "Gestionado" : "Managed", nullptr);
    } else if (up.phase == applehead::updater::UpdatePhase::kUpdateAvailable &&
               !up.asset_url.empty()) {
      add_action("u_dl", es ? "Descargar e instalar actualización" : "Download & Install Update",
                 es ? "ACTUALIZACIONES" : "UPDATES",
                 es ? std::format("Nueva versión {} disponible en GitHub.", up.latest_tag)
                    : std::format("New release {} available on GitHub.", up.latest_tag),
                 up.latest_tag, [this]() {
                   if (cb_.get_exe_dir) updater_.StartDownloadAndStage(cb_.get_exe_dir());
                 });
    } else if (up.phase == applehead::updater::UpdatePhase::kReadyToRestart) {
      add_action("u_ap", es ? "Aplicar actualización y reiniciar" : "Apply Update & Restart",
                 es ? "ACTUALIZACIONES" : "UPDATES",
                 es ? "La actualización se descargó y está lista para aplicarse."
                    : "The update has been staged and is ready to install.",
                 es ? "Reiniciar" : "Restart", [this]() {
                   if (cb_.get_exe_dir && updater_.LaunchStagedUpdateAndQuit(cb_.get_exe_dir())) {
                     action_ = HubAction::kQuit;
                   }
                 });
    } else {
      const std::string cur_lbl =
          (up.phase == applehead::updater::UpdatePhase::kChecking)
              ? (es ? "Buscando..." : "Checking...")
              : ((up.phase == applehead::updater::UpdatePhase::kDownloading)
                     ? std::format("{} %", up.progress_percent)
                     : (es ? "Buscar ahora" : "Check Now"));
      const std::string sub =
          (up.phase == applehead::updater::UpdatePhase::kError)
              ? up.error_message
              : (es ? std::format("Versión actual: {}", APPLEHEAD_VERSION_STR)
                    : std::format("Current version: {}", APPLEHEAD_VERSION_STR));
      add_action("u_chk", es ? "Buscar actualización en GitHub" : "Check GitHub Releases",
                 es ? "ACTUALIZACIONES" : "UPDATES", sub, cur_lbl,
                 [this]() { updater_.StartBackgroundCheck(); });
    }
  } else {
    add_group(es ? "COMPONENTES DE SISTEMA Y SDKs" : "SYSTEM RUNTIMES & OFFICIAL SDKs");
    const auto plist = applehead::prereqs::GetStatuses(es);
    for (const auto& pr : plist) {
      std::string val_str;
      switch (pr.state) {
        case applehead::prereqs::PrereqState::kInstalled:
          val_str = es ? "Instalado" : "Installed";
          break;
        case applehead::prereqs::PrereqState::kNotApplicable:
          val_str = es ? "Solo Windows" : "Windows only";
          break;
        case applehead::prereqs::PrereqState::kDownloading:
          val_str = std::format("{} %", pr.progress_pct);
          break;
        case applehead::prereqs::PrereqState::kInstalling:
          val_str = es ? "Instalando..." : "Installing...";
          break;
        case applehead::prereqs::PrereqState::kError:
          val_str = es ? "Reintentar" : "Retry";
          break;
        default:
          val_str = pr.can_auto_install ? (es ? "Instalar" : "Install")
                                        : (es ? "Sitio oficial" : "Official Site");
          break;
      }
      const std::string help_txt =
          pr.required_note +
          (pr.detail_msg.empty() ? std::string() : ("\n" + pr.detail_msg)) +
          "\nURL: " + pr.official_url;
      add_action(std::format("req_{}", static_cast<int>(pr.id)), pr.name, pr.category, help_txt,
                 val_str, [pid = pr.id, can_dl = pr.can_auto_install, st_val = pr.state]() {
                   if (can_dl && st_val != applehead::prereqs::PrereqState::kNotApplicable) {
                     applehead::prereqs::StartInstallOrDownload(pid);
                   } else {
                     applehead::prereqs::OpenOfficialPage(pid);
                   }
                 });
    }
    add_group(es ? "COMPROBACION Y ENLACES" : "VERIFICATION & LINKS");
    add_action("req_refresh",
               es ? "Volver a verificar requisitos ahora" : "Re-check Installed SDKs Now",
               es ? "DIAGNOSTICO" : "DIAGNOSTICS",
               es ? "Escanea System32, Registro de Windows, Vulkan y carpeta webcam_ai."
                  : "Scans System32, Windows Registry, Vulkan loader, and webcam_ai folder.",
               es ? "Verificar" : "Verify", [this, es]() {
                 applehead::prereqs::RefreshAll(es);
                 RefreshDevices();
               });
    add_action("req_web_v1",
               es ? "Abrir pagina oficial Microsoft Kinect SDK 1.8"
                  : "Open Microsoft Kinect SDK 1.8 Page",
               "KINECT V1", "https://www.microsoft.com/en-us/download/details.aspx?id=40278",
               es ? "Abrir" : "Open",
               []() { applehead::prereqs::OpenOfficialPage(applehead::prereqs::PrereqId::kKinectSdk18); });
    add_action("req_web_v2",
               es ? "Abrir pagina oficial Microsoft Kinect SDK 2.0"
                  : "Open Microsoft Kinect SDK 2.0 Page",
               "KINECT V2", "https://www.microsoft.com/en-us/download/details.aspx?id=44561",
               es ? "Abrir" : "Open",
               []() { applehead::prereqs::OpenOfficialPage(applehead::prereqs::PrereqId::kKinectSdk20); });
  }

  std::vector<int> interactive_indices;
  int modified_count = 0;
  for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
    if (!rows[static_cast<size_t>(i)].is_group) {
      interactive_indices.push_back(i);
      if (rows[static_cast<size_t>(i)].is_modified) {
        ++modified_count;
      }
    }
  }
  if (!interactive_indices.empty()) {
    settings_row_ =
        std::clamp(settings_row_, 0, static_cast<int>(interactive_indices.size()) - 1);
  } else {
    settings_row_ = 0;
  }

  if (!interactive_indices.empty()) {
    if (nav.up) {
      const int n = static_cast<int>(interactive_indices.size());
      settings_row_ = (settings_row_ + n - 1) % n;
      scroll_focus_into_view_ = true;
    } else if (nav.down) {
      const int n = static_cast<int>(interactive_indices.size());
      settings_row_ = (settings_row_ + 1) % n;
      scroll_focus_into_view_ = true;
    }

    auto& focused_row = rows[static_cast<size_t>(interactive_indices[static_cast<size_t>(settings_row_)])];
    if (!focused_row.disabled) {
      if (focused_row.is_action) {
        if (nav.confirm && focused_row.on_press) {
          focused_row.on_press();
        }
      } else {
        if (nav.left && focused_row.on_step) {
          focused_row.on_step(-1);
        } else if ((nav.right || nav.confirm) && focused_row.on_step) {
          focused_row.on_step(1);
        } else if (nav.reset && focused_row.on_reset) {
          focused_row.on_reset();
        }
      }
    }
  }

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float top_y = 84.0f * scale;
  const float pad = 44.0f * scale;
  const float body_h = h - top_y - 70.0f * scale;
  const float left_w = 220.0f * scale;
  const float right_w = 305.0f * scale;
  const float mid_w = std::max(360.0f * scale, w - pad * 2.0f - left_w - right_w - 36.0f * scale);
  const float left_x = pad;
  const float mid_x = left_x + left_w + 18.0f * scale;
  const float right_x = mid_x + mid_w + 18.0f * scale;

  {
    const auto fam = applehead::nui::GetControllerGlyphFamily();
    const char* lz = (fam != applehead::nui::ControllerGlyphFamily::kKeyboard) ? "LT" : "Z";
    const char* rz = (fam != applehead::nui::ControllerGlyphFamily::kKeyboard) ? "RT" : "C";
    float kw = 20.0f * scale;
    const float ky = top_y + 4.0f * scale;
    DrawKeyCap(dl, ImVec2(left_x + 4.0f * scale, ky), 20.0f * scale, lz, mono, 11.0f * scale,
               scale, &kw);
    const char* sec_hdr = es ? "SECCIONES" : "SECTIONS";
    const ImVec2 shsz = mono ? mono->CalcTextSizeA(11.5f * scale, FLT_MAX, 0.0f, sec_hdr)
                             : ImGui::CalcTextSize(sec_hdr);
    const float sx = left_x + 12.0f * scale + kw;
    if (mono) {
      dl->AddText(mono, 11.5f * scale, ImVec2(sx, ky + 3.0f * scale), kTextDim, sec_hdr);
    }
    DrawKeyCap(dl, ImVec2(sx + shsz.x + 8.0f * scale, ky), 20.0f * scale, rz, mono, 11.0f * scale,
               scale);

    for (int i = 0; i < 8; ++i) {
      const float ry = top_y + 38.0f * scale + static_cast<float>(i) * 44.0f * scale;
      const float rw = left_w - 6.0f * scale;
      const float rh = 38.0f * scale;
      const bool sel = (settings_section_ == i);
      ImGui::SetCursorScreenPos(ImVec2(left_x, ry));
      const std::string sid = std::format("##sec_btn_{}", i);
      if (ImGui::InvisibleButton(sid.c_str(), ImVec2(rw, rh))) {
        settings_section_ = i;
        settings_row_ = 0;
        scroll_focus_into_view_ = true;
      }
      const bool hov = ImGui::IsItemHovered();
      if (sel || hov) {
        dl->AddRectFilled(ImVec2(left_x, ry), ImVec2(left_x + rw, ry + rh),
                          sel ? kGlassSectionActive : IM_COL32(24, 36, 56, 175), 9.0f * scale);
      }
      if (sel) {
        dl->AddRect(ImVec2(left_x, ry), ImVec2(left_x + rw, ry + rh), kBorderAccent, 9.0f * scale,
                    0, 1.3f);
      }
      const ImU32 icol = sel ? kAccentFill : (hov ? kTextPrimary : kTextMuted);
      DrawSectionVectorIcon(dl, i, ImVec2(left_x + 20.0f * scale, ry + rh * 0.5f), 7.5f * scale,
                            icol, scale);
      if (semibold) {
        dl->AddText(semibold, 14.5f * scale, ImVec2(left_x + 38.0f * scale, ry + 10.5f * scale),
                    sel ? kTextPrimary : (hov ? kTextPrimary : kTextMuted), sec_names[i]);
      }
    }
  }

  ImGui::SetCursorScreenPos(ImVec2(mid_x, top_y));
  ImGui::BeginChild("##SettingsMid", ImVec2(mid_w, body_h), false, ImGuiWindowFlags_NoBackground);
  ImDrawList* mdl = ImGui::GetWindowDrawList();
  {
    const ImVec2 hp = ImGui::GetCursorScreenPos();
    if (title_font) {
      mdl->AddText(title_font, 32.0f * scale, hp, kTextPrimary, sec_names[settings_section_]);
    }
    if (regular) {
      mdl->AddText(regular, 13.5f * scale, ImVec2(hp.x, hp.y + 39.0f * scale), kTextMuted,
                   sec_subtitles[settings_section_]);
    }
    if (modified_count > 0) {
      const std::string mod_txt =
          es ? std::format("{} {}", modified_count, modified_count == 1 ? "cambio" : "cambios")
             : std::format("{} {}", modified_count, modified_count == 1 ? "change" : "changes");
      const ImVec2 msz = regular ? regular->CalcTextSizeA(12.5f * scale, FLT_MAX, 0.0f, mod_txt.c_str())
                                 : ImGui::CalcTextSize(mod_txt.c_str());
      const float tx = hp.x + mid_w - 10.0f * scale - msz.x;
      const float ty = hp.y + 40.0f * scale;
      mdl->AddCircleFilled(ImVec2(tx - 10.0f * scale, ty + msz.y * 0.55f), 3.6f * scale,
                           kAccentFill, 10);
      if (regular) {
        mdl->AddText(regular, 12.5f * scale, ImVec2(tx, ty), kTextMuted, mod_txt.c_str());
      }
    }
    ImGui::Dummy(ImVec2(mid_w, 68.0f * scale));
  }

  int active_item_cursor = 0;
  for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
    const auto& r = rows[static_cast<size_t>(i)];
    if (r.is_group) {
      ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
      const ImVec2 gp = ImGui::GetCursorScreenPos();
      const float gh = 22.0f * scale;
      if (mono) {
        mdl->AddText(mono, 11.0f * scale, ImVec2(gp.x + 6.0f * scale, gp.y + 4.0f * scale),
                     kTextDim, r.label.c_str());
        if (!r.group_note.empty()) {
          const ImVec2 lsz = mono->CalcTextSizeA(11.0f * scale, FLT_MAX, 0.0f, r.label.c_str());
          if (regular) {
            mdl->AddText(regular, 11.5f * scale,
                         ImVec2(gp.x + 18.0f * scale + lsz.x, gp.y + 3.5f * scale), kTextDim,
                         r.group_note.c_str());
          }
        }
      }
      ImGui::Dummy(ImVec2(mid_w - 12.0f * scale, gh));
      continue;
    }

    const int my_inter_idx = active_item_cursor++;
    const bool is_focused = (settings_row_ == my_inter_idx);
    if (is_focused && scroll_focus_into_view_) {
      ImGui::SetScrollHereY(0.5f);
      scroll_focus_into_view_ = false;
    }

    const float row_w = mid_w - 10.0f * scale;
    const float row_h = 44.0f * scale;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + row_w, p0.y + row_h);

    const std::string bid = std::format("##setrow_{}_{}", settings_section_, my_inter_idx);
    const bool clicked = ImGui::InvisibleButton(bid.c_str(), ImVec2(row_w, row_h));
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) {
      settings_row_ = my_inter_idx;
    }

    if (is_focused) {
      mdl->AddRectFilled(p0, p1, IM_COL32(28, 43, 66, 224), 10.0f * scale);
      mdl->AddRect(p0, p1, kBorderFocus, 10.0f * scale, 0, 1.8f);
    } else if (hovered) {
      mdl->AddRectFilled(p0, p1, IM_COL32(22, 33, 52, 165), 10.0f * scale);
      mdl->AddRect(p0, p1, kBorderSoft, 10.0f * scale, 0, 1.0f);
    }

    float text_x = p0.x + 14.0f * scale;
    if (r.is_dependent) {
      const float lx0 = p0.x + 22.0f * scale;
      const float ly0 = p0.y + row_h * 0.28f;
      const float ly1 = p0.y + row_h * 0.56f;
      const float lx1 = p0.x + 31.0f * scale;
      const ImU32 lcol = r.disabled ? IM_COL32(120, 140, 168, 120) : kTextDim;
      mdl->AddLine(ImVec2(lx0, ly0), ImVec2(lx0, ly1), lcol, 1.4f * scale);
      mdl->AddLine(ImVec2(lx0, ly1), ImVec2(lx1, ly1), lcol, 1.4f * scale);
      text_x = p0.x + 42.0f * scale;
    }

    const ImU32 lbl_col = r.disabled ? kTextDim : kTextPrimary;
    if (bold) {
      const ImVec2 lsz = bold->CalcTextSizeA(15.0f * scale, FLT_MAX, 0.0f, r.label.c_str());
      mdl->AddText(bold, 15.0f * scale, ImVec2(text_x, p0.y + (row_h - lsz.y) * 0.5f), lbl_col,
                   r.label.c_str());
    }

    std::string val_disp =
        r.is_action ? r.value_text
                    : (is_focused && !r.disabled ? std::format("<  {}  >", r.value_text)
                                                 : r.value_text);
    const ImVec2 vsz =
        bold ? bold->CalcTextSizeA(14.5f * scale, FLT_MAX, 0.0f, val_disp.c_str())
             : ImGui::CalcTextSize(val_disp.c_str());
    const float vx = p1.x - 16.0f * scale - vsz.x;
    const float vy = p0.y + (row_h - vsz.y) * 0.5f;
    const ImU32 val_col =
        r.disabled ? kTextDim : (is_focused ? kTextPrimary : (r.is_modified ? kAccentFill : kTextMuted));
    if (bold) {
      mdl->AddText(bold, 14.5f * scale, ImVec2(vx, vy), val_col, val_disp.c_str());
    }

    float badge_right_x = vx - 12.0f * scale;
    if (r.is_modified && !r.disabled) {
      mdl->AddCircleFilled(ImVec2(badge_right_x, p0.y + row_h * 0.5f), 3.6f * scale, kAccentFill,
                           10);
      badge_right_x -= 14.0f * scale;
    }
    if (r.is_recommended) {
      DrawBadgePill(mdl, ImVec2(badge_right_x, p0.y + row_h * 0.5f), true,
                    es ? "RECOMENDADO" : "RECOMMENDED", kBadgeBg, kBadgeText, 0, mono,
                    10.0f * scale, scale);
    }

    if (clicked && !r.disabled) {
      settings_row_ = my_inter_idx;
      if (r.is_action) {
        if (r.on_press) r.on_press();
      } else if (r.on_step) {
        const float mx = ImGui::GetIO().MousePos.x;
        if (is_focused && mx >= vx && mx < vx + vsz.x * 0.36f) {
          r.on_step(-1);
        } else {
          r.on_step(1);
        }
      }
    } else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !r.disabled &&
               r.on_step) {
      r.on_step(-1);
    }

    ImGui::Dummy(ImVec2(0.0f, 3.0f * scale));
  }
  ImGui::Dummy(ImVec2(0.0f, 0.0f));
  ImGui::EndChild();

  dl->AddRectFilled(ImVec2(right_x, top_y), ImVec2(right_x + right_w, top_y + body_h),
                    IM_COL32(13, 19, 31, 218), 14.0f * scale);
  dl->AddRect(ImVec2(right_x, top_y), ImVec2(right_x + right_w, top_y + body_h), kBorderSoft,
              14.0f * scale);

  ImGui::SetCursorScreenPos(ImVec2(right_x + 20.0f * scale, top_y + 20.0f * scale));
  ImGui::BeginChild("##SettingsRight", ImVec2(right_w - 40.0f * scale, body_h - 40.0f * scale),
                    false, ImGuiWindowFlags_NoBackground);
  if (!interactive_indices.empty()) {
    const auto& sel =
        rows[static_cast<size_t>(interactive_indices[static_cast<size_t>(settings_row_)])];
    const std::string eye =
        sel.depends_on_label.empty()
            ? sel.eyebrow
            : std::format("{} - {}", sel.eyebrow, sel.depends_on_label);
    if (mono) {
      ImGui::PushFont(mono);
      ImGui::TextColored(ImVec4(0.80f, 0.90f, 1.0f, 0.92f), "%s", eye.c_str());
      ImGui::PopFont();
    }
    ImGui::Dummy(ImVec2(0.0f, 4.0f * scale));
    if (bold) {
      ImGui::PushFont(bold);
      ImGui::SetWindowFontScale(1.30f);
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.96f, 0.98f, 1.0f, 1.0f));
      ImGui::TextWrapped("%s", sel.label.c_str());
      ImGui::PopStyleColor();
      ImGui::SetWindowFontScale(1.0f);
      ImGui::PopFont();
    }
    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
    if (regular) {
      ImGui::PushFont(regular);
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.76f, 0.85f, 0.94f, 0.95f));
      ImGui::TextWrapped("%s", sel.help.c_str());
      ImGui::PopStyleColor();
      ImGui::PopFont();
    }

    if (!sel.options.empty()) {
      ImGui::Dummy(ImVec2(0.0f, 14.0f * scale));
      if (mono) {
        ImGui::PushFont(mono);
        ImGui::TextColored(ImVec4(0.55f, 0.68f, 0.82f, 0.92f), "%s",
                           es ? "OPCIONES  -  < > PARA CAMBIAR" : "OPTIONS  -  < > TO CHANGE");
        ImGui::PopFont();
      }
      ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
      ImDrawList* rdl = ImGui::GetWindowDrawList();
      const float ow = right_w - 42.0f * scale;
      for (int oi = 0; oi < static_cast<int>(sel.options.size()); ++oi) {
        const auto& opt = sel.options[static_cast<size_t>(oi)];
        const bool is_cur = (sel.current_opt == oi);
        const ImVec2 op0 = ImGui::GetCursorScreenPos();
        const float oh = 36.0f * scale;
        const ImVec2 op1(op0.x + ow, op0.y + oh);
        const std::string oid = std::format("##optpill_{}_{}", sel.id, oi);
        const bool oclick = ImGui::InvisibleButton(oid.c_str(), ImVec2(ow, oh));
        const bool ohov = ImGui::IsItemHovered();

        if (is_cur) {
          rdl->AddRectFilled(op0, op1, IM_COL32(28, 45, 70, 235), 8.0f * scale);
          rdl->AddRect(op0, op1, kBorderAccent, 8.0f * scale, 0, 1.3f);
        } else if (ohov) {
          rdl->AddRectFilled(op0, op1, IM_COL32(22, 34, 52, 180), 8.0f * scale);
          rdl->AddRect(op0, op1, kBorderSoft, 8.0f * scale, 0, 1.0f);
        }

        const ImVec2 rc(op0.x + 15.0f * scale, op0.y + oh * 0.5f);
        rdl->AddCircle(rc, 5.8f * scale, is_cur ? kAccentFill : kTextDim, 14, 1.6f);
        if (is_cur) {
          rdl->AddCircleFilled(rc, 2.8f * scale, kAccentFill, 10);
        }

        float rx = op1.x - 8.0f * scale;
        if (opt.is_default) {
          float bw = 0.0f;
          DrawBadgePill(rdl, ImVec2(rx, op0.y + oh * 0.5f), true,
                        es ? "PREDETERMINADO" : "DEFAULT", IM_COL32(22, 32, 48, 220), kTextMuted,
                        kTagBorder, mono, 9.0f * scale, scale, &bw);
          rx -= bw + 6.0f * scale;
        }
        if (opt.recommended) {
          float rw = 0.0f;
          DrawBadgePill(rdl, ImVec2(rx, op0.y + oh * 0.5f), true,
                        es ? "RECOMENDADO" : "RECOMMENDED", kBadgeBg, kBadgeText, 0, mono,
                        9.0f * scale, scale, &rw);
          rx -= rw + 6.0f * scale;
        }

        if (semibold) {
          const float label_x0 = op0.x + 29.0f * scale;
          const float max_label_w = std::max(32.0f * scale, rx - label_x0);
          std::string lbl = opt.label;
          ImVec2 tsz = semibold->CalcTextSizeA(13.0f * scale, FLT_MAX, 0.0f, lbl.c_str());
          if (tsz.x > max_label_w && lbl.size() > 3u) {
            while (lbl.size() > 3u) {
              while (!lbl.empty() && (static_cast<unsigned char>(lbl.back()) & 0xC0u) == 0x80u) {
                lbl.pop_back();
              }
              if (!lbl.empty()) {
                lbl.pop_back();
              }
              const std::string cand = lbl + "...";
              tsz = semibold->CalcTextSizeA(13.0f * scale, FLT_MAX, 0.0f, cand.c_str());
              if (tsz.x <= max_label_w) {
                lbl = cand;
                break;
              }
            }
          }
          rdl->PushClipRect(ImVec2(label_x0, op0.y), ImVec2(label_x0 + max_label_w, op1.y), true);
          rdl->AddText(semibold, 13.0f * scale,
                       ImVec2(label_x0, op0.y + (oh - tsz.y) * 0.5f),
                       is_cur ? kTextPrimary : kTextMuted, lbl.c_str());
          rdl->PopClipRect();
        }

        if (oclick && !sel.disabled && sel.on_set_opt) {
          sel.on_set_opt(oi);
        }
        ImGui::Dummy(ImVec2(0.0f, 4.0f * scale));
      }
    }
  }
  ImGui::Dummy(ImVec2(0.0f, 0.0f));
  ImGui::EndChild();
}

void LauncherHubDialog::DrawFooterBar(float w, float h, float scale, bool es, ImFont* semibold,
                                      ImFont* mono) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float fy = h - 38.0f * scale;
  if (mono) {
    dl->AddText(mono, 12.0f * scale, ImVec2(44.0f * scale, fy), kTextDim,
                "APPLEHEAD RE-EXPERIENCE - " APPLEHEAD_VERSION_STR);
  }
  const auto fam = applehead::nui::GetControllerGlyphFamily();
  const bool swap_ab = (fam == applehead::nui::ControllerGlyphFamily::kNintendo) &&
                       cb_.get_nintendo_swap_ab && cb_.get_nintendo_swap_ab();
  const char* hints = nullptr;
  if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
    hints = es ? "[Cruceta] Navegar   [X] Cambiar   [Cuadrado] Restablecer   [Circulo] Atras"
               : "[D-Pad] Navigate   [X] Change   [Square] Reset   [Circle] Back";
  } else if (fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
    hints = es ? (swap_ab
                      ? "[Cruceta] Navegar   [A] Cambiar   [Y] Restablecer   [B] Atras"
                      : "[Cruceta] Navegar   [B] Cambiar   [X] Restablecer   [A] Atras")
               : (swap_ab
                      ? "[D-Pad] Navigate   [A] Change   [Y] Reset   [B] Back"
                      : "[D-Pad] Navigate   [B] Change   [X] Reset   [A] Back");
  } else if (fam == applehead::nui::ControllerGlyphFamily::kXbox ||
             fam == applehead::nui::ControllerGlyphFamily::kGeneric) {
    hints = es ? "[Cruceta] Navegar   [A] Cambiar   [X] Restablecer   [B] Atras"
               : "[D-Pad] Navigate   [A] Change   [X] Reset   [B] Back";
  } else {
    hints = es ? "[Flechas] Navegar   [Enter] Cambiar   [F] Restablecer   [Esc] Atras"
               : "[Arrows] Navigate   [Enter] Change   [F] Reset   [Esc] Back";
  }
  if (semibold && hints) {
    const ImVec2 hsz = semibold->CalcTextSizeA(13.0f * scale, FLT_MAX, 0.0f, hints);
    dl->AddText(semibold, 13.0f * scale, ImVec2(w - 44.0f * scale - hsz.x, fy - 1.0f * scale),
                kTextMuted, hints);
  }
}

}
