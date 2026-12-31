// AppleheadReExperience - ReXGlue Recompiled Project

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

#include <rex/logging/log_category.h>
#include <rex/memory/mapped_ptr.h>
#include <rex/ppc/hook.h>

#include "generated/default/AppleheadReExperience_funcs.h"
#include "kinect_nui_bridge.h"

namespace {

using rex::be_f32;
using rex::be_i32;
using rex::be_u32;
using rex::i32;
using rex::u32;

u32 Hook_XamNuiGetDeviceStatus() {
  static std::atomic_flag logged;
  if (!logged.test_and_set()) {
    REXLOG_INFO("Hook_XamNuiGetDeviceStatus -> returning ready ({})",
                applehead::nui::kNuiDeviceStatusReady);
  }
  return applehead::nui::IsReady() ? applehead::nui::kNuiDeviceStatusReady : 0u;
}

u32 Hook_XamShowNuiHardwareRequiredUI() {
  static std::atomic_flag logged;
  if (!logged.test_and_set()) {
    REXLOG_WARN("Suppressed XamShowNuiHardwareRequiredUI dialog");
  }
  return 0u;
}

u32 Hook_XamShowNuiTroubleshooterUI() {
  REXLOG_INFO("Hook_XamShowNuiTroubleshooterUI -> opening Applehead PC Settings Menu");
  applehead::nui::OpenSettingsMenu();
  return 0u;
}

u32 Hook_XamShowNuiGuideUI() {
  REXLOG_INFO("Hook_XamShowNuiGuideUI -> opening Applehead PC Settings Menu");
  applehead::nui::OpenSettingsMenu();
  return 0u;
}

u32 Hook_XamNuiMessageReturnOk() {
  return 0u;
}

u32 Hook_NuiInitialize(u32 flags, [[maybe_unused]] u32 hardware_thread) {
  return applehead::nui::Initialize(flags);
}

u32 Hook_NuiShutdown() {
  applehead::nui::Shutdown();
  return 0u;
}

u32 Hook_NuiSetFrameEndEvent(u32 event_handle, u32 flags) {
  return applehead::nui::SetFrameEndEvent(event_handle, flags);
}

u32 Hook_NuiImageStreamOpen(u32 image_type, u32 resolution, u32 flags, u32 frame_limit,
                            [[maybe_unused]] u32 next_frame_event, be_u32* out_handle) {
  return applehead::nui::OpenImageStream(image_type, resolution, flags, frame_limit, out_handle);
}

u32 Hook_NuiImageStreamGetNextFrame(u32 stream_handle, u32 wait_ms, be_u32* out_image_frame) {
  return applehead::nui::GetNextImageFrame(stream_handle, wait_ms, out_image_frame);
}

u32 Hook_NuiImageStreamReleaseFrame(u32 stream_handle, u32 image_frame) {
  return applehead::nui::ReleaseImageFrame(stream_handle, image_frame);
}

rex::u32 Hook_NuiSkeletonTrackingEnable([[maybe_unused]] u32 next_frame_event, u32 flags) {
  return applehead::nui::EnableSkeletonTracking(flags);
}

rex::u32 Hook_NuiSkeletonGetNextFrame(u32 wait_ms, applehead::nui::XboxNuiSkeletonFrame* out_frame) {
  return applehead::nui::GetNextSkeletonFrame(wait_ms, out_frame);
}

rex::u32 Hook_NuiSkeletonSetTrackedSkeletons(be_u32* tracking_ids) {
  return applehead::nui::SetTrackedSkeletons(tracking_ids);
}

u32 Hook_NuiCameraElevationGetAngle(be_i32* out_angle, be_u32* out_flags) {
  return applehead::nui::GetElevationAngle(out_angle, out_flags);
}

u32 Hook_NuiCameraAdjustTilt() {
  return 0u;
}

u32 Hook_NuiImageGetColorPixelCoordinatesFromDepthPixel(u32 color_resolution,
                                                         const be_u32* view_area, i32 depth_x,
                                                         i32 depth_y, u32 depth_value,
                                                         be_i32* out_color_x, be_i32* out_color_y) {
  return applehead::nui::GetColorPixelCoordinatesFromDepthPixel(
      color_resolution, view_area, depth_x, depth_y, depth_value, out_color_x, out_color_y);
}

u32 Hook_NuiTransformSmooth([[maybe_unused]] u32 skeleton_frame,
                            [[maybe_unused]] u32 smoothing_params) {
  return 0u;
}

u32 Hook_NuiIdentityReturnNotReady() {
  return 0x83010005u;  // E_NUI_NOT_INITIALIZED
}

u32 Hook_NuiIdentityGetEnrollmentInfo(u32 enrollment_index, be_u32* out_info) {
  if (enrollment_index >= 8u || !out_info) {
    return 0x80070057u;
  }
  if (enrollment_index == 0u) {
    out_info[0] = 0u;  // Xbox User 0 (ReXGlue local signed-in profile)
    out_info[1] = 1u;  // Enrolled / signed-in flag (verified in sub_826CD280)
  } else {
    out_info[0] = 254u;  // NUI_IDENTITY_USER_INDEX_UNKNOWN
    out_info[1] = 0u;
  }
  return 0u;
}

u32 Hook_CamToolsDepthRefine() {
  static std::atomic_flag logged;
  if (!logged.test_and_set()) {
    REXLOG_INFO(
        "Hook_CamToolsDepthRefine active (skipping raw depth pixel scan in skeleton-only mode)");
  }
  return 0u;
}

REX_EXTERN(__imp__sub_82F622F0);


std::string ReadGuestWStringAscii(rex::u8* base, u32 guest_addr) {
  if (guest_addr == 0u) {
    return "<null>";
  }
  const auto* p = rex::memory::GuestPtr<const rex::be_u16*>(base, guest_addr);
  std::string out;
  for (size_t i = 0; i < 256; ++i) {
    const uint16_t ch = p[i];
    if (ch == 0) {
      break;
    }
    out.push_back((ch >= 0x20 && ch < 0x7F) ? static_cast<char>(ch) : '?');
  }
  return out;
}

}  // namespace

