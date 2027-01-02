#include "applehead_overlays.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <format>

#include <rex/kernel/object/notification_broadcaster.h>
#include <rex/kernel/title_runtime.h>
#include <rex/ui/dialog.h>
#include <rex/ui/style.h>

#include "kinect_nui_bridge.h"
#include "version.h"

namespace applehead::overlays {

namespace {

constexpr ImU32 kBackdrop = IM_COL32(5, 8, 14, 224);
constexpr ImU32 kPanelBg = IM_COL32(12, 19, 31, 248);
constexpr ImU32 kCardBg = IM_COL32(18, 28, 44, 236);
constexpr ImU32 kCardActive = IM_COL32(28, 44, 68, 246);
constexpr ImU32 kBorderSoft = IM_COL32(205, 231, 255, 48);
constexpr ImU32 kBorderAccent = IM_COL32(205, 231, 255, 210);
constexpr ImU32 kAccent = IM_COL32(205, 231, 255, 255);
constexpr ImU32 kAccentHover = IM_COL32(232, 245, 255, 255);
constexpr ImU32 kOnAccent = IM_COL32(10, 19, 32, 255);
constexpr ImU32 kTextPrimary = IM_COL32(245, 249, 253, 255);
constexpr ImU32 kTextMuted = IM_COL32(176, 198, 222, 236);
constexpr ImU32 kTextDim = IM_COL32(128, 152, 180, 220);
constexpr ImU32 kGreen = IM_COL32(102, 224, 158, 255);
constexpr ImU32 kIce = IM_COL32(166, 216, 255, 255);
constexpr ImU32 kWarn = IM_COL32(250, 200, 110, 255);

constexpr std::array<std::pair<int, int>, 19> kSkeletonBones = {{
    {3, 2},   {2, 1},   {1, 0},   {2, 4},   {4, 5},   {5, 6},   {6, 7},
    {2, 8},   {8, 9},   {9, 10},  {10, 11}, {0, 12},  {12, 13}, {13, 14},
    {14, 15}, {0, 16},  {16, 17}, {17, 18}, {18, 19},
}};

bool DrawActionButton(const char* id, const char* label, const ImVec2& size, bool primary,
                      ImFont* font, float font_px, float rounding, bool focused = false) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  const bool clicked = ImGui::InvisibleButton(id, size);
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();

  const ImU32 bg = primary ? (active ? kAccent : (hovered || focused ? kAccentHover : kAccent))
                           : (active ? IM_COL32(42, 62, 92, 245)
                                     : (hovered || focused ? IM_COL32(34, 52, 78, 242) : kCardBg));
  const ImU32 border =
      focused ? IM_COL32(255, 255, 255, 255)
              : (primary ? IM_COL32(255, 255, 255, hovered ? 255 : 185)
                         : (hovered ? kBorderAccent : kBorderSoft));
  const ImU32 txt_col = primary ? kOnAccent : kTextPrimary;

  const ImVec2 pmax(pos.x + size.x, pos.y + size.y);
  dl->AddRectFilled(pos, pmax, bg, rounding);
  dl->AddRect(pos, pmax, border, rounding, 0,
              focused ? 2.4f : (primary && hovered ? 2.0f : 1.2f));

  const ImVec2 tsz = font ? font->CalcTextSizeA(font_px, FLT_MAX, 0.0f, label)
                          : ImGui::CalcTextSize(label);
  const ImVec2 tpos(pos.x + (size.x - tsz.x) * 0.5f, pos.y + (size.y - tsz.y) * 0.5f);
  if (font) {
    dl->AddText(font, font_px, tpos, txt_col, label);
  } else {
    dl->AddText(tpos, txt_col, label);
  }
  return clicked;
}

bool ProjectJointToBox(const std::array<float, 3>& j, const ImVec2& box_min,
                       const ImVec2& box_size, ImVec2& out_pt) {
  const float z = j[2];
  if (z < 0.35f || !std::isfinite(z)) {
    return false;
  }
  const float nx = 0.5f + (j[0] / (z * 1.12f)) * 0.5f;
  const float ny = 0.52f - (j[1] / (z * 0.84f)) * 0.5f;
  out_pt.x = box_min.x + std::clamp(nx, 0.03f, 0.97f) * box_size.x;
  out_pt.y = box_min.y + std::clamp(ny, 0.03f, 0.97f) * box_size.y;
  return true;
}

}

void AppleheadModalOverlays::Bind(rex::ui::IUISystem* ui, rex::hid::IInputSystem* input,
                                  OverlayCallbacks callbacks) {
  ui_ = ui;
  input_ = input;
  cb_ = std::move(callbacks);
}

void AppleheadModalOverlays::Clear() {
  rumble_.Stop(input_);
  CloseAll();
  ui_ = nullptr;
  input_ = nullptr;
  cb_ = {};
}

void AppleheadModalOverlays::SetModalOpen(bool kinect_open, bool credits_open, bool from_game_guide) {
  const bool want_block = kinect_open || credits_open;
  if (!want_block) {
    rumble_.Stop(input_);
  }
  if (want_block && !holding_ui_block_ && input_) {
    input_->AcquireUIBlock();
    holding_ui_block_ = true;
  } else if (!want_block && holding_ui_block_ && input_) {
    input_->ReleaseUIBlock();
    holding_ui_block_ = false;
  }
  if (kinect_open && from_game_guide && !guide_ui_notified_) {
    guide_ui_notified_ = true;
    if (auto* rt = REX_RUNTIME()) {
      rt->GetNotificationBroadcaster().BroadcastNotification(0x00000009u, 1u);
    }
  } else if (!kinect_open && guide_ui_notified_) {
    guide_ui_notified_ = false;
    if (auto* rt = REX_RUNTIME()) {
      rt->GetNotificationBroadcaster().BroadcastNotification(0x00000009u, 0u);
    }
  }
  kinect_tuner_open_ = kinect_open;
  credits_open_ = credits_open;
  applehead::nui::SetPreviewCaptureEnabled(kinect_open);
  rex::hid::PadState init_pad{};
  if (applehead::pad::PollMergedPadForUI(input_, init_pad, &active_pad_slot_)) {
    prev_pad_buttons_ = init_pad.buttons;
  } else {
    prev_pad_buttons_ = 0;
  }
  for (double& t : pad_next_repeat_s_) {
    t = 0.0;
  }
}

void AppleheadModalOverlays::OpenKinectTuner(bool from_game_guide) {
  show_depth_view_ = false;
  const std::string cur_mode = cb_.get_sensor_mode ? cb_.get_sensor_mode() : "kinect_v1";
  tuner_focus_ = (cur_mode == "kinect_v2") ? 1
                 : ((cur_mode == "webcam") ? 2 : ((cur_mode == "virtual") ? 3 : 0));
  SetModalOpen(true, false, from_game_guide);
}

