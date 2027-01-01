#include "launcher_hub.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <format>

#include <imgui.h>

#include <rex/logging/log_category.h>
#include <rex/setting.h>
#include <rex/string/text.h>
#include <rex/ui/style.h>

#include "kinect_nui_bridge.h"
#include "version.h"

namespace applehead::hub {

namespace {

constexpr ImU32 kBgTop = IM_COL32(8, 12, 20, 255);
constexpr ImU32 kBgBottom = IM_COL32(13, 21, 35, 255);
constexpr ImU32 kGlassCard = IM_COL32(18, 27, 42, 224);
constexpr ImU32 kGlassCardActive = IM_COL32(28, 43, 66, 240);
constexpr ImU32 kBorderSoft = IM_COL32(205, 231, 255, 40);
constexpr ImU32 kBorderAccent = IM_COL32(205, 231, 255, 195);
constexpr ImU32 kAccentFill = IM_COL32(205, 231, 255, 255);
constexpr ImU32 kAccentHover = IM_COL32(230, 244, 255, 255);
constexpr ImU32 kOnAccent = IM_COL32(11, 21, 34, 255);
constexpr ImU32 kTextPrimary = IM_COL32(245, 249, 253, 255);
constexpr ImU32 kTextMuted = IM_COL32(174, 196, 220, 235);
constexpr ImU32 kTextDim = IM_COL32(126, 150, 178, 220);
constexpr ImU32 kStatusGreen = IM_COL32(102, 224, 158, 255);
constexpr ImU32 kStatusIce = IM_COL32(166, 216, 255, 255);
constexpr ImU32 kStatusWarn = IM_COL32(250, 200, 110, 255);

constexpr std::array<double, 5> kMicGains = {-12.0, -6.0, 0.0, 6.0, 12.0};
constexpr std::array<const char*, 5> kMicGainLabels = {"-12 dB", "-6 dB", "0 dB", "+6 dB", "+12 dB"};

bool DrawPillButton(const char* id, const char* label, const ImVec2& size, bool primary,
                    ImFont* font, float font_px, float rounding, bool play_icon = false) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  const bool clicked = ImGui::InvisibleButton(id, size);
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();

  ImU32 bg = primary ? (active ? kAccentFill : (hovered ? kAccentHover : kAccentFill))
                     : (active ? IM_COL32(42, 62, 92, 245)
                               : (hovered ? IM_COL32(32, 48, 72, 235) : kGlassCard));
  ImU32 border = primary ? IM_COL32(255, 255, 255, hovered ? 255 : 180)
                         : (hovered ? kBorderAccent : kBorderSoft);
  ImU32 txt_col = primary ? kOnAccent : kTextPrimary;

  const ImVec2 pmax(pos.x + size.x, pos.y + size.y);
  dl->AddRectFilled(pos, pmax, bg, rounding);
  dl->AddRect(pos, pmax, border, rounding, 0, primary && hovered ? 2.2f : 1.3f);

  const ImVec2 tsz = font ? font->CalcTextSizeA(font_px, FLT_MAX, 0.0f, label)
                          : ImGui::CalcTextSize(label);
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
                    bool* out_hovered = nullptr) {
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

  dl->AddRectFilled(pos, pmax, hovered ? kGlassCardActive : kGlassCard, 10.0f * scale);
  dl->AddRect(pos, pmax, hovered ? kBorderAccent : kBorderSoft, 10.0f * scale, 0,
              hovered ? 1.5f : 1.0f);

  const float label_px = 15.0f * scale;
  const float hint_px = 12.0f * scale;
  const float pad_x = 16.0f * scale;
  const float text_y = (hint && *hint) ? (pos.y + 9.0f * scale) : (pos.y + (h - label_px) * 0.5f);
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
    dl->AddText(bold, 14.5f * scale, ImVec2(vx, vy), hovered ? kAccentHover : kAccentFill,
                val_str.c_str());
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
                   float scale, ImFont* bold, ImFont* regular, bool es,
                   bool* out_hovered = nullptr) {
  int delta = 0;
  const char* vtext = value ? (es ? "Activado" : "On") : (es ? "Desactivado" : "Off");
  return DrawStepperRow(id, label, vtext, hint, width, scale, bold, regular, delta, out_hovered);
}

}

void LauncherHubDialog::Bind(rex::ui::IUISystem* ui, rex::apu::IAudioSystem* audio,
                             HubCallbacks callbacks) {
  ui_ = ui;
  audio_ = audio;
  cb_ = std::move(callbacks);
  action_ = HubAction::kStillOpen;
  active_tab_ = 0;
  selected_device_ = 0;
  focused_mic_row_ = 0;
  cache_cleared_feedback_ = false;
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
  ReleasePreviewMic();
  ui_ = nullptr;
  audio_ = nullptr;
  cb_ = {};
}