// XAM NUI wrappers & 0xFE messages
REX_HOOK(sub_82747790, Hook_XamNuiGetDeviceStatus);
REX_HOOK(sub_82747430, Hook_XamShowNuiHardwareRequiredUI);
REX_HOOK(sub_82747418, Hook_XamShowNuiGuideUI);
REX_HOOK(sub_826CCF88, Hook_XamShowNuiTroubleshooterUI);
REX_HOOK(sub_82747710, Hook_XamNuiMessageReturnOk);
REX_HOOK(sub_82747748, Hook_XamNuiMessageReturnOk);
REX_HOOK(sub_82747760, Hook_XamNuiMessageReturnOk);
REX_HOOK(sub_82747778, Hook_XamNuiMessageReturnOk);
REX_HOOK(sub_82748458, Hook_XamNuiMessageReturnOk);
REX_HOOK(sub_82748490, Hook_XamNuiMessageReturnOk);

// High-level Xbox 360 NUI SDK routines linked in Default.xex
REX_HOOK(sub_826D7F90, Hook_NuiInitialize);
REX_HOOK(sub_826D5FA0, Hook_NuiShutdown);
REX_HOOK(sub_826CDB30, Hook_NuiSetFrameEndEvent);
REX_HOOK(sub_826CE840, Hook_NuiImageStreamOpen);
REX_HOOK(sub_826CDBD8, Hook_NuiImageStreamGetNextFrame);
REX_HOOK(sub_826CDF00, Hook_NuiImageStreamReleaseFrame);
REX_HOOK(sub_826D9BF0, Hook_NuiSkeletonTrackingEnable);
REX_HOOK(sub_826D9D40, Hook_NuiSkeletonGetNextFrame);
REX_HOOK(sub_826D9450, Hook_NuiSkeletonSetTrackedSkeletons);
REX_HOOK(sub_826CED98, Hook_NuiCameraElevationGetAngle);
REX_HOOK(sub_826CF738, Hook_NuiCameraAdjustTilt);
REX_HOOK(sub_826CE6D8, Hook_NuiImageGetColorPixelCoordinatesFromDepthPixel);
REX_HOOK(sub_826D9718, Hook_NuiTransformSmooth);
REX_HOOK(sub_826CCF98, Hook_NuiIdentityReturnNotReady);
REX_HOOK(sub_826CD158, Hook_NuiIdentityReturnNotReady);
REX_HOOK(sub_826CD280, Hook_NuiIdentityGetEnrollmentInfo);

