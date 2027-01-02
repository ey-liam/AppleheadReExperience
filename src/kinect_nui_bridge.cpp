#include "kinect_nui_bridge.h"
#include "applehead_gfx_hooks.h"
#include "kinect_v2_backend.h"
#include "shape360_menu_mod.h"
#include "webcam_tracker.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include <rex/kernel/heap.h>
#include <rex/kernel/object/event_object.h>
#include <rex/kernel/object/notification_broadcaster.h>
#include <rex/kernel/object/object_table.h>
#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/context.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace applehead::nui {

namespace {

#ifdef _WIN32
using FnNuiGetSensorCount = HRESULT(__stdcall*)(int* pCount);
using FnNuiInitialize = HRESULT(__stdcall*)(DWORD dwFlags);
using FnNuiShutdown = void(__stdcall*)();
using FnNuiSkeletonTrackingEnable = HRESULT(__stdcall*)(HANDLE hNextFrameEvent, DWORD dwFlags);
using FnNuiSkeletonSetTrackedSkeletons = HRESULT(__stdcall*)(DWORD* pTrackingIDs);
using FnNuiSkeletonGetNextFrame = HRESULT(__stdcall*)(DWORD dwMillisecondsToWait,
                                                      WinNuiSkeletonFrame* pSkeletonFrame);
using FnNuiTransformSmooth = HRESULT(__stdcall*)(WinNuiSkeletonFrame* pSkeletonFrame,
                                                 const void* pSmoothingParams);
using FnNuiCameraElevationGetAngle = HRESULT(__stdcall*)(LONG* plAngleDegrees);
using FnNuiCameraElevationSetAngle = HRESULT(__stdcall*)(LONG lAngleDegrees);

struct WinNuiLockedRect {
  int32_t pitch;
  int32_t size;
  uint8_t* p_bits;
};
struct WinNuiSurfaceDesc {
  uint32_t width;
  uint32_t height;
  uint32_t format;
  uint32_t pool;
  uint8_t reserved[16];
};
struct WinFrameTexture;
struct WinFrameTextureVtbl {
  void* query_interface;
  void* add_ref;
  void* release;
  int32_t(__stdcall* buffer_len)(WinFrameTexture*);
  int32_t(__stdcall* pitch)(WinFrameTexture*);
  HRESULT(__stdcall* lock_rect)(WinFrameTexture*, uint32_t, WinNuiLockedRect*, void*, uint32_t);
  HRESULT(__stdcall* get_level_desc)(WinFrameTexture*, uint32_t, WinNuiSurfaceDesc*);
  HRESULT(__stdcall* unlock_rect)(WinFrameTexture*, uint32_t);
};
struct WinFrameTexture {
  WinFrameTextureVtbl* vtbl;
};
struct WinNuiImageFrame {
  int64_t li_time_stamp;
  uint32_t dw_frame_number;
  int32_t e_image_type;
  int32_t e_resolution;
  WinFrameTexture* p_frame_texture;
  uint32_t dw_frame_flags;
  struct {
    int32_t zoom;
    int32_t center_x;
    int32_t center_y;
  } view_area;
};
static_assert(sizeof(WinNuiImageFrame) == 48);
static_assert(sizeof(WinNuiLockedRect) == 16);

using FnNuiImageStreamOpen = HRESULT(__stdcall*)(int32_t, int32_t, DWORD, DWORD, HANDLE, HANDLE*);
using FnNuiImageStreamGetNextFrame =
    HRESULT(__stdcall*)(HANDLE, DWORD, const WinNuiImageFrame**);
using FnNuiImageStreamReleaseFrame = HRESULT(__stdcall*)(HANDLE, const WinNuiImageFrame*);

constexpr DWORD kWinNuiUsesDepthAndPlayerIndex = 0x00000001u;
constexpr DWORD kWinNuiUsesColor = 0x00000002u;
constexpr DWORD kWinNuiUsesSkeleton = 0x00000008u;
constexpr DWORD kWinNuiInitFlags =
    kWinNuiUsesDepthAndPlayerIndex | kWinNuiUsesColor | kWinNuiUsesSkeleton;
#endif

enum class NuiMode {
  kUninitialized = 0,
  kRealKinectV1 = 1,
  kRealKinectV2 = 2,
  kWebcam = 3,
  kVirtualFallback = 4,
};

struct MenuButtonEntry {
  rex::u32 btn = 0u;
  bool is_right = false;
  float elev_deg = 0.0f;
  float half_span_deg = 0.0f;
  float reach_m = 0.66f;
  bool state5 = false;
  bool hovered = false;
  std::chrono::steady_clock::time_point seen{};
  bool valid = false;
};

struct ActiveMenuSnapshot {
  std::vector<MenuButtonEntry> left_buttons;
  std::vector<MenuButtonEntry> right_buttons;
  bool any_hovered = false;
};

struct ImageStreamSlot {
  rex::u32 entry_addr = 0;
  rex::u32 frame_addr = 0;
  rex::u32 texture_addr = 0;
  rex::u32 pixels_addr = 0;
  rex::u32 orig_fetch_dw0 = 0;
};

struct ImageStreamState {
  rex::u32 guest_handle = 0;
  rex::u32 guest_type = 0;
  rex::u32 guest_res = 0;
  rex::u32 width = 0;
  rex::u32 height = 0;
  rex::u32 pitch = 0;
  rex::u32 bytes_per_frame = 0;
  rex::u32 d3dfmt = 0;
  rex::u32 fetch_format = 0;
  rex::u32 fetch_endian = 0;
  rex::u32 fetch_pitch_bytes = 0;
  std::vector<ImageStreamSlot> slots;
  size_t next_slot = 0;
  rex::u32 frame_number = 0;
  rex::u32 last_player_pixels = 0;
  int64_t last_player_log_ms = -5000;
  int64_t last_synthetic_ms = -5000;
  bool logged_first = false;
#ifdef _WIN32
  HANDLE host_handle = nullptr;
#endif
};

struct BridgeState {
  std::mutex mutex;
  NuiMode mode = NuiMode::kUninitialized;
  bool skeleton_enabled = false;
  rex::u32 skeleton_flags = 0x2u;
  std::array<rex::u32, 2> tracked_ids{0u, 0u};
  rex::i64 last_hotplug_check_ms = 0;
  int consecutive_real_errors = 0;
  bool logged_real_tracked = false;
  bool logged_real_detected = false;

  std::atomic<int> real_detected_count{0};
  std::atomic<int> real_tracked_count{0};
  bool sensor_initialized = false;
  std::chrono::steady_clock::time_point last_init_attempt{};
  std::chrono::steady_clock::time_point last_init_fail_log{};
  std::chrono::steady_clock::time_point init_time{};
  std::chrono::steady_clock::time_point last_virtual_frame{};
  rex::u32 frame_number = 0;

  std::atomic<bool> using_virtual{true};
  std::atomic<bool> force_virtual_kinect{false};
  std::atomic<rex::u8> mode_pref{static_cast<rex::u8>(SensorModePreference::kKinectV1)};
  std::atomic<bool> auto_skip_intro{false};
  std::atomic<bool> auto_start_title{false};
  std::atomic<bool> mouse_cursor_control{true};
  std::atomic<bool> log_menu_buttons{false};
  std::atomic<bool> test_camera_silhouette{false};
  std::atomic<bool> has_real_depth_frame{false};
  std::atomic<rex::u8> controller_glyph{0};
  std::atomic<int> last_physical_count{0};
  std::atomic<int> last_v2_count{0};
  std::atomic<int> last_webcam_count{0};
  std::atomic<int> cached_elevation_deg{0};
  std::atomic<rex::i64> last_menu_log_ms{-5000};
  std::atomic<bool> auto_skip_fired{false};
  std::atomic<bool> auto_start_fired{false};
  std::atomic<bool> auto_guide_fired{false};
  std::atomic<bool> auto_settings_fired{false};
  std::atomic<bool> f2_was_down{false};
  std::atomic<bool> y_was_down{false};
  std::atomic<bool> wave_key_was_down{false};
  std::atomic<bool> back_was_down{false};
  std::atomic<bool> nintendo_swap_ab{true};
  std::atomic<float> stick_deadzone{0.22f};
  std::atomic<bool> pad_confirm_down{false};
  std::atomic<bool> pad_back_down{false};
  std::atomic<float> pad_lx{0.0f};
  std::atomic<float> pad_ly{0.0f};
  std::atomic<float> pad_rx{0.0f};
  std::atomic<float> pad_ry{0.0f};
  std::atomic<rex::u8> pad_lt{0u};
  std::atomic<rex::u8> pad_rt{0u};
  std::atomic<rex::u16> pad_buttons{0u};
  std::atomic<bool> hud_pointer_captured{false};
  std::atomic<bool> preview_capture_enabled{false};
  std::atomic<bool> manual_wave_consume{false};
  std::atomic<bool> manual_wave_anim{false};
  std::atomic<rex::i64> manual_wave_end_ms{-5000};
  std::atomic<rex::i64> init_epoch_ms{0};
  std::atomic<rex::i64> last_wave_trigger_ms{-5000};
  std::atomic<rex::i64> last_guide_trigger_ms{-5000};
  std::atomic<rex::i64> last_overlay_open_ms{-5000};
  std::chrono::steady_clock::time_point opciones_dwell_start{};
  rex::i64 last_opciones_trigger_ms{-5000};

  std::mutex host_in_mtx;
  HostInputSnapshot host_in{};
  std::vector<std::uint8_t> scratch_color_bgra;
  std::vector<std::uint16_t> scratch_depth_packed;

  std::mutex ui_cb_mutex;
  std::function<void()> open_settings_cb;
  std::function<void(bool)> open_kinect_tuner_cb;
  std::function<bool()> is_overlay_open_cb;

  std::mutex preview_mutex;
  KinectPreviewSnapshot preview_snap{};

  std::mutex menu_mutex;
  std::array<MenuButtonEntry, 32> menu_buttons{};

  std::mutex hud_mutex;
  VirtualHudState hud_state{};

  std::mutex ticker_mutex;
  std::condition_variable ticker_cv;
  std::atomic<bool> ticker_running{false};
  std::atomic<rex::u32> frame_end_event_handle{0};
  std::thread ticker_thread;

#ifdef _WIN32
  HMODULE kinect_dll = nullptr;
  bool dll_loaded_attempted = false;
  FnNuiGetSensorCount fn_get_sensor_count = nullptr;
  FnNuiInitialize fn_initialize = nullptr;
  FnNuiShutdown fn_shutdown = nullptr;
  FnNuiSkeletonTrackingEnable fn_skeleton_enable = nullptr;
  FnNuiSkeletonSetTrackedSkeletons fn_set_tracked_skeletons = nullptr;
  FnNuiSkeletonGetNextFrame fn_skeleton_get_next_frame = nullptr;
  FnNuiTransformSmooth fn_transform_smooth = nullptr;
  FnNuiCameraElevationGetAngle fn_get_angle = nullptr;
  FnNuiCameraElevationSetAngle fn_set_angle = nullptr;
  FnNuiImageStreamOpen fn_image_open = nullptr;
  FnNuiImageStreamGetNextFrame fn_image_get_next = nullptr;
  FnNuiImageStreamReleaseFrame fn_image_release = nullptr;
#endif
  std::map<rex::u32, ImageStreamState> image_streams;
  std::atomic<rex::u32> current_depth_pixels{0};
  std::atomic<rex::u32> current_depth_width{0};
  std::atomic<rex::u32> current_depth_stride_px{0};
};

BridgeState& State() {
  static BridgeState state;
  return state;
}

void ArmImageStreamLocked(ImageStreamState& stream);

void YetiRangeToElevDeg(bool is_right, float a, float b, float& out_elev, float& out_half_span) {
  if (!is_right) {
    while (a < 0.0f) a += 360.0f;
    while (a >= 360.0f) a -= 360.0f;
    while (b < 0.0f) b += 360.0f;
    while (b >= 360.0f) b -= 360.0f;
    if (std::fabs(b - a) > 180.0f) {
      if (a < b) {
        a += 360.0f;
      } else {
        b += 360.0f;
      }
    }
    const float mid = 0.5f * (a + b);

    float elev = mid - 180.0f;
    while (elev > 180.0f) elev -= 360.0f;
    while (elev <= -180.0f) elev += 360.0f;
    out_elev = elev;
    out_half_span = 0.5f * std::fabs(b - a);
  } else {
    while (a >= 180.0f) a -= 360.0f;
    while (a < -180.0f) a += 360.0f;
    while (b >= 180.0f) b -= 360.0f;
    while (b < -180.0f) b += 360.0f;
    if (std::fabs(b - a) > 180.0f) {
      if (a < b) {
        a += 360.0f;
      } else {
        b += 360.0f;
      }
    }
    const float mid = 0.5f * (a + b);

    out_elev = -mid;
    out_half_span = 0.5f * std::fabs(b - a);
  }
}

void DedupeAndSortButtons(std::vector<MenuButtonEntry>& buttons) {
  std::vector<MenuButtonEntry> unique;
  unique.reserve(buttons.size());
  for (const auto& candidate : buttons) {
    bool merged = false;
    for (auto& existing : unique) {
      if (std::fabs(existing.elev_deg - candidate.elev_deg) <= 6.0f) {
        const float max_span = std::max(existing.half_span_deg, candidate.half_span_deg);
        if ((candidate.hovered && !existing.hovered) ||
            (candidate.hovered == existing.hovered && !candidate.state5 && existing.state5)) {
          existing = candidate;
        }
        existing.half_span_deg = max_span;
        merged = true;
        break;
      }
    }
    if (!merged) {
      unique.push_back(candidate);
    }
  }

  std::sort(unique.begin(), unique.end(),
            [](const MenuButtonEntry& a, const MenuButtonEntry& b) {
              return a.elev_deg > b.elev_deg;
            });
  buttons = std::move(unique);
}

ActiveMenuSnapshot QueryActiveButtons(BridgeState& st, std::chrono::steady_clock::time_point now) {
  ActiveMenuSnapshot snap;
  std::lock_guard<std::mutex> lock(st.menu_mutex);
  for (auto& e : st.menu_buttons) {
    if (!e.valid) {
      continue;
    }
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - e.seen).count() > 350) {
      e.valid = false;
      continue;
    }
    if (e.hovered) {
      snap.any_hovered = true;
    }
    if (e.is_right) {
      snap.right_buttons.push_back(e);
    } else {
      snap.left_buttons.push_back(e);
    }
  }
  DedupeAndSortButtons(snap.left_buttons);
  DedupeAndSortButtons(snap.right_buttons);
  return snap;
}