void AppleheadModalOverlays::OpenRecompCredits() {
  credits_scroll_y_ = 0.0f;
  credits_manual_scroll_ = false;
  SetModalOpen(false, true);
}

void AppleheadModalOverlays::CloseAll() {
  SetModalOpen(false, false);
}

void AppleheadModalOverlays::Draw(ImGuiIO& io) {
  if (!ui_ || !IsAnyOpen()) {
    return;
  }
  const bool es = cb_.is_spanish ? cb_.is_spanish() : true;
  if (kinect_tuner_open_) {
    DrawKinectTuner(io, es);
  } else if (credits_open_) {
    DrawRecompCredits(io, es);
  }
}

void AppleheadModalOverlays::DrawKinectTuner(ImGuiIO& io, bool es) {
  const float w = io.DisplaySize.x;
  const float h = io.DisplaySize.y;
  const float scale = std::clamp(h / 720.0f, 0.80f, 1.85f);

  rex::hid::PadState pad_state{};
  rex::u16 pad_pressed = 0;
  if (applehead::pad::PollMergedPadForUI(input_, pad_state, &active_pad_slot_)) {
    pad_pressed = static_cast<rex::u16>(pad_state.buttons & ~prev_pad_buttons_);
    prev_pad_buttons_ = pad_state.buttons;
  } else {
    prev_pad_buttons_ = 0;
  }

  const double now_s = ImGui::GetTime();
  rumble_.Tick(input_, now_s);
  const bool vib_on = !input_ || input_->GetSettings().vibration.Get();

  const auto glyph_fam = applehead::nui::GetControllerGlyphFamily();
  const bool swap_ab =
      (glyph_fam == applehead::nui::ControllerGlyphFamily::kNintendo) &&
      applehead::nui::GetNintendoSwapAB();
  const rex::u16 confirm_mask = swap_ab ? rex::hid::kPadB : rex::hid::kPadA;
  const rex::u16 back_mask = swap_ab ? rex::hid::kPadA : rex::hid::kPadB;

  if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
      (pad_pressed & back_mask) != 0 ||
      (pad_pressed & rex::hid::kPadBack) != 0) {
    CloseAll();
    return;
  }
  if ((pad_pressed & rex::hid::kPadStart) != 0 || ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
    CloseAll();
    if (cb_.open_advanced_settings) {
      cb_.open_advanced_settings();
    }
    return;
  }
  if ((pad_pressed & (rex::hid::kPadX | rex::hid::kPadLeftShoulder | rex::hid::kPadRightShoulder)) != 0 ||
      ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {
    show_depth_view_ = !show_depth_view_;
    if (vib_on) {
      rumble_.Trigger(input_, active_pad_slot_, 0x0000, 0x2800, now_s, 0.035);
    }
  }

  const float lx = static_cast<float>(pad_state.thumb_lx) / 32767.0f;
  const float ly = static_cast<float>(pad_state.thumb_ly) / 32767.0f;
  const float nav_thresh = std::max(0.45f, applehead::nui::GetStickDeadzone() + 0.18f);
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
      pad_next_repeat_s_[slot] = now_s + 0.105;
      return true;
    }
    return false;
  };
  const bool pad_dir_u =
      sample_pad_dir(0, (pad_state.buttons & rex::hid::kPadDPadUp) != 0 || ly > nav_thresh);
  const bool pad_dir_d =
      sample_pad_dir(1, (pad_state.buttons & rex::hid::kPadDPadDown) != 0 || ly < -nav_thresh);
  const bool pad_dir_l =
      sample_pad_dir(2, (pad_state.buttons & rex::hid::kPadDPadLeft) != 0 || lx < -nav_thresh);
  const bool pad_dir_r =
      sample_pad_dir(3, (pad_state.buttons & rex::hid::kPadDPadRight) != 0 || lx > nav_thresh);
  const bool nav_up = ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) || pad_dir_u;
  const bool nav_down = ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) || pad_dir_d;
  const bool nav_left = ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true) || pad_dir_l;
  const bool nav_right = ImGui::IsKeyPressed(ImGuiKey_RightArrow, true) || pad_dir_r;
  const bool pad_nav_moved = pad_dir_u || pad_dir_d || pad_dir_l || pad_dir_r;

  bool nav_moved = false;
  if (nav_up) {
    tuner_focus_ = (tuner_focus_ >= 4) ? 3 : ((tuner_focus_ == 0) ? 4 : (tuner_focus_ - 1));
    nav_moved = true;
  } else if (nav_down) {
    tuner_focus_ = (tuner_focus_ >= 4) ? 0 : (tuner_focus_ + 1);
    nav_moved = true;
  } else if (nav_left || nav_right) {
    if (tuner_focus_ == 4 || tuner_focus_ == 5) {
      tuner_focus_ = (tuner_focus_ == 4) ? 5 : 4;
      nav_moved = true;
    } else if (nav_right && tuner_focus_ < 4) {
      tuner_focus_ = 5;
      nav_moved = true;
    } else if (nav_left) {
      tuner_focus_ = 4;
      nav_moved = true;
    }
  }
  if (nav_moved && pad_nav_moved && vib_on) {
    rumble_.Trigger(input_, active_pad_slot_, 0x0000, 0x2200, now_s, 0.028);
  }

  const bool pad_confirm_now = (pad_pressed & confirm_mask) != 0;
  const bool nav_confirm = ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                           ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
                           ImGui::IsKeyPressed(ImGuiKey_Space, false) || pad_confirm_now;
  if (nav_confirm) {
    if (tuner_focus_ == 4) {
      CloseAll();
      return;
    }
    if (tuner_focus_ == 5) {
      CloseAll();
      if (cb_.open_advanced_settings) {
        cb_.open_advanced_settings();
      }
      return;
    }
    static constexpr std::array<const char*, 4> kTunerModes = {
        "kinect_v1", "kinect_v2", "webcam", "virtual"};
    if (tuner_focus_ >= 0 && tuner_focus_ < 4 && cb_.set_sensor_mode) {
      cb_.set_sensor_mode(kTunerModes[static_cast<size_t>(tuner_focus_)]);
      if (pad_confirm_now && vib_on) {
        rumble_.Trigger(input_, active_pad_slot_, 0x2000, 0x4200, now_s, 0.055);
      }
    }
  }

  ImFont* title_font = ui_->GetDialogFont(rex::ui::DialogFont::kTitle);
  ImFont* bold = ui_->GetDialogFont(rex::ui::DialogFont::kBold);
  ImFont* semibold = ui_->GetDialogFont(rex::ui::DialogFont::kSemiBold);
  ImFont* regular = ui_->GetDialogFont(rex::ui::DialogFont::kRegular);
  ImFont* mono = ui_->GetDialogFont(rex::ui::DialogFont::kMono);

  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.02f, 0.03f, 0.06f, 0.88f));

  constexpr ImGuiWindowFlags kModalFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
      ImGuiWindowFlags_NoSavedSettings;

  if (ImGui::Begin("##AppleheadKinectTunerModal", nullptr, kModalFlags)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(w, h), kBackdrop);

    const float pw = std::min(1040.0f * scale, w - 56.0f * scale);
    const float ph = std::min(620.0f * scale, h - 44.0f * scale);
    const float px = (w - pw) * 0.5f;
    const float py = (h - ph) * 0.5f;

    dl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw, py + ph), kPanelBg, 16.0f * scale);
    dl->AddRect(ImVec2(px, py), ImVec2(px + pw, py + ph), kBorderAccent, 16.0f * scale, 0, 1.5f);

    const float pad = 26.0f * scale;
    if (mono) {
      dl->AddText(mono, 11.5f * scale, ImVec2(px + pad, py + 20.0f * scale), kAccent,
                  es ? "CONFIGURADOR DE KINECT - VISTA PREVIA Y ESPACIO DE JUEGO"
                     : "KINECT CONFIGURATOR - LIVE PREVIEW & PLAY SPACE");
    }
    if (title_font) {
      dl->AddText(title_font, 28.0f * scale, ImVec2(px + pad, py + 38.0f * scale), kTextPrimary,
                  es ? "Sensor, Cámara y Recomendaciones" : "Sensor, Camera & Setup Guide");
    }

    const auto snap = applehead::nui::GetKinectPreviewSnapshot();
    const std::string cur_mode = cb_.get_sensor_mode ? cb_.get_sensor_mode() : "kinect_v1";

    const float body_y = py + 84.0f * scale;
    const float left_w = std::min(430.0f * scale, pw * 0.44f);
    const float right_x = px + pad + left_w + 22.0f * scale;
    const float right_w = (px + pw - pad) - right_x;

    const float cam_w = left_w;
    const float cam_h = cam_w * 0.75f;
    const ImVec2 cam_min(px + pad, body_y + 34.0f * scale);
    const ImVec2 cam_max(cam_min.x + cam_w, cam_min.y + cam_h);

    ImGui::SetCursorScreenPos(ImVec2(cam_min.x, body_y));
    if (DrawActionButton("##view_rgb_btn",
                         es ? "Cámara Color + Silueta" : "Color Camera + Silhouette",
                         ImVec2((cam_w - 8.0f * scale) * 0.5f, 28.0f * scale), !show_depth_view_,
                         semibold, 12.5f * scale, 7.0f * scale)) {
      show_depth_view_ = false;
    }
    ImGui::SameLine(0.0f, 8.0f * scale);
    if (DrawActionButton("##view_ir_btn",
                         es ? "Profundidad IR + Esqueleto" : "IR Depth + Skeleton",
                         ImVec2((cam_w - 8.0f * scale) * 0.5f, 28.0f * scale), show_depth_view_,
                         semibold, 12.5f * scale, 7.0f * scale)) {
      show_depth_view_ = true;
    }

    dl->AddRectFilled(cam_min, cam_max, IM_COL32(7, 11, 18, 255), 10.0f * scale);

    const bool has_live_pixels =
        snap.real_sensor_active && (show_depth_view_ ? snap.has_depth_feed : snap.has_color_feed);
    if (has_live_pixels || (snap.real_sensor_active && snap.has_depth_feed)) {
      const float cw = cam_w / static_cast<float>(applehead::nui::kPreviewWidth);
      const float ch = cam_h / static_cast<float>(applehead::nui::kPreviewHeight);
      for (int cy = 0; cy < applehead::nui::kPreviewHeight; ++cy) {
        for (int cx = 0; cx < applehead::nui::kPreviewWidth; ++cx) {
          const size_t idx = static_cast<size_t>(cy * applehead::nui::kPreviewWidth + cx);
          ImU32 col = IM_COL32(10, 16, 26, 255);
          const uint8_t pmask = snap.player_mask[idx];
          if (!show_depth_view_ && snap.has_color_feed) {
            col = snap.color_abgr[idx];
            if (pmask != 0u) {
              const uint32_t r = std::min(255u, ((col >> 0) & 0xFFu) + 25u);
              const uint32_t g = std::min(255u, ((col >> 8) & 0xFFu) + 45u);
              const uint32_t b = std::min(255u, ((col >> 16) & 0xFFu) + 65u);
              col = 0xFF000000u | (b << 16) | (g << 8) | r;
            }
          } else {
            const uint16_t dmm = snap.depth_mm[idx];
            if (dmm > 300u && dmm < 4500u) {
              const float t = 1.0f - std::clamp((static_cast<float>(dmm) - 800.0f) / 3200.0f,
                                                0.0f, 1.0f);
              if (pmask != 0u) {
                const int br = static_cast<int>(155.0f + 100.0f * t);
                col = IM_COL32(br - 35, br - 10, br, 255);
              } else {
                const int v = static_cast<int>(22.0f + 82.0f * t);
                col = IM_COL32(v / 2, v, v + 26, 255);
              }
            }
          }
          const ImVec2 p0(cam_min.x + static_cast<float>(cx) * cw,
                          cam_min.y + static_cast<float>(cy) * ch);
          dl->AddRectFilled(p0, ImVec2(p0.x + cw + 0.6f, p0.y + ch + 0.6f), col);
        }
      }
    } else {
      for (int i = 1; i < 6; ++i) {
        const float gx = cam_min.x + (cam_w * static_cast<float>(i)) / 6.0f;
        const float gy = cam_min.y + (cam_h * static_cast<float>(i)) / 6.0f;
        dl->AddLine(ImVec2(gx, cam_min.y), ImVec2(gx, cam_max.y), IM_COL32(160, 205, 255, 18));
        dl->AddLine(ImVec2(cam_min.x, gy), ImVec2(cam_max.x, gy), IM_COL32(160, 205, 255, 18));
      }
      const ImVec2 zone_min(cam_min.x + cam_w * 0.22f, cam_min.y + cam_h * 0.72f);
      const ImVec2 zone_max(cam_min.x + cam_w * 0.78f, cam_min.y + cam_h * 0.92f);
      dl->AddRectFilled(zone_min, zone_max, IM_COL32(102, 224, 158, 22), 6.0f * scale);
      dl->AddRect(zone_min, zone_max, IM_COL32(102, 224, 158, 95), 6.0f * scale);
      if (mono) {
        const char* ztxt = es ? "ZONA OPTIMA 1.8 m - 2.5 m" : "OPTIMAL ZONE 1.8 m - 2.5 m";
        const ImVec2 zsz = mono->CalcTextSizeA(10.5f * scale, FLT_MAX, 0.0f, ztxt);
        dl->AddText(mono, 10.5f * scale,
                    ImVec2(cam_min.x + (cam_w - zsz.x) * 0.5f, cam_max.y - 22.0f * scale),
                    IM_COL32(150, 232, 186, 210), ztxt);
      }
    }

    if (snap.has_skeleton) {
      const ImVec2 box_sz(cam_w, cam_h);
      for (const auto& [a, b] : kSkeletonBones) {
        if (snap.joint_tracked[static_cast<size_t>(a)] == 0 ||
            snap.joint_tracked[static_cast<size_t>(b)] == 0) {
          continue;
        }
        ImVec2 pa{}, pb{};
        if (ProjectJointToBox(snap.joints[static_cast<size_t>(a)], cam_min, box_sz, pa) &&
            ProjectJointToBox(snap.joints[static_cast<size_t>(b)], cam_min, box_sz, pb)) {
          dl->AddLine(pa, pb, snap.real_sensor_active ? kGreen : kIce, 2.4f * scale);
        }
      }
      for (size_t j = 0; j < 20; ++j) {
        if (snap.joint_tracked[j] == 0) continue;
        ImVec2 pj{};
        if (ProjectJointToBox(snap.joints[j], cam_min, box_sz, pj)) {
          const float r = (j == 3 || j == 7 || j == 11) ? (4.6f * scale) : (3.1f * scale);
          dl->AddCircleFilled(pj, r, IM_COL32(240, 250, 255, 245), 12);
        }
      }
    }

    dl->AddRect(cam_min, cam_max, kBorderAccent, 10.0f * scale, 0, 1.4f);

    const float tele_y = cam_max.y + 10.0f * scale;
    const float tele_h = 84.0f * scale;
    dl->AddRectFilled(ImVec2(cam_min.x, tele_y), ImVec2(cam_max.x, tele_y + tele_h), kCardBg,
                      10.0f * scale);
    dl->AddRect(ImVec2(cam_min.x, tele_y), ImVec2(cam_max.x, tele_y + tele_h), kBorderSoft,
                10.0f * scale);

    ImU32 badge_col = kIce;
    std::string status_line;
    std::string dist_line;
    if (cur_mode == "webcam") {
      if (snap.legacy_sensor_active) {
        badge_col = kGreen;
        status_line = es ? "Webcam activa via Legacy Sensor" : "Webcam active via Legacy Sensor";
        dist_line =
            (snap.tracked_count > 0)
                ? (es ? "Puente compartido activo - 20 articulaciones y silueta listas."
                      : "Shared bridge active - 20 joints & silhouette ready.")
                : (es ? "Esperando silueta desde Legacy Sensor..."
                      : "Waiting for skeleton from Legacy Sensor...");
      } else if (snap.webcam_ai_ready && snap.webcam_present) {
        badge_col = (snap.tracked_count > 0) ? kGreen : kWarn;
        status_line = (snap.tracked_count > 0)
                          ? (es ? "Webcam IA activa (MoveNet 20 art.)"
                                : "Webcam AI active (MoveNet 20 joints)")
                          : (es ? "Webcam IA activa - Colocate frente a la camara"
                                : "Webcam AI active - Step in front of camera");
        dist_line = es ? "Rastreo corporal neuronal + silueta 320x240 en vivo."
                       : "Neural full-body pose + live 320x240 silhouette feed.";
      } else if (snap.webcam_present) {
        badge_col = kWarn;
        status_line = es ? "Webcam activa (Movimiento basico)" : "Webcam active (Basic motion)";
        dist_line =
            es ? "Instala 'Motor IA Webcam' en Ajustes -> Requisitos para 20 art."
               : "Install 'Webcam AI Engine' in Settings -> Prerequisites for 20 joints.";
      } else {
        badge_col = kWarn;
        status_line = es ? "Modo Webcam - Camara no detectada" : "Webcam mode - No camera found";
        dist_line = es ? "Conecta una camara USB o usa Kinect Virtual."
                       : "Plug in a USB webcam or switch to Virtual Kinect.";
      }
    } else if (cur_mode == "kinect_v2") {
      if (snap.active_kind == applehead::nui::ActiveSensorKind::kKinectV2) {
        if (snap.tracked_count > 0) {
          badge_col = kGreen;
          status_line = es ? "Kinect v2 (Xbox One) rastreando 20 articulaciones"
                           : "Kinect v2 (Xbox One) tracking 20 joints";
        } else {
          badge_col = kWarn;
          status_line = es ? "Kinect v2 activo - Ningun jugador frente al sensor"
                           : "Kinect v2 active - No player in front of sensor";
        }
        dist_line = (snap.player_distance_m > 0.2f)
                        ? std::format("{}: {:.2f} m (Kinect v2 SDK 2.0)",
                                      es ? "Distancia" : "Distance", snap.player_distance_m)
                        : (es ? "Sensor Xbox One conectado - 1.8 m a 2.8 m recomendados."
                              : "Xbox One sensor connected - stand 1.8 m to 2.8 m away.");
      } else {
        badge_col = kWarn;
        status_line = es ? "Kinect v2 no conectado (Virtual de respaldo)"
                         : "Kinect v2 unplugged (Virtual fallback)";
        dist_line = es ? "Requiere Kinect for Windows SDK v2.0 y sensor Xbox One."
                       : "Requires Kinect for Windows SDK v2.0 and Xbox One sensor.";
      }
    } else if (snap.real_sensor_active) {
      if (snap.tracked_count > 0) {
        badge_col = kGreen;
        status_line = es ? "Jugador detectado y rastreado (20 articulaciones)"
                         : "Player detected and tracked (20 joints)";
      } else if (snap.detected_count > 0) {
        badge_col = kWarn;
        status_line = es ? "Silueta detectada - Da un paso al centro"
                         : "Player detected - Step toward the center";
      } else {
        badge_col = kWarn;
        status_line = es ? "Kinect v1 activo - Ningun jugador frente al sensor"
                         : "Kinect v1 active - No player in front of sensor";
      }
      if (snap.player_distance_m > 0.2f) {
        const char* hint =
            (snap.player_distance_m < 1.75f)
                ? (es ? "(Muy cerca: retrocede a 1.8 - 2.5 m)" : "(Too close: step back to 1.8 - 2.5 m)")
                : ((snap.player_distance_m > 2.85f)
                       ? (es ? "(Lejos: acercate a 1.8 - 2.5 m)" : "(Far: step closer to 1.8 - 2.5 m)")
                       : (es ? "(Distancia optima)" : "(Optimal distance)"));
        dist_line = std::format("{}: {:.2f} m {}  |  Tilt: {} deg",
                                es ? "Distancia" : "Distance", snap.player_distance_m, hint,
                                snap.elevation_deg);
      } else {
        dist_line = es ? "Colocate entre 1.8 m y 2.5 m frente al sensor Kinect."
                       : "Stand 1.8 m to 2.5 m (6 to 8 ft) in front of the Kinect sensor.";
      }
    } else {
      badge_col = kIce;
      status_line = es ? "Kinect Virtual activo (Mouse, Teclado y Control)"
                       : "Virtual Kinect active (Mouse, Keyboard & Controller)";
      dist_line = snap.kinect_v1_present || snap.kinect_v2_present
                      ? (es ? "Sensor Kinect detectado por USB (pausado por modo Virtual)."
                            : "Physical Kinect detected via USB (paused in Virtual mode).")
                      : (es ? "Esqueleto simulado a 2.55 m - Listo para jugar sin camara."
                            : "Simulated skeleton at 2.55 m - Ready to play sensor-free.");
    }

    dl->AddCircleFilled(ImVec2(cam_min.x + 18.0f * scale, tele_y + 22.0f * scale), 5.0f * scale,
                        badge_col, 12);
    if (bold) {
      dl->AddText(bold, 14.5f * scale, ImVec2(cam_min.x + 30.0f * scale, tele_y + 14.0f * scale),
                  kTextPrimary, status_line.c_str());
    }
    if (regular) {
      dl->AddText(regular, 12.8f * scale, ImVec2(cam_min.x + 16.0f * scale, tele_y + 40.0f * scale),
                  kTextMuted, dist_line.c_str());
      const std::string px_info =
          snap.real_sensor_active
              ? std::format("{}: {} px", es ? "Píxeles de silueta" : "Silhouette pixels",
                            snap.player_pixels)
              : (es ? "Mueve el mouse o pulsa 1-4 / Q / E para probar el esqueleto en vivo."
                    : "Move mouse or press 1-4 / Q / E to preview live skeleton motion.");
      dl->AddText(regular, 12.0f * scale, ImVec2(cam_min.x + 16.0f * scale, tele_y + 60.0f * scale),
                  kTextDim, px_info.c_str());
    }

    if (mono) {
      dl->AddText(mono, 11.5f * scale, ImVec2(right_x, body_y), kAccent,
                  es ? "MODO DE ENTRADA DE MOVIMIENTO" : "MOTION INPUT SOURCE");
    }

    auto draw_mode_card = [&](int idx, const char* mode_id, const char* title, const char* sub,
                              const char* badge_txt, ImU32 badge_c, float y_top, float card_h) {
      ImGui::SetCursorScreenPos(ImVec2(right_x, y_top));
      const std::string bid = std::format("##kt_mode_{}", idx);
      const bool clicked = ImGui::InvisibleButton(bid.c_str(), ImVec2(right_w, card_h));
      const bool hov = ImGui::IsItemHovered();
      const bool sel = (cur_mode == mode_id);
      const bool foc = (tuner_focus_ == idx);

      dl->AddRectFilled(ImVec2(right_x, y_top), ImVec2(right_x + right_w, y_top + card_h),
                        sel ? kCardActive : ((hov || foc) ? IM_COL32(26, 40, 64, 244) : kCardBg),
                        10.0f * scale);
      dl->AddRect(ImVec2(right_x, y_top), ImVec2(right_x + right_w, y_top + card_h),
                  foc ? IM_COL32(236, 246, 255, 255) : (sel ? kBorderAccent : kBorderSoft),
                  10.0f * scale, 0, foc ? 2.4f : (sel ? 1.8f : 1.0f));

      dl->AddCircle(ImVec2(right_x + 18.0f * scale, y_top + 18.0f * scale), 5.8f * scale,
                    sel ? kAccent : kTextDim, 14, 1.6f);
      if (sel) {
        dl->AddCircleFilled(ImVec2(right_x + 18.0f * scale, y_top + 18.0f * scale), 3.0f * scale,
                            kAccent, 10);
      }
      if (bold) {
        dl->AddText(bold, 14.0f * scale, ImVec2(right_x + 32.0f * scale, y_top + 9.0f * scale),
                    kTextPrimary, title);
      }
      if (badge_txt && *badge_txt && mono) {
        const ImVec2 bsz = mono->CalcTextSizeA(10.0f * scale, FLT_MAX, 0.0f, badge_txt);
        const float bx = right_x + right_w - 14.0f * scale - bsz.x - 12.0f * scale;
        dl->AddRectFilled(ImVec2(bx, y_top + 8.0f * scale),
                          ImVec2(bx + bsz.x + 12.0f * scale, y_top + 25.0f * scale),
                          IM_COL32(10, 16, 26, 230), 6.0f * scale);
        dl->AddText(mono, 10.0f * scale, ImVec2(bx + 6.0f * scale, y_top + 11.0f * scale), badge_c,
                    badge_txt);
      }
      if (regular) {
        dl->AddText(regular, 12.5f * scale, ImVec2(right_x + 32.0f * scale, y_top + 29.0f * scale),
                    IM_COL32(178, 204, 230, 242), sub, nullptr, right_w - 42.0f * scale);
      }
      if (clicked && cb_.set_sensor_mode) {
        tuner_focus_ = idx;
        cb_.set_sensor_mode(mode_id);
        if (vib_on) {
          rumble_.Trigger(input_, active_pad_slot_, 0x2000, 0x4200, now_s, 0.055);
        }
      }
    };

    float cy_right = body_y + 20.0f * scale;
    draw_mode_card(
        0, "kinect_v1",
        es ? "Kinect v1 (Xbox 360 / Kinect for Windows)"
           : "Kinect v1 (Xbox 360 / Kinect for Windows)",
        es ? "RGB + profundidad IR y esqueleto nativo (SDK v1.8)."
           : "RGB + IR depth silhouette & 20-joint skeleton (SDK v1.8).",
        snap.kinect_v1_present ? (es ? "DETECTADO" : "DETECTED")
                               : (es ? "NO CONECTADO" : "UNPLUGGED"),
        snap.kinect_v1_present ? kGreen : kWarn, cy_right, 52.0f * scale);
    cy_right += 57.0f * scale;

    draw_mode_card(
        1, "kinect_v2",
        es ? "Kinect v2 (Xbox One / Windows SDK v2.0)"
           : "Kinect v2 (Xbox One / Windows SDK v2.0)",
        es ? "Remapeo nativo 25->20 art. + BodyIndex (SDK v2.0)."
           : "Native 25->20 joint COM bridge + BodyIndex mask (SDK v2.0).",
        snap.kinect_v2_present ? (es ? "DETECTADO" : "DETECTED")
                               : (es ? "NO CONECTADO" : "UNPLUGGED"),
        snap.kinect_v2_present ? kGreen : kWarn, cy_right, 52.0f * scale);
    cy_right += 57.0f * scale;

    const char* wc_badge =
        snap.legacy_sensor_active
            ? "LEGACY SENSOR"
            : (snap.webcam_ai_ready
                   ? (snap.webcam_present ? (es ? "IA LISTA" : "AI READY")
                                          : (es ? "SIN CAMARA" : "NO CAMERA"))
                   : (snap.webcam_present ? (es ? "BASICO" : "BASIC")
                                          : (es ? "SIN CAMARA" : "NO CAMERA")));
    const ImU32 wc_col =
        (snap.legacy_sensor_active || (snap.webcam_ai_ready && snap.webcam_present)) ? kGreen : kWarn;
    draw_mode_card(
        2, "webcam",
        es ? "Webcam / Legacy Sensor (Cuerpo Completo)"
           : "Webcam / Legacy Sensor (Full-Body)",
        es ? "MoveNet IA 20 art., puente Legacy Sensor o movimiento basico."
           : "MoveNet 20-joint AI, Legacy Sensor bridge, or motion fallback.",
        wc_badge, wc_col, cy_right, 52.0f * scale);
    cy_right += 57.0f * scale;

    draw_mode_card(
        3, "virtual",
        es ? "Kinect Virtual (Mouse, Teclado o Control)"
           : "Virtual Kinect (Mouse, Keyboard or Gamepad)",
        es ? "Emulacion ligera sin camara para menus, canto y partidas."
           : "Zero-camera lightweight emulation for menus, singing & play.",
        es ? "BAJO CONSUMO" : "LOW OVERHEAD", kIce, cy_right, 52.0f * scale);
    cy_right += 60.0f * scale;

    if (mono) {
      dl->AddText(mono, 11.5f * scale, ImVec2(right_x, cy_right), kAccent,
                  es ? "RECOMENDACIONES OFICIALES DE ESPACIO E ILUMINACION"
                     : "OFFICIAL PLAY-SPACE & LIGHTING GUIDELINES");
    }
    cy_right += 18.0f * scale;

    const float guide_h = (py + ph - 66.0f * scale) - cy_right;
    dl->AddRectFilled(ImVec2(right_x, cy_right), ImVec2(right_x + right_w, cy_right + guide_h),
                      kCardBg, 10.0f * scale);
    dl->AddRect(ImVec2(right_x, cy_right), ImVec2(right_x + right_w, cy_right + guide_h),
                kBorderSoft, 10.0f * scale);

    if (regular) {
      const char* tips =
          es ? "- Distancia al sensor: juega a 1.8 m - 2.5 m (6 a 8 pies) del Kinect (2.5 m para 2 jugadores).\n"
               "- Buena iluminación: ilumina tu cuarto de forma uniforme; evita ventanas con sol directo detrás de ti.\n"
               "- Ubicación del sensor: colócalo centrado entre 0.6 m y 1.8 m de altura, sin obstruir su motor de inclinación.\n"
               "- Espacio despejado: despeja muebles, mascotas y objetos en un radio de 2.0 m para mover brazos y piernas."
             : "- Sensor distance: stand 1.8 m - 2.5 m (6 to 8 ft) from Kinect (2.5 m for 2 players).\n"
               "- Even room lighting: keep your face and body well lit; avoid direct sunlight or bright windows behind you.\n"
               "- Sensor placement: place centered 0.6 m to 1.8 m off the floor without blocking its tilt base.\n"
               "- Clear play area: clear obstacles within 2.0 m so you can extend arms and step safely.";
      ImGui::SetCursorScreenPos(ImVec2(right_x + 14.0f * scale, cy_right + 10.0f * scale));
      ImGui::PushFont(regular);
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.84f, 0.91f, 0.97f, 0.96f));
      ImGui::PushTextWrapPos(right_x + right_w - 14.0f * scale);
      ImGui::TextUnformatted(tips);
      ImGui::PopTextWrapPos();
      ImGui::PopStyleColor();
      ImGui::PopFont();
    }

    const float btn_y = py + ph - 52.0f * scale;
    ImGui::SetCursorScreenPos(ImVec2(px + pad, btn_y));
    if (DrawActionButton("##kt_close",
                         es ? "Listo / Volver al juego (Esc / B)" : "Done / Back to Game (Esc / B)",
                         ImVec2(255.0f * scale, 38.0f * scale), true, bold, 14.0f * scale,
                         19.0f * scale, tuner_focus_ == 4)) {
      CloseAll();
    }
    ImGui::SameLine(0.0f, 12.0f * scale);
    if (DrawActionButton("##kt_adv", es ? "Abrir Ajustes Avanzados (F2)" : "Open Advanced Settings (F2)",
                         ImVec2(240.0f * scale, 38.0f * scale), false, semibold, 13.5f * scale,
                         19.0f * scale, tuner_focus_ == 5)) {
      CloseAll();
      if (cb_.open_advanced_settings) {
        cb_.open_advanced_settings();
      }
    }

    if (mono) {
      const char* kt_hint = nullptr;
      if (glyph_fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
        kt_hint = es ? "[Cruceta] Mover  [X] Elegir  [Cuadrado] Vista  [Circulo] Volver"
                     : "[D-Pad] Move  [X] Select  [Square] View  [Circle] Back";
      } else if (glyph_fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
        kt_hint = es ? (swap_ab ? "[Cruceta] Mover  [A] Elegir  [Y] Vista  [B] Volver"
                                : "[Cruceta] Mover  [B] Elegir  [Y] Vista  [A] Volver")
                     : (swap_ab ? "[D-Pad] Move  [A] Select  [Y] View  [B] Back"
                                : "[D-Pad] Move  [B] Select  [Y] View  [A] Back");
      } else if (glyph_fam == applehead::nui::ControllerGlyphFamily::kXbox ||
                 glyph_fam == applehead::nui::ControllerGlyphFamily::kGeneric) {
        kt_hint = es ? "[Cruceta] Mover  [A] Elegir  [X] Vista  [B] Volver"
                     : "[D-Pad] Move  [A] Select  [X] View  [B] Back";
      } else {
        kt_hint = es ? "[Flechas] Mover  [Enter] Elegir  [Tab] Vista  [Esc] Volver"
                     : "[Arrows] Move  [Enter] Select  [Tab] View  [Esc] Back";
      }
      const ImVec2 hsz = mono->CalcTextSizeA(10.5f * scale, FLT_MAX, 0.0f, kt_hint);
      dl->AddText(mono, 10.5f * scale,
                  ImVec2(px + pw - pad - hsz.x, btn_y + (38.0f * scale - hsz.y) * 0.5f), kTextDim,
                  kt_hint);
    }
  }
  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
}