// Replaces Natal head-crown finder (`sub_82F8FA10`), which reads raw depth pixels
// when depth buffers are unavailable in Virtual Kinect / skeleton-only mode.
REX_HOOK_RAW(sub_82F8FA10) {
  const u32 natal_frame_addr = ctx.r3.u32;
  const u32 out_head_pos_addr = ctx.r4.u32;
  const u32 out_head_clipped_addr = ctx.r5.u32;

  if (out_head_clipped_addr != 0u) {
    *rex::memory::GuestPtr<be_u32*>(base, out_head_clipped_addr) = 0u;
  }

  if (natal_frame_addr != 0u && out_head_pos_addr != 0u) {
    u32 player_idx = *rex::memory::GuestPtr<const be_u32*>(base, 0x831FA514u);
    if (player_idx >= 6u) {
      player_idx = 0u;
    }
    const auto* head_xyz = rex::memory::GuestPtr<const be_f32*>(
        base, natal_frame_addr + player_idx * 448u + 208u);
    auto* dst = rex::memory::GuestPtr<be_f32*>(base, out_head_pos_addr);
    dst[0] = static_cast<float>(head_xyz[0]);
    dst[1] = static_cast<float>(head_xyz[1]) + 0.12f;
    dst[2] = static_cast<float>(head_xyz[2]);
  }

  static std::atomic_flag logged;
  if (!logged.test_and_set()) {
    REXLOG_INFO("Hook_NatalComputeHeadCrown active (depth-free crown estimation)");
  }
}

// CamToolsDepthRefine reads depth pixels via *(frame+72) with stride *(frame+48).
// On real Xbox the NUI kernel fills those fields; our synthesized frames only publish
// the pixel buffer through the bridge, so populate them before running the original
// (alpha.7 crashed at lr=82F62480 reading guest 0x2A with *(frame+72)==0, log _025).
// Virtual Kinect has no depth buffer: keep the stub (crown comes from the skeleton hook).
REX_HOOK_RAW(sub_82F622F0) {
  if (applehead::nui::IsUsingVirtualKinect()) {
    ctx.r3.u64 = Hook_CamToolsDepthRefine();
    return;
  }
  const rex::u32 frame = ctx.r4.u32;
  const rex::u32 pixels = applehead::nui::CurrentDepthPixelsGuestAddr();
  static std::atomic_flag logged_depth;
  if (frame != 0u && pixels != 0u) {
    *rex::memory::GuestPtr<be_u32*>(base, frame + 72u) = pixels;
    auto* width = rex::memory::GuestPtr<be_u32*>(base, frame + 48u);
    if (static_cast<rex::u32>(*width) == 0u) {
      *width = applehead::nui::CurrentDepthWidth();
    }
    if (!logged_depth.test_and_set()) {
      REXLOG_INFO("CamToolsDepthRefine: populated frame depth buffer @ {:#x} (w={})", pixels,
                  applehead::nui::CurrentDepthWidth());
    }
  }
  __imp__sub_82F622F0(ctx, base);
}