bool IsMainMenuSnapshot(const ActiveMenuSnapshot& snap) {
  if (snap.left_buttons.size() != 2 || snap.right_buttons.empty()) {
    return false;
  }
  for (const auto& b : snap.left_buttons) {
    if (b.elev_deg >= 14.0f && b.elev_deg <= 36.0f && !b.state5 && b.half_span_deg <= 12.0f) {
      return true;
    }
  }
  return false;
}

bool EvaluateKinectOpcionesHover(BridgeState& st, const ActiveMenuSnapshot& menu,
                                 const XboxNuiSkeletonData& skel, bool on_main_menu,
                                 bool overlay_open, rex::i64 elapsed_ms,
                                 std::chrono::steady_clock::time_point now, bool& out_hover,
                                 float& out_progress) {
  out_hover = false;
  out_progress = 0.0f;
  if (!on_main_menu || overlay_open || menu.any_hovered ||
      static_cast<rex::u32>(skel.eTrackingState) != 2u ||
      (elapsed_ms - st.last_opciones_trigger_ms < 2500)) {
    st.opciones_dwell_start = {};
    return false;
  }

  const float sx = static_cast<float>(skel.SkeletonPositions[4].x);
  const float sy = static_cast<float>(skel.SkeletonPositions[4].y);
  const float wx = static_cast<float>(skel.SkeletonPositions[6].x);
  const float wy = static_cast<float>(skel.SkeletonPositions[6].y);
  const float dx = wx - sx;
  const float dy = wy - sy;
  const float dist = std::hypot(dx, dy);

  if (dx <= -0.30f && dist >= 0.34f) {
    const float elev_deg = std::atan2(dy, -dx) * (180.0f / 3.14159265f);
    if (elev_deg >= -38.0f && elev_deg <= -3.0f) {
      out_hover = true;
      if (st.opciones_dwell_start.time_since_epoch().count() == 0) {
        st.opciones_dwell_start = now;
      }
      const float held_s =
          static_cast<float>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                 now - st.opciones_dwell_start)
                                 .count()) /
          1000.0f;
      out_progress = std::clamp(held_s / 1.0f, 0.0f, 1.0f);
      if (out_progress >= 1.0f) {
        st.opciones_dwell_start = {};
        st.last_opciones_trigger_ms = elapsed_ms;
        out_progress = 0.0f;
        REXLOG_INFO("Kinect hand dwell triggered OPCIONES (elev={:.1f} deg, dist={:.2f} m)",
                    elev_deg, dist);
        return true;
      }
      return false;
    }
  }

  st.opciones_dwell_start = {};
  return false;
}

bool IsOverlayOpen(BridgeState& st) {
  std::function<bool()> query;
  {
    std::lock_guard<std::mutex> lock(st.ui_cb_mutex);
    query = st.is_overlay_open_cb;
  }
  return query ? query() : false;
}

void StartTickerIfNeeded(BridgeState& st) {
  std::thread old_thread;
  {
    std::lock_guard<std::mutex> lock(st.ticker_mutex);
    if (st.ticker_running.load(std::memory_order_acquire)) {
      return;
    }
    if (st.ticker_thread.joinable()) {
      old_thread = std::move(st.ticker_thread);
    }
    st.ticker_running.store(true, std::memory_order_release);
    st.ticker_thread = std::thread([&st]() {
      while (st.ticker_running.load(std::memory_order_acquire)) {
        {
          std::unique_lock<std::mutex> wait_lock(st.ticker_mutex);
          st.ticker_cv.wait_for(wait_lock, std::chrono::milliseconds(33), [&st]() {
            return !st.ticker_running.load(std::memory_order_acquire);
          });
        }
        if (!st.ticker_running.load(std::memory_order_acquire)) {
          break;
        }
        const rex::u32 handle = st.frame_end_event_handle.load(std::memory_order_acquire);
        if (handle == 0u) {
          continue;
        }
        if (auto* rt = REX_RUNTIME(); rt && rt->IsRunning()) {
          if (auto ev = rt->GetObjectTable().Get<rex::kernel::EventObject>(handle)) {
            ev->Set();
          }
        }
      }
    });
  }
  if (old_thread.joinable()) {
    old_thread.join();
  }
}

#ifdef _WIN32
template <typename Fn>
Fn ResolveExport(HMODULE mod, const char* name) {
  return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(mod, name)));
}

void EnsureKinectDllLoaded(BridgeState& st) {
  if (st.dll_loaded_attempted) {
    return;
  }
  st.dll_loaded_attempted = true;
  st.kinect_dll = LoadLibraryW(L"Kinect10.dll");
  if (!st.kinect_dll) {
    REXLOG_INFO("Kinect10.dll not found in system PATH; Virtual Kinect fallback ready");
    return;
  }

  st.fn_get_sensor_count = ResolveExport<FnNuiGetSensorCount>(st.kinect_dll, "NuiGetSensorCount");
  st.fn_initialize = ResolveExport<FnNuiInitialize>(st.kinect_dll, "NuiInitialize");
  st.fn_shutdown = ResolveExport<FnNuiShutdown>(st.kinect_dll, "NuiShutdown");
  st.fn_skeleton_enable =
      ResolveExport<FnNuiSkeletonTrackingEnable>(st.kinect_dll, "NuiSkeletonTrackingEnable");
  st.fn_set_tracked_skeletons = ResolveExport<FnNuiSkeletonSetTrackedSkeletons>(
      st.kinect_dll, "NuiSkeletonSetTrackedSkeletons");
  st.fn_skeleton_get_next_frame =
      ResolveExport<FnNuiSkeletonGetNextFrame>(st.kinect_dll, "NuiSkeletonGetNextFrame");
  st.fn_transform_smooth =
      ResolveExport<FnNuiTransformSmooth>(st.kinect_dll, "NuiTransformSmooth");
  st.fn_get_angle =
      ResolveExport<FnNuiCameraElevationGetAngle>(st.kinect_dll, "NuiCameraElevationGetAngle");
  st.fn_set_angle =
      ResolveExport<FnNuiCameraElevationSetAngle>(st.kinect_dll, "NuiCameraElevationSetAngle");

  st.fn_image_open = ResolveExport<FnNuiImageStreamOpen>(st.kinect_dll, "NuiImageStreamOpen");
  st.fn_image_get_next =
      ResolveExport<FnNuiImageStreamGetNextFrame>(st.kinect_dll, "NuiImageStreamGetNextFrame");
  st.fn_image_release =
      ResolveExport<FnNuiImageStreamReleaseFrame>(st.kinect_dll, "NuiImageStreamReleaseFrame");

  if (!st.fn_get_sensor_count || !st.fn_initialize || !st.fn_shutdown ||
      !st.fn_skeleton_enable || !st.fn_skeleton_get_next_frame) {
    REXLOG_WARN("Kinect10.dll loaded but missing required Nui* exports; using Virtual fallback");
    FreeLibrary(st.kinect_dll);
    st.kinect_dll = nullptr;
  }
}

bool TryActivateRealKinectLocked(BridgeState& st, rex::u32 guest_flags, bool enable_skeleton) {
  EnsureKinectDllLoaded(st);
  if (st.force_virtual_kinect.load(std::memory_order_relaxed) || !st.kinect_dll ||
      !st.fn_get_sensor_count || !st.fn_initialize) {
    return false;
  }
  int count = 0;
  const HRESULT hr_count = st.fn_get_sensor_count(&count);
  if (FAILED(hr_count) || count <= 0) {
    return false;
  }
  if (!st.sensor_initialized) {

    const auto now = std::chrono::steady_clock::now();
    if (st.last_init_attempt.time_since_epoch().count() != 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - st.last_init_attempt)
                .count() < 10000) {
      return false;
    }
    st.last_init_attempt = now;
    const HRESULT hr_init = st.fn_initialize(kWinNuiInitFlags);
    if (FAILED(hr_init)) {
      if (std::chrono::duration_cast<std::chrono::milliseconds>(now - st.last_init_fail_log)
                  .count() >= 30000) {
        st.last_init_fail_log = now;
        REXLOG_WARN(
            "Kinect v1 NuiInitialize failed ({:#x}); Virtual fallback (retry in 10 s). "
            "If this persists, unplug/replug the Kinect USB.",
            static_cast<rex::u32>(hr_init));
      }
      return false;
    }
    st.sensor_initialized = true;
  }
  if (enable_skeleton && st.skeleton_enabled && st.fn_skeleton_enable) {

    const DWORD win_skel_flags = static_cast<DWORD>(st.skeleton_flags & ~0x2u);
    const HRESULT hr_skel = st.fn_skeleton_enable(nullptr, win_skel_flags);
    if (FAILED(hr_skel)) {
      REXLOG_WARN(
          "Real NuiSkeletonTrackingEnable({:#x}) failed on hot-plug ({:#x}); keeping Virtual "
          "fallback",
          win_skel_flags, static_cast<rex::u32>(hr_skel));
      if (st.fn_shutdown) {
        st.fn_shutdown();
      }
      st.sensor_initialized = false;
      return false;
    }
  }
  st.mode = NuiMode::kRealKinectV1;
  st.using_virtual.store(false, std::memory_order_release);

  for (auto& entry : st.image_streams) {
    ArmImageStreamLocked(entry.second);
  }
  st.consecutive_real_errors = 0;
  st.logged_real_tracked = false;
  st.logged_real_detected = false;
  REXLOG_INFO("Kinect v1 sensor active (Kinect10.dll), sensorCount={}, guestFlags={:#x}{}",
              count, guest_flags, enable_skeleton ? " [hot-plug]" : "");
  return true;
}