void AppleheadModalOverlays::DrawRecompCredits(ImGuiIO& io, bool es) {
  const float w = io.DisplaySize.x;
  const float h = io.DisplaySize.y;
  const float scale = std::clamp(h / 720.0f, 0.80f, 1.85f);

  rex::hid::PadState pad_state{};
  rex::u16 pad_pressed = 0;
  if (applehead::pad::PollMergedPadForUI(input_, pad_state, &active_pad_slot_)) {
    pad_pressed = static_cast<rex::u16>(pad_state.buttons & ~prev_pad_buttons_);
    prev_pad_buttons_ = pad_state.buttons;
  } else {
    prev_pad_buttons_ = 0;
  }

  const bool swap_ab =
      (applehead::nui::GetControllerGlyphFamily() == applehead::nui::ControllerGlyphFamily::kNintendo) &&
      applehead::nui::GetNintendoSwapAB();
  const rex::u16 confirm_mask = swap_ab ? rex::hid::kPadB : rex::hid::kPadA;
  const rex::u16 back_mask = swap_ab ? rex::hid::kPadA : rex::hid::kPadB;

  if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
      (pad_pressed & back_mask) != 0) {
    CloseAll();
    return;
  }
  if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
      ImGui::IsKeyPressed(ImGuiKey_Space, false) ||
      (pad_pressed & confirm_mask) != 0 ||
      (pad_pressed & rex::hid::kPadStart) != 0) {
    CloseAll();
    if (cb_.continue_original_credits) {
      cb_.continue_original_credits();
    }
    return;
  }

  const float ly = static_cast<float>(pad_state.thumb_ly) / 32767.0f;
  const float dz = applehead::nui::GetStickDeadzone();
  const bool pad_scroll_down = (pad_state.buttons & rex::hid::kPadDPadDown) != 0 || ly < -dz;
  const bool pad_scroll_up = (pad_state.buttons & rex::hid::kPadDPadUp) != 0 || ly > dz;

  if (std::fabs(io.MouseWheel) > 0.01f) {
    credits_manual_scroll_ = true;
    credits_scroll_y_ = std::max(0.0f, credits_scroll_y_ - io.MouseWheel * 42.0f * scale);
  } else if (ImGui::IsKeyDown(ImGuiKey_DownArrow) || pad_scroll_down) {
    credits_manual_scroll_ = true;
    credits_scroll_y_ += 180.0f * scale * io.DeltaTime;
  } else if (ImGui::IsKeyDown(ImGuiKey_UpArrow) || pad_scroll_up) {
    credits_manual_scroll_ = true;
    credits_scroll_y_ = std::max(0.0f, credits_scroll_y_ - 180.0f * scale * io.DeltaTime);
  } else if (!credits_manual_scroll_) {
    credits_scroll_y_ += 24.0f * scale * io.DeltaTime;
  }

  ImFont* title_font = ui_->GetDialogFont(rex::ui::DialogFont::kTitle);
  ImFont* bold = ui_->GetDialogFont(rex::ui::DialogFont::kBold);
  ImFont* semibold = ui_->GetDialogFont(rex::ui::DialogFont::kSemiBold);
  ImFont* regular = ui_->GetDialogFont(rex::ui::DialogFont::kRegular);
  ImFont* mono = ui_->GetDialogFont(rex::ui::DialogFont::kMono);

  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.02f, 0.03f, 0.06f, 0.90f));

  constexpr ImGuiWindowFlags kModalFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
      ImGuiWindowFlags_NoSavedSettings;

  if (ImGui::Begin("##AppleheadRecompCreditsModal", nullptr, kModalFlags)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(w, h), kBackdrop);

    const float pw = std::min(880.0f * scale, w - 64.0f * scale);
    const float ph = std::min(600.0f * scale, h - 48.0f * scale);
    const float px = (w - pw) * 0.5f;
    const float py = (h - ph) * 0.5f;
    const float pad = 28.0f * scale;

    dl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw, py + ph), kPanelBg, 16.0f * scale);
    dl->AddRect(ImVec2(px, py), ImVec2(px + pw, py + ph), kBorderAccent, 16.0f * scale, 0, 1.5f);

    if (mono) {
      dl->AddText(mono, 11.5f * scale, ImVec2(px + pad, py + 20.0f * scale), kAccent,
                  "APPLEHEAD RE-EXPERIENCE - " APPLEHEAD_VERSION_STR);
    }
    if (title_font) {
      dl->AddText(title_font, 28.0f * scale, ImVec2(px + pad, py + 38.0f * scale), kTextPrimary,
                  es ? "Créditos del Recompilado para PC" : "PC Recompilation Credits");
    }

    const float scroll_y = py + 84.0f * scale;
    const float scroll_h = ph - 152.0f * scale;
    ImGui::SetCursorScreenPos(ImVec2(px + pad, scroll_y));
    ImGui::BeginChild("##RecompCreditsScroll", ImVec2(pw - pad * 2.0f, scroll_h), true,
                      ImGuiWindowFlags_NoBackground);
    if (!credits_manual_scroll_) {
      const float max_sy = ImGui::GetScrollMaxY();
      if (max_sy > 0.0f && credits_scroll_y_ > max_sy) {
        credits_scroll_y_ = max_sy;
      }
      ImGui::SetScrollY(credits_scroll_y_);
    }

    auto section_heading = [&](const char* txt) {
      ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));
      if (mono) ImGui::PushFont(mono);
      ImGui::TextColored(ImVec4(0.80f, 0.91f, 1.00f, 1.0f), "%s", txt);
      if (mono) ImGui::PopFont();
      ImGui::Dummy(ImVec2(0.0f, 3.0f * scale));
    };
    auto credit_entry = [&](const char* name, const char* role) {
      if (bold) ImGui::PushFont(bold);
      ImGui::TextColored(ImVec4(0.96f, 0.98f, 1.00f, 1.0f), "%s", name);
      if (bold) ImGui::PopFont();
      if (regular) ImGui::PushFont(regular);
      ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.72f, 0.82f, 0.92f, 0.95f));
      ImGui::TextWrapped("%s", role);
      ImGui::PopStyleColor();
      if (regular) ImGui::PopFont();
      ImGui::Dummy(ImVec2(0.0f, 5.0f * scale));
    };

    section_heading(es ? "CREADOR Y CONTRIBUIDOR DEL PROYECTO" : "PROJECT CREATOR & CONTRIBUTOR");
    credit_entry(
        "Liam (ey-liam)",
        es ? "Dirección, arquitectura de capa no destructiva sobre Xbox 360, interfaz PC, "
             "integración Kinect v1 / Kinect Virtual, modding Shape360/Yeti y publicación."
           : "Project lead, non-destructive PC host layer architecture, PC UI, Kinect v1 / "
             "Virtual Kinect bridge, Shape360/Yeti modding engine, and release.");

    section_heading(es ? "SDK, RENDERIZADOR Y HERRAMIENTAS UTILIZADAS"
                       : "SDK, RENDERER & CORE TOOLS");
    credit_entry("ReXGlue SDK (rexglue/rexglue-sdk & ElGuslml/rexglue-sdk)",
                 "Tom Clay (tomc), ElGuslml & contributors - Xbox 360 static recompilation runtime & kernel.");
    credit_entry("NativeXRenderer (ElGuslml/NativeXRenderer)",
                 "ElGuslml - Native Vulkan renderer on DiligentCore (FSR 3.1, DLSS/DLAA, Frame Generation, XeGTAO, HD textures).");
    credit_entry("DiligentCore (DiligentGraphics/DiligentCore) & Dear ImGui (ocornut/imgui)",
                 "Diligent Graphics & Omar Cornut - Cross-platform Vulkan backend & overlay UI.");
    credit_entry("RecompLauncher SDK (elripalda/RecompLauncher)",
                 "elripalda - RecompLauncher manifest specification & Easy Setup standard.");
    credit_entry("Quiver Launcher (quiverlauncher.com)",
                 "QuiverLauncher - Community catalog, Easy Setup host & release tracking API.");
    credit_entry("RecompAchievements (elripalda/RecompAchievements)",
                 "elripalda - Native Xbox 360 achievement unlock & quiet-toast bridge over RecompLauncher.");
    credit_entry("Microsoft Kinect for Windows SDK v1.8 & v2.0 (1409)",
                 "Microsoft Corporation - Host Kinect10.dll & Kinect20.dll sensor and skeleton runtime.");
    credit_entry("Legacy Sensor Open Source (VexorstudioitsVexorOpenSource/LegacySensorOpenSource)",
                 "ItsVexor / VexorStudio - MIT shared-memory webcam Kinect bridge & MoveNet Apache-2.0 inspiration.");
    credit_entry("ONNX Runtime (microsoft/onnxruntime) & MoveNet MultiPose",
                 "Microsoft (MIT) & Google TensorFlow (Apache-2.0) - Optional neural 20-joint webcam tracking.");
    credit_entry("LegacyDownloader (VenB304/LegacyDownloader) & Ghidra (NSA)",
                 "VenB304 (prerequisite/SDK detection UX) & National Security Agency (static reverse engineering).");

    section_heading(es ? "REPOSITORIOS CONSULTADOS E INSPIRACION COMUNITARIA"
                       : "REFERENCED REPOSITORIES & COMMUNITY INSPIRATION");
    credit_entry("GHWoR: Ultimate Edition (ElGuslml/GHWoR-Ultimate-Edition)",
                 "ElGuslml - Reference ReXGlue + NativeXRenderer architecture and launcher UX.");
    credit_entry("Xenia & Xenia Canary (xenia-project / xenia-canary)",
                 "Ben Vanik & contributors - Xbox 360 XAM/NUI research reference.");
    credit_entry("XenonRecomp (hedge-dev/XenonRecomp)",
                 "Skyth (Sajid) & hedge-dev - PowerPC static recompilation pioneering work.");
    credit_entry("KinectSportsRecomp (fayaz12g) & Free-Riders-Recompiled (YuutaTsubasa)",
                 "fayaz12g & YuutaTsubasa - Xbox 360 Kinect recompilation community references.");
    credit_entry("dc3-decomp (rjkiv) & dance-central-1-deluxe (hmxmilohax)",
                 "rjkiv, LocalH & MiloHax - Kinect dance game preservation & modding inspiration.");

    section_heading(es ? "ARQUITECTURA Y ASISTENCIA DE IA" : "ARCHITECTURE & AI DISCLOSURE");
    credit_entry(
        es ? "Capa de compatibilidad sin modificar el juego original"
           : "Non-destructive runtime compatibility layer",
        es ? "Todas las mejoras funcionan por encima de la copia legítima del usuario (similar a "
             "LayerFS), sin alterar ni redistribuir ejecutables o recursos originales de Xbox 360."
           : "All enhancements run on top of the user's own legal game copy without altering or "
             "redistributing copyrighted Xbox 360 binaries or assets.");
    credit_entry(
        "Antigravity con Gemini Neon/Carbon & Claude Opus 5.5",
        es ? "Proyecto desarrollado con asistencia de inteligencia artificial bajo supervisión y "
             "autoría de ey-liam."
           : "Developed with AI assistance under the direction and authorship of ey-liam.");

    ImGui::EndChild();

    const float btn_y = py + ph - 54.0f * scale;
    ImGui::SetCursorScreenPos(ImVec2(px + pad, btn_y));
    if (DrawActionButton("##cred_orig_btn",
                         es ? "Continuar a Créditos Originales del Juego (Enter)"
                            : "Continue to Original Game Credits (Enter)",
                         ImVec2(410.0f * scale, 40.0f * scale), true, bold, 14.0f * scale,
                         20.0f * scale)) {
      CloseAll();
      if (cb_.continue_original_credits) {
        cb_.continue_original_credits();
      }
    }
    ImGui::SameLine(0.0f, 12.0f * scale);
    if (DrawActionButton("##cred_back_btn", es ? "Volver a Opciones (Esc)" : "Back to Options (Esc)",
                         ImVec2(215.0f * scale, 40.0f * scale), false, semibold, 13.5f * scale,
                         20.0f * scale)) {
      CloseAll();
    }
  }
  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
}

}