// Play Space & gesture detours: Virtual Kinect accepts its synthetic player, and a real
// player seen by the sensor is accepted the same way. The game's own checks depend on
// internal tracker state that is not populated in emulation (they return 0 even for the
// clean upright virtual pose), so without this a real host-tracked player was rejected
// and the game never selected it, never showed "Mueve la mano para EMPEZAR" and never
// armed the wave / menu gestures. PlaySpace only needs a detected body; the upright and
// facing checks need a fully tracked skeleton.
REX_DETOUR(sub_82F5C000, rex::u32, (rex::u32 self, rex::be_f32* pos)) {
  const rex::f32 in_x = pos ? static_cast<rex::f32>(pos[0]) : 0.0f;
  const rex::f32 in_y = pos ? static_cast<rex::f32>(pos[1]) : 0.0f;
  const rex::f32 in_z = pos ? static_cast<rex::f32>(pos[2]) : 0.0f;
  const rex::u32 res = original(self, pos);
  const bool virtual_mode = applehead::nui::IsUsingVirtualKinect();
  const bool force_pass = virtual_mode || applehead::nui::HasRealDetectedSkeleton();
  static std::atomic<int> calls{0};
  const int call = calls.fetch_add(1, std::memory_order_relaxed) + 1;
  if (call <= 4) {
    const rex::f32 out_x = pos ? static_cast<rex::f32>(pos[0]) : 0.0f;
    const rex::f32 out_y = pos ? static_cast<rex::f32>(pos[1]) : 0.0f;
    const rex::f32 out_z = pos ? static_cast<rex::f32>(pos[2]) : 0.0f;
    REXLOG_INFO(
        "PlaySpace check #{} (sub_82F5C000): orig={}, in=({:.1f},{:.1f},{:.1f}), "
        "transformed=({:.1f},{:.1f},{:.1f}), virtual={}, forced={}",
        call, res, in_x, in_y, in_z, out_x, out_y, out_z, virtual_mode, force_pass);
  }
  return force_pass ? 1u : res;
}

REX_DETOUR(sub_82F61B30, rex::u32, (rex::u32 tracker)) {
  const rex::u32 res = original(tracker);
  const bool virtual_mode = applehead::nui::IsUsingVirtualKinect();
  const bool force_pass = virtual_mode || applehead::nui::HasRealTrackedSkeleton();
  static std::atomic<int> calls{0};
  const int call = calls.fetch_add(1, std::memory_order_relaxed) + 1;
  if (call <= 3) {
    REXLOG_INFO("Pose upright check #{} (sub_82F61B30): orig={}, virtual={}, forced={}", call, res,
                virtual_mode, force_pass);
  }
  return force_pass ? 1u : res;
}

REX_DETOUR(sub_82F61EC8, rex::u32, (rex::u32 tracker)) {
  const rex::u32 res = original(tracker);
  const bool virtual_mode = applehead::nui::IsUsingVirtualKinect();
  const bool force_pass = virtual_mode || applehead::nui::HasRealTrackedSkeleton();
  static std::atomic<int> calls{0};
  const int call = calls.fetch_add(1, std::memory_order_relaxed) + 1;
  if (call <= 3) {
    REXLOG_INFO("Pose facing check #{} (sub_82F61EC8): orig={}, virtual={}, forced={}", call, res,
                virtual_mode, force_pass);
  }
  return force_pass ? 1u : res;
}

REX_DETOUR(sub_82F63260, rex::u32, (rex::u32 wave_state, rex::u32 is_right_hand, rex::f32 dt)) {
  const rex::u32 res = original(wave_state, is_right_hand, dt);
  if (res != 0u) {
    static std::atomic_flag logged_real_wave;
    if (!logged_real_wave.test_and_set()) {
      REXLOG_INFO("Wave gesture recognised by the game (orig=1, right_hand={}, virtual={})",
                  is_right_hand != 0u, applehead::nui::IsUsingVirtualKinect());
    }
    return res;
  }
  if (is_right_hand != 0u && applehead::nui::ConsumeVirtualWaveTrigger()) {
    REXLOG_INFO("Virtual Kinect: triggered Wave gesture (skip/start)");
    return 1u;
  }
  return 0u;
}