HWND GetForegroundGameWindow() {
  HWND fg = GetForegroundWindow();
  if (!fg) {
    return nullptr;
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(fg, &pid);
  if (pid != GetCurrentProcessId()) {
    return nullptr;
  }
  return fg;
}
#endif

HostInputSnapshot ReadHostInputSnapshot(BridgeState& st) {
#ifdef _WIN32
  HostInputSnapshot s{};
  HWND fg = GetForegroundGameWindow();
  s.focused = (fg != nullptr);
  if (!fg) {
    return s;
  }
  s.f2_down = (GetAsyncKeyState(VK_F2) & 0x8000) != 0;
  s.y_down = (GetAsyncKeyState('Y') & 0x8000) != 0;
  s.p_down = (GetAsyncKeyState('P') & 0x8000) != 0;
  s.space_down = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
  s.enter_down = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
  s.w_down = (GetAsyncKeyState('W') & 0x8000) != 0;
  s.left_mouse_down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
  s.left_down = (GetAsyncKeyState(VK_LEFT) & 0x8000) != 0;
  s.right_down = (GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0;
  s.up_down = (GetAsyncKeyState(VK_UP) & 0x8000) != 0;
  s.down_down = (GetAsyncKeyState(VK_DOWN) & 0x8000) != 0;
  s.a_down = (GetAsyncKeyState('A') & 0x8000) != 0;
  s.d_down = (GetAsyncKeyState('D') & 0x8000) != 0;
  s.k1_down = (GetAsyncKeyState('1') & 0x8000) != 0;
  s.k2_down = (GetAsyncKeyState('2') & 0x8000) != 0;
  s.k3_down = (GetAsyncKeyState('3') & 0x8000) != 0;
  s.k4_down = (GetAsyncKeyState('4') & 0x8000) != 0;
  s.q_down = (GetAsyncKeyState('Q') & 0x8000) != 0;
  s.e_down = (GetAsyncKeyState('E') & 0x8000) != 0;
  RECT rc{};
  POINT pt{};
  if (GetClientRect(fg, &rc) && GetCursorPos(&pt) && ScreenToClient(fg, &pt)) {
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w > 0 && h > 0 && pt.x >= 0 && pt.x <= w && pt.y >= 0 && pt.y <= h) {
      s.has_cursor = true;
      s.cursor_nx = static_cast<float>(pt.x) / static_cast<float>(w);
      s.cursor_ny = static_cast<float>(pt.y) / static_cast<float>(h);
    }
  }
  return s;
#else
  std::lock_guard<std::mutex> lk(st.host_in_mtx);
  return st.host_in;
#endif
}

bool IsUserWaveKeyHeld() {
  if (applehead::gfx::IsFreeCameraEnabled()) {
    return false;
  }
  const HostInputSnapshot s = ReadHostInputSnapshot(State());
  return s.focused && (s.space_down || s.enter_down || s.w_down);
}

bool IsUserWavingInput(bool allow_left_click) {
  if (applehead::gfx::IsFreeCameraEnabled()) {
    return false;
  }
  const HostInputSnapshot s = ReadHostInputSnapshot(State());
  if (!s.focused) {
    return false;
  }
  if (s.space_down || s.enter_down || s.w_down) {
    return true;
  }
  return allow_left_click && s.left_mouse_down;
}

void UpdatePreviewFromColor(BridgeState& st, const uint8_t* src, uint32_t src_pitch,
                            uint32_t width, uint32_t height) {
  if (!st.preview_capture_enabled.load(std::memory_order_relaxed) || !src || width == 0 ||
      height == 0) {
    return;
  }
  std::lock_guard<std::mutex> lk(st.preview_mutex);
  for (int py = 0; py < kPreviewHeight; ++py) {
    const uint32_t sy = (static_cast<uint32_t>(py) * height) / kPreviewHeight;
    const uint8_t* srow = src + sy * src_pitch;
    for (int px = 0; px < kPreviewWidth; ++px) {
      const uint32_t sx = (static_cast<uint32_t>(px) * width) / kPreviewWidth;
      const uint8_t* p = srow + sx * 4u;
      const uint32_t abgr = 0xFF000000u | (static_cast<uint32_t>(p[0]) << 16) |
                            (static_cast<uint32_t>(p[1]) << 8) | p[2];
      st.preview_snap.color_abgr[static_cast<size_t>(py * kPreviewWidth + px)] = abgr;
    }
  }
  st.preview_snap.has_color_feed = true;
}

void UpdatePreviewFromDepth(BridgeState& st, const uint16_t* src, uint32_t src_pitch_px,
                            uint32_t width, uint32_t height, rex::u32 player_pixels) {
  if (!st.preview_capture_enabled.load(std::memory_order_relaxed) || !src || width == 0 ||
      height == 0) {
    return;
  }
  std::lock_guard<std::mutex> lk(st.preview_mutex);
  for (int py = 0; py < kPreviewHeight; ++py) {
    const uint32_t sy = (static_cast<uint32_t>(py) * height) / kPreviewHeight;
    const uint16_t* srow = src + sy * src_pitch_px;
    for (int px = 0; px < kPreviewWidth; ++px) {
      const uint32_t sx = (static_cast<uint32_t>(px) * width) / kPreviewWidth;
      const uint16_t packed = srow[sx];
      const size_t idx = static_cast<size_t>(py * kPreviewWidth + px);
      st.preview_snap.depth_mm[idx] = static_cast<uint16_t>(packed >> 3);
      st.preview_snap.player_mask[idx] = static_cast<uint8_t>(packed & 7u);
    }
  }
  st.preview_snap.player_pixels = player_pixels;
  st.preview_snap.has_depth_feed = true;
}

void UpdatePreviewFromSkeleton(BridgeState& st, const XboxNuiSkeletonData& skel, bool is_real,
                               int detected, int tracked) {
  if (!st.preview_capture_enabled.load(std::memory_order_relaxed)) {
    return;
  }
  std::lock_guard<std::mutex> lk(st.preview_mutex);
  st.preview_snap.real_sensor_active = is_real;
  st.preview_snap.detected_count = detected;
  st.preview_snap.tracked_count = tracked;
  const rex::u32 ts = static_cast<rex::u32>(skel.eTrackingState);
  st.preview_snap.has_skeleton = (ts > 0u);
  st.preview_snap.player_distance_m =
      (ts > 0u) ? static_cast<float>(skel.Position.z) : 0.0f;
  for (size_t j = 0; j < 20; ++j) {
    st.preview_snap.joints[j][0] = static_cast<float>(skel.SkeletonPositions[j].x);
    st.preview_snap.joints[j][1] = static_cast<float>(skel.SkeletonPositions[j].y);
    st.preview_snap.joints[j][2] = static_cast<float>(skel.SkeletonPositions[j].z);
    st.preview_snap.joint_tracked[j] =
        static_cast<uint8_t>(static_cast<rex::u32>(skel.eSkeletonPositionTrackingState[j]));
  }
}

inline void SetVec4(XboxNuiVector4& dst, float x, float y, float z, float w = 1.0f) {
  dst.x = x;
  dst.y = y;
  dst.z = z;
  dst.w = w;
}

void ExtendVirtualArm(XboxNuiSkeletonData& skel, bool is_right, float ux, float uy, float reach) {
  const float sx = is_right ? 0.20f : -0.20f;
  const float sy = 0.38f;
  const float sz = 2.53f;
  const float cy = 0.17f;
  const float wrist_r = std::clamp(reach, 0.56f, 0.72f);
  const float hand_r = wrist_r + 0.09f;

  const float side_ux = is_right ? std::max(ux, 0.25f) : std::min(ux, -0.25f);
  const float norm = std::hypot(side_ux, uy);
  const float nx = (norm > 0.001f) ? (side_ux / norm) : (is_right ? 1.0f : -1.0f);
  const float ny = (norm > 0.001f) ? (uy / norm) : 0.0f;

  const float wx = nx * wrist_r;
  const float wy = cy + ny * wrist_r;

  const float wz = sz + (wy - cy) * 0.416f;

  const float hx = nx * hand_r;
  const float hy = cy + ny * hand_r;
  const float hz = sz + (hy - cy) * 0.416f;

  const float ex = 0.5f * (sx + wx);
  const float ey = 0.5f * (sy + wy);
  const float ez = 0.5f * (sz + wz);

  const int elbow = is_right ? 9 : 5;
  const int wrist = is_right ? 10 : 6;
  const int hand = is_right ? 11 : 7;

  SetVec4(skel.SkeletonPositions[elbow], ex, ey, ez);
  SetVec4(skel.SkeletonPositions[wrist], wx, wy, wz);
  SetVec4(skel.SkeletonPositions[hand], hx, hy, hz);
}

void ConvertWinFrameToXbox(const WinNuiSkeletonFrame& src, XboxNuiSkeletonFrame& dst,
                           rex::i64 fallback_ms, rex::u32 fallback_frame_num) {
  dst = {};
  dst.liTimeStamp = (src.liTimeStamp > 0) ? src.liTimeStamp : fallback_ms;
  dst.dwFrameNumber = (src.dwFrameNumber != 0) ? src.dwFrameNumber : fallback_frame_num;
  dst.dwFlags = src.dwFlags;

  float floor_w = src.vFloorClipPlane.w;
  float grav_x = src.vNormalToGravity.x;
  float grav_y = src.vNormalToGravity.y;
  float grav_z = src.vNormalToGravity.z;
  const float grav_len = std::sqrt(grav_x * grav_x + grav_y * grav_y + grav_z * grav_z);
  if (grav_len < 0.01f) {
    grav_x = 0.0f;
    grav_y = 1.0f;
    grav_z = 0.0f;
  } else {
    grav_x /= grav_len;
    grav_y /= grav_len;
    grav_z /= grav_len;
  }
  if (std::fabs(floor_w) < 0.01f) {
    floor_w = grav_y * 1.05f;
  }

  const float plane_len = std::sqrt(src.vFloorClipPlane.x * src.vFloorClipPlane.x +
                                    src.vFloorClipPlane.y * src.vFloorClipPlane.y +
                                    src.vFloorClipPlane.z * src.vFloorClipPlane.z);
  if (plane_len < 0.01f) {
    SetVec4(dst.vFloorClipPlane, grav_x, grav_y, grav_z, floor_w);
  } else {
    SetVec4(dst.vFloorClipPlane, src.vFloorClipPlane.x, src.vFloorClipPlane.y,
            src.vFloorClipPlane.z, floor_w);
  }
  SetVec4(dst.vNormalToGravity, grav_x, grav_y, grav_z, src.vNormalToGravity.w);

  int dst_slot = 0;
  for (int i = 0; i < 6; ++i) {
    const WinNuiSkeletonData& s = src.SkeletonData[i];
    if (s.eTrackingState == 0u) {
      continue;
    }
    XboxNuiSkeletonData& d = dst.SkeletonData[dst_slot];
    d.eTrackingState = s.eTrackingState;
    d.dwTrackingID = s.dwTrackingID;
    d.dwEnrollmentIndex = (s.dwEnrollmentIndex < 8u) ? s.dwEnrollmentIndex : 0u;
    d.dwUserIndex = static_cast<rex::u32>(dst_slot);
    ++dst_slot;
    SetVec4(d.Position, s.Position.x, s.Position.y, s.Position.z, s.Position.w);
    for (int j = 0; j < 20; ++j) {
      SetVec4(d.SkeletonPositions[j], s.SkeletonPositions[j].x, s.SkeletonPositions[j].y,
              s.SkeletonPositions[j].z, s.SkeletonPositions[j].w);
      d.eSkeletonPositionTrackingState[j] = s.eSkeletonPositionTrackingState[j];
    }
    d.dwQualityFlags = s.dwQualityFlags;
  }
}

void PopulateVirtualSkeletonFrame(BridgeState& st, XboxNuiSkeletonFrame& dst, rex::i64 elapsed_ms,
                                  std::chrono::steady_clock::time_point now) {
  dst = {};
  dst.liTimeStamp = elapsed_ms + 1000;
  dst.dwFrameNumber = ++st.frame_number;
  dst.dwFlags = 0;
  SetVec4(dst.vFloorClipPlane, 0.0f, 1.0f, 0.0f, 1.05f);
  SetVec4(dst.vNormalToGravity, 0.0f, 1.0f, 0.0f, 0.0f);

  XboxNuiSkeletonData& skel = dst.SkeletonData[0];
  skel.eTrackingState = 2u;
  skel.dwTrackingID = 1u;
  skel.dwEnrollmentIndex = 0u;
  skel.dwUserIndex = 0u;
  SetVec4(skel.Position, 0.0f, 0.0f, 2.55f, 1.0f);

  SetVec4(skel.SkeletonPositions[0], 0.00f, -0.10f, 2.55f);
  SetVec4(skel.SkeletonPositions[1], 0.00f, 0.08f, 2.55f);
  SetVec4(skel.SkeletonPositions[2], 0.00f, 0.42f, 2.53f);
  SetVec4(skel.SkeletonPositions[3], 0.00f, 0.65f, 2.51f);

  SetVec4(skel.SkeletonPositions[4], -0.20f, 0.38f, 2.53f);
  SetVec4(skel.SkeletonPositions[5], -0.28f, 0.12f, 2.50f);
  SetVec4(skel.SkeletonPositions[6], -0.32f, -0.12f, 2.45f);
  SetVec4(skel.SkeletonPositions[7], -0.34f, -0.20f, 2.43f);

  SetVec4(skel.SkeletonPositions[8], 0.20f, 0.38f, 2.53f);
  SetVec4(skel.SkeletonPositions[9], 0.28f, 0.16f, 2.47f);
  SetVec4(skel.SkeletonPositions[10], 0.32f, -0.04f, 2.41f);
  SetVec4(skel.SkeletonPositions[11], 0.34f, -0.12f, 2.39f);

  SetVec4(skel.SkeletonPositions[12], -0.11f, -0.15f, 2.55f);
  SetVec4(skel.SkeletonPositions[13], -0.12f, -0.52f, 2.57f);
  SetVec4(skel.SkeletonPositions[14], -0.13f, -0.88f, 2.59f);
  SetVec4(skel.SkeletonPositions[15], -0.14f, -0.96f, 2.51f);

  SetVec4(skel.SkeletonPositions[16], 0.11f, -0.15f, 2.55f);
  SetVec4(skel.SkeletonPositions[17], 0.12f, -0.52f, 2.57f);
  SetVec4(skel.SkeletonPositions[18], 0.13f, -0.88f, 2.59f);
  SetVec4(skel.SkeletonPositions[19], 0.14f, -0.96f, 2.51f);

  const ActiveMenuSnapshot menu = QueryActiveButtons(st, now);
  const bool has_left = !menu.left_buttons.empty();
  const bool has_right = !menu.right_buttons.empty();
  const bool has_menu_buttons = has_left || has_right;

  if (st.manual_wave_anim.exchange(false, std::memory_order_acq_rel)) {
    st.manual_wave_end_ms.store(elapsed_ms + 1200, std::memory_order_relaxed);
  }
  const bool hud_wave_anim = (elapsed_ms <= st.manual_wave_end_ms.load(std::memory_order_relaxed));
  const bool auto_skip_anim = st.auto_skip_intro.load(std::memory_order_relaxed) &&
                              (elapsed_ms >= 15500 && elapsed_ms <= 20500);
  const bool auto_start_anim = st.auto_start_title.load(std::memory_order_relaxed) &&
                               (elapsed_ms >= 33500 && elapsed_ms <= 36500);
  bool waving = hud_wave_anim || auto_skip_anim || auto_start_anim;
  bool back_gesture = false;
  bool user_back_pressed = false;
  bool aim_mouse = false;
  bool mouse_is_right = true;
  bool confirm_glove_ready = false;
  bool pad_pose_held = false;
  bool pad_arm_active = false;
  bool pad_right_arm_pref = false;
  float cursor_nx = 0.5f;
  float cursor_ny = 0.5f;
  float mouse_ux = 0.0f;
  float mouse_uy = 0.0f;
  float mouse_reach = 0.66f;
  float key_dx = 0.0f;
  float key_dy = 0.0f;

  const bool overlay_open = IsOverlayOpen(st);
  const bool hud_captured = st.hud_pointer_captured.load(std::memory_order_relaxed);
  bool k_left = false;
  bool k_right = false;
  bool k_up = false;
  bool k_down = false;

  const HostInputSnapshot host = ReadHostInputSnapshot(st);
  const bool freecam_active = applehead::gfx::IsFreeCameraEnabled();
  const bool direct_nav = applehead::shape360::IsDirectMenuNavActive() && has_menu_buttons;
  if (overlay_open) {
    st.last_overlay_open_ms.store(elapsed_ms, std::memory_order_relaxed);
    st.f2_was_down.store(true, std::memory_order_relaxed);
    st.y_was_down.store(true, std::memory_order_relaxed);
    st.back_was_down.store(true, std::memory_order_relaxed);
  } else if (host.focused) {
    const bool post_overlay_cooldown =
        (elapsed_ms - st.last_overlay_open_ms.load(std::memory_order_relaxed) < 500);

    const bool f2_down = host.f2_down;
    const bool f2_prev = st.f2_was_down.exchange(f2_down, std::memory_order_relaxed);
    if (!post_overlay_cooldown && f2_down && !f2_prev) {
      OpenSettingsMenu();
    }

    const bool y_down = !freecam_active && host.y_down;
    const bool y_prev = st.y_was_down.exchange(y_down, std::memory_order_relaxed);
    if (!post_overlay_cooldown && y_down && !y_prev) {
      OpenKinectTuner(false);
    }

    const bool can_hotkey_pause =
        !freecam_active && !applehead::shape360::IsOptionsCarouselActive() &&
        !applehead::shape360::HasActiveDirectMenuBackZone();
    const bool back_down = can_hotkey_pause && host.p_down;
    const bool back_prev = st.back_was_down.exchange(back_down, std::memory_order_relaxed);

    if (!post_overlay_cooldown) {
      back_gesture = false;
      user_back_pressed = (back_down && !back_prev);

      if (!direct_nav && !hud_captured &&
          st.mouse_cursor_control.load(std::memory_order_relaxed) && host.has_cursor) {
        cursor_nx = host.cursor_nx;
        cursor_ny = host.cursor_ny;

        const bool over_native_opciones =
            applehead::shape360::IsPointOverNativeOpciones(cursor_nx, cursor_ny);
        const bool suppress_main_left_bottom =
            IsMainMenuSnapshot(menu) && cursor_nx < 0.50f && cursor_ny > 0.45f;

        if (over_native_opciones || suppress_main_left_bottom) {
          aim_mouse = false;
        } else if (has_left && !has_right) {
          mouse_is_right = false;
          aim_mouse = true;
        } else if (has_right && !has_left) {
          mouse_is_right = true;
          aim_mouse = true;
        } else if (std::fabs(cursor_nx - 0.50f) >= 0.04f) {
          mouse_is_right = (cursor_nx >= 0.50f);
          aim_mouse = true;
        }

        if (aim_mouse) {
          const auto& side_btns = mouse_is_right ? menu.right_buttons : menu.left_buttons;
          const MenuButtonEntry* closest = nullptr;
          const MenuButtonEntry* lowest_btn = nullptr;
          float best_diff = 1e9f;
          size_t narrow_count = 0;
          for (const auto& candidate : side_btns) {
            if (candidate.half_span_deg <= 16.0f) {
              ++narrow_count;
              if (!lowest_btn || candidate.elev_deg < lowest_btn->elev_deg) {
                lowest_btn = &candidate;
              }
            }
          }

          const float center_ny =
              (narrow_count == 0u && !side_btns.empty()) ? 0.28f : 0.40f;
          const float raw_elev =
              std::clamp((center_ny - cursor_ny) * 115.0f, -55.0f, 55.0f);
          float target_elev = raw_elev;
          float target_reach = 0.66f;

          if (!side_btns.empty()) {
            for (const auto& candidate : side_btns) {
              if (candidate.half_span_deg > 16.0f) {
                continue;
              }
              const float diff = std::fabs(candidate.elev_deg - raw_elev);
              if (diff < best_diff) {
                best_diff = diff;
                closest = &candidate;
              }
            }

            if (closest != nullptr) {
              float snap_tol =
                  (narrow_count == 1u) ? 16.0f : std::min(closest->half_span_deg + 4.0f, 12.0f);
              if (closest == lowest_btn && raw_elev < closest->elev_deg) {
                snap_tol = std::max(snap_tol, 28.0f);
              }
              if (best_diff <= snap_tol) {
                target_elev = closest->elev_deg;
                target_reach = closest->reach_m;
              }
            }
          }

          if (st.log_menu_buttons.load(std::memory_order_relaxed) && has_menu_buttons) {
            const rex::i64 last_log = st.last_menu_log_ms.load(std::memory_order_relaxed);
            if (elapsed_ms - last_log >= 500) {
              st.last_menu_log_ms.store(elapsed_ms, std::memory_order_relaxed);
              std::string desc;
              for (size_t idx = 0; idx < side_btns.size(); ++idx) {
                char buf[64];
                std::snprintf(buf, sizeof(buf), "%s(%.1f+-%.1f,h=%d,s5=%d)",
                              idx == 0 ? "" : ",", side_btns[idx].elev_deg,
                              side_btns[idx].half_span_deg, side_btns[idx].hovered ? 1 : 0,
                              side_btns[idx].state5 ? 1 : 0);
                desc += buf;
              }
              REXLOG_INFO(
                  "DiagMenuBtn side={} cursor=({:.2f},{:.2f}) raw={:.1f} target={:.1f} "
                  "n={} [{}]",
                  mouse_is_right ? "R" : "L", cursor_nx, cursor_ny, raw_elev, target_elev,
                  side_btns.size(), desc);
            }
          }

          const float rad = target_elev * (3.14159265f / 180.0f);
          mouse_ux = (mouse_is_right ? 1.0f : -1.0f) * std::cos(rad);
          mouse_uy = std::sin(rad);
          mouse_reach = target_reach;
        }
      }

      if (!direct_nav && !applehead::shape360::IsOptionsCarouselActive() &&
          IsUserWavingInput(!hud_captured && !has_menu_buttons && !aim_mouse)) {
        waving = true;
      }

      const float dz = std::clamp(st.stick_deadzone.load(std::memory_order_relaxed), 0.05f, 0.65f);
      const rex::u8 plt = st.pad_lt.load(std::memory_order_relaxed);
      const rex::u8 prt = st.pad_rt.load(std::memory_order_relaxed);
      const rex::u16 pbtn = st.pad_buttons.load(std::memory_order_relaxed);
      const bool pad_gameplay = !freecam_active && !direct_nav && !has_menu_buttons &&
                                !applehead::shape360::IsOptionsCarouselActive();
      (void)dz;

      if (!freecam_active) {
        if (!direct_nav) {
          k_left = host.left_down || host.a_down;
          k_right = host.right_down || host.d_down;
          k_up = host.up_down;
          k_down = host.down_down;
        }

        const bool pose_v = host.k1_down || (pad_gameplay && (pbtn & 0x4000u) != 0);
        const bool pose_fedora = host.k2_down || (pad_gameplay && (pbtn & 0x8000u) != 0);
        const bool pose_sky = host.k3_down || (pad_gameplay && (pbtn & 0x1000u) != 0);
        const bool pose_crouch = host.k4_down || (pad_gameplay && (pbtn & 0x2000u) != 0);
        const bool pose_lean_l = host.q_down || (pad_gameplay && (pbtn & 0x0100u) != 0);
        const bool pose_lean_r = host.e_down || (pad_gameplay && (pbtn & 0x0200u) != 0);
        pad_pose_held =
            pose_v || pose_fedora || pose_sky || pose_crouch || pose_lean_l || pose_lean_r;

        if (pose_v) {
          SetVec4(skel.SkeletonPositions[5], -0.34f, 0.54f, 2.39f);
          SetVec4(skel.SkeletonPositions[6], -0.44f, 0.72f, 2.29f);
          SetVec4(skel.SkeletonPositions[7], -0.48f, 0.82f, 2.25f);
          SetVec4(skel.SkeletonPositions[9], 0.34f, 0.54f, 2.39f);
          SetVec4(skel.SkeletonPositions[10], 0.44f, 0.72f, 2.29f);
          SetVec4(skel.SkeletonPositions[11], 0.48f, 0.82f, 2.25f);
        } else if (pose_fedora) {
          SetVec4(skel.SkeletonPositions[1], -0.05f, 0.08f, 2.55f);
          SetVec4(skel.SkeletonPositions[2], -0.08f, 0.41f, 2.53f);
          SetVec4(skel.SkeletonPositions[3], -0.08f, 0.64f, 2.50f);
          SetVec4(skel.SkeletonPositions[9], 0.24f, 0.56f, 2.37f);
          SetVec4(skel.SkeletonPositions[10], 0.08f, 0.68f, 2.40f);
          SetVec4(skel.SkeletonPositions[11], 0.02f, 0.70f, 2.43f);
          SetVec4(skel.SkeletonPositions[5], -0.40f, 0.32f, 2.47f);
          SetVec4(skel.SkeletonPositions[6], -0.56f, 0.24f, 2.41f);
          SetVec4(skel.SkeletonPositions[7], -0.64f, 0.20f, 2.37f);
        } else if (pose_sky) {
          SetVec4(skel.SkeletonPositions[9], 0.30f, 0.58f, 2.40f);
          SetVec4(skel.SkeletonPositions[10], 0.42f, 0.84f, 2.31f);
          SetVec4(skel.SkeletonPositions[11], 0.46f, 0.94f, 2.27f);
          SetVec4(skel.SkeletonPositions[5], -0.32f, 0.14f, 2.51f);
          SetVec4(skel.SkeletonPositions[6], -0.18f, -0.06f, 2.49f);
          SetVec4(skel.SkeletonPositions[7], -0.14f, -0.10f, 2.51f);
        } else if (pose_crouch) {
          SetVec4(skel.SkeletonPositions[0], 0.00f, -0.18f, 2.55f);
          SetVec4(skel.SkeletonPositions[13], -0.22f, -0.56f, 2.51f);
          SetVec4(skel.SkeletonPositions[14], -0.28f, -0.90f, 2.59f);
          SetVec4(skel.SkeletonPositions[15], -0.30f, -0.98f, 2.51f);
          SetVec4(skel.SkeletonPositions[17], 0.22f, -0.56f, 2.51f);
          SetVec4(skel.SkeletonPositions[18], 0.28f, -0.90f, 2.59f);
          SetVec4(skel.SkeletonPositions[19], 0.30f, -0.98f, 2.51f);
        } else if (pose_lean_l) {
          SetVec4(skel.SkeletonPositions[0], -0.12f, -0.10f, 2.55f);
          SetVec4(skel.SkeletonPositions[5], -0.36f, 0.46f, 2.37f);
          SetVec4(skel.SkeletonPositions[6], -0.44f, 0.56f, 2.27f);
          SetVec4(skel.SkeletonPositions[7], -0.48f, 0.62f, 2.23f);
        } else if (pose_lean_r) {
          SetVec4(skel.SkeletonPositions[0], 0.12f, -0.10f, 2.55f);
          SetVec4(skel.SkeletonPositions[9], 0.36f, 0.46f, 2.37f);
          SetVec4(skel.SkeletonPositions[10], 0.44f, 0.56f, 2.27f);
          SetVec4(skel.SkeletonPositions[11], 0.48f, 0.62f, 2.23f);
        }
        if (pad_gameplay && (plt > 110 || prt > 110)) {
          const float kick = (static_cast<float>(prt) - static_cast<float>(plt)) / 255.0f;
          SetVec4(skel.SkeletonPositions[0], kick * 0.10f, -0.12f, 2.55f);
          if (plt > 110) {
            SetVec4(skel.SkeletonPositions[13], -0.24f, -0.54f, 2.48f);
            SetVec4(skel.SkeletonPositions[14], -0.34f, -0.86f, 2.42f);
            SetVec4(skel.SkeletonPositions[15], -0.36f, -0.94f, 2.36f);
          }
          if (prt > 110) {
            SetVec4(skel.SkeletonPositions[17], 0.24f, -0.54f, 2.48f);
            SetVec4(skel.SkeletonPositions[18], 0.34f, -0.86f, 2.42f);
            SetVec4(skel.SkeletonPositions[19], 0.36f, -0.94f, 2.36f);
          }
        }
      }
    }
  } else {
    st.f2_was_down.store(false, std::memory_order_relaxed);
    st.y_was_down.store(false, std::memory_order_relaxed);
    st.back_was_down.store(false, std::memory_order_relaxed);
  }

  if (k_left || k_right || k_up || k_down) {
    key_dx = (k_right ? 1.0f : 0.0f) - (k_left ? 1.0f : 0.0f);
    if (k_left || k_right) {
      if (k_up && !k_down) {
        key_dy = 0.44f;
      } else if (k_down && !k_up) {
        key_dy = -0.44f;
      } else {
        key_dy = 0.0f;
      }
    } else {
      key_dx = (has_left && !has_right) ? -1.0f : 1.0f;
      key_dy = k_up ? 0.44f : -0.44f;
    }
  }

  const bool auto_guide_anim =
      st.auto_start_title.load(std::memory_order_relaxed) &&
      (elapsed_ms >= 43500 && elapsed_ms <= 45000);
  if (auto_guide_anim) {
    back_gesture = true;
  }
  const bool auto_guide_trigger =
      st.auto_start_title.load(std::memory_order_relaxed) && elapsed_ms >= 44000 &&
      !st.auto_guide_fired.exchange(true, std::memory_order_acq_rel);
  if (user_back_pressed || auto_guide_trigger) {
    const rex::i64 last_guide = st.last_guide_trigger_ms.load(std::memory_order_relaxed);
    if (auto_guide_trigger || (elapsed_ms - last_guide >= 2000)) {
      st.last_guide_trigger_ms.store(elapsed_ms, std::memory_order_relaxed);
      if (auto* rt = REX_RUNTIME()) {
        rt->GetNotificationBroadcaster().BroadcastNotification(0x0006001Au, 0u);
        REXLOG_INFO(
            "Virtual Kinect: triggered Guide/Pause gesture (XN_SYS_NUIPAUSE 0x0006001a)");
      }
    }
  }

  if (back_gesture) {

    SetVec4(skel.SkeletonPositions[5], -0.42f, 0.22f, 2.49f);
    SetVec4(skel.SkeletonPositions[6], -0.60f, 0.08f, 2.45f);
    SetVec4(skel.SkeletonPositions[7], -0.68f, 0.02f, 2.43f);
  }

  const float key_mag = std::hypot(key_dx, key_dy);
  if (waving) {
    const float phase = static_cast<float>(elapsed_ms) * 0.0138f;
    const float swing = std::sin(phase);
    SetVec4(skel.SkeletonPositions[9], 0.26f + 0.14f * swing, 0.38f, 2.31f);
    SetVec4(skel.SkeletonPositions[10], 0.22f + 0.35f * swing, 0.48f, 2.15f);
    SetVec4(skel.SkeletonPositions[11], 0.20f + 0.45f * swing, 0.52f, 2.07f);
  } else if (key_mag > 0.01f) {
    const float ux = key_dx / key_mag;
    const float uy = key_dy / key_mag;
    ExtendVirtualArm(skel, key_dx >= 0.0f, ux, uy, 0.66f);
  } else if (aim_mouse) {
    ExtendVirtualArm(skel, mouse_is_right, mouse_ux, mouse_uy, mouse_reach);
  } else if (host.focused && !freecam_active && !direct_nav && !has_menu_buttons &&
             !overlay_open && !applehead::shape360::IsOptionsCarouselActive() && !pad_pose_held &&
             (std::hypot(st.pad_lx.load(std::memory_order_relaxed),
                         st.pad_ly.load(std::memory_order_relaxed)) >
                  std::clamp(st.stick_deadzone.load(std::memory_order_relaxed), 0.05f, 0.65f) ||
              std::hypot(st.pad_rx.load(std::memory_order_relaxed),
                         st.pad_ry.load(std::memory_order_relaxed)) >
                  std::clamp(st.stick_deadzone.load(std::memory_order_relaxed), 0.05f, 0.65f))) {
    const float dz_cur =
        std::clamp(st.stick_deadzone.load(std::memory_order_relaxed), 0.05f, 0.65f);
    const float denom = std::max(1.0f - dz_cur, 0.1f);
    const float cur_lx = st.pad_lx.load(std::memory_order_relaxed);
    const float cur_ly = st.pad_ly.load(std::memory_order_relaxed);
    const float cur_rx = st.pad_rx.load(std::memory_order_relaxed);
    const float cur_ry = st.pad_ry.load(std::memory_order_relaxed);
    const float l_mag = std::hypot(cur_lx, cur_ly);
    const float r_mag = std::hypot(cur_rx, cur_ry);
    pad_arm_active = true;
    pad_right_arm_pref = (r_mag >= l_mag);
    if (l_mag > dz_cur) {
      const float reach = 0.56f + 0.16f * std::clamp((l_mag - dz_cur) / denom, 0.0f, 1.0f);
      const float lux = (cur_lx < 0.0f) ? (cur_lx / l_mag) : -0.25f;
      const float luy = cur_ly / l_mag;
      ExtendVirtualArm(skel, false, lux, luy, reach);
    }
    if (r_mag > dz_cur) {
      const float reach = 0.56f + 0.16f * std::clamp((r_mag - dz_cur) / denom, 0.0f, 1.0f);
      const float rux = (cur_rx > 0.0f) ? (cur_rx / r_mag) : 0.25f;
      const float ruy = cur_ry / r_mag;
      ExtendVirtualArm(skel, true, rux, ruy, reach);
    }
  } else if (!back_gesture && st.auto_start_title.load(std::memory_order_relaxed)) {
    if (elapsed_ms >= 46500 && elapsed_ms <= 63000) {
      if (elapsed_ms < 49500) {
        ExtendVirtualArm(skel,  false, -0.927f, 0.375f, 0.66f);
      } else if (elapsed_ms < 53500) {
        ExtendVirtualArm(skel,  false, -0.997f, 0.080f, 0.66f);
      } else if (elapsed_ms >= 54500 && elapsed_ms < 58000) {
        ExtendVirtualArm(skel,  true, 0.914f, 0.407f, 0.66f);
      } else if (elapsed_ms >= 58000) {
        ExtendVirtualArm(skel,  true, 0.997f, 0.080f, 0.66f);
      }
    } else if (elapsed_ms >= 76000 && elapsed_ms <= 83500) {
      if (elapsed_ms < 79500) {
        ExtendVirtualArm(skel,  true, 0.914f, 0.407f, 0.66f);
      } else {
        ExtendVirtualArm(skel,  true, 0.997f, 0.080f, 0.66f);
      }
    }
    if (elapsed_ms >= 90000 &&
        !st.auto_settings_fired.exchange(true, std::memory_order_acq_rel)) {
      OpenSettingsMenu();
    }
  }

  for (int j = 0; j < 20; ++j) {
    skel.eSkeletonPositionTrackingState[j] = 2u;
  }
  skel.dwQualityFlags = 0u;

  VirtualHudState hud{};
  hud.active_virtual = !overlay_open;
  hud.has_menu_buttons = has_menu_buttons;
  hud.on_main_menu = IsMainMenuSnapshot(menu);
  hud.aiming = aim_mouse || (key_mag > 0.01f) || pad_arm_active;
  hud.hovered = menu.any_hovered;
  hud.is_right_arm =
      pad_arm_active ? pad_right_arm_pref : ((key_mag > 0.01f) ? (key_dx >= 0.0f) : mouse_is_right);
  hud.confirm_glove_ready = confirm_glove_ready;
  hud.cursor_nx = cursor_nx;
  hud.cursor_ny = cursor_ny;
  hud.active_left_count = static_cast<int>(menu.left_buttons.size());
  hud.active_right_count = static_cast<int>(menu.right_buttons.size());
  {
    std::lock_guard<std::mutex> hud_lock(st.hud_mutex);
    st.hud_state = hud;
  }
}

rex::u8* GuestBase() {
  auto* rt = REX_RUNTIME();
  return rt ? rt->GetMembase().GetBase() : nullptr;
}

template <typename T>
T* GuestAt(rex::u8* base, rex::u32 guest_addr) {
  return rex::memory::GuestPtr<T*>(base, guest_addr);
}

void GuestWriteU32(rex::u8* base, rex::u32 guest_addr, rex::u32 value) {
  *GuestAt<rex::be_u32>(base, guest_addr) = value;
}

rex::u32 GuestReadU32(rex::u8* base, rex::u32 guest_addr) {
  return static_cast<rex::u32>(*GuestAt<const rex::be_u32>(base, guest_addr));
}

inline uint8_t ClampU8(int v) {
  return static_cast<uint8_t>(std::clamp(v, 0, 255));
}

void ConvertColorFrameToGuest(const ImageStreamState& stream, const uint8_t* src,
                              uint32_t src_pitch, uint8_t* dst) {
  const uint32_t dst_pitch = stream.fetch_pitch_bytes ? stream.fetch_pitch_bytes : stream.pitch;
  const uint32_t bpp = (stream.width > 0) ? (stream.pitch / stream.width) : 4u;

  if (bpp == 2u) {

    const bool is_uyvy = (stream.fetch_format == 0x2Au);
    for (uint32_t y = 0; y < stream.height; ++y) {
      const uint8_t* srow = src + y * src_pitch;
      uint8_t* drow = dst + y * dst_pitch;
      for (uint32_t x = 0; x + 1 < stream.width; x += 2) {
        const uint8_t b0 = srow[x * 4 + 0];
        const uint8_t g0 = srow[x * 4 + 1];
        const uint8_t r0 = srow[x * 4 + 2];
        const uint8_t b1 = srow[(x + 1) * 4 + 0];
        const uint8_t g1 = srow[(x + 1) * 4 + 1];
        const uint8_t r1 = srow[(x + 1) * 4 + 2];

        const uint8_t y0 = ClampU8(((66 * r0 + 129 * g0 + 25 * b0 + 128) >> 8) + 16);
        const uint8_t y1 = ClampU8(((66 * r1 + 129 * g1 + 25 * b1 + 128) >> 8) + 16);
        const int rm = (r0 + r1) >> 1;
        const int gm = (g0 + g1) >> 1;
        const int bm = (b0 + b1) >> 1;
        const uint8_t u = ClampU8(((-38 * rm - 74 * gm + 112 * bm + 128) >> 8) + 128);
        const uint8_t v = ClampU8(((112 * rm - 94 * gm - 18 * bm + 128) >> 8) + 128);

        uint8_t c0, c1, c2, c3;
        if (is_uyvy) {
          c0 = u; c1 = y0; c2 = v; c3 = y1;
        } else {
          c0 = y0; c1 = u; c2 = y1; c3 = v;
        }
        uint8_t* out = drow + x * 2;
        if (stream.fetch_endian == 2u) {
          out[0] = c3; out[1] = c2; out[2] = c1; out[3] = c0;
        } else if (stream.fetch_endian == 1u) {
          out[0] = c1; out[1] = c0; out[2] = c3; out[3] = c2;
        } else {
          out[0] = c0; out[1] = c1; out[2] = c2; out[3] = c3;
        }
      }
    }
    return;
  }

  for (uint32_t y = 0; y < stream.height; ++y) {
    const uint8_t* srow = src + y * src_pitch;
    uint32_t* drow = reinterpret_cast<uint32_t*>(dst + y * dst_pitch);
    for (uint32_t x = 0; x < stream.width; ++x) {
      const uint8_t* p = srow + x * 4;
      const uint32_t argb = 0xFF000000u | (static_cast<uint32_t>(p[2]) << 16) |
                            (static_cast<uint32_t>(p[1]) << 8) | p[0];
      drow[x] = (stream.fetch_endian == 0u) ? argb : __builtin_bswap32(argb);
    }
  }
}

void ConvertDepthFrameToGuest(const ImageStreamState& stream, const uint16_t* src,
                              uint32_t src_pitch_px, uint8_t* dst, rex::u32& out_player_pixels) {
  const uint32_t dst_pitch = stream.fetch_pitch_bytes ? stream.fetch_pitch_bytes : stream.pitch;
  rex::u32 player_pixels = 0;
  for (uint32_t y = 0; y < stream.height; ++y) {
    uint16_t* drow = reinterpret_cast<uint16_t*>(dst + y * dst_pitch);
    for (uint32_t x = 0; x < stream.width; ++x) {
      const uint16_t packed = src[y * src_pitch_px + x];
      if ((packed & 7u) != 0 && (packed >> 3) != 0) {
        ++player_pixels;
      }

      drow[x] = (stream.fetch_endian == 0u) ? packed : static_cast<uint16_t>(__builtin_bswap16(packed));
    }
  }
  out_player_pixels = player_pixels;
}

void FillSyntheticTestSilhouette(const ImageStreamState& stream, uint8_t* dst,
                                 rex::u32& out_player_pixels) {
  const uint32_t dst_pitch = stream.fetch_pitch_bytes ? stream.fetch_pitch_bytes : stream.pitch;
  const uint32_t w = stream.width;
  const uint32_t h = stream.height;
  auto in_silhouette = [w, h](uint32_t x, uint32_t y) -> bool {
    const float nx = (static_cast<float>(x) / static_cast<float>(w)) * 2.0f - 1.0f;
    const float ny = (static_cast<float>(y) / static_cast<float>(h)) * 2.0f - 1.0f;

    const float hx = nx / 0.11f;
    const float hy = (ny + 0.52f) / 0.16f;
    if (hx * hx + hy * hy <= 1.0f) return true;

    if (std::fabs(nx) <= 0.19f && ny >= -0.35f && ny <= 0.25f) return true;

    if (ny >= -0.30f && ny <= 0.12f) {
      const float arm_x = 0.18f + (ny + 0.30f) * 0.55f;
      if (std::fabs(std::fabs(nx) - arm_x) <= 0.06f) return true;
    }

    if (ny > 0.25f && ny <= 0.92f) {
      if (std::fabs(nx + 0.09f) <= 0.075f || std::fabs(nx - 0.09f) <= 0.075f) return true;
    }
    return false;
  };

  if (stream.guest_type == 4u) {
    rex::u32 px = 0;
    const uint16_t player_depth = static_cast<uint16_t>((2400u << 3) | 1u);
    const uint16_t bg_depth = static_cast<uint16_t>(4000u << 3);
    for (uint32_t y = 0; y < h; ++y) {
      uint16_t* drow = reinterpret_cast<uint16_t*>(dst + y * dst_pitch);
      for (uint32_t x = 0; x < w; ++x) {
        const bool hit = in_silhouette(x, y);
        if (hit) ++px;
        const uint16_t val = hit ? player_depth : bg_depth;
        drow[x] = (stream.fetch_endian == 0u) ? val : static_cast<uint16_t>(__builtin_bswap16(val));
      }
    }
    out_player_pixels = px;
  } else {

    std::vector<uint8_t> tmp(static_cast<size_t>(w) * h * 4u, 0u);
    for (uint32_t y = 0; y < h; ++y) {
      uint8_t* srow = tmp.data() + static_cast<size_t>(y) * w * 4u;
      for (uint32_t x = 0; x < w; ++x) {
        const bool hit = in_silhouette(x, y);
        srow[x * 4 + 0] = hit ? 245u : 22u;
        srow[x * 4 + 1] = hit ? 230u : 18u;
        srow[x * 4 + 2] = hit ? 175u : 14u;
        srow[x * 4 + 3] = 255u;
      }
    }
    ConvertColorFrameToGuest(stream, tmp.data(), w * 4u, dst);
    out_player_pixels = 0;
  }
}

void ArmImageStreamLocked(ImageStreamState& stream) {
#ifdef _WIN32
  BridgeState& st = State();
  if (stream.host_handle != nullptr) {
    return;
  }
  if (st.mode != NuiMode::kRealKinectV1 || !st.fn_image_open || !st.fn_image_get_next) {
    return;
  }
  const int32_t host_type = (stream.guest_type == 1u) ? 1 : 0;
  const int32_t host_res = (stream.guest_type == 1u) ? 2 : 1;
  HANDLE host_stream = nullptr;
  const HRESULT hr = st.fn_image_open(host_type, host_res, 0, 2, nullptr, &host_stream);
  if (FAILED(hr) || host_stream == nullptr) {
    REXLOG_WARN("Host NuiImageStreamOpen(type={}, res={}) failed ({:#x}); stream stays NO_DATA",
                host_type, host_res, static_cast<rex::u32>(hr));
    return;
  }
  stream.host_handle = host_stream;
  REXLOG_INFO("Image stream {} armed on Kinect10.dll (host=open, {}x{}, {} native D3D9 slots)",
              stream.guest_type, stream.width, stream.height, stream.slots.size());
#else
  (void)stream;
#endif
}

ActiveSensorKind ResolveActiveSensorKind(const BridgeState& st) {
  if (st.force_virtual_kinect.load(std::memory_order_relaxed)) {
    return ActiveSensorKind::kVirtual;
  }
  switch (st.mode) {
    case NuiMode::kRealKinectV1:
      return ActiveSensorKind::kKinectV1;
    case NuiMode::kRealKinectV2:
      return ActiveSensorKind::kKinectV2;
    case NuiMode::kWebcam:
      switch (webcam::ActiveBackendKind()) {
        case webcam::WebcamBackendKind::kLegacySensorBridge:
          return ActiveSensorKind::kWebcamLegacyBridge;
        case webcam::WebcamBackendKind::kNativeOnnxMoveNet:
          return ActiveSensorKind::kWebcamAi;
        case webcam::WebcamBackendKind::kNativeMotionFallback:
          return ActiveSensorKind::kWebcamBasic;
        default:
          return ActiveSensorKind::kVirtual;
      }
    default:
      return ActiveSensorKind::kVirtual;
  }
}

void DeactivateNonSelectedBackendsLocked(BridgeState& st, NuiMode keep) {
#ifdef _WIN32
  if (keep != NuiMode::kRealKinectV1 && st.mode == NuiMode::kRealKinectV1) {
    if (st.fn_shutdown) {
      st.fn_shutdown();
    }
    st.sensor_initialized = false;
    for (auto& entry : st.image_streams) {
      entry.second.host_handle = nullptr;
    }
  }
#endif
  if (keep != NuiMode::kRealKinectV2 && v2::IsActive()) {
    v2::Shutdown();
  }
  if (keep != NuiMode::kWebcam && webcam::IsRunning()) {
    webcam::Stop();
  }
}

bool TryActivateDesiredModeLocked(BridgeState& st, rex::u32 guest_flags, bool enable_skeleton) {
  const auto pref =
      static_cast<SensorModePreference>(st.mode_pref.load(std::memory_order_acquire));
  if (pref == SensorModePreference::kVirtual ||
      st.force_virtual_kinect.load(std::memory_order_relaxed)) {
    DeactivateNonSelectedBackendsLocked(st, NuiMode::kVirtualFallback);
    st.mode = NuiMode::kVirtualFallback;
    st.using_virtual.store(true, std::memory_order_release);
    return false;
  }
  if (pref == SensorModePreference::kKinectV2) {
    DeactivateNonSelectedBackendsLocked(st, NuiMode::kRealKinectV2);
    if (v2::IsActive() || v2::Initialize()) {
      st.mode = NuiMode::kRealKinectV2;
      st.using_virtual.store(false, std::memory_order_release);
      return true;
    }
    return false;
  }
  if (pref == SensorModePreference::kWebcam) {
    DeactivateNonSelectedBackendsLocked(st, NuiMode::kWebcam);
    webcam::Start();
    st.mode = NuiMode::kWebcam;
    st.using_virtual.store(false, std::memory_order_release);
    return true;
  }
  DeactivateNonSelectedBackendsLocked(st, NuiMode::kRealKinectV1);
#ifdef _WIN32
  if (TryActivateRealKinectLocked(st, guest_flags, enable_skeleton)) {
    return true;
  }
#else
  (void)guest_flags;
  (void)enable_skeleton;
#endif
  return false;
}

bool PublishRealOrWebcamSkeletonLocked(BridgeState& st, const WinNuiSkeletonFrame& win_frame,
                                       XboxNuiSkeletonFrame& out_frame, int detected, int tracked,
                                       ActiveSensorKind kind, rex::i64 elapsed_ms,
                                       std::chrono::steady_clock::time_point now) {
  st.real_detected_count.store(detected, std::memory_order_release);
  st.real_tracked_count.store(tracked, std::memory_order_release);
  if (detected > 0 && !st.logged_real_detected) {
    st.logged_real_detected = true;
    REXLOG_INFO("Sensor ({}) sees a player: detected={}, tracked={}", static_cast<int>(kind),
                detected, tracked);
  }
  if (tracked > 0 && !st.logged_real_tracked) {
    st.logged_real_tracked = true;
    REXLOG_INFO("Sensor ({}) tracking player skeleton(s): tracked={}, detected={}",
                static_cast<int>(kind), tracked, detected);
  }
  ConvertWinFrameToXbox(win_frame, out_frame, elapsed_ms, ++st.frame_number);
  UpdatePreviewFromSkeleton(st, out_frame.SkeletonData[0], true, detected, tracked);
  const ActiveMenuSnapshot menu = QueryActiveButtons(st, now);
  const bool on_main_menu = IsMainMenuSnapshot(menu);
  const bool overlay_open = IsOverlayOpen(st);
  bool opciones_hover = false;
  float opciones_progress = 0.0f;
  const bool trigger_opciones = EvaluateKinectOpcionesHover(
      st, menu, out_frame.SkeletonData[0], on_main_menu, overlay_open, elapsed_ms, now,
      opciones_hover, opciones_progress);
  applehead::shape360::SetNativeOpcionesInteraction(opciones_hover, opciones_progress);
  {
    std::lock_guard<std::mutex> hud_lock(st.hud_mutex);
    st.hud_state = {};
    st.hud_state.active_virtual = false;
    st.hud_state.real_kinect_connected = (kind != ActiveSensorKind::kVirtual);
    st.hud_state.active_kind = kind;
    st.hud_state.real_detected_count = detected;
    st.hud_state.real_tracked_count = tracked;
    st.hud_state.has_menu_buttons =
        !menu.left_buttons.empty() || !menu.right_buttons.empty();
    st.hud_state.on_main_menu = on_main_menu;
    st.hud_state.opciones_hover = opciones_hover;
    st.hud_state.opciones_progress = opciones_progress;
    st.hud_state.active_left_count = static_cast<int>(menu.left_buttons.size());
    st.hud_state.active_right_count = static_cast<int>(menu.right_buttons.size());
  }
  return trigger_opciones;
}

}

