#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>

#include <rex/hid/input_system.h>
#include <rex/hid/pad.h>
#include <rex/types.h>

#include "kinect_nui_bridge.h"

namespace applehead::pad {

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
  if (info.type == PadType::kPS5 ||
      (info.vendor == 0x054Cu && (info.product == 0x0CE6u || info.product == 0x0DF2u))) {
    return "PlayStation DualSense (PS5)";
  }
  if (info.type == PadType::kPS4 ||
      (info.vendor == 0x054Cu && (info.product == 0x05C4u || info.product == 0x09CCu))) {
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

class AsyncPadHost {
 public:
  static AsyncPadHost& Instance() {
    static AsyncPadHost inst;
    return inst;
  }

  void Start(rex::hid::IInputSystem* input) {
    Stop();
    {
      std::lock_guard<std::mutex> lk(cmd_mtx_);
      input_ = input;
      stop_ = false;
      info_dirty_ = false;
      rumble_pending_ = false;
      rumble_stop_req_ = false;
      rumble_active_ = false;
    }
    if (!input) {
      return;
    }
    worker_ = std::thread([this]() { WorkerLoop(); });
  }

  void Stop() {
    {
      std::lock_guard<std::mutex> lk(cmd_mtx_);
      stop_ = true;
      rumble_pending_ = false;
    }
    cv_.notify_all();
    if (worker_.joinable()) {
      worker_.join();
    }
    {
      std::lock_guard<std::mutex> lk(cmd_mtx_);
      input_ = nullptr;
      rumble_active_ = false;
    }
  }

  void RequestInfoRefresh() {
    {
      std::lock_guard<std::mutex> lk(cmd_mtx_);
      if (!input_ || stop_) {
        return;
      }
      info_dirty_ = true;
    }
    cv_.notify_one();
  }

  void RefreshBlocking(rex::hid::IInputSystem* input) {
    if (!input) {
      return;
    }
    std::array<rex::hid::PadInfo, rex::hid::IInputSystem::kMaxUsers> next_info{};
    std::array<bool, rex::hid::IInputSystem::kMaxUsers> next_present{};
    for (rex::u32 s = 0u; s < rex::hid::IInputSystem::kMaxUsers; ++s) {
      if (auto info = input->GetPadInfo(s)) {
        next_info[s] = *info;
        next_present[s] = (info->type != rex::hid::PadType::kUnknown || info->vendor != 0u ||
                           info->product != 0u);
      }
    }
    std::lock_guard<std::mutex> clk(cache_mtx_);
    cached_info_ = next_info;
    cached_present_ = next_present;
    cache_populated_ = true;
  }

  bool GetCachedInfo(rex::u32 slot, rex::hid::PadInfo& out_info) {
    out_info = {};
    if (slot >= rex::hid::IInputSystem::kMaxUsers) {
      return false;
    }
    std::lock_guard<std::mutex> clk(cache_mtx_);
    if (!cached_present_[slot]) {
      return false;
    }
    out_info = cached_info_[slot];
    return true;
  }

  bool HasCachedInfoForSlot(rex::u32 slot) {
    if (slot >= rex::hid::IInputSystem::kMaxUsers) {
      return false;
    }
    std::lock_guard<std::mutex> clk(cache_mtx_);
    return cached_present_[slot];
  }

  void EnqueueRumble(rex::u32 slot, rex::u16 left, rex::u16 right, double duration_s) {
    const auto now = std::chrono::steady_clock::now();
    const auto dur_ms = static_cast<long long>(std::clamp(duration_s, 0.01, 1.0) * 1000.0);
    {
      std::lock_guard<std::mutex> lk(cmd_mtx_);
      if (!input_ || stop_) {
        return;
      }
      pending_slot_ = slot;
      pending_left_ = left;
      pending_right_ = right;
      pending_deadline_ = now + std::chrono::milliseconds(dur_ms);
      rumble_pending_ = true;
      rumble_stop_req_ = false;
    }
    cv_.notify_one();
  }

  void EnqueueStop() {
    {
      std::lock_guard<std::mutex> lk(cmd_mtx_);
      if (!input_ || stop_ || (!rumble_active_ && !rumble_pending_)) {
        return;
      }
      rumble_pending_ = false;
      rumble_stop_req_ = true;
    }
    cv_.notify_one();
  }

 private:
  void WorkerLoop() {
    for (;;) {
      rex::hid::IInputSystem* in_ptr = nullptr;
      bool do_info = false;
      bool do_start_rumble = false;
      bool do_stop_rumble = false;
      rex::u32 target_slot = 0u;
      rex::u16 target_l = 0u;
      rex::u16 target_r = 0u;

      {
        std::unique_lock<std::mutex> lk(cmd_mtx_);
        for (;;) {
          if (stop_) {
            in_ptr = input_;
            do_stop_rumble = rumble_active_;
            rumble_active_ = false;
            break;
          }
          if (info_dirty_ || rumble_pending_ || rumble_stop_req_) {
            break;
          }
          const auto now = std::chrono::steady_clock::now();
          if (rumble_active_ && now >= active_deadline_) {
            rumble_stop_req_ = true;
            break;
          }
          if (rumble_active_) {
            cv_.wait_until(lk, active_deadline_);
          } else {
            cv_.wait(lk);
          }
        }
        if (stop_) {
          lk.unlock();
          if (do_stop_rumble && in_ptr) {
            (void)in_ptr->SetVibration(active_slot_, {0, 0});
          }
          return;
        }
        in_ptr = input_;
        if (info_dirty_) {
          do_info = true;
          info_dirty_ = false;
        }
        if (rumble_stop_req_) {
          do_stop_rumble = rumble_active_;
          target_slot = active_slot_;
          rumble_stop_req_ = false;
          rumble_active_ = false;
        } else if (rumble_pending_) {
          if (rumble_active_ && active_slot_ != pending_slot_) {
            do_stop_rumble = true;
            target_slot = active_slot_;
          }
          do_start_rumble = true;
          active_slot_ = pending_slot_;
          active_deadline_ = pending_deadline_;
          target_l = pending_left_;
          target_r = pending_right_;
          rumble_pending_ = false;
          rumble_active_ = true;
        }
      }

      if (!in_ptr) {
        continue;
      }
      if (do_info) {
        RefreshBlocking(in_ptr);
      }
      if (do_stop_rumble) {
        (void)in_ptr->SetVibration(target_slot, {0, 0});
      }
      if (do_start_rumble) {
        (void)in_ptr->SetVibration(active_slot_, {target_l, target_r});
      }
    }
  }

  std::mutex cache_mtx_;
  std::array<rex::hid::PadInfo, rex::hid::IInputSystem::kMaxUsers> cached_info_{};
  std::array<bool, rex::hid::IInputSystem::kMaxUsers> cached_present_{};
  bool cache_populated_ = false;

  std::mutex cmd_mtx_;
  std::condition_variable cv_;
  std::thread worker_;
  rex::hid::IInputSystem* input_ = nullptr;
  bool stop_ = false;
  bool info_dirty_ = false;
  bool rumble_pending_ = false;
  bool rumble_stop_req_ = false;
  bool rumble_active_ = false;
  rex::u32 pending_slot_ = 0u;
  rex::u16 pending_left_ = 0u;
  rex::u16 pending_right_ = 0u;
  std::chrono::steady_clock::time_point pending_deadline_{};
  rex::u32 active_slot_ = 0u;
  std::chrono::steady_clock::time_point active_deadline_{};
};

inline void StartAsyncHost(rex::hid::IInputSystem* input) {
  AsyncPadHost::Instance().Start(input);
}

inline void StopAsyncHost() {
  AsyncPadHost::Instance().Stop();
}

inline void RequestInfoRefresh() {
  AsyncPadHost::Instance().RequestInfoRefresh();
}

inline void RefreshPadInfoBlocking(rex::hid::IInputSystem* input) {
  AsyncPadHost::Instance().RefreshBlocking(input);
}

inline bool GetCachedPadInfo(rex::u32 slot, rex::hid::PadInfo& out_info) {
  return AsyncPadHost::Instance().GetCachedInfo(slot, out_info);
}

inline bool FindFirstConnectedPadInfo(rex::hid::IInputSystem* input, rex::hid::PadInfo& out_info,
                                      rex::u32* out_slot = nullptr) {
  out_info = {};
  if (!input) {
    return false;
  }
  auto& host = AsyncPadHost::Instance();
  for (rex::u32 s = 0u; s < rex::hid::IInputSystem::kMaxUsers; ++s) {
    if (!input->GetStateForUI(s)) {
      continue;
    }
    if (!host.GetCachedInfo(s, out_info)) {
      host.RequestInfoRefresh();
    }
    if (out_slot) {
      *out_slot = s;
    }
    return true;
  }
  for (rex::u32 s = 0u; s < rex::hid::IInputSystem::kMaxUsers; ++s) {
    if (host.GetCachedInfo(s, out_info)) {
      if (out_slot) {
        *out_slot = s;
      }
      return true;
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
    (void)now_s;
    if (!input || !input->GetSettings().vibration.Get() || !input->GetStateForUI(slot)) {
      return;
    }
    AsyncPadHost::Instance().EnqueueRumble(slot, left, right, duration_s);
  }

  void Tick(rex::hid::IInputSystem* input, double now_s) {
    (void)input;
    (void)now_s;
  }

  void Stop(rex::hid::IInputSystem* input) {
    (void)input;
    AsyncPadHost::Instance().EnqueueStop();
  }
};

}