REX_EXTERN(__imp__XamShowMessageBoxUI);
REX_EXTERN(__imp__XamShowDeviceSelectorUI);
REX_EXTERN(__imp__XamShowSigninUI);

// Forward Xbox 360 NUI system UI wrappers (which prepend r3 = trackingID) to ReXGlue's
// implemented XAM dialogs so XOVERLAPPED completes and Main Menu transitions never stall.
REX_HOOK_RAW(sub_82747450) {
  const rex::u32 result_ptr =
      *rex::memory::GuestPtr<const rex::be_u32*>(base, ctx.r1.u32 + 84u);
  const rex::u32 overlapped =
      *rex::memory::GuestPtr<const rex::be_u32*>(base, ctx.r1.u32 + 92u);
  REXLOG_INFO(
      "Forwarded XamShowNuiMessageBoxUI -> XamShowMessageBoxUI (user={}, title='{}', text='{}', "
      "buttons={})",
      ctx.r4.u32, ReadGuestWStringAscii(base, ctx.r5.u32), ReadGuestWStringAscii(base, ctx.r6.u32),
      ctx.r7.u32);

  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = ctx.r5.u64;
  ctx.r5.u64 = ctx.r6.u64;
  ctx.r6.u64 = ctx.r7.u64;
  ctx.r7.u64 = ctx.r8.u64;
  ctx.r8.u64 = ctx.r9.u64;
  ctx.r9.u64 = ctx.r10.u64;
  ctx.r10.u64 = result_ptr;

  auto* slot84 = rex::memory::GuestPtr<rex::be_u32*>(base, ctx.r1.u32 + 84u);
  const rex::be_u32 old_slot84 = *slot84;
  *slot84 = overlapped;
  __imp__XamShowMessageBoxUI(ctx, base);
  *slot84 = old_slot84;
}

REX_HOOK_RAW(sub_82747448) {
  REXLOG_INFO("Forwarded XamShowNuiDeviceSelectorUI -> XamShowDeviceSelectorUI (user={})",
              ctx.r4.u32);
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = ctx.r5.u64;
  ctx.r5.u64 = ctx.r6.u64;
  ctx.r6.u64 = ctx.r7.u64;
  ctx.r7.u64 = ctx.r8.u64;
  ctx.r8.u64 = ctx.r9.u64;
  __imp__XamShowDeviceSelectorUI(ctx, base);
}

REX_HOOK_RAW(sub_82747420) {
  REXLOG_INFO("Forwarded XamShowNuiSigninUI -> XamShowSigninUI (panes={})", ctx.r4.u32);
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = 0u;
  __imp__XamShowSigninUI(ctx, base);
}

REX_DETOUR(sub_82F90E18, void, (rex::be_u32* self, rex::u32 natal_frame)) {
  original(self, natal_frame);
  if (self != nullptr && applehead::nui::IsUsingVirtualKinect()) {
    const rex::u32 flag20 = self[5];
    const rex::u32 flag24 = self[6];
    if (flag20 != 0u || flag24 != 0u) {
      static std::atomic_flag logged;
      if (!logged.test_and_set()) {
        REXLOG_INFO(
            "Clearing Virtual Kinect PlaySpace tilt warning (state={}, flag20={}, flag24={})",
            static_cast<rex::u32>(self[3]), flag20, flag24);
      }
      self[5] = 0u;
      self[6] = 0u;
    }
  }
}

REX_EXTERN(__imp__sub_82DFFC00);
REX_EXTERN(__imp__sub_82FED8F0);