rex::u32 Initialize(rex::u32 flags) {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);

  st.init_time = std::chrono::steady_clock::now();
  st.last_virtual_frame = st.init_time - std::chrono::milliseconds(50);
  st.frame_number = 0;
  st.skeleton_flags = 0x2u;
  st.tracked_ids = {0u, 0u};
  st.image_streams.clear();
  st.has_real_depth_frame.store(false, std::memory_order_release);
  st.current_depth_pixels.store(0u, std::memory_order_release);
  st.current_depth_width.store(0u, std::memory_order_release);
  st.current_depth_stride_px.store(0u, std::memory_order_release);
  st.opciones_dwell_start = {};
  st.last_opciones_trigger_ms = -5000;
  st.last_hotplug_check_ms = 0;
  st.consecutive_real_errors = 0;
  st.logged_real_tracked = false;
  st.auto_skip_fired.store(false, std::memory_order_relaxed);
  st.auto_start_fired.store(false, std::memory_order_relaxed);
  st.auto_guide_fired.store(false, std::memory_order_relaxed);
  st.auto_settings_fired.store(false, std::memory_order_relaxed);
  st.f2_was_down.store(false, std::memory_order_relaxed);
  st.y_was_down.store(false, std::memory_order_relaxed);
  st.back_was_down.store(false, std::memory_order_relaxed);
  st.hud_pointer_captured.store(false, std::memory_order_relaxed);
  st.manual_wave_consume.store(false, std::memory_order_relaxed);
  st.manual_wave_anim.store(false, std::memory_order_relaxed);
  st.manual_wave_end_ms.store(-5000, std::memory_order_relaxed);
  st.last_wave_trigger_ms.store(-5000, std::memory_order_relaxed);
  st.last_guide_trigger_ms.store(-5000, std::memory_order_relaxed);
  st.last_overlay_open_ms.store(-5000, std::memory_order_relaxed);
  st.init_epoch_ms.store(
      std::chrono::duration_cast<std::chrono::milliseconds>(st.init_time.time_since_epoch())
          .count(),
      std::memory_order_release);

  {
    std::lock_guard<std::mutex> menu_lock(st.menu_mutex);
    st.menu_buttons = {};
  }
  st.last_menu_log_ms.store(-5000, std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> hud_lock(st.hud_mutex);
    st.hud_state = {};
  }

  if (TryActivateDesiredModeLocked(st, flags, false)) {
    if (st.mode == NuiMode::kWebcam) {
      REXLOG_INFO("Kinect NUI bridge initialized in Webcam mode (guestFlags={:#x})", flags);
    }
    return 0u;
  }

  st.mode = NuiMode::kVirtualFallback;
  st.using_virtual.store(true, std::memory_order_release);
  REXLOG_INFO("Running Virtual Kinect fallback (pref={}, guestFlags={:#x})",
              static_cast<int>(st.mode_pref.load(std::memory_order_relaxed)), flags);
  return 0u;
}