void LauncherHubDialog::RefreshDevices() {
  kinect_count_ = applehead::nui::ProbePhysicalKinectCount();
  rec_devices_.clear();
  if (audio_) {
    rec_devices_ = audio_->ListRecordingDevices();
  }
  if (cb_.get_exe_dir) {
    mods_ = mods::ScanMods(cb_.get_exe_dir());
  }
  last_hw_poll_ = std::chrono::steady_clock::now();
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
  const rex::u32 only =
      static_cast<rex::u32>(std::clamp<rex::i32>(as.usb_microphone_1_channel.Get(), 0,
                                                 static_cast<rex::i32>(ch)));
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

  const auto now = std::chrono::steady_clock::now();
  if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last_hw_poll_).count() >= 4000) {
    kinect_count_ = applehead::nui::ProbePhysicalKinectCount();
    if (audio_) {
      rec_devices_ = audio_->ListRecordingDevices();
    }
    last_hw_poll_ = now;
  }

  const bool es = cb_.is_spanish ? cb_.is_spanish() : true;
  const bool has_game = cb_.has_valid_game_root ? cb_.has_valid_game_root() : true;

  const bool want_mic_preview = has_game && !ui_->IsSettingsMenuOpen() &&
                                (active_tab_ == 0 || (active_tab_ == 1 && selected_device_ == 3));
  EnsureMicPreviewState(want_mic_preview);
  PollMicPreviewLevel();

  const float w = io.DisplaySize.x;
  const float h = io.DisplaySize.y;
  const float scale = std::clamp(h / 720.0f, 0.80f, 1.85f);

  ImFont* title_font = ui_->GetDialogFont(rex::ui::DialogFont::kTitle);
  ImFont* bold_font = ui_->GetDialogFont(rex::ui::DialogFont::kBold);
  ImFont* semi_font = ui_->GetDialogFont(rex::ui::DialogFont::kSemiBold);
  ImFont* reg_font = ui_->GetDialogFont(rex::ui::DialogFont::kRegular);
  ImFont* mono_font = ui_->GetDialogFont(rex::ui::DialogFont::kMono);

  if (!ui_->IsSettingsMenuOpen() && !ui_->IsAnyOverlayVisible()) {
    if (has_game) {
      if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) {
        active_tab_ = (active_tab_ + 5) % 6;
      } else if (ImGui::IsKeyPressed(ImGuiKey_E, false)) {
        active_tab_ = (active_tab_ + 1) % 6;
      } else if (active_tab_ == 1 && ImGui::IsKeyPressed(ImGuiKey_DownArrow, false)) {
        selected_device_ = (selected_device_ + 1) % 4;
      } else if (active_tab_ == 1 && ImGui::IsKeyPressed(ImGuiKey_UpArrow, false)) {
        selected_device_ = (selected_device_ + 3) % 4;
      } else if (active_tab_ == 0 && ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
        ReleasePreviewMic();
        if (cb_.save_settings) cb_.save_settings();
        action_ = HubAction::kPlay;
        return false;
      }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
      if (active_tab_ != 0) {
        active_tab_ = 0;
      } else {
        ReleasePreviewMic();
        action_ = HubAction::kQuit;
        return false;
      }
    }
  }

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

    dl->AddCircleFilled(ImVec2(w * 0.78f, h * 0.28f), h * 0.52f, IM_COL32(150, 205, 255, 18), 48);
    dl->AddCircleFilled(ImVec2(w * 0.78f, h * 0.28f), h * 0.28f, IM_COL32(205, 232, 255, 20), 40);

    dl->AddLine(ImVec2(w * 0.42f, -40.0f), ImVec2(w * 1.05f, h + 40.0f),
                IM_COL32(205, 231, 255, 16), 90.0f * scale);
    dl->AddLine(ImVec2(w * 1.02f, -40.0f), ImVec2(w * 0.36f, h + 40.0f),
                IM_COL32(180, 220, 255, 14), 70.0f * scale);

    dl->AddLine(ImVec2(40.0f * scale, h - 54.0f * scale),
                ImVec2(w - 40.0f * scale, h - 54.0f * scale), IM_COL32(205, 231, 255, 32), 1.0f);

    if (!has_game) {
      DrawOnboarding(w, h, scale, es, title_font, bold_font, semi_font, reg_font);
    } else {
      DrawTopBar(w, scale, es, bold_font, semi_font, mono_font);

      switch (active_tab_) {
        case 0:
          DrawHomeTab(w, h, scale, es, title_font, bold_font, semi_font, reg_font, mono_font);
          break;
        case 1:
          DrawControlsTab(w, h, scale, es, title_font, bold_font, semi_font, reg_font, mono_font);
          break;
        case 2:
          DrawGraphicsTab(w, h, scale, es, title_font, bold_font, semi_font, reg_font);
          break;
        case 3:
          DrawAudioTab(w, h, scale, es, title_font, bold_font, semi_font, reg_font);
          break;
        case 4:
          DrawModsTab(w, h, scale, es, title_font, bold_font, semi_font, reg_font, mono_font);
          break;
        case 5:
        default:
          DrawSettingsTab(w, h, scale, es, title_font, bold_font, semi_font, reg_font);
          break;
      }

      DrawFooterBar(w, h, scale, es, semi_font, mono_font);
    }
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

  const std::array<const char*, 6> tabs = {
      es ? "Inicio" : "Home",     es ? "Controles" : "Controls",
      es ? "Gráficos" : "Graphics", "Audio",
      "Mods",                     es ? "Ajustes" : "Settings",
  };

  float cur_x = left_x + 36.0f * scale;
  std::array<float, 6> tab_w{};
  for (size_t i = 0; i < tabs.size(); ++i) {
    const ImVec2 tsz = semibold ? semibold->CalcTextSizeA(14.5f * scale, FLT_MAX, 0.0f, tabs[i])
                                : ImGui::CalcTextSize(tabs[i]);
    tab_w[i] = tsz.x + 28.0f * scale;
    cur_x += tab_w[i] + 4.0f * scale;
  }
  const float nav_total_w = (cur_x - left_x) + 34.0f * scale;

  dl->AddRectFilled(ImVec2(left_x, top_y), ImVec2(left_x + nav_total_w, top_y + pill_h),
                    IM_COL32(14, 21, 34, 220), pill_h * 0.5f);
  dl->AddRect(ImVec2(left_x, top_y), ImVec2(left_x + nav_total_w, top_y + pill_h), kBorderSoft,
              pill_h * 0.5f, 0, 1.2f);

  const float qx = left_x + 12.0f * scale;
  const float qy = top_y + 9.0f * scale;
  const float qsz = 22.0f * scale;
  dl->AddRect(ImVec2(qx, qy), ImVec2(qx + qsz, qy + qsz), kBorderSoft, 5.0f * scale);
  if (mono) {
    dl->AddText(mono, 12.0f * scale, ImVec2(qx + 6.5f * scale, qy + 4.0f * scale), kTextDim, "Q");
  }

  float tx = left_x + 40.0f * scale;
  for (int i = 0; i < 6; ++i) {
    const bool selected = (active_tab_ == i);
    ImGui::SetCursorScreenPos(ImVec2(tx, top_y + 4.0f * scale));
    const std::string bid = std::format("##navtab_{}", i);
    const bool clicked = ImGui::InvisibleButton(bid.c_str(), ImVec2(tab_w[i], pill_h - 8.0f * scale));
    const bool hovered = ImGui::IsItemHovered();
    if (clicked) {
      active_tab_ = i;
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

  const float ex = left_x + nav_total_w - 32.0f * scale;
  dl->AddRect(ImVec2(ex, qy), ImVec2(ex + qsz, qy + qsz), kBorderSoft, 5.0f * scale);
  if (mono) {
    dl->AddText(mono, 12.0f * scale, ImVec2(ex + 6.5f * scale, qy + 4.0f * scale), kTextDim, "E");
  }

  const bool force_virt = cb_.get_force_virtual_kinect && cb_.get_force_virtual_kinect();
  const bool real_active = !force_virt && kinect_count_ > 0;
  const std::string sensor_txt =
      real_active ? (es ? "Kinect v1 conectado" : "Kinect v1 Connected")
                  : (es ? "Virtual Kinect (Mouse)" : "Virtual Kinect (Mouse)");
  const std::string player_name = cb_.get_player_name ? cb_.get_player_name() : "User";
  const std::string profile_txt = player_name.empty() ? "User" : player_name;

  const ImVec2 prof_sz =
      bold ? bold->CalcTextSizeA(14.0f * scale, FLT_MAX, 0.0f, profile_txt.c_str())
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
  const char initial[2] = {static_cast<char>(std::toupper(static_cast<unsigned char>(profile_txt[0]))), 0};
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

  const ImVec2 sens_sz =
      semibold ? semibold->CalcTextSizeA(13.5f * scale, FLT_MAX, 0.0f, sensor_txt.c_str())
               : ImGui::CalcTextSize(sensor_txt.c_str());
  const float sens_w = sens_sz.x + 40.0f * scale;
  const float sens_x = prof_x - 10.0f * scale - sens_w;

  ImGui::SetCursorScreenPos(ImVec2(sens_x, top_y));
  const bool sens_click = ImGui::InvisibleButton("##sensor_chip", ImVec2(sens_w, pill_h));
  const bool sens_hov = ImGui::IsItemHovered();
  dl->AddRectFilled(ImVec2(sens_x, top_y), ImVec2(sens_x + sens_w, top_y + pill_h),
                    sens_hov ? kGlassCardActive : kGlassCard, pill_h * 0.5f);
  dl->AddRect(ImVec2(sens_x, top_y), ImVec2(sens_x + sens_w, top_y + pill_h),
              sens_hov ? kBorderAccent : kBorderSoft, pill_h * 0.5f);
  dl->AddCircleFilled(ImVec2(sens_x + 17.0f * scale, top_y + pill_h * 0.5f), 4.5f * scale,
                      real_active ? kStatusGreen : kStatusIce, 12);
  if (semibold) {
    dl->AddText(semibold, 13.5f * scale,
                ImVec2(sens_x + 29.0f * scale, top_y + (pill_h - sens_sz.y) * 0.5f), kTextPrimary,
                sensor_txt.c_str());
  }
  if (sens_click) {
    active_tab_ = 1;
    selected_device_ = real_active ? 0 : 1;
  }
}

void LauncherHubDialog::DrawOnboarding(float w, float h, float scale, bool es, ImFont* title_font,
                                       ImFont* bold, ImFont* semibold, ImFont* regular) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float lx = 72.0f * scale;
  float y = h * 0.17f;

  if (semibold) {
    dl->AddText(semibold, 13.0f * scale, ImVec2(lx, y), kAccentFill,
                es ? "PRIMER ARRANQUE - APPLEHEAD RE-EXPERIENCE" : "FIRST LAUNCH - APPLEHEAD RE-EXPERIENCE");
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

  const float cw = std::min(520.0f * scale, w - lx * 2.0f);
  const float ch = 112.0f * scale;
  dl->AddRectFilled(ImVec2(lx, y), ImVec2(lx + cw, y + ch), kGlassCard, 12.0f * scale);
  dl->AddRect(ImVec2(lx, y), ImVec2(lx + cw, y + ch), kBorderSoft, 12.0f * scale);
  if (bold && regular) {
    dl->AddText(bold, 15.0f * scale, ImVec2(lx + 20.0f * scale, y + 18.0f * scale), kTextPrimary,
                es ? "Carpeta extraída con Default.xex" : "Extracted folder with Default.xex");
    dl->AddText(regular, 13.5f * scale, ImVec2(lx + 20.0f * scale, y + 42.0f * scale), kTextDim,
                es ? "El launcher no incluye archivos del juego. Usa tu copia legal."
                   : "No game files are bundled. Provide your own legal copy.");
    dl->AddText(regular, 13.5f * scale, ImVec2(lx + 20.0f * scale, y + 70.0f * scale), kAccentFill,
                es ? "También compatible con paquetes GOD/SVOD e imágenes .iso"
                   : "Also compatible with GOD/SVOD packages and .iso disc images");
  }
  y += ch + 28.0f * scale;

  ImGui::SetCursorScreenPos(ImVec2(lx, y));
  if (DrawPillButton("##pick_game_btn", es ? "Seleccionar carpeta del juego" : "Select Game Folder",
                     ImVec2(280.0f * scale, 50.0f * scale), true, bold, 16.0f * scale,
                     25.0f * scale)) {
    if (cb_.pick_game_root && cb_.pick_game_root()) {
      RefreshDevices();
    }
  }
  ImGui::SameLine(0.0f, 14.0f * scale);
  if (DrawPillButton("##quit_onboard", es ? "Salir" : "Exit",
                     ImVec2(110.0f * scale, 50.0f * scale), false, semibold, 15.0f * scale,
                     25.0f * scale)) {
    action_ = HubAction::kQuit;
  }
}

void LauncherHubDialog::DrawHomeTab(float w, float h, float scale, bool es, ImFont* title_font,
                                    ImFont* bold, ImFont* semibold, ImFont* regular, ImFont* mono) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float lx = 58.0f * scale;
  float y = 112.0f * scale;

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
  const char* backend_tag = (backend == "d3d12") ? "DIRECT3D 12 - XENOS"
                            : (backend == "vulkan") ? "VULKAN - XENOS"
                                                    : "NATIVEXRENDERER - VULKAN";
  const std::string meta = std::format("{}  -  {}", APPLEHEAD_VERSION_STR, backend_tag);
  if (mono) {
    dl->AddText(mono, 13.0f * scale, ImVec2(lx, y), kTextDim, meta.c_str());
  }
  y += 30.0f * scale;

  const auto up_snap = updater_.GetSnapshot();
  if (up_snap.phase == applehead::updater::UpdatePhase::kUpdateAvailable ||
      up_snap.phase == applehead::updater::UpdatePhase::kReadyToRestart) {
    const float bw = 540.0f * scale;
    const float bh = 38.0f * scale;
    ImGui::SetCursorScreenPos(ImVec2(lx, y));
    if (ImGui::InvisibleButton("##upd_home_banner", ImVec2(bw, bh))) {
      active_tab_ = 5;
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

  if (cb_.has_pending_restart && cb_.has_pending_restart()) {
    const float bw = 540.0f * scale;
    const float bh = 40.0f * scale;
    dl->AddRectFilled(ImVec2(lx, y), ImVec2(lx + bw, y + bh), IM_COL32(45, 38, 20, 225),
                      10.0f * scale);
    dl->AddRect(ImVec2(lx, y), ImVec2(lx + bw, y + bh), kStatusWarn, 10.0f * scale);
    if (semibold) {
      dl->AddText(semibold, 13.5f * scale, ImVec2(lx + 14.0f * scale, y + 11.0f * scale),
                  kStatusWarn,
                  es ? "Cambiaste ajustes de motor/render: pulsa 'Aplicar y relanzar'."
                     : "Startup engine setting changed: click 'Apply & Relaunch'.");
    }
    y += bh + 16.0f * scale;
  }

  ImGui::SetCursorScreenPos(ImVec2(lx, y));
  const bool need_relaunch = cb_.has_pending_restart && cb_.has_pending_restart();
  if (need_relaunch) {
    if (DrawPillButton("##relaunch_btn", es ? "Aplicar y relanzar" : "Apply & Relaunch",
                       ImVec2(230.0f * scale, 56.0f * scale), true, bold, 17.5f * scale,
                       28.0f * scale)) {
      ReleasePreviewMic();
      if (cb_.save_settings) cb_.save_settings();
      action_ = HubAction::kRestart;
      return;
    }
    ImGui::SameLine(0.0f, 12.0f * scale);
    if (DrawPillButton("##play_btn_sec", es ? "Jugar ahora" : "Play Now",
                       ImVec2(165.0f * scale, 56.0f * scale), false, bold, 16.0f * scale,
                       28.0f * scale)) {
      ReleasePreviewMic();
      if (cb_.save_settings) cb_.save_settings();
      action_ = HubAction::kPlay;
      return;
    }
  } else {
    if (DrawPillButton("##play_btn", es ? "Jugar" : "Play",
                       ImVec2(215.0f * scale, 58.0f * scale), true, bold, 19.0f * scale,
                       29.0f * scale,  true)) {
      ReleasePreviewMic();
      if (cb_.save_settings) cb_.save_settings();
      action_ = HubAction::kPlay;
      return;
    }
  }
  ImGui::SameLine(0.0f, 12.0f * scale);
  if (DrawPillButton("##home_controls_btn", es ? "Kinect y Micrófono" : "Kinect & Mic",
                     ImVec2(185.0f * scale, 56.0f * scale), false, semibold, 15.0f * scale,
                     28.0f * scale)) {
    active_tab_ = 1;
  }
  ImGui::SameLine(0.0f, 12.0f * scale);
  if (DrawPillButton("##home_quit_btn", es ? "Salir" : "Exit",
                     ImVec2(110.0f * scale, 56.0f * scale), false, semibold, 15.0f * scale,
                     28.0f * scale)) {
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
  const bool real_active = !force_virt && kinect_count_ > 0;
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
                               int target_dev, bool show_mic_bar) {
    const float cx = lx + static_cast<float>(idx) * (card_w + gap);
    ImGui::SetCursorScreenPos(ImVec2(cx, card_y));
    const std::string cid = std::format("##home_card_{}", idx);
    const bool clicked = ImGui::InvisibleButton(cid.c_str(), ImVec2(card_w, card_h));
    const bool hov = ImGui::IsItemHovered();

    dl->AddRectFilled(ImVec2(cx, card_y), ImVec2(cx + card_w, card_y + card_h),
                      hov ? kGlassCardActive : kGlassCard, 12.0f * scale);
    dl->AddRect(ImVec2(cx, card_y), ImVec2(cx + card_w, card_y + card_h),
                hov ? kBorderAccent : kBorderSoft, 12.0f * scale, 0, hov ? 1.5f : 1.0f);

    dl->AddCircleFilled(ImVec2(cx + 18.0f * scale, card_y + 22.0f * scale), 4.5f * scale, dot_col,
                        12);
    if (mono) {
      dl->AddText(mono, 11.5f * scale, ImVec2(cx + 30.0f * scale, card_y + 15.0f * scale), kTextDim,
                  eyebrow);
    }
    if (bold) {
      std::string trunc = main_txt;
      if (trunc.size() > 28) trunc = trunc.substr(0, 27) + "...";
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
    }
  };

  draw_summary_card(
      0, es ? "SENSOR DE MOVIMIENTO" : "MOTION SENSOR",
      real_active ? "Kinect v1 (Real)" : "Virtual Kinect",
      real_active ? (es ? "Cámara + silueta 3D listas - Clic para ajustar"
                        : "Camera + 3D silhouette ready - Click to configure")
                  : (kinect_count_ > 0
                         ? (es ? "Forzado a Mouse/Teclado - Clic para cambiar"
                               : "Forced to Mouse/Keyboard - Click to switch")
                         : (es ? "Mouse y Teclado - Conecta Kinect v1 cuando quieras"
                               : "Mouse & Keyboard - Plug Kinect v1 anytime")),
      real_active ? kStatusGreen : kStatusIce, 1, real_active ? 0 : 1, false);

  draw_summary_card(
      1, es ? "MICRÓFONO (CANTO)" : "MICROPHONE (SINGING)", mic_disp,
      es ? "Elige Kinect, USB GH/RB, laptop o headset" : "Pick Kinect, USB GH/RB, laptop or headset",
      mic_on ? kStatusGreen : kTextDim, 1, 3, true);

  const int active_mods = static_cast<int>(std::count_if(
      mods_.begin(), mods_.end(), [](const mods::ModEntry& m) { return m.enabled; }));
  draw_summary_card(
      2, es ? "PANTALLA - PERFIL - MODS" : "DISPLAY - PROFILE - MODS",
      std::format("{} - {}", res_disp, pname.empty() ? "User" : pname),
      es ? std::format("60 FPS - {} mod(s) activos - Clic para Gráficos", active_mods)
         : std::format("60 FPS - {} active mod(s) - Click for Graphics", active_mods),
      kStatusIce, 2, -1, false);
}

void LauncherHubDialog::DrawControlsTab(float w, float h, float scale, bool es, ImFont* title_font,
                                        ImFont* bold, ImFont* semibold, ImFont* regular,
                                        ImFont* mono) {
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
                kTextDim, es ? "DISPOSITIVOS" : "DEVICES");
  }

  const bool force_virt = cb_.get_force_virtual_kinect && cb_.get_force_virtual_kinect();
  const std::string cur_mic = audio_ ? audio_->GetSettings().usb_microphone_1.Get() : "";
  const bool mic_active = !cur_mic.empty() && cur_mic != "none";

  auto draw_dev_tile = [&](int idx, const char* title, const std::string& sub, bool active_dot) {
    const float ty = top_y + 42.0f * scale + static_cast<float>(idx) * 74.0f * scale;
    const float tx = left_x + 12.0f * scale;
    const float tw = left_w - 24.0f * scale;
    const float th = 64.0f * scale;
    ImGui::SetCursorScreenPos(ImVec2(tx, ty));
    const std::string bid = std::format("##devtile_{}", idx);
    if (ImGui::InvisibleButton(bid.c_str(), ImVec2(tw, th))) {
      selected_device_ = idx;
    }
    const bool sel = (selected_device_ == idx);
    const bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(ImVec2(tx, ty), ImVec2(tx + tw, ty + th),
                      sel ? kGlassCardActive : (hov ? IM_COL32(22, 34, 52, 220) : kGlassCard),
                      10.0f * scale);
    dl->AddRect(ImVec2(tx, ty), ImVec2(tx + tw, ty + th), sel ? kBorderAccent : kBorderSoft,
                10.0f * scale, 0, sel ? 1.8f : 1.0f);
    if (bold) {
      dl->AddText(bold, 15.0f * scale, ImVec2(tx + 14.0f * scale, ty + 12.0f * scale),
                  kTextPrimary, title);
    }
    if (regular) {
      std::string trunc = sub;
      if (trunc.size() > 24) trunc = trunc.substr(0, 23) + "...";
      dl->AddText(regular, 12.5f * scale, ImVec2(tx + 14.0f * scale, ty + 35.0f * scale),
                  sel ? kAccentFill : kTextDim, trunc.c_str());
    }
    if (active_dot) {
      dl->AddCircleFilled(ImVec2(tx + tw - 16.0f * scale, ty + th * 0.5f), 4.5f * scale,
                          kStatusGreen, 12);
    }
  };

  const std::string sensor_mode = cb_.get_sensor_mode ? cb_.get_sensor_mode()
                                                      : (force_virt ? "virtual" : "kinect_v1");

  draw_dev_tile(0, "Kinect v1 (Real)",
                kinect_count_ > 0 ? (sensor_mode != "kinect_v1"
                                         ? (es ? "Conectado (en pausa)" : "Connected (paused)")
                                         : (es ? "Conectado y activo" : "Connected & active"))
                                  : (es ? "No detectado" : "Not detected"),
                kinect_count_ > 0 && sensor_mode == "kinect_v1");

  draw_dev_tile(1, es ? "Kinect Virtual" : "Virtual Kinect",
                sensor_mode == "virtual"
                    ? (es ? "Activo (Mouse/Teclado)" : "Active (Mouse/Keys)")
                    : (kinect_count_ > 0 ? (es ? "Respaldo automático" : "Auto fallback")
                                         : (es ? "Activo (Mouse/Teclado)" : "Active (Mouse/Keys)")),
                sensor_mode == "virtual" || (sensor_mode == "kinect_v1" && kinect_count_ == 0));

  draw_dev_tile(2, "Webcam (IA)",
                es ? "En desarrollo (Próximamente)" : "In development (Soon)",
                sensor_mode == "webcam");

  draw_dev_tile(3, es ? "Micrófono" : "Microphone",
                !mic_active ? (es ? "Desactivado" : "Disabled")
                            : (cur_mic == "default" ? (es ? "Predeterminado" : "Windows Default")
                                                    : cur_mic),
                mic_active);

  ImGui::SetCursorScreenPos(ImVec2(left_x + 14.0f * scale, top_y + body_h - 50.0f * scale));
  if (DrawPillButton("##refresh_hw", es ? "Actualizar dispositivos" : "Refresh Devices",
                     ImVec2(left_w - 28.0f * scale, 36.0f * scale), false, semibold, 13.0f * scale,
                     9.0f * scale)) {
    RefreshDevices();
  }

  ImGui::SetCursorScreenPos(ImVec2(mid_x, top_y));
  ImGui::BeginChild("##ControlsMid", ImVec2(mid_w, body_h), false, ImGuiWindowFlags_NoBackground);
  ImDrawList* mdl = ImGui::GetWindowDrawList();

  auto draw_mid_header = [&](const char* eyebrow, const char* heading, const char* sub) {
    const ImVec2 hp = ImGui::GetCursorScreenPos();
    if (mono) {
      mdl->AddText(mono, 11.5f * scale, hp, kAccentFill, eyebrow);
    }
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

  std::string help_title;
  std::string help_body;
  std::vector<std::pair<std::string, bool>> right_options;

  if (selected_device_ == 0) {
    draw_mid_header(
        es ? "SENSOR FÍSICO - KINECT10.DLL" : "PHYSICAL SENSOR - KINECT10.DLL",
        "Kinect v1 (Xbox 360)",
        es ? "Los cambios se aplican al instante al iniciar el juego"
           : "Changes apply immediately when you click Play");

    int delta = 0;
    const char* mode_val = force_virt ? (es ? "Forzar Virtual Kinect" : "Force Virtual Kinect")
                                      : (es ? "Automático (Usar Kinect v1)" : "Auto (Use Kinect v1)");
    if (DrawStepperRow("kinect_mode", es ? "Modo de sensor al jugar" : "Preferred Sensor Mode",
                       mode_val,
                       es ? "Elige si prefieres jugar con tu Kinect físico o con mouse y teclado"
                          : "Choose physical Kinect v1 or mouse/keyboard before launching",
                       mid_w, scale, bold, regular, delta)) {
      if (cb_.set_force_virtual_kinect) {
        cb_.set_force_virtual_kinect(!force_virt);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const bool auto_skip = cb_.get_auto_skip_intro && cb_.get_auto_skip_intro();
    if (DrawSwitchRow("kinect_skip", es ? "Salto automático de intro" : "Auto-Skip Intro Video",
                      auto_skip,
                      es ? "Avanza automáticamente del video inicial a la pantalla de título"
                         : "Automatically waves past the opening attract video",
                      mid_w, scale, bold, regular, es)) {
      if (cb_.set_auto_skip_intro) {
        cb_.set_auto_skip_intro(!auto_skip);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const bool show_hud = cb_.get_show_virtual_hud && cb_.get_show_virtual_hud();
    if (DrawSwitchRow("kinect_hud", es ? "Barra HUD y botón OPCIONES" : "HUD Bar & OPTIONS",
                      show_hud,
                      es ? "Muestra accesos en pantalla y el botón OPCIONES manejable con tu mano"
                         : "Shows on-screen bar and hand-selectable OPTIONS  on Main Menu",
                      mid_w, scale, bold, regular, es)) {
      if (cb_.set_show_virtual_hud) {
        cb_.set_show_virtual_hud(!show_hud);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float dh = 96.0f * scale;
    mdl->AddRectFilled(p, ImVec2(p.x + mid_w, p.y + dh), kGlassCard, 10.0f * scale);
    mdl->AddRect(p, ImVec2(p.x + mid_w, p.y + dh), kBorderSoft, 10.0f * scale);
    mdl->AddCircleFilled(ImVec2(p.x + 21.0f * scale, p.y + 22.0f * scale), 4.5f * scale,
                         kinect_count_ > 0 ? kStatusGreen : kStatusWarn, 12);
    if (bold && regular) {
      mdl->AddText(bold, 14.5f * scale, ImVec2(p.x + 33.0f * scale, p.y + 14.0f * scale),
                   kinect_count_ > 0 ? kStatusGreen : kStatusWarn,
                   kinect_count_ > 0
                       ? (es ? "Sensor Kinect v1 detectado y listo" : "Kinect v1 detected and ready")
                       : (es ? "Sensor Kinect v1 no conectado ahora" : "Kinect v1 currently unplugged"));
      mdl->AddText(
          regular, 13.0f * scale, ImVec2(p.x + 16.0f * scale, p.y + 42.0f * scale), kTextMuted,
          es ? "Cámara Color 640×480 + Profundidad 320×240 (Player Projection) con texturas\n"
               "D3D9 nativas de Xbox 360 y auto-tracking de 20 articulaciones."
             : "Color 640x480 + Depth 320x240 (Player Projection) via native Xbox 360 D3D9\n"
               "textures and automatic 20-joint skeleton tracking.");
    }
    ImGui::Dummy(ImVec2(mid_w, dh + 6.0f * scale));

    help_title = es ? "Kinect v1 en PC" : "Kinect v1 on PC";
    help_body = es ? "Conecta tu Kinect de Xbox 360 con adaptador USB/corriente y el "
                     "Kinect for Windows Runtime v1.8.\n\n"
                     "En el Menú Principal podrás apuntar con tu mano izquierda hacia abajo "
                     "sobre 'OPCIONES' para abrir la configuración sin soltar el baile.\n\n"
                     "Si conectas el sensor después de empezar a jugar, el puente lo detecta "
                     "en caliente automáticamente."
                   : "Plug in your Xbox 360 Kinect with USB power adapter and Kinect Runtime v1.8.\n\n"
                     "Point your left hand toward 'OPTIONS' on the Main Menu to open settings "
                     "hands-free.";
    right_options = {
        {es ? "Automático (Usar Kinect v1)" : "Auto (Use Kinect v1)", !force_virt},
        {es ? "Forzar Virtual Kinect" : "Force Virtual Kinect", force_virt},
    };
  } else if (selected_device_ == 1) {
    draw_mid_header(
        es ? "CONTROL SIN SENSOR" : "SENSOR-FREE CONTROL",
        es ? "Virtual Kinect (Mouse y Teclado)" : "Virtual Kinect (Mouse & Keyboard)",
        es ? "Ideal para jugar o probar menús sin tener el Kinect conectado"
           : "Play and navigate menus smoothly without a physical sensor");

    if (DrawSwitchRow("virt_force", es ? "Usar siempre Virtual Kinect" : "Always Use Virtual Kinect",
                      force_virt,
                      es ? "Ignora el Kinect v1 aunque esté conectado por USB"
                         : "Ignore physical Kinect v1 even when plugged in",
                      mid_w, scale, bold, regular, es)) {
      if (cb_.set_force_virtual_kinect) {
        cb_.set_force_virtual_kinect(!force_virt);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const bool mouse_on = cb_.get_mouse_cursor_control && cb_.get_mouse_cursor_control();
    if (DrawSwitchRow("virt_mouse", es ? "Control de mano con Mouse" : "Mouse Hand Aiming",
                      mouse_on,
                      es ? "Mueve el cursor por cualquier menú de 1, 2 o 3 barras"
                         : "Aim freely across 1-, 2-, and 3-bar menus with the mouse",
                      mid_w, scale, bold, regular, es)) {
      if (cb_.set_mouse_cursor_control) {
        cb_.set_mouse_cursor_control(!mouse_on);
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const std::array<std::pair<const char*, const char*>, 5> binds = {{
        {es ? "Apuntar mano en menús" : "Aim hand in menus", es ? "Mouse / Flechas" : "Mouse / Arrows"},
        {es ? "Empezar / Saltar cinemática" : "Start / Skip intro", es ? "Enter / A (Xbox/Switch) / X (PS)" : "Enter / A (Xbox/Switch) / X (PS)"},
        {es ? "Configurador de Kinect" : "Kinect Configurator", es ? "Tecla Y / Y (Xbox) / Triángulo (PS)" : "Y Key / Y (Xbox) / Triangle (PS)"},
        {es ? "Abrir Configuración / Modo Foto" : "PC Settings / Photo Mode", es ? "F2 / OPCIONES / F8" : "F2 / OPTIONS / F8"},
        {es ? "Poses de baile rápidas" : "Quick dance poses", "1 - 2 - 3 - 4 - Q - E"},
    }};
    for (const auto& [act, key] : binds) {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float rh = 38.0f * scale;
      mdl->AddRectFilled(p, ImVec2(p.x + mid_w, p.y + rh), IM_COL32(16, 24, 38, 195), 8.0f * scale);
      if (regular && mono) {
        mdl->AddText(regular, 14.0f * scale, ImVec2(p.x + 14.0f * scale, p.y + 10.0f * scale),
                     kTextPrimary, act);
        const ImVec2 ksz = mono->CalcTextSizeA(12.5f * scale, FLT_MAX, 0.0f, key);
        const float kx = p.x + mid_w - 14.0f * scale - ksz.x - 16.0f * scale;
        mdl->AddRectFilled(ImVec2(kx, p.y + 7.0f * scale),
                           ImVec2(p.x + mid_w - 12.0f * scale, p.y + rh - 7.0f * scale),
                           IM_COL32(30, 44, 68, 255), 6.0f * scale);
        mdl->AddText(mono, 12.5f * scale, ImVec2(kx + 8.0f * scale, p.y + 11.0f * scale),
                     kAccentFill, key);
      }
      ImGui::Dummy(ImVec2(mid_w, rh + 5.0f * scale));
    }

    help_title = es ? "Virtual Kinect" : "Virtual Kinect";
    help_body = es ? "Simula un esqueleto completo de 20 articulaciones a 30 Hz.\n\n"
                     "Puedes saltar la intro o iniciar el juego con Enter / A / X según tu "
                     "control conectado, navegar menús con el mouse y abrir el Configurador "
                     "de Kinect con Y o Triángulo."
                   : "Simulates a full 20-joint skeleton at 30 Hz with gamepad-aware prompts.";
  } else if (selected_device_ == 2) {
    draw_mid_header(
        es ? "EMULACIÓN POR CÁMARA WEB - EN DESARROLLO" : "WEBCAM POSE EMULATION - IN DEVELOPMENT",
        es ? "Webcam (Cuerpo Completo)" : "Webcam (Full-Body Tracking)",
        es ? "Opción planificada para próximas actualizaciones de la Beta"
           : "Planned feature for upcoming Public Beta updates");

    const bool webcam_sel = (sensor_mode == "webcam");
    if (DrawSwitchRow("webcam_sel_row",
                      es ? "Dejar seleccionada la opción Webcam (usa Virtual por ahora)"
                         : "Pre-select Webcam Mode (uses Virtual fallback for now)",
                      webcam_sel,
                      es ? "En desarrollo: mientras se completa, el juego usará Kinect Virtual"
                         : "In development: falls back safely to Virtual Kinect in v0.1.0",
                      mid_w, scale, bold, regular, es)) {
      if (cb_.set_sensor_mode) {
        cb_.set_sensor_mode(webcam_sel ? "virtual" : "webcam");
        if (cb_.save_settings) cb_.save_settings();
      }
    }

    const ImVec2 wp = ImGui::GetCursorScreenPos();
    const float wh = 128.0f * scale;
    mdl->AddRectFilled(wp, ImVec2(wp.x + mid_w, wp.y + wh), kGlassCard, 10.0f * scale);
    mdl->AddRect(wp, ImVec2(wp.x + mid_w, wp.y + wh), kStatusWarn, 10.0f * scale);
    if (bold && regular) {
      mdl->AddText(bold, 14.5f * scale, ImVec2(wp.x + 16.0f * scale, wp.y + 14.0f * scale),
                   kStatusWarn,
                   es ? "Estado: En desarrollo - Aviso importante de rendimiento"
                      : "Status: In development - Resource usage notice");
      mdl->AddText(
          regular, 13.0f * scale, ImVec2(wp.x + 16.0f * scale, wp.y + 42.0f * scale), kTextMuted,
          es ? "La estimación de esqueleto de 20 articulaciones y recorte de silueta en vivo\n"
               "mediante una cámara web estándar consumirá más recursos de CPU y GPU que usar\n"
               "un sensor Kinect v1 físico o el modo Kinect Virtual."
             : "Real-time 20-joint pose estimation and silhouette segmentation from a standard\n"
               "webcam will consume more CPU and GPU resources than physical Kinect v1 or\n"
               "Virtual Kinect.");
    }
    ImGui::Dummy(ImVec2(mid_w, wh + 6.0f * scale));

    help_title = es ? "Emulación con Webcam" : "Webcam Emulation";
    help_body = es ? "Esta función permitirá jugar frente a una cámara web convencional sin "
                     "necesidad de hardware Kinect.\n\n"
                     "Dado que la inferencia neuronal de postura y segmentación corre en tu PC "
                     "(a diferencia del chip interno del Kinect v1), requerirá mayor potencia "
                     "de procesador y tarjeta gráfica."
                   : "This upcoming mode will run pose estimation and player segmentation on "
                     "your PC from a standard webcam, requiring extra CPU/GPU headroom.";
  } else {

    draw_mid_header(
        es ? "ASIGNACIÓN - CANTO USB XBOX 360" : "ASSIGNMENT - XBOX 360 USB SINGING",
        es ? "Micrófono" : "Microphone",
        es ? "Se aplica directo al pulsar Jugar - Sin crashes (X_KEVENT corregido)"
           : "Applies directly when you click Play - Crash-free (X_KEVENT fixed)");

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
      bool hov = false;
      std::string disp_mic = mic_labels[static_cast<size_t>(cur_idx)];
      if (disp_mic.size() > 30) disp_mic = disp_mic.substr(0, 29) + "...";
      if (DrawStepperRow("mic_dev", es ? "Dispositivo" : "Device", disp_mic.c_str(),
                         es ? "Kinect integrado, USB Guitar Hero / Rock Band, laptop o headset"
                            : "Kinect array, USB GH/RB mic, laptop mic, or headset",
                         mid_w, scale, bold, regular, delta, &hov)) {
        const int n = static_cast<int>(mic_values.size());
        const int next = (cur_idx + delta + n) % n;
        (void)as.usb_microphone_1.Set(rex::SettingLayer::kRuntime, mic_values[static_cast<size_t>(next)]);
        if (cb_.save_settings) cb_.save_settings();
        cur_idx = next;
      }
      if (hov) focused_mic_row_ = 0;

      const rex::i32 cur_ch = std::clamp<rex::i32>(as.usb_microphone_1_channel.Get(), 0, 4);
      const std::array<const char*, 5> ch_labels = {
          es ? "Todos los canales" : "All Channels",
          es ? "Canal 1" : "Channel 1",
          es ? "Canal 2" : "Channel 2",
          es ? "Canal 3" : "Channel 3",
          es ? "Canal 4" : "Channel 4",
      };
      if (DrawStepperRow("mic_ch", es ? "Canal" : "Channel", ch_labels[static_cast<size_t>(cur_ch)],
                         es ? "Útil para el array de 4 micrófonos del Kinect o interfaces USB"
                            : "Helpful for Kinect 4-mic array or multi-input USB interfaces",
                         mid_w, scale, bold, regular, delta, &hov)) {
        const rex::i32 next_ch = (cur_ch + delta + 5) % 5;
        (void)as.usb_microphone_1_channel.Set(rex::SettingLayer::kRuntime, next_ch);
        if (cb_.save_settings) cb_.save_settings();
      }
      if (hov) focused_mic_row_ = 1;

      const double cur_gain = as.usb_microphone_1_gain.Get();
      int g_idx = 2;
      double best_d = 100.0;
      for (int i = 0; i < 5; ++i) {
        if (std::fabs(cur_gain - kMicGains[static_cast<size_t>(i)]) < best_d) {
          best_d = std::fabs(cur_gain - kMicGains[static_cast<size_t>(i)]);
          g_idx = i;
        }
      }
      if (DrawStepperRow("mic_gain", es ? "Ganancia" : "Gain",
                         kMicGainLabels[static_cast<size_t>(g_idx)],
                         es ? "Sube a +6/+12 dB si se oye bajo, o baja si satura"
                            : "Raise to +6/+12 dB if quiet, lower if clipping",
                         mid_w, scale, bold, regular, delta, &hov)) {
        const int next_g = std::clamp(g_idx + delta, 0, 4);
        (void)as.usb_microphone_1_gain.Set(rex::SettingLayer::kRuntime,
                                           kMicGains[static_cast<size_t>(next_g)]);
        if (cb_.save_settings) cb_.save_settings();
      }
      if (hov) focused_mic_row_ = 2;

      const bool cur_raw = as.usb_microphone_raw.Get();
      if (DrawSwitchRow("mic_raw", es ? "Audio puro sin filtros" : "Raw Unprocessed Audio", cur_raw,
                        es ? "Evita cancelación de ruido de Windows que afecta la afinación"
                           : "Bypasses Windows AGC/noise suppression for cleaner pitch tracking",
                        mid_w, scale, bold, regular, es, &hov)) {
        (void)as.usb_microphone_raw.Set(rex::SettingLayer::kRuntime, !cur_raw);
        if (cb_.save_settings) cb_.save_settings();
      }
      if (hov) focused_mic_row_ = 3;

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
                      : (!preview_mic_error_.empty()
                             ? preview_mic_error_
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
        const float g_end = std::min(fill, bw * 0.70f);
        if (g_end > 0.0f) {
          mdl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + g_end, by + bh), kStatusGreen,
                             4.0f * scale);
        }
        if (fill > bw * 0.70f) {
          const float y_end = std::min(fill, bw * 0.88f);
          mdl->AddRectFilled(ImVec2(bx + bw * 0.70f, by), ImVec2(bx + y_end, by + bh), kStatusWarn,
                             0.0f);
        }
        if (fill > bw * 0.88f) {
          mdl->AddRectFilled(ImVec2(bx + bw * 0.88f, by), ImVec2(bx + fill, by + bh),
                             IM_COL32(245, 92, 92, 255), 4.0f * scale);
        }
      }
      ImGui::Dummy(ImVec2(mid_w, mh + 6.0f * scale));

      help_title = es ? "Dispositivo de canto" : "Singing Device";
      help_body = es ? "El juego escucha el micrófono que elijas aquí como un Micrófono USB "
                       "original de Xbox 360.\n\n"
                       "Puedes usar el micrófono integrado del Kinect v1, un micrófono USB de "
                       "Guitar Hero / Rock Band, el micrófono interno de tu laptop o unos "
                       "audífonos/headset.\n\n"
                       "Habla frente al micrófono para comprobar que la barra verde se mueve "
                       "antes de entrar a cantar."
                     : "The game listens to your selected Windows recording device as a native "
                       "Xbox 360 USB Microphone (Kinect array, GH/RB USB mic, laptop, or headset).";
      for (size_t i = 0; i < mic_labels.size(); ++i) {
        right_options.push_back({mic_labels[i], static_cast<int>(i) == cur_idx});
      }
    }
  }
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
    ImGui::TextColored(ImVec4(0.80f, 0.90f, 1.0f, 0.90f), "%s",
                       es ? "INFORMACIÓN" : "DETAILS");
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
      if (selected_device_ == 3 && audio_) {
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
        rdl->AddCircleFilled(ImVec2(p.x + 8.0f * scale, p.y + rh * 0.5f), 2.8f * scale, kAccentFill,
                             10);
      }
      if (semibold) {
        std::string trunc = opt_name;
        if (trunc.size() > 26) trunc = trunc.substr(0, 25) + "...";
        rdl->AddText(semibold, 13.0f * scale, ImVec2(p.x + 22.0f * scale, p.y + 6.0f * scale),
                     is_sel ? kTextPrimary : kTextMuted, trunc.c_str());
      }
    }
  }
  ImGui::EndChild();
}

void LauncherHubDialog::DrawGraphicsTab(float w, float h, float scale, bool es, ImFont* title_font,
                                        ImFont* bold, ImFont* semibold, ImFont* regular) {
  const float top_y = 86.0f * scale;
  const float pad = 54.0f * scale;
  const float content_w = std::min(780.0f * scale, w - pad * 2.0f);
  const float content_h = h - top_y - 72.0f * scale;

  ImGui::SetCursorScreenPos(ImVec2(pad, top_y));
  ImGui::BeginChild("##GraphicsTab", ImVec2(content_w, content_h), false,
                    ImGuiWindowFlags_NoBackground);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  {
    const ImVec2 hp = ImGui::GetCursorScreenPos();
    if (title_font) {
      dl->AddText(title_font, 30.0f * scale, hp, kTextPrimary,
                  es ? "Pantalla y Gráficos" : "Display & Graphics");
    }
    if (regular) {
      dl->AddText(regular, 14.0f * scale, ImVec2(hp.x, hp.y + 40.0f * scale), kTextMuted,
                  es ? "NativeXRenderer Vulkan, panorámica Hor+, nitidez y efectos Yeti en vivo."
                     : "NativeXRenderer Vulkan, true Hor+ widescreen, sharpness, and live Yeti effects.");
    }
    ImGui::Dummy(ImVec2(content_w, 72.0f * scale));
  }

  int delta = 0;
  const bool fs = cb_.get_fullscreen && cb_.get_fullscreen();
  if (DrawSwitchRow("g_fs", es ? "Pantalla completa" : "Fullscreen", fs,
                    es ? "Alterna al instante entre ventana y pantalla completa"
                       : "Switch immediately between windowed and fullscreen",
                    content_w, scale, bold, regular, es)) {
    if (cb_.set_fullscreen) cb_.set_fullscreen(!fs);
  }
  if (DrawStepperRow("g_res", es ? "Resolución de ventana" : "Window Resolution",
                     cb_.get_resolution_label ? cb_.get_resolution_label().c_str() : "1280x720",
                     es ? "Tamaño de ventana en píxeles (540p hasta 4K)" : "Window size (540p to 4K)",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_resolution) cb_.step_resolution(delta);
  }
  if (DrawStepperRow("g_asp", es ? "Relación de aspecto (Hor+)" : "Aspect Ratio (Hor+)",
                     cb_.get_aspect_mode ? cb_.get_aspect_mode().c_str() : "auto",
                     es ? "Panorámica real sin franjas negras ni estiramiento 3D/HUD"
                        : "True Hor+ widescreen with zero black bars or stretching",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_aspect_mode) cb_.step_aspect_mode(delta);
  }
  if (DrawStepperRow("g_be", es ? "Renderizador gráfico" : "Graphics Renderer",
                     cb_.get_gpu_backend ? cb_.get_gpu_backend().c_str() : "native",
                     es ? "native = NativeXRenderer Vulkan (60 FPS) - Requiere relanzar"
                        : "native = NativeXRenderer Vulkan (60 FPS) - Relaunch to switch",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_gpu_backend) cb_.step_gpu_backend(delta);
  }
  if (DrawStepperRow("g_scale", es ? "Escala de render 3D" : "3D Render Scale",
                     cb_.get_render_scale_label ? cb_.get_render_scale_label().c_str() : "1.0x",
                     es ? "Resolución interna 3D de NativeXRenderer - Aplica al relanzar"
                        : "Internal NativeXRenderer 3D resolution - Applies on relaunch",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_render_scale) cb_.step_render_scale(delta);
  }
  if (DrawStepperRow("g_aa", es ? "Antialiasing y Super-Resolución" : "AA & Super-Resolution",
                     cb_.get_aa_label ? cb_.get_aa_label().c_str() : "SMAA",
                     es ? "SMAA, AMD FSR 3.1, NVIDIA DLSS / DLAA o FXAA"
                        : "SMAA, AMD FSR 3.1, NVIDIA DLSS / DLAA, or FXAA",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_aa) cb_.step_aa(delta);
  }
  const bool fg = cb_.get_frame_gen && cb_.get_frame_gen();
  if (DrawSwitchRow("g_fg", es ? "Frame Generation (AMD FSR 3.1)" : "Frame Generation (AMD FSR 3.1)",
                    fg,
                    es ? "Interpolación de cuadros en Vulkan (activa FSR 3.1 o DLSS si estaba en SMAA)"
                       : "Vulkan frame interpolation (pairs with FSR 3.1 or DLSS motion vectors)",
                    content_w, scale, bold, regular, es)) {
    if (cb_.set_frame_gen) cb_.set_frame_gen(!fg);
  }
  if (DrawStepperRow("g_hdr", "HDR",
                     cb_.get_hdr_label ? cb_.get_hdr_label().c_str() : "SDR",
                     es ? "SDR estándar o presentación DXGI compatible con Windows 11 Auto HDR / RTX HDR"
                        : "Standard SDR or DXGI swapchain presentation for Windows 11 Auto HDR / RTX HDR",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_hdr) cb_.step_hdr(delta);
  }
  if (DrawStepperRow("g_ao", es ? "Oclusión ambiental (XeGTAO)" : "Ambient Occlusion (XeGTAO)",
                     cb_.get_ao_label ? cb_.get_ao_label().c_str() : "off",
                     es ? "Sombras de contacto calibradas para el motor Yeti"
                        : "Modern contact shadows calibrated for Yeti engine",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_ao) cb_.step_ao(delta);
  }
  if (DrawStepperRow("g_blur", es ? "Post-procesado y Desenfoque (Yeti)" : "Yeti Post-Processing & Blur",
                     cb_.get_yeti_blur_label ? cb_.get_yeti_blur_label().c_str() : "original",
                     es ? "Original, Reducido, Sin Blur o Todo Post-Procesado Apagado (+FPS)"
                        : "Original, Reduced, No Blur, or All Post-FX Off (+FPS)",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_yeti_blur) cb_.step_yeti_blur(delta);
  }
  if (DrawStepperRow("g_part", es ? "Partículas y efectos de escenario" : "Stage Particles & VFX",
                     cb_.get_yeti_particles_label ? cb_.get_yeti_particles_label().c_str() : "normal",
                     es ? "Apagadas, Reducidas (+FPS), Normales o Ultra (en vivo)"
                        : "Off, Reduced (+FPS), Normal, or Ultra (live)",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_yeti_particles) cb_.step_yeti_particles(delta);
  }
  const bool refl = cb_.get_yeti_reflections && cb_.get_yeti_reflections();
  if (DrawSwitchRow("g_refl", es ? "Reflejos del escenario (Yeti)" : "Stage Floor Reflections",
                    refl,
                    es ? "Reflejos planares del suelo del escenario (en vivo)"
                       : "Planar stage floor reflection pass (live)",
                    content_w, scale, bold, regular, es)) {
    if (cb_.set_yeti_reflections) cb_.set_yeti_reflections(!refl);
  }

  ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
  if (DrawPillButton("##open_full_gfx",
                     es ? "Abrir todas las opciones avanzadas (8 pestañas)" : "Open Full Advanced Settings",
                     ImVec2(360.0f * scale, 42.0f * scale), false, semibold, 14.0f * scale,
                     10.0f * scale)) {
    if (cb_.open_full_settings) cb_.open_full_settings();
  }
  ImGui::EndChild();
}

void LauncherHubDialog::DrawAudioTab(float w, float h, float scale, bool es, ImFont* title_font,
                                     ImFont* bold, ImFont* semibold, ImFont* regular) {
  const float top_y = 86.0f * scale;
  const float pad = 54.0f * scale;
  const float content_w = std::min(760.0f * scale, w - pad * 2.0f);
  const float content_h = h - top_y - 72.0f * scale;

  ImGui::SetCursorScreenPos(ImVec2(pad, top_y));
  ImGui::BeginChild("##AudioTab", ImVec2(content_w, content_h), false, ImGuiWindowFlags_NoBackground);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  {
    const ImVec2 hp = ImGui::GetCursorScreenPos();
    if (title_font) {
      dl->AddText(title_font, 30.0f * scale, hp, kTextPrimary, "Audio");
    }
    if (regular) {
      dl->AddText(regular, 14.0f * scale, ImVec2(hp.x, hp.y + 40.0f * scale), kTextMuted,
                  es ? "Sincronía anti-cortes para canciones, volumen maestro y acceso rápido al micrófono."
                     : "Anti-stutter song timing, master volume, and quick link to singing microphone.");
    }
    ImGui::Dummy(ImVec2(content_w, 72.0f * scale));
  }

  int delta = 0;
  const rex::i32 vol = cb_.get_volume ? cb_.get_volume() : 100;
  const std::string vol_s = std::format("{} %", vol);
  if (DrawStepperRow("a_vol", es ? "Volumen maestro" : "Master Volume", vol_s.c_str(),
                     es ? "Nivel general de salida (0 % a 150 %)" : "Overall audio level (0% to 150%)",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_volume) cb_.step_volume(delta);
  }
  if (DrawStepperRow("a_mode", es ? "Estabilidad y sincronía de audio" : "Audio Timing & Stability",
                     cb_.get_audio_mode_label ? cb_.get_audio_mode_label().c_str() : "Sin cortes",
                     es ? "'Sin cortes' elimina chasquidos en canciones con Pro Audio + 12 frames"
                        : "'Stable' eliminates song stutter with Pro Audio priority + 12 frames",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_audio_mode) cb_.step_audio_mode(delta);
  }
  if (DrawStepperRow("a_ch", es ? "Canales de salida" : "Output Channels",
                     cb_.get_audio_channels_label ? cb_.get_audio_channels_label().c_str() : "Automático",
                     es ? "Automático (5.1 si tu equipo soporta), Estéreo o Mono"
                        : "Auto (5.1 on surround), Stereo, or Mono",
                     content_w, scale, bold, regular, delta)) {
    if (cb_.step_audio_channels) cb_.step_audio_channels(delta);
  }

  ImGui::Dummy(ImVec2(0.0f, 10.0f * scale));
  if (DrawPillButton("##goto_mic_btn",
                     es ? "Configurar Micrófono y Medidor en Vivo ->" : "Configure Singing Mic & Live Meter ->",
                     ImVec2(360.0f * scale, 44.0f * scale), true, bold, 14.5f * scale,
                     22.0f * scale)) {
    active_tab_ = 1;
    selected_device_ = 3;
  }
  ImGui::EndChild();
}

void LauncherHubDialog::DrawModsTab(float w, float h, float scale, bool es, ImFont* title_font,
                                    ImFont* bold, ImFont* semibold, ImFont* regular, ImFont* mono) {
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
      dl->AddText(regular, 14.0f * scale, ImVec2(hp.x, hp.y + 40.0f * scale), kTextMuted,
                  es ? "Carga mods de archivos del motor Yeti (mods/) sin alterar assets/ y packs HD (textures/)."
                     : "Load Yeti file overlay mods (mods/) without touching assets/, plus HD texture packs.");
    }
    ImGui::Dummy(ImVec2(content_w, 72.0f * scale));
  }

  const bool ctex = cb_.get_custom_textures && cb_.get_custom_textures();
  if (DrawSwitchRow("m_tex", es ? "Packs de texturas HD externos (textures/)" : "External HD Texture Packs",
                    ctex,
                    es ? "Reemplaza texturas por hash de 16 dígitos (.png/.dds/.jpg)"
                       : "Replaces textures by 16-hex-digit hash (.png/.dds/.jpg)",
                    content_w, scale, bold, regular, es)) {
    if (cb_.set_custom_textures) cb_.set_custom_textures(!ctex);
  }
  const bool tdump = cb_.get_texture_dump && cb_.get_texture_dump();
  if (DrawSwitchRow("m_dump", es ? "Volcar texturas del juego a DDS (texture_dump/)" : "Dump Game Textures to DDS",
                    tdump,
                    es ? "Actívalo solo cuando vayas a extraer texturas para crear un pack HD"
                       : "Enable only when extracting textures to author an HD pack",
                    content_w, scale, bold, regular, es)) {
    if (cb_.set_texture_dump) cb_.set_texture_dump(!tdump);
  }

  ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
  if (DrawPillButton("##open_mods_dir", es ? "Abrir carpeta mods/" : "Open mods/ Folder",
                     ImVec2(190.0f * scale, 38.0f * scale), false, semibold, 13.5f * scale,
                     9.0f * scale)) {
    if (cb_.open_mods_folder) cb_.open_mods_folder();
  }
  ImGui::SameLine(0.0f, 10.0f * scale);
  if (DrawPillButton("##open_tex_dir", es ? "Abrir carpeta textures/" : "Open textures/ Folder",
                     ImVec2(210.0f * scale, 38.0f * scale), false, semibold, 13.5f * scale,
                     9.0f * scale)) {
    if (cb_.open_textures_folder) cb_.open_textures_folder();
  }
  ImGui::SameLine(0.0f, 10.0f * scale);
  if (DrawPillButton("##rescan_mods", es ? "Reescanear mods" : "Rescan Mods",
                     ImVec2(160.0f * scale, 38.0f * scale), false, semibold, 13.5f * scale,
                     9.0f * scale)) {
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
                       "Bink, Audio o paquetes .LIN) y aparecerá aquí lista para activar antes de jugar.\n"
                       "Consulta mods/LEEME-MODS.txt para la guía rápida de creación de mods."
                     : "Place any mod subfolder under mods/ with replacement Scripts, PostureRecording,\n"
                       "Bink videos, Dare audio, or .LIN menu packages and toggle it here before playing.");
    }
  } else {
    for (size_t i = 0; i < mods_.size(); ++i) {
      auto& mod = mods_[i];
      const std::string sub =
          mod.description.empty()
              ? (mod.author.empty() ? mod.folder_name : std::format("{} - {}", mod.author, mod.version))
              : mod.description;
      const std::string row_id = std::format("mod_row_{}", i);
      if (DrawSwitchRow(row_id.c_str(), mod.display_name.c_str(), mod.enabled, sub.c_str(),
                        content_w, scale, bold, regular, es)) {
        mod.enabled = !mod.enabled;
        if (cb_.get_exe_dir) {
          mods::SaveModsState(cb_.get_exe_dir(), mods_);
        }
      }
    }
  }
  (void)mono;
  ImGui::EndChild();
}

void LauncherHubDialog::DrawSettingsTab(float w, float h, float scale, bool es, ImFont* title_font,
                                        ImFont* bold, ImFont* semibold, ImFont* regular) {
  const float top_y = 86.0f * scale;
  const float pad = 54.0f * scale;
  const float content_w = std::min(760.0f * scale, w - pad * 2.0f);
  const float content_h = h - top_y - 72.0f * scale;

  ImGui::SetCursorScreenPos(ImVec2(pad, top_y));
  ImGui::BeginChild("##SettingsTab", ImVec2(content_w, content_h), false,
                    ImGuiWindowFlags_NoBackground);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  {
    const ImVec2 hp = ImGui::GetCursorScreenPos();
    if (title_font) {
      dl->AddText(title_font, 30.0f * scale, hp, kTextPrimary,
                  es ? "Perfil y Ajustes Generales" : "Profile & General Settings");
    }
    if (regular) {
      dl->AddText(regular, 14.0f * scale, ImVec2(hp.x, hp.y + 40.0f * scale), kTextMuted,
                  es ? "Nombre del jugador, idioma, comportamiento del launcher y carpetas locales."
                     : "Player gamertag, language, launcher behavior, and local folders.");
    }
    ImGui::Dummy(ImVec2(content_w, 72.0f * scale));
  }

  const std::string cur_name = cb_.get_player_name ? cb_.get_player_name() : "User";
  int delta = 0;
  if (DrawStepperRow("s_name", es ? "Nombre de usuario (Gamertag)" : "Player Name (Gamertag)",
                     cur_name.empty() ? "User" : cur_name.c_str(),
                     es ? "Clic para editar - Aparece en el Menú Principal sin tocar tus partidas"
                        : "Click to edit - Shown on Main Menu without affecting your saves",
                     content_w, scale, bold, regular, delta)) {
    TriggerNameEdit(es);
  }

  static constexpr std::array<rex::i32, 8> kLangIds = {0, 5, 1, 4, 3, 6, 16, 11};
  static constexpr std::array<const char*, 8> kLangLabels = {
      "Auto (Sistema)", "Español", "English", "Français",
      "Deutsch",        "Italiano", "Nederlands", "Polski",
  };
  const rex::i32 cur_lang = cb_.get_game_language ? cb_.get_game_language() : 0;
  int lidx = 0;
  for (int i = 0; i < 8; ++i) {
    if (kLangIds[static_cast<size_t>(i)] == cur_lang) lidx = i;
  }
  if (DrawStepperRow("s_lang", es ? "Idioma del juego" : "Game Language",
                     kLangLabels[static_cast<size_t>(lidx)],
                     es ? "Idioma de textos y menús internos de Xbox 360"
                        : "Xbox 360 in-game text and menu language",
                     content_w, scale, bold, regular, delta)) {
    const int next = (lidx + delta + 8) % 8;
    if (cb_.set_game_language) {
      cb_.set_game_language(kLangIds[static_cast<size_t>(next)]);
      if (cb_.save_settings) cb_.save_settings();
    }
  }

  const bool skip_hub = cb_.get_skip_launcher && cb_.get_skip_launcher();
  if (DrawSwitchRow("s_skip_hub", es ? "Entrar directo al juego (saltar este Hub)" : "Skip Hub on Launch",
                    skip_hub,
                    es ? "Puedes volver a activarlo desde Configuración (F2) -> General"
                       : "Can be re-enabled anytime from in-game Settings (F2) -> General",
                    content_w, scale, bold, regular, es)) {
    if (cb_.set_skip_launcher) {
      cb_.set_skip_launcher(!skip_hub);
      if (cb_.save_settings) cb_.save_settings();
    }
  }

  ImGui::Dummy(ImVec2(0.0f, 10.0f * scale));
  if (DrawPillButton("##s_saves", es ? "Carpeta de partidas" : "Saves Folder",
                     ImVec2(180.0f * scale, 40.0f * scale), false, semibold, 13.5f * scale,
                     9.0f * scale)) {
    if (cb_.open_saves_folder) cb_.open_saves_folder();
  }
  ImGui::SameLine(0.0f, 10.0f * scale);
  if (DrawPillButton("##s_logs", es ? "Carpeta de logs" : "Logs Folder",
                     ImVec2(160.0f * scale, 40.0f * scale), false, semibold, 13.5f * scale,
                     9.0f * scale)) {
    if (cb_.open_logs_folder) cb_.open_logs_folder();
  }
  ImGui::SameLine(0.0f, 10.0f * scale);
  if (DrawPillButton("##s_assets", es ? "Cambiar carpeta del juego" : "Change Game Folder",
                     ImVec2(220.0f * scale, 40.0f * scale), false, semibold, 13.5f * scale,
                     9.0f * scale)) {
    if (cb_.pick_game_root) cb_.pick_game_root();
  }
  ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
  if (DrawPillButton("##s_cache",
                     cache_cleared_feedback_
                         ? (es ? "Listo: caché de shaders limpia" : "Done: Shader Cache Cleared")
                         : (es ? "Limpiar caché de shaders (no borra partidas)"
                               : "Clear Shader Cache (Keeps Saves)"),
                     ImVec2(360.0f * scale, 40.0f * scale), false, semibold, 13.5f * scale,
                     9.0f * scale)) {
    if (cb_.clear_shader_cache) {
      cb_.clear_shader_cache();
      cache_cleared_feedback_ = true;
    }
  }

  ImGui::Dummy(ImVec2(0.0f, 12.0f * scale));
  {
    const auto up = updater_.GetSnapshot();
    const ImVec2 up_pos = ImGui::GetCursorScreenPos();
    const float up_h = 88.0f * scale;
    dl->AddRectFilled(up_pos, ImVec2(up_pos.x + content_w, up_pos.y + up_h), kGlassCard,
                      12.0f * scale);
    dl->AddRect(up_pos, ImVec2(up_pos.x + content_w, up_pos.y + up_h), kBorderSoft, 12.0f * scale);

    const std::string up_title = es ? "Actualizaciones de Applehead Re-Experience"
                                    : "Applehead Re-Experience Updates";
    std::string up_sub;
    if (up.phase == applehead::updater::UpdatePhase::kManagedByLauncher) {
      up_sub = es ? "RecompLauncher mantiene este juego actualizado automáticamente."
                  : "RecompLauncher keeps this up to date automatically.";
    } else if (up.phase == applehead::updater::UpdatePhase::kChecking) {
      up_sub = es ? "Buscando nuevas versiones en GitHub..." : "Checking GitHub Releases...";
    } else if (up.phase == applehead::updater::UpdatePhase::kUpdateAvailable) {
      up_sub = es ? std::format("Nueva versión {} disponible para descargar e instalar.",
                                up.latest_tag)
                  : std::format("New release {} is ready to download and install.", up.latest_tag);
    } else if (up.phase == applehead::updater::UpdatePhase::kDownloading) {
      up_sub = es ? std::format("Descargando y preparando actualización ({} %)...",
                                up.progress_percent)
                  : std::format("Downloading and staging update ({}%)...", up.progress_percent);
    } else if (up.phase == applehead::updater::UpdatePhase::kReadyToRestart) {
      up_sub = es ? "Actualización lista. Pulsa el botón para cerrar y aplicar."
                  : "Update staged. Click the button to close and apply.";
    } else if (up.phase == applehead::updater::UpdatePhase::kError) {
      up_sub = std::format("{}: {}", es ? "Aviso" : "Notice", up.error_message);
    } else {
      up_sub = es ? std::format("Estás al día ({}).", APPLEHEAD_VERSION_STR)
                  : std::format("Up to date ({}).", APPLEHEAD_VERSION_STR);
    }

    if (bold) {
      dl->AddText(bold, 15.0f * scale, ImVec2(up_pos.x + 18.0f * scale, up_pos.y + 16.0f * scale),
                  kTextPrimary, up_title.c_str());
    }
    if (regular) {
      dl->AddText(regular, 13.0f * scale, ImVec2(up_pos.x + 18.0f * scale, up_pos.y + 44.0f * scale),
                  kTextMuted, up_sub.c_str());
    }

    if (up.phase != applehead::updater::UpdatePhase::kManagedByLauncher &&
        up.phase != applehead::updater::UpdatePhase::kChecking &&
        up.phase != applehead::updater::UpdatePhase::kDownloading) {
      const float btn_w = 215.0f * scale;
      const float btn_h = 38.0f * scale;
      ImGui::SetCursorScreenPos(
          ImVec2(up_pos.x + content_w - btn_w - 16.0f * scale, up_pos.y + 25.0f * scale));
      if (up.phase == applehead::updater::UpdatePhase::kUpdateAvailable && !up.asset_url.empty()) {
        if (DrawPillButton("##upd_dl_btn", es ? "Descargar y actualizar" : "Download & Update",
                           ImVec2(btn_w, btn_h), true, bold, 13.5f * scale, 19.0f * scale)) {
          if (cb_.get_exe_dir) updater_.StartDownloadAndStage(cb_.get_exe_dir());
        }
      } else if (up.phase == applehead::updater::UpdatePhase::kReadyToRestart) {
        if (DrawPillButton("##upd_apply_btn", es ? "Aplicar y reiniciar" : "Apply & Restart",
                           ImVec2(btn_w, btn_h), true, bold, 13.5f * scale, 19.0f * scale)) {
          if (cb_.get_exe_dir && updater_.LaunchStagedUpdateAndQuit(cb_.get_exe_dir())) {
            action_ = HubAction::kQuit;
          }
        }
      } else {
        if (DrawPillButton("##upd_chk_btn", es ? "Buscar actualización" : "Check for Updates",
                           ImVec2(btn_w, btn_h), false, semibold, 13.5f * scale, 19.0f * scale)) {
          updater_.StartBackgroundCheck();
        }
      }
    }
    ImGui::SetCursorScreenPos(ImVec2(up_pos.x, up_pos.y + up_h + 6.0f * scale));
  }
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
  const char* hints = es ? "[Enter] Jugar   -   [Q / E] Secciones   -   [Esc] Salir"
                         : "[Enter] Play   -   [Q / E] Sections   -   [Esc] Exit";
  if (semibold) {
    const ImVec2 hsz = semibold->CalcTextSizeA(13.0f * scale, FLT_MAX, 0.0f, hints);
    dl->AddText(semibold, 13.0f * scale, ImVec2(w - 44.0f * scale - hsz.x, fy - 1.0f * scale),
                kTextMuted, hints);
  }
}

}