// Feed active radial menu button bounds into Virtual Kinect for smart mouse aiming & HUD
// feedback (only active when Virtual Kinect is running; silent unless log_menu_buttons is on).
REX_HOOK_RAW(sub_82DFFC00) {
  const rex::u32 btn = ctx.r3.u32;
  const rex::u32 jidx = ctx.r4.u32;
  __imp__sub_82DFFC00(ctx, base);
  // Report in both modes: HUD (OPCIONES button on the main menu) needs the button counts
  // with a real sensor too; virtual aiming simply ignores them when real Kinect drives.
  if (btn < 0x00010000u || btn >= 0xF0000000u || (btn & 3u) != 0u) {
    return;
  }
  if (jidx != 6u && jidx != 9u) {
    return;
  }
  const float start_ang =
      static_cast<float>(*rex::memory::GuestPtr<const be_f32*>(base, btn + 896u));
  const float end_ang =
      static_cast<float>(*rex::memory::GuestPtr<const be_f32*>(base, btn + 900u));
  const float min_r =
      static_cast<float>(*rex::memory::GuestPtr<const be_f32*>(base, btn + 904u));
  const float max_r =
      static_cast<float>(*rex::memory::GuestPtr<const be_f32*>(base, btn + 908u));
  if (!std::isfinite(start_ang) || !std::isfinite(end_ang) || !std::isfinite(min_r) ||
      !std::isfinite(max_r)) {
    return;
  }
  if (min_r < 100.0f || max_r <= min_r) {
    return;
  }
  const u32 res = ctx.r3.u32;
  // Pass wrap-around angle pairs and state-5 idle buttons through; YetiRangeToElevDeg validates span.
  const bool state5 = ((res & 0x40u) != 0u);
  const bool hovered = (res == 1u);
  applehead::nui::ReportMenuButtonSample(btn, jidx == 9u, start_ang, end_ang, min_r, max_r, state5,
                                          hovered);
}

// Guard Ubisoft deserializer (`sub_82FED8F0`) against an unchecked NULL dereference when
// `sub_82F9B318` -> `sub_8300A188` rejects a buffer lacking the 6-byte magic at `0x82187EC8`.
// Valid payloads forward untouched to `__imp__sub_82FED8F0`; invalid/empty payloads return `16u`
// (the function's own failure code at `0x82FED9B8`).
REX_HOOK_RAW(sub_82FED8F0) {
  const rex::u32 obj = ctx.r3.u32;
  const rex::u32 buf_ptr = ctx.r4.u32;
  const rex::u32 buf_size = ctx.r5.u32;
  const auto* expected_magic = rex::memory::GuestPtr<const std::uint8_t*>(base, 0x82187EC8u);
  bool valid_header = false;
  if (buf_ptr != 0u && buf_size >= 7u) {
    const auto* buf = rex::memory::GuestPtr<const std::uint8_t*>(base, buf_ptr);
    valid_header = (std::memcmp(buf, expected_magic, 6) == 0);
  }
  if (!valid_header) {
    std::uint8_t sample[8] = {};
    if (buf_ptr != 0u && buf_size > 0u) {
      const std::size_t n = std::min<std::size_t>(buf_size, sizeof(sample));
      std::memcpy(sample, rex::memory::GuestPtr<const std::uint8_t*>(base, buf_ptr), n);
    }
    REXLOG_WARN(
        "Guard sub_82FED8F0: invalid/empty buffer (obj={:#x}, buf={:#x}, size={:#x}, "
        "first8={:02x} {:02x} {:02x} {:02x} {:02x} {:02x} {:02x} {:02x}, "
        "magic={:02x} {:02x} {:02x} {:02x} {:02x} {:02x}) -> returning 16",
        obj, buf_ptr, buf_size, sample[0], sample[1], sample[2], sample[3], sample[4], sample[5],
        sample[6], sample[7], expected_magic[0], expected_magic[1], expected_magic[2],
        expected_magic[3], expected_magic[4], expected_magic[5]);
    ctx.r3.u64 = 16u;
    return;
  }
  __imp__sub_82FED8F0(ctx, base);
}