void StopTicker() {
  auto& st = State();
  st.frame_end_event_handle.store(0u, std::memory_order_release);
  std::thread thread_to_join;
  {
    std::lock_guard<std::mutex> lock(st.ticker_mutex);
    st.ticker_running.store(false, std::memory_order_release);
    thread_to_join = std::move(st.ticker_thread);
  }
  st.ticker_cv.notify_all();
  if (thread_to_join.joinable()) {
    thread_to_join.join();
  }
}

void Shutdown() {
  StopTicker();
  auto& st = State();
  {
    std::lock_guard<std::mutex> ui_lock(st.ui_cb_mutex);
    st.open_settings_cb = {};
    st.open_kinect_tuner_cb = {};
    st.is_overlay_open_cb = {};
  }
  std::lock_guard<std::mutex> lock(st.mutex);

#ifdef _WIN32
  if (st.mode == NuiMode::kRealKinectV1 && st.fn_shutdown) {
    st.fn_shutdown();
  }
  st.sensor_initialized = false;
#endif
  v2::Shutdown();
  webcam::Stop();
  st.skeleton_enabled = false;
  st.mode = NuiMode::kUninitialized;
  st.using_virtual.store(true, std::memory_order_release);
  st.has_real_depth_frame.store(false, std::memory_order_release);
  st.hud_pointer_captured.store(false, std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> hud_lock(st.hud_mutex);
    st.hud_state = {};
  }
  REXLOG_INFO("Kinect NUI bridge shut down");
}

