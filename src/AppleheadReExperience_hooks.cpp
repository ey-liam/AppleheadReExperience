#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <rex/kernel/heap.h>
#include <rex/kernel/object/event_object.h>
#include <rex/kernel/object/object_table.h>
#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/memory/mapped_ptr.h>
#include <rex/ppc/hook.h>

#include "generated/default/AppleheadReExperience_funcs.h"
#include "kinect_nui_bridge.h"
#include "shape360_menu_mod.h"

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
  REXLOG_INFO("Hook_XamShowNuiTroubleshooterUI -> opening Applehead Kinect Configurator");
  applehead::nui::OpenKinectTuner();
  return 0u;
}

u32 Hook_XamShowNuiGuideUI() {
  REXLOG_INFO("Hook_XamShowNuiGuideUI -> opening Applehead Kinect Configurator");
  applehead::nui::OpenKinectTuner();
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
  return 0x83010005u;
}

u32 Hook_NuiIdentityGetEnrollmentInfo(u32 enrollment_index, be_u32* out_info) {
  if (enrollment_index >= 8u || !out_info) {
    return 0x80070057u;
  }
  if (enrollment_index == 0u) {
    out_info[0] = 0u;
    out_info[1] = 1u;
  } else {
    out_info[0] = 254u;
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

}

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

REX_HOOK(sub_826D7F90, Hook_NuiInitialize);
REX_HOOK(sub_826D5FA0, Hook_NuiShutdown);
REX_HOOK(sub_826CDB30, Hook_NuiSetFrameEndEvent);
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

REX_HOOK_RAW(sub_826CE840) {
  const u32 image_type = ctx.r3.u32;
  const u32 resolution = ctx.r4.u32;
  const u32 flags = ctx.r5.u32;
  const u32 frame_limit = ctx.r6.u32;
  const u32 out_handle_addr = ctx.r8.u32;

  applehead::nui::NativeImageStreamDesc desc{};
  desc.image_type = image_type;
  desc.resolution = resolution;
  desc.flags = flags;
  desc.frame_count = std::clamp(frame_limit + 2u, 2u, 8u);

  if (image_type < 9u) {

    const u32 stream_kind =
        static_cast<u32>(*rex::memory::GuestPtr<const be_u32*>(base, 0x8205CD70u + image_type * 16u));
    const u32 spec_addr = 0x8205CE00u + stream_kind * 28u;
    const auto* spec = rex::memory::GuestPtr<const be_u32*>(base, spec_addr);
    desc.stream_kind = stream_kind;
    desc.bytes_per_frame = spec[0];
    desc.width = spec[1];
    desc.height = spec[2];
    desc.pitch_div = spec[3];
    desc.d3dfmt_array = spec[4];
    desc.d3dfmt_single = spec[5];

    if (auto* rt = REX_RUNTIME()) {
      const u32 stream_obj = rt->GetGuestHeap().SystemHeapAlloc(128u, 16u);
      if (stream_obj != 0u) {
        const u64 saved_r3 = ctx.r3.u64;
        const u64 saved_r4 = ctx.r4.u64;
        const u64 saved_r5 = ctx.r5.u64;
        const u64 saved_r6 = ctx.r6.u64;
        const u64 saved_r7 = ctx.r7.u64;
        const u64 saved_r8 = ctx.r8.u64;
        const u64 saved_lr = ctx.lr;

        ctx.r3.u64 = stream_obj;
        ctx.r4.u64 = stream_kind;
        ctx.r5.u64 = desc.frame_count;
        ctx.r6.u64 = image_type;
        ctx.r7.u64 = resolution;
        ctx.r8.u64 = flags;
        sub_826CE050(ctx, base);
        const i32 init_hr = ctx.r3.s32;

        ctx.r3.u64 = saved_r3;
        ctx.r4.u64 = saved_r4;
        ctx.r5.u64 = saved_r5;
        ctx.r6.u64 = saved_r6;
        ctx.r7.u64 = saved_r7;
        ctx.r8.u64 = saved_r8;
        ctx.lr = saved_lr;

        if (init_hr >= 0) {
          desc.ring_base = static_cast<u32>(
              *rex::memory::GuestPtr<const be_u32*>(base, stream_obj + 28u));
          desc.phys_base = static_cast<u32>(
              *rex::memory::GuestPtr<const be_u32*>(base, stream_obj + 60u));
        } else {
          REXLOG_WARN("sub_826CE050 failed ({:#x}) for type={} kind={}",
                      static_cast<u32>(init_hr), image_type, stream_kind);
        }
      }
    }
  }

  auto* out_handle =
      out_handle_addr ? rex::memory::GuestPtr<be_u32*>(base, out_handle_addr) : nullptr;
  ctx.r3.u64 = applehead::nui::OpenNativeImageStream(desc, out_handle);
}

REX_DETOUR(sub_828E8028, rex::u32, (rex::u32 ctx_obj)) {
  const rex::u32 res = original(ctx_obj);
  if (ctx_obj != 0u) {
    if (auto* rt = REX_RUNTIME()) {
      const rex::u32 ev_addr = ctx_obj + 4u;
      auto& table = rt->GetObjectTable();
      if (auto pin = table.GetByAddress(ev_addr)) {
        if (auto* ev = std::get_if<rex::kernel::EventObject>(&pin.GetData())) {
          ev->Reset();
        } else {
          pin.Reset();
          table.ForgetAddress(ev_addr);
        }
      }
    }
  }
  return res;
}

REX_EXTERN(__imp__sub_82F4D000);
REX_HOOK_RAW(sub_82F4D000) {
  const u32 self = ctx.r3.u32;
  const u32 rate = ctx.r6.u32;
  if (self != 0u) {
    u32 voice = 0u;
    if (rate == 16000u) voice = *rex::memory::GuestPtr<const be_u32*>(base, self + 8u);
    else if (rate == 32000u) voice = *rex::memory::GuestPtr<const be_u32*>(base, self + 12u);
    else if (rate == 48000u) voice = *rex::memory::GuestPtr<const be_u32*>(base, self + 16u);
    if (voice != 0u) {

      const u32 queued =
          static_cast<u32>(*rex::memory::GuestPtr<const be_u32*>(base, voice + 440u));
      if (queued >= 12u) {
        static std::atomic<int> throttled{0};
        if (throttled.fetch_add(1, std::memory_order_relaxed) < 5) {
          REXLOG_WARN("Mic vocal monitor: throttling SubmitSourceBuffer (queued={}, rate={})",
                      queued, rate);
        }
        return;
      }
    }
  }
  __imp__sub_82F4D000(ctx, base);
}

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

REX_HOOK_RAW(sub_82F622F0) {
  if (!applehead::nui::HasRealDepthFrame()) {
    ctx.r3.u64 = Hook_CamToolsDepthRefine();
    return;
  }
  const rex::u32 frame = ctx.r4.u32;
  const rex::u32 pixels = applehead::nui::CurrentDepthPixelsGuestAddr();
  const rex::u32 stride_px = applehead::nui::CurrentDepthStridePixels();
  static std::atomic_flag logged_depth;
  if (frame != 0u && pixels != 0u) {
    *rex::memory::GuestPtr<be_u32*>(base, frame + 72u) = pixels;
    *rex::memory::GuestPtr<be_u32*>(base, frame + 48u) = stride_px;
    if (!logged_depth.test_and_set()) {
      REXLOG_INFO("CamToolsDepthRefine: populated frame depth buffer @ {:#x} (stride={} px)",
                  pixels, stride_px);
    }
  }
  __imp__sub_82F622F0(ctx, base);
}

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

REX_HOOK_RAW(sub_82DFFC00) {
  const rex::u32 btn = ctx.r3.u32;
  const rex::u32 jidx = ctx.r4.u32;
  __imp__sub_82DFFC00(ctx, base);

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

  const bool state5 = ((res & 0x40u) != 0u);
  const bool hovered = (res == 1u);
  if (applehead::nui::GetLogMenuButtons()) {
    static std::atomic<int> dump_budget{0};
    static std::atomic<u32> seen_btns[8]{};
    bool already = false;
    for (auto& s : seen_btns) {
      if (s.load(std::memory_order_relaxed) == btn) {
        already = true;
        break;
      }
    }
    if (!already && dump_budget.load(std::memory_order_relaxed) < 8) {
      const int idx = dump_budget.fetch_add(1, std::memory_order_relaxed);
      if (idx < 8) {
        seen_btns[idx].store(btn, std::memory_order_relaxed);
        auto rd = [base](u32 a) {
          return static_cast<u32>(*rex::memory::GuestPtr<const be_u32*>(base, a));
        };
        const u32 st_obj = rd(btn + 436u);
        const u32 vis_obj = rd(btn + 388u);
        const u32 cb_obj = rd(btn + 828u);
        const u32 cond_obj = rd(btn + 888u);
        const u32 mgr_obj = rd(btn + 364u);
        const u32 st72 = st_obj ? rd(st_obj + 72u) : 0u;
        const u32 st68 = st_obj ? rd(st_obj + 68u) : 0u;
        const u32 st76 = st_obj ? rd(st_obj + 76u) : 0u;
        const u32 vis_vt = vis_obj ? rd(vis_obj) : 0u;
        const u32 btn_vt = rd(btn);
        REXLOG_INFO(
            "YetiBtnDump[{}]: btn={:#x} vt={:#x} jidx={} ang=[{:.1f},{:.1f}] r=[{:.0f},{:.0f}] "
            "res={:#x} st={:#x}(68={},72={},76={}) vis={:#x}(vt={:#x}) cb={:#x} cond={:#x} mgr={:#x}",
            idx, btn, btn_vt, jidx, start_ang, end_ang, min_r, max_r, res, st_obj, st68, st72,
            st76, vis_obj, vis_vt, cb_obj, cond_obj, mgr_obj);
      }
    }
  }
  applehead::nui::ReportMenuButtonSample(btn, jidx == 9u, start_ang, end_ang, min_r, max_r, state5,
                                          hovered);
}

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

REX_DETOUR(sub_82F68448, void, (rex::u32 self, rex::u32 texture, rex::u32 format, rex::u32 flag)) {
  original(self, texture, format, flag);
  if (flag == 1u && texture != 0u) {
    static std::atomic<int> logged_count{0};
    const int n = logged_count.fetch_add(1, std::memory_order_relaxed) + 1;
    if (n <= 4) {
      if (rex::u8* base = REX_RUNTIME() ? REX_RUNTIME()->GetMembase().GetBase() : nullptr) {
        auto rd = [base](rex::u32 a) {
          return static_cast<rex::u32>(*rex::memory::GuestPtr<const be_u32*>(base, a));
        };
        REXLOG_INFO(
            "Yeti NUI texture bound #{}: fmt={} tex={:#x} type={:#x} pitch={:#x} (this+68={} +72={})",
            n, format, texture, rd(texture + 0u), rd(self + 40u), rd(self + 68u), rd(self + 72u));
      }
    }
  }
}

namespace {

std::string ReadGearString(rex::u8* base, u32 str_obj) {
  if (str_obj < 0x10000u || str_obj >= 0xF0000000u) return "<bad>";
  const u32 flags = static_cast<u32>(*rex::memory::GuestPtr<const be_u32*>(base, str_obj + 8u));
  if ((flags & 0x10000000u) == 0u) return "";
  const u32 hdr = static_cast<u32>(*rex::memory::GuestPtr<const be_u32*>(base, str_obj + 4u));
  if (hdr < 0x10000u || hdr >= 0xF0000000u) return "<badhdr>";
  const char* s = rex::memory::GuestPtr<const char*>(base, hdr + 12u);
  std::string out;
  for (int i = 0; i < 96 && s[i] != '\0'; ++i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    out.push_back((c >= 32 && c < 127) ? static_cast<char>(c) : '?');
  }
  return out;
}

}

REX_EXTERN(__imp__sub_82898228);
REX_EXTERN(__imp__sub_82E02250);
REX_EXTERN(__imp__sub_82DF9110);
REX_EXTERN(__imp__sub_82E02558);
REX_EXTERN(__imp__sub_82EC7658);
REX_EXTERN(__imp__sub_82E4FC98);
REX_EXTERN(__imp__sub_82E62948);
REX_EXTERN(__imp__sub_82E5C6D0);
REX_EXTERN(__imp__sub_82E05DE0);
REX_EXTERN(__imp__sub_82898350);

REX_HOOK_RAW(sub_82E02250) {
  const u32 cte = ctx.r3.u32;
  const u32 dt = ctx.r4.u32;
  applehead::shape360::OnCircularTriggerUpdatePre(ctx, base, cte, dt);
  __imp__sub_82E02250(ctx, base);
  applehead::shape360::OnCircularTriggerUpdatePost(ctx, base, cte, dt);
}

REX_HOOK_RAW(sub_82DF9110) {
  const u32 cte = ctx.r3.u32;
  const u32 render_pass = ctx.r4.u32;
  __imp__sub_82DF9110(ctx, base);
  applehead::shape360::OnCircularTriggerRenderPost(ctx, base, cte, render_pass);
}

REX_HOOK_RAW(sub_82E02558) {
  const u32 cte = ctx.r3.u32;
  applehead::shape360::OnCircularTriggerDeactivatePre(ctx, base, cte);
  __imp__sub_82E02558(ctx, base);
}

REX_HOOK_RAW(sub_82EC7658) {
  const u32 out_str = ctx.r3.u32;
  const u32 in_str = ctx.r5.u32;
  const std::string key =
      (in_str >= 0x10000u && in_str < 0xF0000000u) ? ReadGearString(base, in_str) : std::string();
  if (applehead::shape360::TryApplyLocalizationOverride(ctx, base, out_str, key)) {
    ctx.r3.u64 = out_str;
    return;
  }
  __imp__sub_82EC7658(ctx, base);
  applehead::shape360::PostProcessLocalizedString(ctx, base, out_str);
  ctx.r3.u64 = out_str;
}

REX_HOOK_RAW(sub_82E4FC98) {
  u32 count = 0u;
  if (applehead::shape360::TryHandleCarouselGetCount(base, ctx.r3.u32, count)) {
    ctx.r3.u64 = count;
    return;
  }
  __imp__sub_82E4FC98(ctx, base);
}

REX_HOOK_RAW(sub_82E62948) {
  if (applehead::shape360::TryHandleCarouselPopulateSlot(ctx, base, ctx.r3.u32, ctx.r4.u32,
                                                         ctx.r5.u32)) {
    return;
  }
  __imp__sub_82E62948(ctx, base);
}

REX_HOOK_RAW(sub_82E5C6D0) {
  if (applehead::shape360::TryHandleCarouselProcessSelection(ctx, base, ctx.r3.u32)) {
    return;
  }
  __imp__sub_82E5C6D0(ctx, base);
}

REX_HOOK_RAW(sub_82E05DE0) {
  applehead::shape360::OnCarouselSetCenteredSlot(ctx.r3.u32, ctx.r4.u32);
  __imp__sub_82E05DE0(ctx, base);
}

REX_HOOK_RAW(sub_82898350) {
  applehead::shape360::OnFlashGotoAndPlayLabel(base, ctx.r4.u32, ctx.r5.u32);
  __imp__sub_82898350(ctx, base);
}

REX_HOOK_RAW(sub_82898228) {
  const u32 handle_ptr = ctx.r4.u32;
  const u32 utf16_addr = ctx.r5.u32;
  if (utf16_addr >= 0x10000u && utf16_addr < 0xF0000000u) {
    const std::string s = ReadGuestWStringAscii(base, utf16_addr);
    if (applehead::nui::GetLogMenuButtons() && !s.empty()) {
      static std::mutex mtx;
      static std::set<std::string> seen;
      char kbuf[160];
      std::snprintf(kbuf, sizeof(kbuf), "%#x|%s", handle_ptr, s.c_str());
      if (seen.size() < 120u) {
        std::lock_guard<std::mutex> lk(mtx);
        if (seen.insert(kbuf).second) {
          REXLOG_INFO("SHAPE360_FLASH_TEXT: fh={:#x} text='{}'", handle_ptr, s);
        }
      }
    }

    std::string replacement;
    const auto fam = applehead::nui::GetControllerGlyphFamily();
    if (s.find("Mueve") != std::string::npos && s.find("EMPEZAR") != std::string::npos) {
      if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
        replacement = "Pulsa X o mueve la mano para EMPEZAR.";
      } else if (fam == applehead::nui::ControllerGlyphFamily::kXbox ||
                 fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
        replacement = "Pulsa A o mueve la mano para EMPEZAR.";
      } else {
        replacement = "Pulsa ENTER o mueve la mano para EMPEZAR.";
      }
    } else if ((s.find("Wave") != std::string::npos || s.find("Move") != std::string::npos) &&
               s.find("START") != std::string::npos) {
      if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
        replacement = "Press X or wave your hand to START.";
      } else if (fam == applehead::nui::ControllerGlyphFamily::kXbox ||
                 fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
        replacement = "Press A or wave your hand to START.";
      } else {
        replacement = "Press ENTER or wave your hand to START.";
      }
    } else if (s.find("CONFIGURADOR") != std::string::npos &&
               s.find("KINECT") != std::string::npos &&
               fam != applehead::nui::ControllerGlyphFamily::kXbox) {
      if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
        replacement = "CONFIGURADOR DE KINECT [TRIANGULO]";
      } else if (fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
        replacement = "CONFIGURADOR DE KINECT [X / Y]";
      } else {
        replacement = "CONFIGURADOR DE KINECT [TECLA Y]";
      }
    } else if (s.find("KINECT") != std::string::npos &&
               s.find("TUNER") != std::string::npos &&
               fam != applehead::nui::ControllerGlyphFamily::kXbox) {
      if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
        replacement = "LAUNCH KINECT TUNER [TRIANGLE]";
      } else if (fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
        replacement = "LAUNCH KINECT TUNER [X / Y]";
      } else {
        replacement = "LAUNCH KINECT TUNER [Y KEY]";
      }
    }

    if (!replacement.empty()) {
      const u32 old_sp = ctx.r1.u32;
      const u32 new_sp = (old_sp - 512u) & ~15u;
      *rex::memory::GuestPtr<be_u32*>(base, new_sp) = old_sp;
      const u32 wstr_addr = new_sp + 64u;
      auto* wp = rex::memory::GuestPtr<rex::be_u16*>(base, wstr_addr);
      const size_t n = std::min<size_t>(replacement.size(), 180u);
      for (size_t i = 0; i < n; ++i) {
        wp[i] = static_cast<uint16_t>(static_cast<unsigned char>(replacement[i]));
      }
      wp[n] = 0u;
      const u64 saved_r5 = ctx.r5.u64;
      ctx.r1.u32 = new_sp;
      ctx.r5.u64 = wstr_addr;
      __imp__sub_82898228(ctx, base);
      ctx.r5.u64 = saved_r5;
      ctx.r1.u32 = old_sp;
      return;
    }
  }
  __imp__sub_82898228(ctx, base);
}
