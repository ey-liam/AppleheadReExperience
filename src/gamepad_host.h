#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include <rex/hid/input_system.h>
#include <rex/hid/pad.h>
#include <rex/types.h>

#include "kinect_nui_bridge.h"

namespace applehead::pad {

inline std::string LowerAsciiCopy(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for (unsigned char c : sv) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

inline applehead::nui::ControllerGlyphFamily DetectPadFamilyFromInfo(const rex::hid::PadInfo& info) {
  using rex::hid::PadType;
  if (info.type == PadType::kPS3 || info.type == PadType::kPS4 || info.type == PadType::kPS5) {
    return applehead::nui::ControllerGlyphFamily::kPlayStation;
  }
  if (info.type == PadType::kSwitchPro || info.type == PadType::kSwitchJoyCon) {
    return applehead::nui::ControllerGlyphFamily::kNintendo;
  }
  if (info.type == PadType::kX360 || info.type == PadType::kXOne) {
    return applehead::nui::ControllerGlyphFamily::kXbox;
  }

  if (info.vendor == 0x054Cu) {
    return applehead::nui::ControllerGlyphFamily::kPlayStation;
  }
  if (info.vendor == 0x057Eu) {
    return applehead::nui::ControllerGlyphFamily::kNintendo;
  }
  if (info.vendor == 0x045Eu) {
    return applehead::nui::ControllerGlyphFamily::kXbox;
  }
  if (info.type != PadType::kUnknown || info.vendor != 0u || info.product != 0u) {
    return applehead::nui::ControllerGlyphFamily::kGeneric;
  }
  return applehead::nui::ControllerGlyphFamily::kKeyboard;
}

inline std::string DescribePadFromInfo(const rex::hid::PadInfo& info, bool es) {
  using rex::hid::PadType;
  if (info.type == PadType::kPS5 || (info.vendor == 0x054Cu && (info.product == 0x0CE6u || info.product == 0x0DF2u))) {
    return "PlayStation DualSense (PS5)";
  }
  if (info.type == PadType::kPS4 || (info.vendor == 0x054Cu && (info.product == 0x05C4u || info.product == 0x09CCu))) {
    return "PlayStation DualShock 4";
  }
  if (info.type == PadType::kPS3 || info.vendor == 0x054Cu) {
    return "PlayStation Controller";
  }
  if (info.type == PadType::kSwitchPro || (info.vendor == 0x057Eu && info.product == 0x2009u)) {
    return "Nintendo Switch Pro Controller";
  }
  if (info.type == PadType::kSwitchJoyCon || info.vendor == 0x057Eu) {
    return "Nintendo Joy-Con / Pad";
  }
  if (info.type == PadType::kXOne) {
    return "Xbox One / Series Controller";
  }
  if (info.type == PadType::kX360 || info.vendor == 0x045Eu) {
    return "Xbox / XInput Controller";
  }
  if (info.vendor != 0u) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "USB Gamepad (%04X:%04X)", info.vendor, info.product);
    return buf;
  }
  return es ? "Mando generico SDL3" : "Generic SDL3 Gamepad";
}

inline bool FindFirstConnectedPadInfo(rex::hid::IInputSystem* input, rex::hid::PadInfo& out_info,
                                      rex::u32* out_slot = nullptr) {
  out_info = {};
  if (!input) {
    return false;
  }
  for (rex::u32 s = 0u; s < rex::hid::IInputSystem::kMaxUsers; ++s) {
    if (!input->GetStateForUI(s)) {
      continue;
    }
    if (auto info = input->GetPadInfo(s)) {
      out_info = *info;
    }
    if (out_slot) {
      *out_slot = s;
    }
    return true;
  }
  for (rex::u32 s = 0u; s < rex::hid::IInputSystem::kMaxUsers; ++s) {
    if (auto info = input->GetPadInfo(s)) {
      if (info->type != rex::hid::PadType::kUnknown || info->vendor != 0u ||
          info->product != 0u) {
        out_info = *info;
        if (out_slot) {
          *out_slot = s;
        }
        return true;
      }
    }
  }
  return false;
}

inline bool PollMergedPadForUI(rex::hid::IInputSystem* input, rex::hid::PadState& out_state,
                               rex::u32* out_active_slot = nullptr) {
  out_state = {};
  if (!input) {
    return false;
  }
  bool any = false;
  rex::u32 active_slot = 0u;
  float best_lmag = -1.0f;
  float best_rmag = -1.0f;
  bool any_activity = false;
  for (rex::u32 s = 0u; s < rex::hid::IInputSystem::kMaxUsers; ++s) {
    auto st = input->GetStateForUI(s);
    if (!st) {
      continue;
    }
    if (!any) {
      any = true;
      active_slot = s;
    }
    out_state.buttons |= st->buttons;
    out_state.left_trigger = std::max(out_state.left_trigger, st->left_trigger);
    out_state.right_trigger = std::max(out_state.right_trigger, st->right_trigger);
    const float lmag =
        std::hypot(static_cast<float>(st->thumb_lx), static_cast<float>(st->thumb_ly));
    const float rmag =
        std::hypot(static_cast<float>(st->thumb_rx), static_cast<float>(st->thumb_ry));
    if (lmag > best_lmag) {
      best_lmag = lmag;
      out_state.thumb_lx = st->thumb_lx;
      out_state.thumb_ly = st->thumb_ly;
    }
    if (rmag > best_rmag) {
      best_rmag = rmag;
      out_state.thumb_rx = st->thumb_rx;
      out_state.thumb_ry = st->thumb_ry;
    }
    const bool slot_active = (st->buttons != 0u) || (st->left_trigger > 25u) ||
                             (st->right_trigger > 25u) || (lmag > 8500.0f) || (rmag > 8500.0f);
    if (slot_active && !any_activity) {
      any_activity = true;
      active_slot = s;
    }
  }
  if (out_active_slot && any) {
    *out_active_slot = active_slot;
  }
  return any;
}

class GamepadRumblePulse {
 public:
  void Trigger(rex::hid::IInputSystem* input, rex::u32 slot, rex::u16 left, rex::u16 right,
               double now_s, double duration_s) {
    if (!input || !input->GetSettings().vibration.Get()) {
      return;
    }
    if (active_ && slot_ != slot) {
      (void)input->SetVibration(slot_, {0, 0});
    }
    (void)input->SetVibration(slot, {left, right});
    slot_ = slot;
    stop_at_s_ = now_s + duration_s;
    active_ = true;
  }

  void Tick(rex::hid::IInputSystem* input, double now_s) {
    if (active_ && now_s >= stop_at_s_) {
      Stop(input);
    }
  }

  void Stop(rex::hid::IInputSystem* input) {
    if (!active_) {
      return;
    }
    active_ = false;
    if (input) {
      (void)input->SetVibration(slot_, {0, 0});
    }
  }

 private:
  rex::u32 slot_ = 0u;
  double stop_at_s_ = 0.0;
  bool active_ = false;
};

}