rex::u32 SetFrameEndEvent(rex::u32 event_handle, [[maybe_unused]] rex::u32 flags) {
  auto& st = State();
  bool valid = false;
  if (event_handle != 0u) {
    if (auto* rt = REX_RUNTIME()) {
      if (auto ev = rt->GetObjectTable().Get<rex::kernel::EventObject>(event_handle)) {
        valid = true;
        ev->Set();
      }
    }
  }
  st.frame_end_event_handle.store(event_handle, std::memory_order_release);
  if (event_handle != 0u) {
    StartTickerIfNeeded(st);
  } else {
    StopTicker();
  }

  static std::atomic_flag logged;
  if (!logged.test_and_set()) {
    REXLOG_INFO("NuiSetFrameEndEvent registered (handle={:#x}, valid={})", event_handle, valid);
  }
  return 0u;
}

rex::u32 OpenImageStream(rex::u32 image_type, rex::u32 resolution, rex::u32 flags,
                         rex::u32 frame_limit, rex::be_u32* out_handle) {
  NativeImageStreamDesc desc{};
  desc.image_type = image_type;
  desc.resolution = resolution;
  desc.flags = flags;
  desc.frame_count = frame_limit + 2u;
  return OpenNativeImageStream(desc, out_handle);
}

rex::u32 OpenNativeImageStream(const NativeImageStreamDesc& desc, rex::be_u32* out_handle) {
  static std::atomic<rex::u32> next_stream_id{0x4B494E01u};
  rex::u32 handle = 0x4B494E00u;
  if (desc.image_type == 1u) {
    handle = 0x4B494E01u;
  } else if (desc.image_type == 4u) {
    handle = 0x4B494E02u;
  } else {
    handle = next_stream_id.fetch_add(1u);
  }
  if (out_handle) {
    *out_handle = handle;
  }

  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);
  ImageStreamState stream;
  stream.guest_handle = handle;
  stream.guest_type = desc.image_type;
  stream.guest_res = desc.resolution;
  stream.width = desc.width ? desc.width : ((desc.image_type == 1u) ? 640u : 320u);
  stream.height = desc.height ? desc.height : ((desc.image_type == 1u) ? 480u : 240u);
  stream.bytes_per_frame =
      desc.bytes_per_frame ? desc.bytes_per_frame
                           : (stream.width * stream.height * ((desc.image_type == 1u) ? 4u : 2u));
  stream.pitch = (stream.height > 0) ? (stream.bytes_per_frame / stream.height) : 0u;
  stream.d3dfmt = desc.d3dfmt_single;

  rex::u8* base = GuestBase();
  if (base && desc.ring_base != 0u && desc.frame_count > 0u) {
    stream.slots.reserve(desc.frame_count);
    for (rex::u32 i = 0; i < desc.frame_count; ++i) {
      const rex::u32 entry = desc.ring_base + i * 120u;
      const rex::u32 frame = entry + 8u;
      const rex::u32 tex = entry + 48u;
      const rex::u32 pixels = GuestReadU32(base, entry + 100u);
      const rex::u32 dw0 = GuestReadU32(base, tex + 28u);
      const rex::u32 dw1 = GuestReadU32(base, tex + 32u);
      const rex::u32 dw2 = GuestReadU32(base, tex + 36u);
      const rex::u32 dw3 = GuestReadU32(base, tex + 40u);
      const rex::u32 dw4 = GuestReadU32(base, tex + 44u);
      const rex::u32 dw5 = GuestReadU32(base, tex + 48u);
      if (i == 0) {

        stream.fetch_format = dw1 & 0x3Fu;
        stream.fetch_endian = (dw1 >> 6) & 0x3u;
        const rex::u32 pitch_blocks32 = (dw0 >> 22) & 0x1FFu;
        const rex::u32 bpp = (stream.height > 0 && stream.width > 0)
                                 ? (stream.bytes_per_frame / (stream.width * stream.height))
                                 : ((desc.image_type == 1u) ? 4u : 2u);
        stream.fetch_pitch_bytes = pitch_blocks32 ? (pitch_blocks32 * 32u * bpp) : stream.pitch;
        REXLOG_INFO(
            "Native NUI D3D9 stream type={} res={} kind={}: {}x{} bpf={} fmt={:#x} "
            "(fetch_fmt={:#x}, endian={}, pitch={}/{}, slots={}, pix0={:#x}) "
            "fetch=[{:#x},{:#x},{:#x},{:#x},{:#x},{:#x}]",
            desc.image_type, desc.resolution, desc.stream_kind, stream.width, stream.height,
            stream.bytes_per_frame, desc.d3dfmt_single, stream.fetch_format, stream.fetch_endian,
            stream.pitch, stream.fetch_pitch_bytes, desc.frame_count, pixels, dw0, dw1, dw2, dw3,
            dw4, dw5);
      }
      stream.slots.push_back({entry, frame, tex, pixels, dw0});
    }
  } else {
    REXLOG_WARN(
        "OpenNativeImageStream(type={}, res={}): missing native ring (ring={:#x}, count={})",
        desc.image_type, desc.resolution, desc.ring_base, desc.frame_count);
  }

  st.image_streams[handle] = std::move(stream);
  ArmImageStreamLocked(st.image_streams[handle]);
  return 0u;
}

rex::u32 GetNextImageFrame(rex::u32 guest_handle, rex::u32  , rex::be_u32* out_frame_slot) {
  if (!out_frame_slot) {
    return 0x80070057u;
  }
  *out_frame_slot = 0u;

  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);
  auto it = st.image_streams.find(guest_handle);
  if (it == st.image_streams.end()) {
    return kNuiErrFrameNoData;
  }
  ImageStreamState& stream = it->second;
  if (stream.slots.empty()) {
    return kNuiErrFrameNoData;
  }

  rex::u8* base = GuestBase();
  if (!base) {
    return kNuiErrFrameNoData;
  }

  const auto now = std::chrono::steady_clock::now();
  const auto elapsed_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(now - st.init_time).count();

  const bool synthetic_test = st.test_camera_silhouette.load(std::memory_order_relaxed);
  const bool force_virt = st.force_virtual_kinect.load(std::memory_order_relaxed);
  const bool use_v1_stream = !force_virt && st.mode == NuiMode::kRealKinectV1 &&
                             stream.host_handle != nullptr && st.fn_image_get_next != nullptr;
  const bool use_v2_stream = !force_virt && st.mode == NuiMode::kRealKinectV2 && v2::IsActive();
  const bool use_webcam_stream =
      !force_virt && st.mode == NuiMode::kWebcam &&
      webcam::ActiveBackendKind() != webcam::WebcamBackendKind::kNone;

  if (!use_v1_stream && !use_v2_stream && !use_webcam_stream && !synthetic_test) {
    return kNuiErrFrameNoData;
  }

  const ImageStreamSlot& slot = stream.slots[stream.next_slot % stream.slots.size()];
  if (slot.pixels_addr == 0u || slot.frame_addr == 0u || slot.texture_addr == 0u) {
    return kNuiErrFrameNoData;
  }
  uint8_t* dst = rex::memory::GuestPtr<uint8_t*>(base, slot.pixels_addr);
  rex::u32 player_pixels = 0;

  if (use_v1_stream) {
#ifdef _WIN32
    const WinNuiImageFrame* host_frame = nullptr;
    const HRESULT hr = st.fn_image_get_next(stream.host_handle, 0, &host_frame);
    if (FAILED(hr) || host_frame == nullptr || host_frame->p_frame_texture == nullptr) {
      return kNuiErrFrameNoData;
    }

    WinNuiLockedRect locked{};
    WinFrameTexture* texture = host_frame->p_frame_texture;
    const HRESULT hr_lock = texture->vtbl->lock_rect(texture, 0, &locked, nullptr, 0);
    if (FAILED(hr_lock) || locked.p_bits == nullptr) {
      if (st.fn_image_release) {
        st.fn_image_release(stream.host_handle, host_frame);
      }
      return kNuiErrFrameNoData;
    }

    if (stream.guest_type == 4u) {
      const uint16_t* src = reinterpret_cast<const uint16_t*>(locked.p_bits);
      const uint32_t src_pitch_px = static_cast<uint32_t>(locked.pitch) / 2u;
      ConvertDepthFrameToGuest(stream, src, src_pitch_px, dst, player_pixels);
      UpdatePreviewFromDepth(st, src, src_pitch_px, stream.width, stream.height, player_pixels);
    } else {
      ConvertColorFrameToGuest(stream, locked.p_bits, static_cast<uint32_t>(locked.pitch), dst);
      UpdatePreviewFromColor(st, locked.p_bits, static_cast<uint32_t>(locked.pitch), stream.width,
                             stream.height);
    }

    (void)texture->vtbl->unlock_rect(texture, 0);
    if (st.fn_image_release) {
      st.fn_image_release(stream.host_handle, host_frame);
    }
#endif
  } else if (use_v2_stream) {
    if (stream.guest_type == 4u) {
      if (!v2::PollDepthAndPlayer320x240(st.scratch_depth_packed)) {
        return kNuiErrFrameNoData;
      }
      ConvertDepthFrameToGuest(stream, st.scratch_depth_packed.data(), 320u, dst, player_pixels);
      UpdatePreviewFromDepth(st, st.scratch_depth_packed.data(), 320u, 320u, 240u, player_pixels);
    } else {
      if (!v2::PollColorFrame640x480Bgra(st.scratch_color_bgra)) {
        return kNuiErrFrameNoData;
      }
      ConvertColorFrameToGuest(stream, st.scratch_color_bgra.data(), 640u * 4u, dst);
      UpdatePreviewFromColor(st, st.scratch_color_bgra.data(), 640u * 4u, 640u, 480u);
    }
  } else if (use_webcam_stream) {
    if (elapsed_ms - stream.last_synthetic_ms < 30) {
      return kNuiErrFrameNoData;
    }
    if (stream.guest_type == 4u) {
      if (!webcam::CopyLatestDepth320x240Packed(st.scratch_depth_packed)) {
        return kNuiErrFrameNoData;
      }
      stream.last_synthetic_ms = elapsed_ms;
      ConvertDepthFrameToGuest(stream, st.scratch_depth_packed.data(), 320u, dst, player_pixels);
      UpdatePreviewFromDepth(st, st.scratch_depth_packed.data(), 320u, 320u, 240u, player_pixels);
    } else {
      if (!webcam::CopyLatestColor640x480Bgra(st.scratch_color_bgra)) {
        return kNuiErrFrameNoData;
      }
      stream.last_synthetic_ms = elapsed_ms;
      ConvertColorFrameToGuest(stream, st.scratch_color_bgra.data(), 640u * 4u, dst);
      UpdatePreviewFromColor(st, st.scratch_color_bgra.data(), 640u * 4u, 640u, 480u);
    }
  } else {
    if (elapsed_ms - stream.last_synthetic_ms < 33) {
      return kNuiErrFrameNoData;
    }
    stream.last_synthetic_ms = elapsed_ms;
    FillSyntheticTestSilhouette(stream, dst, player_pixels);
  }

  ++stream.frame_number;
  stream.next_slot = (stream.next_slot + 1u) % stream.slots.size();
  stream.last_player_pixels = player_pixels;
  if (stream.guest_type == 4u) {
    const rex::u32 stride_px =
        (stream.fetch_pitch_bytes >= stream.width * 2u) ? (stream.fetch_pitch_bytes / 2u)
                                                        : stream.width;
    st.current_depth_pixels.store(slot.pixels_addr, std::memory_order_release);
    st.current_depth_width.store(stream.width, std::memory_order_release);
    st.current_depth_stride_px.store(stride_px, std::memory_order_release);
    st.has_real_depth_frame.store(true, std::memory_order_release);
  }

  GuestWriteU32(base, slot.texture_addr + 28u, slot.orig_fetch_dw0);
  *GuestAt<rex::be_i64>(base, slot.frame_addr + 0u) = static_cast<rex::i64>(elapsed_ms);
  GuestWriteU32(base, slot.frame_addr + 8u, stream.frame_number);
  GuestWriteU32(base, slot.frame_addr + 12u, stream.guest_type);
  GuestWriteU32(base, slot.frame_addr + 16u, stream.guest_res);
  GuestWriteU32(base, slot.frame_addr + 20u, slot.texture_addr);
  GuestWriteU32(base, slot.frame_addr + 24u, 0u);

  GuestWriteU32(base, slot.entry_addr + 108u, 1u);

  *out_frame_slot = slot.frame_addr;

  if (!stream.logged_first) {
    stream.logged_first = true;
    REXLOG_INFO(
        "First native D3D9 image frame delivered (type={}, {}x{}, frame={}, tex={:#x}, pix={:#x}{})",
        stream.guest_type, stream.width, stream.height, stream.frame_number, slot.texture_addr,
        slot.pixels_addr, synthetic_test && !use_v1_stream && !use_v2_stream && !use_webcam_stream
                              ? " [synthetic-test]"
                              : "");
  }
  if (stream.guest_type == 4u && player_pixels > 0 &&
      elapsed_ms - stream.last_player_log_ms >= 5000) {
    stream.last_player_log_ms = elapsed_ms;
    REXLOG_INFO("Depth stream sees player pixels: {} (frame {})", player_pixels,
                stream.frame_number);
  }
  return 0u;
}

rex::u32 ReleaseImageFrame(rex::u32  , rex::u32 guest_frame) {
  if (guest_frame >= 8u) {
    if (rex::u8* base = GuestBase()) {
      GuestWriteU32(base, guest_frame - 8u + 108u, 0u);
    }
  }
  return 0u;
}

rex::u32 CurrentDepthPixelsGuestAddr() {
  return State().current_depth_pixels.load(std::memory_order_acquire);
}

rex::u32 CurrentDepthWidth() {
  return State().current_depth_width.load(std::memory_order_acquire);
}

rex::u32 CurrentDepthStridePixels() {
  const rex::u32 stride = State().current_depth_stride_px.load(std::memory_order_acquire);
  return stride ? stride : CurrentDepthWidth();
}

bool HasRealDepthFrame() {
  return State().has_real_depth_frame.load(std::memory_order_acquire);
}

int ProbePhysicalKinectCount() {
#ifdef _WIN32
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);
  EnsureKinectDllLoaded(st);
  if (!st.fn_get_sensor_count) {
    return 0;
  }
  int count = 0;
  if (SUCCEEDED(st.fn_get_sensor_count(&count)) && count > 0) {
    st.last_physical_count.store(count, std::memory_order_relaxed);
    return count;
  }
  st.last_physical_count.store(0, std::memory_order_relaxed);
#endif
  return 0;
}

int ProbePhysicalKinectV2Count() {
  const int c = v2::ProbeSensorCount();
  State().last_v2_count.store(c, std::memory_order_relaxed);
  return c;
}

int ProbeWebcamCount() {
  const int c = static_cast<int>(webcam::ListCameras().size());
  State().last_webcam_count.store(c, std::memory_order_relaxed);
  return c;
}

void SetSensorModePreference(SensorModePreference pref) {
  auto& st = State();
  st.mode_pref.store(static_cast<rex::u8>(pref), std::memory_order_release);
  st.force_virtual_kinect.store(pref == SensorModePreference::kVirtual, std::memory_order_release);
}

SensorModePreference GetSensorModePreference() {
  return static_cast<SensorModePreference>(State().mode_pref.load(std::memory_order_acquire));
}

ActiveSensorKind GetActiveSensorKind() {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);
  return ResolveActiveSensorKind(st);
}

void UpdateHostInputSnapshot(const HostInputSnapshot& snap) {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.host_in_mtx);
  st.host_in = snap;
}

rex::u32 EnableSkeletonTracking(rex::u32 flags) {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);
  st.skeleton_flags = flags;

#ifdef _WIN32
  if (st.mode == NuiMode::kRealKinectV1 && st.fn_skeleton_enable) {

    const DWORD win_flags = static_cast<DWORD>(flags & ~0x2u);
    const HRESULT hr = st.fn_skeleton_enable(nullptr, win_flags);
    if (FAILED(hr)) {
      REXLOG_WARN("Real NuiSkeletonTrackingEnable({:#x}) failed ({:#x}); keeping Virtual fallback",
                  win_flags, static_cast<rex::u32>(hr));
      st.mode = NuiMode::kVirtualFallback;
      st.using_virtual.store(true, std::memory_order_release);
    }
  }
#endif
  st.skeleton_enabled = true;
  REXLOG_INFO("NuiSkeletonTrackingEnable(guestFlags={:#x}, winAutoTrack=true) ready", flags);
  return 0u;
}

rex::u32 SetTrackedSkeletons(const rex::be_u32* tracking_ids) {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);

  rex::u32 id0 = 0u;
  rex::u32 id1 = 0u;
  if (tracking_ids != nullptr) {
    id0 = tracking_ids[0];
    id1 = tracking_ids[1];
  }
  st.tracked_ids = {id0, id1};

  if (id0 != 0u || id1 != 0u) {
    static std::atomic_flag logged_nonzero;
    if (!logged_nonzero.test_and_set()) {
      REXLOG_INFO("NuiSkeletonSetTrackedSkeletons({:#x}, {:#x}) recorded (auto-track active)",
                  id0, id1);
    }
  }
  return 0u;
}

rex::u32 GetNextSkeletonFrame([[maybe_unused]] rex::u32 wait_ms, XboxNuiSkeletonFrame* out_frame) {
  if (!out_frame) {
    return 0x80070057u;
  }

  auto& st = State();
  bool trigger_opciones_after_unlock = false;
  rex::u32 result = 0u;
  {
    std::lock_guard<std::mutex> lock(st.mutex);

    if (st.mode == NuiMode::kUninitialized) {
      return kNuiErrFrameNoData;
    }

    const auto now = std::chrono::steady_clock::now();
    const auto elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(now - st.init_time).count();

    const auto want_pref =
        static_cast<SensorModePreference>(st.mode_pref.load(std::memory_order_acquire));
    const bool want_virtual =
        st.force_virtual_kinect.load(std::memory_order_relaxed) ||
        (want_pref == SensorModePreference::kVirtual);

    bool mode_mismatch = false;
    if (want_virtual) {
      mode_mismatch = (st.mode != NuiMode::kVirtualFallback);
    } else if (want_pref == SensorModePreference::kKinectV2) {
      mode_mismatch = (st.mode != NuiMode::kRealKinectV2);
    } else if (want_pref == SensorModePreference::kWebcam) {
      mode_mismatch = (st.mode != NuiMode::kWebcam);
    } else {
      mode_mismatch = (st.mode != NuiMode::kRealKinectV1);
    }

    if (mode_mismatch && (want_virtual || elapsed_ms - st.last_hotplug_check_ms >= 2000)) {
      st.last_hotplug_check_ms = elapsed_ms;
      (void)TryActivateDesiredModeLocked(st, 0u, true);
    }

    if (!want_virtual && st.mode == NuiMode::kRealKinectV2) {
      WinNuiSkeletonFrame v2_frame{};
      int detected = 0;
      int tracked = 0;
      if (!v2::IsActive()) {
        REXLOG_WARN("Kinect v2 stream lost; falling back until reconnected");
        st.mode = NuiMode::kVirtualFallback;
        st.using_virtual.store(true, std::memory_order_release);
        st.real_detected_count.store(0, std::memory_order_release);
        st.real_tracked_count.store(0, std::memory_order_release);
      } else if (!v2::PollSkeletonFrame(v2_frame, detected, tracked)) {
        return kNuiErrFrameNoData;
      } else {
        trigger_opciones_after_unlock = PublishRealOrWebcamSkeletonLocked(
            st, v2_frame, *out_frame, detected, tracked, ActiveSensorKind::kKinectV2, elapsed_ms,
            now);
        result = 0u;
        goto done_unlock;
      }
    }

    if (!want_virtual && st.mode == NuiMode::kWebcam) {
      if (now - st.last_virtual_frame < std::chrono::milliseconds(25)) {
        return kNuiErrFrameNoData;
      }
      st.last_virtual_frame = now;
      WinNuiSkeletonFrame cam_frame{};
      int detected = 0;
      int tracked = 0;
      if (webcam::PollSkeletonFrame(cam_frame, detected, tracked)) {
        const auto kind = ResolveActiveSensorKind(st);
        trigger_opciones_after_unlock = PublishRealOrWebcamSkeletonLocked(
            st, cam_frame, *out_frame, detected, tracked, kind, elapsed_ms, now);
        result = 0u;
        goto done_unlock;
      }
    }

#ifdef _WIN32
    if (!want_virtual && st.mode == NuiMode::kRealKinectV1 && st.fn_skeleton_get_next_frame) {
      WinNuiSkeletonFrame win_frame{};
      const HRESULT hr = st.fn_skeleton_get_next_frame(0, &win_frame);
      if (FAILED(hr)) {
        if (hr == static_cast<HRESULT>(kNuiErrFrameNoData)) {
          return kNuiErrFrameNoData;
        }
        const rex::u32 hru = static_cast<rex::u32>(hr);
        const bool device_lost =
            (hru == 0x83010005u || hru == 0x83010006u || hru == 0x83010007u) ||
            (++st.consecutive_real_errors >= 60);
        if (!device_lost) {
          return kNuiErrFrameNoData;
        }
        REXLOG_WARN("Real Kinect v1 stream lost ({:#x}); switching to Virtual Kinect fallback",
                    hru);
        if (st.fn_shutdown) {
          st.fn_shutdown();
        }
        st.sensor_initialized = false;
        for (auto& entry : st.image_streams) {
          entry.second.host_handle = nullptr;
        }
        st.mode = NuiMode::kVirtualFallback;
        st.using_virtual.store(true, std::memory_order_release);
        st.consecutive_real_errors = 0;
        st.logged_real_tracked = false;
        st.logged_real_detected = false;
        st.real_detected_count.store(0, std::memory_order_release);
        st.real_tracked_count.store(0, std::memory_order_release);
        {
          std::lock_guard<std::mutex> hud_lock(st.hud_mutex);
          st.hud_state = {};
        }
      } else {
        st.consecutive_real_errors = 0;
        if (st.fn_transform_smooth) {
          (void)st.fn_transform_smooth(&win_frame, nullptr);
        }
        int detected = 0;
        int tracked = 0;
        for (int i = 0; i < 6; ++i) {
          const rex::u32 ts = win_frame.SkeletonData[i].eTrackingState;
          if (ts >= 1u) {
            ++detected;
          }
          if (ts == 2u) {
            ++tracked;
          }
        }
        trigger_opciones_after_unlock = PublishRealOrWebcamSkeletonLocked(
            st, win_frame, *out_frame, detected, tracked, ActiveSensorKind::kKinectV1, elapsed_ms,
            now);
        static std::atomic_flag delivered_real;
        if (!delivered_real.test_and_set()) {
          REXLOG_INFO("First NuiSkeletonGetNextFrame delivered to guest (mode=RealKinectV1)");
        }
        result = 0u;
        goto done_unlock;
      }
    }
#endif

    if (now - st.last_virtual_frame < std::chrono::milliseconds(25)) {
      return kNuiErrFrameNoData;
    }
    st.last_virtual_frame = now;
    st.real_detected_count.store(0, std::memory_order_release);
    st.real_tracked_count.store(0, std::memory_order_release);
    *out_frame = {};
    PopulateVirtualSkeletonFrame(st, *out_frame, elapsed_ms, now);
    {
      std::lock_guard<std::mutex> hud_lock(st.hud_mutex);
      st.hud_state.active_kind = ResolveActiveSensorKind(st);
    }
    UpdatePreviewFromSkeleton(st, out_frame->SkeletonData[0], false, 1, 1);
    static std::atomic_flag delivered_virtual;
    if (!delivered_virtual.test_and_set()) {
      REXLOG_INFO("First NuiSkeletonGetNextFrame delivered to guest (mode=VirtualFallback)");
    }
    result = 0u;
  done_unlock:;
  }
  if (trigger_opciones_after_unlock) {
    TriggerGuidePauseNow();
  }
  return result;
}

rex::u32 GetColorPixelCoordinatesFromDepthPixel(rex::u32 color_resolution,
                                                const rex::be_u32* view_area,
                                                rex::i32 depth_x, rex::i32 depth_y,
                                                [[maybe_unused]] rex::u32 depth_value,
                                                rex::be_i32* out_color_x,
                                                rex::be_i32* out_color_y) {
  if (!out_color_x || !out_color_y || color_resolution != 2u) {
    return 0x80070057u;
  }
  if (view_area) {
    const rex::u32 zoom = *view_area;
    if (zoom != 0u && zoom != 1u) {
      return 0x80070057u;
    }
  }
  *out_color_x = std::clamp(depth_x * 2, 0, 639);
  *out_color_y = std::clamp(depth_y * 2, 0, 479);
  return 0u;
}

rex::u32 GetElevationAngle(rex::be_i32* out_angle, rex::be_u32* out_flags) {
  rex::i32 angle = 0;

#ifdef _WIN32
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);
  if (!st.force_virtual_kinect.load(std::memory_order_relaxed) &&
      st.mode == NuiMode::kRealKinectV1 && st.fn_get_angle) {
    LONG win_angle = 0;
    if (SUCCEEDED(st.fn_get_angle(&win_angle))) {
      angle = static_cast<rex::i32>(win_angle);
      st.cached_elevation_deg.store(angle, std::memory_order_relaxed);
    }
  }
#endif

  if (out_angle) {
    *out_angle = angle;
  }
  if (out_flags) {
    *out_flags = 0u;
  }
  return 0u;
}

bool IsReady() {
  return true;
}

bool IsUsingVirtualKinect() {
  auto& st = State();
  return st.force_virtual_kinect.load(std::memory_order_relaxed) ||
         st.using_virtual.load(std::memory_order_acquire);
}

bool HasRealDetectedSkeleton() {
  auto& st = State();
  return !IsUsingVirtualKinect() &&
         st.real_detected_count.load(std::memory_order_acquire) > 0;
}

bool HasRealTrackedSkeleton() {
  auto& st = State();
  return !IsUsingVirtualKinect() &&
         st.real_tracked_count.load(std::memory_order_acquire) > 0;
}

bool ConsumeVirtualWaveTrigger() {
  auto& st = State();

  if (IsOverlayOpen(st)) {
    return false;
  }
  const rex::i64 init_ms = st.init_epoch_ms.load(std::memory_order_acquire);
  if (init_ms <= 0) {
    return false;
  }
  const auto now = std::chrono::steady_clock::now();
  const rex::i64 now_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
  const rex::i64 elapsed_ms = now_ms - init_ms;
  if (st.manual_wave_consume.exchange(false, std::memory_order_acq_rel)) {
    st.last_wave_trigger_ms.store(elapsed_ms, std::memory_order_relaxed);
    return true;
  }
  if (elapsed_ms - st.last_overlay_open_ms.load(std::memory_order_relaxed) < 500) {
    return false;
  }
  const rex::i64 last_ms = st.last_wave_trigger_ms.load(std::memory_order_relaxed);
  if (elapsed_ms - last_ms < 2500) {
    return false;
  }

  const ActiveMenuSnapshot menu = QueryActiveButtons(st, now);
  const bool has_menu_buttons = !menu.left_buttons.empty() || !menu.right_buttons.empty();
  const bool hud_captured = st.hud_pointer_captured.load(std::memory_order_relaxed);
  const bool wave_now = IsUserWavingInput(!hud_captured && !has_menu_buttons);
  const bool wave_prev = st.wave_key_was_down.exchange(wave_now, std::memory_order_relaxed);
  if (wave_now && (!wave_prev || (elapsed_ms - last_ms >= 2200))) {
    if (elapsed_ms - last_ms >= 650) {
      st.last_wave_trigger_ms.store(elapsed_ms, std::memory_order_relaxed);
      return true;
    }
  }
  if (st.auto_skip_intro.load(std::memory_order_relaxed) && elapsed_ms >= 15500 &&
      !st.auto_skip_fired.exchange(true, std::memory_order_acq_rel)) {
    st.last_wave_trigger_ms.store(elapsed_ms, std::memory_order_relaxed);
    return true;
  }
  if (st.auto_start_title.load(std::memory_order_relaxed) && elapsed_ms >= 34000 &&
      !st.auto_start_fired.exchange(true, std::memory_order_acq_rel)) {
    st.last_wave_trigger_ms.store(elapsed_ms, std::memory_order_relaxed);
    return true;
  }
  return false;
}

void SetForceVirtualKinect(bool enabled) {
  auto& st = State();
  st.force_virtual_kinect.store(enabled, std::memory_order_relaxed);
  if (enabled) {
    st.mode_pref.store(static_cast<rex::u8>(SensorModePreference::kVirtual),
                       std::memory_order_release);
  } else if (static_cast<SensorModePreference>(st.mode_pref.load(std::memory_order_acquire)) ==
             SensorModePreference::kVirtual) {
    st.mode_pref.store(static_cast<rex::u8>(SensorModePreference::kKinectV1),
                       std::memory_order_release);
  }
}

void SetAutoSkipIntro(bool enabled) {
  State().auto_skip_intro.store(enabled, std::memory_order_relaxed);
}

void SetAutoStartTitle(bool enabled) {
  State().auto_start_title.store(enabled, std::memory_order_relaxed);
}

void SetMouseCursorControl(bool enabled) {
  State().mouse_cursor_control.store(enabled, std::memory_order_relaxed);
}

void SetLogMenuButtons(bool enabled) {
  State().log_menu_buttons.store(enabled, std::memory_order_relaxed);
}

bool GetLogMenuButtons() {
  return State().log_menu_buttons.load(std::memory_order_relaxed);
}

void SetTestCameraSilhouette(bool enabled) {
  State().test_camera_silhouette.store(enabled, std::memory_order_relaxed);
}

void SetControllerGlyphFamily(ControllerGlyphFamily family) {
  State().controller_glyph.store(static_cast<rex::u8>(family), std::memory_order_relaxed);
}

ControllerGlyphFamily GetControllerGlyphFamily() {
  return static_cast<ControllerGlyphFamily>(
      State().controller_glyph.load(std::memory_order_relaxed));
}

void SetOpenSettingsCallback(std::function<void()> callback) {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.ui_cb_mutex);
  st.open_settings_cb = std::move(callback);
}

void SetOpenKinectTunerCallback(std::function<void(bool)> callback) {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.ui_cb_mutex);
  st.open_kinect_tuner_cb = std::move(callback);
}

void SetOverlayOpenQuery(std::function<bool()> query) {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.ui_cb_mutex);
  st.is_overlay_open_cb = std::move(query);
}

void OpenSettingsMenu() {
  auto& st = State();
  std::function<void()> cb;
  {
    std::lock_guard<std::mutex> lock(st.ui_cb_mutex);
    cb = st.open_settings_cb;
  }
  if (cb) {
    cb();
  }
}

void OpenKinectTuner(bool from_game_guide) {
  auto& st = State();
  std::function<void(bool)> cb;
  std::function<void()> fallback;
  {
    std::lock_guard<std::mutex> lock(st.ui_cb_mutex);
    cb = st.open_kinect_tuner_cb;
    fallback = st.open_settings_cb;
  }
  if (cb) {
    cb(from_game_guide);
  } else if (fallback) {
    fallback();
  }
}

void SetNintendoSwapAB(bool swap) {
  State().nintendo_swap_ab.store(swap, std::memory_order_relaxed);
}

bool GetNintendoSwapAB() {
  return State().nintendo_swap_ab.load(std::memory_order_relaxed);
}

void SetStickDeadzone(float dz) {
  State().stick_deadzone.store(std::clamp(dz, 0.05f, 0.65f), std::memory_order_relaxed);
}

float GetStickDeadzone() {
  return State().stick_deadzone.load(std::memory_order_relaxed);
}

void UpdateGamepadSnapshot(float lx, float ly, float rx, float ry, rex::u8 lt, rex::u8 rt,
                           rex::u16 buttons, bool nintendo_family) {
  auto& st = State();
  st.pad_lx.store(lx, std::memory_order_relaxed);
  st.pad_ly.store(ly, std::memory_order_relaxed);
  st.pad_rx.store(rx, std::memory_order_relaxed);
  st.pad_ry.store(ry, std::memory_order_relaxed);
  st.pad_lt.store(lt, std::memory_order_relaxed);
  st.pad_rt.store(rt, std::memory_order_relaxed);
  st.pad_buttons.store(buttons, std::memory_order_relaxed);
  const bool swap = nintendo_family && st.nintendo_swap_ab.load(std::memory_order_relaxed);
  const bool a_raw = (buttons & 0x1000u) != 0;
  const bool b_raw = (buttons & 0x2000u) != 0;
  st.pad_confirm_down.store(swap ? b_raw : a_raw, std::memory_order_relaxed);
  st.pad_back_down.store(swap ? a_raw : b_raw, std::memory_order_relaxed);
}

bool IsGamepadBackDown() {
  return State().pad_back_down.load(std::memory_order_relaxed);
}

bool IsGamepadConfirmDown() {
  return State().pad_confirm_down.load(std::memory_order_relaxed);
}

void GetGamepadUiAxes(float& out_lx, float& out_ly, rex::u16& out_buttons) {
  auto& st = State();
  out_lx = st.pad_lx.load(std::memory_order_relaxed);
  out_ly = st.pad_ly.load(std::memory_order_relaxed);
  out_buttons = st.pad_buttons.load(std::memory_order_relaxed);
}

void SetHudPointerCaptured(bool captured) {
  State().hud_pointer_captured.store(captured, std::memory_order_relaxed);
}

void SetPreviewCaptureEnabled(bool enabled) {
  State().preview_capture_enabled.store(enabled, std::memory_order_release);
}

void TriggerVirtualWaveNow() {
  auto& st = State();
  st.manual_wave_consume.store(true, std::memory_order_release);
  st.manual_wave_anim.store(true, std::memory_order_release);
  REXLOG_INFO("HUD button: triggered Virtual Wave gesture");
}

void TriggerGuidePauseNow() {
  auto& st = State();
  if (IsOverlayOpen(st)) {
    return;
  }
  if (applehead::shape360::IsOptionsCarouselActive()) {
    applehead::shape360::RequestNativeBackNavigation();
    return;
  }
  const rex::i64 init_ms = st.init_epoch_ms.load(std::memory_order_acquire);
  const rex::i64 now_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count();
  const rex::i64 elapsed_ms = (init_ms > 0) ? (now_ms - init_ms) : now_ms;
  const rex::i64 last_guide = st.last_guide_trigger_ms.load(std::memory_order_relaxed);
  if (elapsed_ms - last_guide < 2000) {
    return;
  }
  st.last_guide_trigger_ms.store(elapsed_ms, std::memory_order_relaxed);
  if (auto* rt = REX_RUNTIME()) {
    rt->GetNotificationBroadcaster().BroadcastNotification(0x0006001Au, 0u);
    REXLOG_INFO("Triggered Guide/Pause gesture (XN_SYS_NUIPAUSE 0x0006001a)");
  }
}

void ReportMenuButtonSample(rex::u32 btn_addr, bool is_right, float start_ang, float end_ang,
                            float min_r, float max_r, bool state5, bool hovered) {
  auto& st = State();
  float elev_deg = 0.0f;
  float half_span_deg = 0.0f;
  YetiRangeToElevDeg(is_right, start_ang, end_ang, elev_deg, half_span_deg);
  if (half_span_deg < 0.5f || half_span_deg > 85.0f) {
    return;
  }
  const float reach_m = std::clamp(0.5f * (min_r + max_r) * 0.001f, 0.58f, 0.70f);
  const auto now = std::chrono::steady_clock::now();

  std::lock_guard<std::mutex> lock(st.menu_mutex);
  MenuButtonEntry* target = nullptr;
  MenuButtonEntry* oldest = nullptr;
  for (auto& e : st.menu_buttons) {
    if (e.valid && e.btn == btn_addr) {
      target = &e;
      break;
    }
    if (!e.valid && !target) {
      target = &e;
    }
    if (!oldest || e.seen < oldest->seen) {
      oldest = &e;
    }
  }
  if (!target) {
    target = oldest;
  }
  if (target) {
    target->btn = btn_addr;
    target->is_right = is_right;
    target->elev_deg = elev_deg;
    target->half_span_deg = half_span_deg;
    target->reach_m = reach_m;
    target->state5 = state5;
    target->hovered = hovered;
    target->seen = now;
    target->valid = true;
  }
}

VirtualHudState GetVirtualHudState() {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.hud_mutex);
  return st.hud_state;
}

KinectPreviewSnapshot GetKinectPreviewSnapshot() {
  auto& st = State();
  ActiveSensorKind active = ActiveSensorKind::kVirtual;
  {
    std::lock_guard<std::mutex> lock(st.mutex);
    active = ResolveActiveSensorKind(st);
  }
  std::lock_guard<std::mutex> lock(st.preview_mutex);
  KinectPreviewSnapshot out = st.preview_snap;
  out.active_kind = active;
  out.real_sensor_active = (active != ActiveSensorKind::kVirtual);
  out.kinect_v1_present = (st.last_physical_count.load(std::memory_order_relaxed) > 0);
  out.kinect_v2_present = (st.last_v2_count.load(std::memory_order_relaxed) > 0);
  out.webcam_present = (st.last_webcam_count.load(std::memory_order_relaxed) > 0);
  out.webcam_ai_ready = webcam::IsAiModelReady();
  out.legacy_sensor_active = webcam::IsLegacySensorBridgeActive();
  out.physical_sensor_present =
      out.kinect_v1_present || out.kinect_v2_present || out.legacy_sensor_active;
  out.elevation_deg = st.cached_elevation_deg.load(std::memory_order_relaxed);
  return out;
}

}
