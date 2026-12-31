#include "kinect_nui_bridge.h"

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

// Host (Kinect for Windows SDK v1.8, x64) image-stream structs: NUI_IMAGE_FRAME (48 bytes),
// INuiFrameTexture COM vtable, NUI_LOCKED_RECT and NUI_SURFACE_DESC (NuiImageCamera.h/NuiSensor.h).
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
  kRealKinectV1,
  kVirtualFallback,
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

// One guest NuiImageStreamOpen call: host stream handle plus the synthesized guest
// NUI_IMAGE_FRAME / INuiFrameTexture objects and double pixel buffers allocated on the guest heap.
struct ImageStreamState {
  rex::u32 guest_handle = 0;
  rex::u32 guest_type = 0;
  rex::u32 guest_res = 0;
  rex::u32 width = 0;
  rex::u32 height = 0;
  rex::u32 pitch = 0;
  rex::u32 buffer_size = 0;
  rex::u32 guest_frame = 0;
  rex::u32 guest_texture = 0;
  rex::u32 guest_pixels[2] = {0, 0};
  int pixel_swap = 0;
  rex::u32 frame_number = 0;
  rex::u32 last_player_pixels = 0;
  int64_t last_player_log_ms = -5000;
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
  // Number of host-detected (state >= 1) and host-tracked (state 2) skeletons in the
  // last real frame. Used by the PlaySpace / upright / facing detours to accept a real
  // player the same way the virtual player is accepted (the game's own checks also
  // reject our synthetic pose). PlaySpace only needs a detected body; the pose checks
  // need a fully tracked skeleton.
  std::atomic<int> real_detected_count{0};
  std::atomic<int> real_tracked_count{0};
  bool sensor_initialized = false;
  std::chrono::steady_clock::time_point last_init_attempt{};
  std::chrono::steady_clock::time_point last_init_fail_log{};
  std::chrono::steady_clock::time_point init_time{};
  std::chrono::steady_clock::time_point last_virtual_frame{};
  rex::u32 frame_number = 0;

  // Settings (written by TitleApp config callbacks, read without taking mutex)
  std::atomic<bool> using_virtual{true};
  std::atomic<bool> force_virtual_kinect{false};
  std::atomic<bool> auto_skip_intro{true};
  std::atomic<bool> auto_start_title{false};
  std::atomic<bool> mouse_cursor_control{true};
  std::atomic<bool> log_menu_buttons{false};
  std::atomic<rex::i64> last_menu_log_ms{-5000};
  std::atomic<bool> auto_skip_fired{false};
  std::atomic<bool> auto_start_fired{false};
  std::atomic<bool> auto_guide_fired{false};
  std::atomic<bool> auto_settings_fired{false};
  std::atomic<bool> f2_was_down{false};
  std::atomic<bool> back_was_down{false};
  std::atomic<bool> hud_pointer_captured{false};
  std::atomic<bool> manual_wave_consume{false};
  std::atomic<bool> manual_wave_anim{false};
  std::atomic<rex::i64> manual_wave_end_ms{-5000};
  std::atomic<rex::i64> init_epoch_ms{0};
  std::atomic<rex::i64> last_wave_trigger_ms{-5000};
  std::atomic<rex::i64> last_guide_trigger_ms{-5000};
  std::atomic<rex::i64> last_overlay_open_ms{-5000};

  // UI callbacks (leaf lock; copied out before invoking)
  std::mutex ui_cb_mutex;
  std::function<void()> open_settings_cb;
  std::function<bool()> is_overlay_open_cb;

  // Active radial menu telemetry (leaf lock; updated by sub_82DFFC00 hook)
  std::mutex menu_mutex;
  std::array<MenuButtonEntry, 32> menu_buttons{};

  // HUD state (leaf lock; read on UI thread)
  std::mutex hud_mutex;
  VirtualHudState hud_state{};

  // Dedicated 30 Hz NuiSetFrameEndEvent ticker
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
    // Yeti left-side radial angles increase downward across 180 deg (+elev above, -elev below).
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
    // Yeti right-side radial angles map negative angles upward (+elev) and positive angles down.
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
  // Sort descending by elevation angle: front() is top button, back() is bottom button.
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

// Main Menu radial signature (measured telemetry): two left buttons — ESCUELA MJ at
// ~+23° (narrow, active) plus the dormant slot at ~+4.5° (state5) — and at least one
// right button (UN JUGADOR / GRUPO). Used to place the OPCIONES ◆ HUD entry only there.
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
  // Image streams are optional: without them the bridge keeps the skeleton-only NO_DATA path.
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
    // Back off failed initializations: hammering a wedged/absent sensor every 2 s keeps
    // its USB camera in Error state (measured: PID_02AE Error, hr=0x83010007 forever).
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
    const HRESULT hr_skel = st.fn_skeleton_enable(nullptr, static_cast<DWORD>(st.skeleton_flags));
    if (FAILED(hr_skel)) {
      REXLOG_WARN(
          "Real NuiSkeletonTrackingEnable({:#x}) failed on hot-plug ({:#x}); keeping Virtual "
          "fallback",
          st.skeleton_flags, static_cast<rex::u32>(hr_skel));
      if (st.fn_shutdown) {
        st.fn_shutdown();
      }
      st.sensor_initialized = false;
      return false;
    }
    if (st.fn_set_tracked_skeletons && (st.tracked_ids[0] != 0u || st.tracked_ids[1] != 0u)) {
      DWORD ids[2] = {st.tracked_ids[0], st.tracked_ids[1]};
      const HRESULT hr_track = st.fn_set_tracked_skeletons(ids);
      if (FAILED(hr_track)) {
        REXLOG_WARN("Real NuiSkeletonSetTrackedSkeletons({:#x}, {:#x}) failed ({:#x})", ids[0],
                    ids[1], static_cast<rex::u32>(hr_track));
      }
    }
  }
  st.mode = NuiMode::kRealKinectV1;
  st.using_virtual.store(false, std::memory_order_release);
  // Streams opened while virtual (sensor plugged in later) arm now that the sensor is live.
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

bool IsUserWaveKeyHeld() {
#ifdef _WIN32
  if (!GetForegroundGameWindow()) {
    return false;
  }
  return (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0 ||
         (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0 ||
         (GetAsyncKeyState('W') & 0x8000) != 0;
#else
  return false;
#endif
}

bool IsUserWavingInput(bool allow_left_click) {
#ifdef _WIN32
  if (!GetForegroundGameWindow()) {
    return false;
  }
  if (IsUserWaveKeyHeld()) {
    return true;
  }
  return allow_left_click && ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
#else
  (void)allow_left_click;
  return false;
#endif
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
  const float cy = 0.17f;  // Yeti radial menu vertical pivot in Kinect Y-up meters
  const float wrist_r = std::clamp(reach, 0.56f, 0.72f);
  const float hand_r = wrist_r + 0.09f;

  // Keep the active arm on its own side of the torso so radial angles stay well-defined.
  const float side_ux = is_right ? std::max(ux, 0.25f) : std::min(ux, -0.25f);
  const float norm = std::hypot(side_ux, uy);
  const float nx = (norm > 0.001f) ? (side_ux / norm) : (is_right ? 1.0f : -1.0f);
  const float ny = (norm > 0.001f) ? (uy / norm) : 0.0f;

  const float wx = nx * wrist_r;
  const float wy = cy + ny * wrist_r;
  // Compensate Yeti's ~22.6 deg sensor pitch (tan(22.6 deg) ~= 0.416) so pDist stays near 0 mm.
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
  // Floor plane: the host returns w=0 when its floor fit is unavailable, and the game's
  // PlaySpace check then rejects the player entirely. Synthesize a standard plane
  // (sensor ~1.05 m above the floor along gravity) in that case, like Virtual Kinect.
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
  // The plane normal follows gravity when the host plane is degenerate.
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

  // Compact tracked skeletons into the front slots: the host SDK may deliver the only
  // player in slot 4 (measured: DiagRealSkel[4], user=0), but Yeti reads player 0 from
  // slot 0 — with the raw layout the game saw an empty slot 0 and ignored the sensor.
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

  // Player 0 standing centered ~2.55 m in front of the sensor.
  XboxNuiSkeletonData& skel = dst.SkeletonData[0];
  skel.eTrackingState = 2u;  // NUI_SKELETON_TRACKED
  skel.dwTrackingID = 1u;
  skel.dwEnrollmentIndex = 0u;
  skel.dwUserIndex = 0u;
  SetVec4(skel.Position, 0.0f, 0.0f, 2.55f, 1.0f);

  // Neutral upright pose (joint indices 0..19 match NUI_SKELETON_POSITION_INDEX).
  SetVec4(skel.SkeletonPositions[0], 0.00f, -0.10f, 2.55f);   // HIP_CENTER
  SetVec4(skel.SkeletonPositions[1], 0.00f, 0.08f, 2.55f);    // SPINE
  SetVec4(skel.SkeletonPositions[2], 0.00f, 0.42f, 2.53f);    // SHOULDER_CENTER
  SetVec4(skel.SkeletonPositions[3], 0.00f, 0.65f, 2.51f);    // HEAD

  SetVec4(skel.SkeletonPositions[4], -0.20f, 0.38f, 2.53f);   // SHOULDER_LEFT
  SetVec4(skel.SkeletonPositions[5], -0.28f, 0.12f, 2.50f);   // ELBOW_LEFT
  SetVec4(skel.SkeletonPositions[6], -0.32f, -0.12f, 2.45f);  // WRIST_LEFT
  SetVec4(skel.SkeletonPositions[7], -0.34f, -0.20f, 2.43f);  // HAND_LEFT

  SetVec4(skel.SkeletonPositions[8], 0.20f, 0.38f, 2.53f);    // SHOULDER_RIGHT
  SetVec4(skel.SkeletonPositions[9], 0.28f, 0.16f, 2.47f);    // ELBOW_RIGHT
  SetVec4(skel.SkeletonPositions[10], 0.32f, -0.04f, 2.41f);  // WRIST_RIGHT
  SetVec4(skel.SkeletonPositions[11], 0.34f, -0.12f, 2.39f);  // HAND_RIGHT

  SetVec4(skel.SkeletonPositions[12], -0.11f, -0.15f, 2.55f);  // HIP_LEFT
  SetVec4(skel.SkeletonPositions[13], -0.12f, -0.52f, 2.57f);  // KNEE_LEFT
  SetVec4(skel.SkeletonPositions[14], -0.13f, -0.88f, 2.59f);  // ANKLE_LEFT
  SetVec4(skel.SkeletonPositions[15], -0.14f, -0.96f, 2.51f);  // FOOT_LEFT

  SetVec4(skel.SkeletonPositions[16], 0.11f, -0.15f, 2.55f);   // HIP_RIGHT
  SetVec4(skel.SkeletonPositions[17], 0.12f, -0.52f, 2.57f);   // KNEE_RIGHT
  SetVec4(skel.SkeletonPositions[18], 0.13f, -0.88f, 2.59f);   // ANKLE_RIGHT
  SetVec4(skel.SkeletonPositions[19], 0.14f, -0.96f, 2.51f);   // FOOT_RIGHT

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

#ifdef _WIN32
  HWND fg = GetForegroundGameWindow();
  if (overlay_open) {
    st.last_overlay_open_ms.store(elapsed_ms, std::memory_order_relaxed);
    st.f2_was_down.store(true, std::memory_order_relaxed);
    st.back_was_down.store(true, std::memory_order_relaxed);
  } else if (fg) {
    const bool post_overlay_cooldown =
        (elapsed_ms - st.last_overlay_open_ms.load(std::memory_order_relaxed) < 500);

    const bool f2_down = (GetAsyncKeyState(VK_F2) & 0x8000) != 0;
    const bool f2_prev = st.f2_was_down.exchange(f2_down, std::memory_order_relaxed);
    if (!post_overlay_cooldown && f2_down && !f2_prev) {
      OpenSettingsMenu();
    }

    const bool back_down =
        (!hud_captured && (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0) ||
        (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 ||
        (GetAsyncKeyState(VK_BACK) & 0x8000) != 0 ||
        (GetAsyncKeyState('P') & 0x8000) != 0;
    const bool back_prev = st.back_was_down.exchange(back_down, std::memory_order_relaxed);

    if (!post_overlay_cooldown) {
      back_gesture = back_down;
      user_back_pressed = (back_down && !back_prev);

      if (!hud_captured && st.mouse_cursor_control.load(std::memory_order_relaxed)) {
        RECT rc{};
        POINT pt{};
        if (GetClientRect(fg, &rc) && GetCursorPos(&pt) && ScreenToClient(fg, &pt)) {
          const int w = rc.right - rc.left;
          const int h = rc.bottom - rc.top;
          if (w > 0 && h > 0 && pt.x >= 0 && pt.x <= w && pt.y >= 0 && pt.y <= h) {
            cursor_nx = static_cast<float>(pt.x) / static_cast<float>(w);
            cursor_ny = static_cast<float>(pt.y) / static_cast<float>(h);

            if (has_left && !has_right) {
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
              float best_diff = 1e9f;
              size_t narrow_count = 0;
              for (const auto& candidate : side_btns) {
                if (candidate.half_span_deg <= 16.0f) {
                  ++narrow_count;
                }
              }
              // Wide radial lists (e.g. 0.0±47.0 3-bar mode select) sit visually higher on screen
              // than discrete main-menu stars; anchor center_ny so visual hover matches 1:1.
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
                  const float snap_tol =
                      (narrow_count == 1u) ? 16.0f : std::min(closest->half_span_deg + 3.0f, 10.0f);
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
                    std::snprintf(buf, sizeof(buf), "%s(%.1f±%.1f,h=%d,s5=%d)",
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
        }
      }

      if (IsUserWavingInput(/*allow_left_click=*/!hud_captured && !has_menu_buttons &&
                            !aim_mouse)) {
        waving = true;
      }

      k_left =
          (GetAsyncKeyState(VK_LEFT) & 0x8000) != 0 || (GetAsyncKeyState('A') & 0x8000) != 0;
      k_right =
          (GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0 || (GetAsyncKeyState('D') & 0x8000) != 0;
      k_up = (GetAsyncKeyState(VK_UP) & 0x8000) != 0;
      k_down = (GetAsyncKeyState(VK_DOWN) & 0x8000) != 0;

      // Quick test dance poses (keys 1-4, Q, E)
      if ((GetAsyncKeyState('1') & 0x8000) != 0) {
        // Arms raised V-pose
        SetVec4(skel.SkeletonPositions[5], -0.34f, 0.54f, 2.39f);
        SetVec4(skel.SkeletonPositions[6], -0.44f, 0.72f, 2.29f);
        SetVec4(skel.SkeletonPositions[7], -0.48f, 0.82f, 2.25f);
        SetVec4(skel.SkeletonPositions[9], 0.34f, 0.54f, 2.39f);
        SetVec4(skel.SkeletonPositions[10], 0.44f, 0.72f, 2.29f);
        SetVec4(skel.SkeletonPositions[11], 0.48f, 0.82f, 2.25f);
      } else if ((GetAsyncKeyState('2') & 0x8000) != 0) {
        // Fedora lean / right hand to head, left arm out
        SetVec4(skel.SkeletonPositions[1], -0.05f, 0.08f, 2.55f);
        SetVec4(skel.SkeletonPositions[2], -0.08f, 0.41f, 2.53f);
        SetVec4(skel.SkeletonPositions[3], -0.08f, 0.64f, 2.50f);
        SetVec4(skel.SkeletonPositions[9], 0.24f, 0.56f, 2.37f);
        SetVec4(skel.SkeletonPositions[10], 0.08f, 0.68f, 2.40f);
        SetVec4(skel.SkeletonPositions[11], 0.02f, 0.70f, 2.43f);
        SetVec4(skel.SkeletonPositions[5], -0.40f, 0.32f, 2.47f);
        SetVec4(skel.SkeletonPositions[6], -0.56f, 0.24f, 2.41f);
        SetVec4(skel.SkeletonPositions[7], -0.64f, 0.20f, 2.37f);
      } else if ((GetAsyncKeyState('3') & 0x8000) != 0) {
        // Point skyward right, left hand on hip
        SetVec4(skel.SkeletonPositions[9], 0.30f, 0.58f, 2.40f);
        SetVec4(skel.SkeletonPositions[10], 0.42f, 0.84f, 2.31f);
        SetVec4(skel.SkeletonPositions[11], 0.46f, 0.94f, 2.27f);
        SetVec4(skel.SkeletonPositions[5], -0.32f, 0.14f, 2.51f);
        SetVec4(skel.SkeletonPositions[6], -0.18f, -0.06f, 2.49f);
        SetVec4(skel.SkeletonPositions[7], -0.14f, -0.10f, 2.51f);
      } else if ((GetAsyncKeyState('4') & 0x8000) != 0) {
        // Wide power stance + knee bend
        SetVec4(skel.SkeletonPositions[0], 0.00f, -0.18f, 2.55f);
        SetVec4(skel.SkeletonPositions[13], -0.22f, -0.56f, 2.51f);
        SetVec4(skel.SkeletonPositions[14], -0.28f, -0.90f, 2.59f);
        SetVec4(skel.SkeletonPositions[15], -0.30f, -0.98f, 2.51f);
        SetVec4(skel.SkeletonPositions[17], 0.22f, -0.56f, 2.51f);
        SetVec4(skel.SkeletonPositions[18], 0.28f, -0.90f, 2.59f);
        SetVec4(skel.SkeletonPositions[19], 0.30f, -0.98f, 2.51f);
      } else if ((GetAsyncKeyState('Q') & 0x8000) != 0) {
        // Left hip/arm groove
        SetVec4(skel.SkeletonPositions[0], -0.12f, -0.10f, 2.55f);
        SetVec4(skel.SkeletonPositions[5], -0.36f, 0.46f, 2.37f);
        SetVec4(skel.SkeletonPositions[6], -0.44f, 0.56f, 2.27f);
        SetVec4(skel.SkeletonPositions[7], -0.48f, 0.62f, 2.23f);
      } else if ((GetAsyncKeyState('E') & 0x8000) != 0) {
        // Right hip/arm groove
        SetVec4(skel.SkeletonPositions[0], 0.12f, -0.10f, 2.55f);
        SetVec4(skel.SkeletonPositions[9], 0.36f, 0.46f, 2.37f);
        SetVec4(skel.SkeletonPositions[10], 0.44f, 0.56f, 2.27f);
        SetVec4(skel.SkeletonPositions[11], 0.48f, 0.62f, 2.23f);
      }
    }
  } else {
    st.f2_was_down.store(false, std::memory_order_relaxed);
    st.back_was_down.store(false, std::memory_order_relaxed);
  }
#endif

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
    if (auto_guide_trigger || (elapsed_ms - last_guide >= 1500)) {
      st.last_guide_trigger_ms.store(elapsed_ms, std::memory_order_relaxed);
      if (auto* rt = REX_RUNTIME()) {
        rt->GetNotificationBroadcaster().BroadcastNotification(0x0006001Au, 0u);
        REXLOG_INFO(
            "Virtual Kinect: triggered Guide/Pause gesture (XN_SYS_NUIPAUSE 0x0006001a)");
      }
    }
  }

  if (back_gesture) {
    // Xbox 360 Kinect standard Back/Pause gesture: left arm extended 45 deg down-left.
    SetVec4(skel.SkeletonPositions[5], -0.42f, 0.22f, 2.49f);
    SetVec4(skel.SkeletonPositions[6], -0.60f, 0.08f, 2.45f);
    SetVec4(skel.SkeletonPositions[7], -0.68f, 0.02f, 2.43f);
  }

  const float key_mag = std::hypot(key_dx, key_dy);
  if (waving) {
    const float phase = static_cast<float>(elapsed_ms) * 0.0138f;  // ~2.2 Hz wave
    const float swing = std::sin(phase);
    SetVec4(skel.SkeletonPositions[9], 0.26f + 0.14f * swing, 0.38f, 2.31f);   // ELBOW_RIGHT
    SetVec4(skel.SkeletonPositions[10], 0.22f + 0.35f * swing, 0.48f, 2.15f);  // WRIST_RIGHT
    SetVec4(skel.SkeletonPositions[11], 0.20f + 0.45f * swing, 0.52f, 2.07f);  // HAND_RIGHT
  } else if (key_mag > 0.01f) {
    const float ux = key_dx / key_mag;
    const float uy = key_dy / key_mag;
    ExtendVirtualArm(skel, key_dx >= 0.0f, ux, uy, 0.66f);
  } else if (aim_mouse) {
    ExtendVirtualArm(skel, mouse_is_right, mouse_ux, mouse_uy, mouse_reach);
  } else if (!back_gesture && st.auto_start_title.load(std::memory_order_relaxed)) {
    if (elapsed_ms >= 46500 && elapsed_ms <= 63000) {
      if (elapsed_ms < 49500) {
        ExtendVirtualArm(skel, /*is_right=*/false, -0.927f, 0.375f, 0.66f);
      } else if (elapsed_ms < 53500) {
        ExtendVirtualArm(skel, /*is_right=*/false, -0.997f, 0.080f, 0.66f);
      } else if (elapsed_ms >= 54500 && elapsed_ms < 58000) {
        ExtendVirtualArm(skel, /*is_right=*/true, 0.914f, 0.407f, 0.66f);
      } else if (elapsed_ms >= 58000) {
        ExtendVirtualArm(skel, /*is_right=*/true, 0.997f, 0.080f, 0.66f);
      }
    } else if (elapsed_ms >= 76000 && elapsed_ms <= 83500) {
      if (elapsed_ms < 79500) {
        ExtendVirtualArm(skel, /*is_right=*/true, 0.914f, 0.407f, 0.66f);
      } else {
        ExtendVirtualArm(skel, /*is_right=*/true, 0.997f, 0.080f, 0.66f);
      }
    }
    if (elapsed_ms >= 90000 &&
        !st.auto_settings_fired.exchange(true, std::memory_order_acq_rel)) {
      OpenSettingsMenu();
    }
  }

  for (int j = 0; j < 20; ++j) {
    skel.eSkeletonPositionTrackingState[j] = 2u;  // NUI_SKELETON_POSITION_TRACKED
  }
  skel.dwQualityFlags = 0u;

  VirtualHudState hud{};
  hud.active_virtual = !overlay_open;
  hud.has_menu_buttons = has_menu_buttons;
  hud.on_main_menu = IsMainMenuSnapshot(menu);
  hud.aiming = aim_mouse || (key_mag > 0.01f);
  hud.hovered = menu.any_hovered;
  hud.is_right_arm = (key_mag > 0.01f) ? (key_dx >= 0.0f) : mouse_is_right;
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

// ---- Guest image-frame synthesis (real Kinect depth/color -> guest NUI_IMAGE_FRAME) ----
// Guest texture object layout (our own INuiFrameTexture): +0 vtable, +4 refcount, +8 width,
// +12 height, +16 pitch, +20 buffer size, +24 pBits (guest addr), +28 flags word.

rex::u8* GuestBase() {
  auto* rt = REX_RUNTIME();
  return rt ? rt->GetMembase().GetBase() : nullptr;
}

rex::u32 GuestAlloc(rex::u32 size, rex::u32 alignment = 64) {
  auto* rt = REX_RUNTIME();
  if (!rt || !GuestBase()) {
    return 0;
  }
  return rt->GetGuestHeap().SystemHeapAlloc(size, alignment);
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

// INuiFrameTexture guest methods, invoked through guest vtable thunks (AllocateThunk).
void GuestTextureQueryInterface(PPCContext& ctx, u8* base) {
  const rex::u32 self = ctx.r3.u32;
  const rex::u32 ppv = ctx.r5.u32;
  if (ppv != 0) {
    GuestWriteU32(base, ppv, self);
  }
  ctx.r3.u64 = 0;
}

void GuestTextureAddRef(PPCContext& ctx, u8* base) {
  const rex::u32 self = ctx.r3.u32;
  const rex::u32 refs = GuestReadU32(base, self + 4) + 1;
  GuestWriteU32(base, self + 4, refs);
  ctx.r3.u64 = refs;
}

void GuestTextureRelease(PPCContext& ctx, u8* /*base*/) {
  // Buffers are owned by the bridge and reused; never actually free here.
  ctx.r3.u64 = 1;
}

void GuestTextureBufferLen(PPCContext& ctx, u8* base) {
  ctx.r3.u64 = GuestReadU32(base, ctx.r3.u32 + 20);
}

void GuestTexturePitch(PPCContext& ctx, u8* base) {
  ctx.r3.u64 = GuestReadU32(base, ctx.r3.u32 + 16);
}

void GuestTextureLockRect(PPCContext& ctx, u8* base) {
  const rex::u32 self = ctx.r3.u32;
  const rex::u32 locked = ctx.r5.u32;
  if (locked != 0) {
    *GuestAt<rex::be_i32>(base, locked + 0) = static_cast<rex::i32>(GuestReadU32(base, self + 16));
    *GuestAt<rex::be_i32>(base, locked + 4) = static_cast<rex::i32>(GuestReadU32(base, self + 20));
    GuestWriteU32(base, locked + 8, GuestReadU32(base, self + 24));
  }
  ctx.r3.u64 = 0;
}

void GuestTextureGetLevelDesc(PPCContext& ctx, u8* base) {
  const rex::u32 self = ctx.r3.u32;
  const rex::u32 desc = ctx.r5.u32;
  if (desc != 0) {
    auto* dst = GuestAt<rex::u8>(base, desc);
    std::memset(dst, 0, 48);
    GuestWriteU32(base, desc + 0, GuestReadU32(base, self + 8));    // Width
    GuestWriteU32(base, desc + 4, GuestReadU32(base, self + 12));   // Height
    GuestWriteU32(base, desc + 8, GuestReadU32(base, self + 36));   // Format (D3DFMT)
    GuestWriteU32(base, desc + 16, GuestReadU32(base, self + 20));  // Size
    GuestWriteU32(base, desc + 20, GuestReadU32(base, self + 16));  // Pitch
  }
  ctx.r3.u64 = 0;
}

void GuestTextureUnlockRect(PPCContext& ctx, u8* /*base*/) { ctx.r3.u64 = 0; }

rex::u32 AllocateGuestTextureVtable() {
  auto* rt = REX_RUNTIME();
  rex::u8* base = GuestBase();
  if (!rt || !base) {
    return 0;
  }
  const rex::u32 vtable = GuestAlloc(8 * 4, 16);
  if (vtable == 0) {
    return 0;
  }
  PPCFunc* methods[8] = {&GuestTextureQueryInterface, &GuestTextureAddRef, &GuestTextureRelease,
                         &GuestTextureBufferLen,     &GuestTexturePitch,     &GuestTextureLockRect,
                         &GuestTextureGetLevelDesc, &GuestTextureUnlockRect};
  for (int i = 0; i < 8; ++i) {
    auto thunk = rt->AllocateThunk(methods[i]);
    GuestWriteU32(base, vtable + static_cast<rex::u32>(i) * 4, thunk ? *thunk : 0);
  }
  return vtable;
}

void ZeroGuestRange(rex::u8* base, rex::u32 guest_addr, rex::u32 size) {
  if (guest_addr != 0 && size != 0) {
    std::memset(GuestAt<rex::u8>(base, guest_addr), 0, size);
  }
}

// Opens the host stream and (once) allocates the guest objects for one guest stream.
// Called with st.mutex held, both from OpenImageStream and from real-Kinect activation
// (streams opened while virtual must arm when the sensor hot-plugs in).
void ArmImageStreamLocked(ImageStreamState& stream) {
#ifdef _WIN32
  BridgeState& st = State();
  if (stream.host_handle != nullptr && stream.guest_frame != 0) {
    return;
  }
  if (st.mode != NuiMode::kRealKinectV1 || !st.fn_image_open || !st.fn_image_get_next) {
    return;
  }
  if (stream.host_handle == nullptr) {
    const int32_t host_type = (stream.guest_type == 1u) ? 1 : 0;  // COLOR / DEPTH_AND_PLAYER_INDEX
    const int32_t host_res = (stream.guest_type == 1u) ? 2 : 1;   // 640x480 / 320x240
    HANDLE host_stream = nullptr;
    const HRESULT hr = st.fn_image_open(host_type, host_res, 0, 2, nullptr, &host_stream);
    if (FAILED(hr) || host_stream == nullptr) {
      REXLOG_WARN("Host NuiImageStreamOpen(type={}, res={}) failed ({:#x}); stream stays NO_DATA",
                  host_type, host_res, static_cast<rex::u32>(hr));
      return;
    }
    stream.host_handle = host_stream;
  }
  if (stream.guest_frame != 0) {
    return;  // host re-opened after a shutdown; guest objects already allocated
  }
  rex::u8* base = GuestBase();
  if (base == nullptr) {
    return;
  }
  stream.guest_frame = GuestAlloc(48);
  stream.guest_texture = GuestAlloc(64, 64);
  const rex::u32 vtable = AllocateGuestTextureVtable();
  stream.guest_pixels[0] = GuestAlloc(stream.buffer_size, 64);
  stream.guest_pixels[1] = GuestAlloc(stream.buffer_size, 64);
  if (stream.guest_frame == 0 || stream.guest_texture == 0 || vtable == 0 ||
      stream.guest_pixels[0] == 0 || stream.guest_pixels[1] == 0) {
    REXLOG_WARN("Guest image allocations failed for stream type={}; staying NO_DATA",
                stream.guest_type);
    stream.guest_frame = 0;
    stream.guest_texture = 0;
    return;
  }
  ZeroGuestRange(base, stream.guest_frame, 48);
  ZeroGuestRange(base, stream.guest_texture, 64);
  GuestWriteU32(base, stream.guest_texture + 0, vtable);
  GuestWriteU32(base, stream.guest_texture + 4, 1);
  GuestWriteU32(base, stream.guest_texture + 8, stream.width);
  GuestWriteU32(base, stream.guest_texture + 12, stream.height);
  GuestWriteU32(base, stream.guest_texture + 16, stream.pitch);
  GuestWriteU32(base, stream.guest_texture + 20, stream.buffer_size);
  GuestWriteU32(base, stream.guest_texture + 24, stream.guest_pixels[0]);
  GuestWriteU32(base, stream.guest_texture + 28, 0);
  // D3DFMT: X8R8G8B8 (22) for color, L16 (81) for depth. Reporting UNKNOWN (0) made
  // the guest upload the color buffer with the wrong pitch (striped photo glitch).
  GuestWriteU32(base, stream.guest_texture + 36, stream.guest_type == 1u ? 22u : 81u);
  REXLOG_INFO("Image stream {} armed (host=open, guest {}x{} @ {:#x})", stream.guest_type,
              stream.width, stream.height, stream.guest_texture);
#endif
}

}  // namespace

rex::u32 Initialize(rex::u32 flags) {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);

  st.init_time = std::chrono::steady_clock::now();
  st.last_virtual_frame = st.init_time - std::chrono::milliseconds(50);
  st.frame_number = 0;
  st.skeleton_flags = 0x2u;
  st.tracked_ids = {0u, 0u};
  st.image_streams.clear();
  st.last_hotplug_check_ms = 0;
  st.consecutive_real_errors = 0;
  st.logged_real_tracked = false;
  st.auto_skip_fired.store(false, std::memory_order_relaxed);
  st.auto_start_fired.store(false, std::memory_order_relaxed);
  st.auto_guide_fired.store(false, std::memory_order_relaxed);
  st.auto_settings_fired.store(false, std::memory_order_relaxed);
  st.f2_was_down.store(false, std::memory_order_relaxed);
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

#ifdef _WIN32
  if (TryActivateRealKinectLocked(st, flags, /*enable_skeleton=*/false)) {
    return 0u;
  }
#endif

  st.mode = NuiMode::kVirtualFallback;
  st.using_virtual.store(true, std::memory_order_release);
  REXLOG_INFO("No physical Kinect v1 detected; running Virtual Kinect fallback (guestFlags={:#x})",
              flags);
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
    st.is_overlay_open_cb = {};
  }
  std::lock_guard<std::mutex> lock(st.mutex);

#ifdef _WIN32
  if (st.mode == NuiMode::kRealKinectV1 && st.fn_shutdown) {
    st.fn_shutdown();
  }
  st.sensor_initialized = false;
#endif
  st.skeleton_enabled = false;
  st.mode = NuiMode::kUninitialized;
  st.using_virtual.store(true, std::memory_order_release);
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
  static std::atomic<rex::u32> next_stream_id{0x4B494E01u};
  rex::u32 handle = 0x4B494E00u;
  if (image_type == 1u) {
    handle = 0x4B494E01u;
  } else if (image_type == 4u) {
    handle = 0x4B494E02u;
  } else {
    handle = next_stream_id.fetch_add(1u);
  }
  if (out_handle) {
    *out_handle = handle;
  }
  REXLOG_INFO("NuiImageStreamOpen(type={}, res={}, flags={:#x}, limit={})", image_type, resolution,
              flags, frame_limit);

  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);
  ImageStreamState stream;
  stream.guest_handle = handle;
  stream.guest_type = image_type;
  stream.guest_res = resolution;
  // Guest geometry (MJ's CamTools opens): type 1 = COLOR 640x480 (res 2),
  // type 4 = DEPTH 320x240 (res 1) — same numbering as the SDK enums. Alpha.7/8 had
  // them swapped, which is why the end-of-song photo was striped and no silhouette showed.
  if (image_type == 1u) {
    stream.width = 640;
    stream.height = 480;
    stream.pitch = 640 * 4;  // X8R8G8B8
  } else if (image_type == 4u) {
    stream.width = 320;
    stream.height = 240;
    stream.pitch = 320 * 2;  // u16 depth+player
  } else {
    stream.width = 320;
    stream.height = 240;
    stream.pitch = 320 * 2;
  }
  stream.buffer_size = stream.pitch * stream.height;

  st.image_streams[handle] = stream;
  ArmImageStreamLocked(st.image_streams[handle]);
  return 0u;
}

rex::u32 GetNextImageFrame(rex::u32 guest_handle, rex::u32 /*wait_ms*/, rex::be_u32* out_frame_slot) {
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
#ifdef _WIN32
  if (stream.host_handle == nullptr || stream.guest_frame == 0 || !st.fn_image_get_next) {
    return kNuiErrFrameNoData;
  }

  const WinNuiImageFrame* host_frame = nullptr;
  HRESULT hr = st.fn_image_get_next(stream.host_handle, 0, &host_frame);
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

  rex::u8* base = GuestBase();
  const rex::u32 dst_addr = stream.guest_pixels[stream.pixel_swap];
  uint8_t* dst = rex::memory::GuestPtr<uint8_t*>(base, dst_addr);
  rex::u32 player_pixels = 0;

  if (stream.guest_type == 4u) {
    // DEPTH 320x240: host depth+player-index packed u16 (depth_mm<<3 | player) delivered
    // as the sensor gave it, byte-swapped to guest big-endian (Free-Riders does the same;
    // MJ's DepthRefine masks player index with &7 and depth with >>3 on the guest side).
    const uint16_t* src = reinterpret_cast<const uint16_t*>(locked.p_bits);
    const uint32_t src_pitch_px = locked.pitch / 2;
    for (uint32_t y = 0; y < stream.height; ++y) {
      uint16_t* row = reinterpret_cast<uint16_t*>(dst + y * stream.pitch);
      for (uint32_t x = 0; x < stream.width; ++x) {
        const uint16_t packed = src[y * src_pitch_px + x];
        if ((packed & 7u) != 0 && (packed >> 3) != 0) {
          ++player_pixels;
        }
        row[x] = static_cast<uint16_t>(__builtin_bswap16(packed));
      }
    }
  } else {
    // COLOR 640x480: host RGB32 (B,G,R,X) -> guest X8R8G8B8 big-endian u32, as Free-Riders.
    const uint8_t* src = locked.p_bits;
    const uint32_t src_pitch = static_cast<uint32_t>(locked.pitch);
    for (uint32_t y = 0; y < stream.height; ++y) {
      const uint8_t* srow = src + y * src_pitch;
      uint32_t* row = reinterpret_cast<uint32_t*>(dst + y * stream.pitch);
      for (uint32_t x = 0; x < stream.width; ++x) {
        const uint8_t* p = srow + x * 4;
        const uint32_t argb = 0xFF000000u | (static_cast<uint32_t>(p[2]) << 16) |
                              (static_cast<uint32_t>(p[1]) << 8) | p[0];
        row[x] = __builtin_bswap32(argb);
      }
    }
  }

  (void)texture->vtbl->unlock_rect(texture, 0);
  if (st.fn_image_release) {
    st.fn_image_release(stream.host_handle, host_frame);
  }

  const auto now = std::chrono::steady_clock::now();
  const auto elapsed_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(now - st.init_time).count();
  ++stream.frame_number;
  stream.pixel_swap ^= 1;
  stream.last_player_pixels = player_pixels;
  if (stream.guest_type == 4u) {
    st.current_depth_pixels.store(dst_addr, std::memory_order_release);
    st.current_depth_width.store(stream.width, std::memory_order_release);
  }

  // Refresh guest texture + frame objects for the buffer just filled.
  GuestWriteU32(base, stream.guest_texture + 24, dst_addr);
  GuestWriteU32(base, stream.guest_texture + 28, 0);
  auto* frame_ts = GuestAt<rex::be_i64>(base, stream.guest_frame + 0);
  *frame_ts = static_cast<rex::i64>(elapsed_ms);
  GuestWriteU32(base, stream.guest_frame + 8, stream.frame_number);
  GuestWriteU32(base, stream.guest_frame + 12, stream.guest_type);
  GuestWriteU32(base, stream.guest_frame + 16, stream.guest_res);
  GuestWriteU32(base, stream.guest_frame + 20, stream.guest_texture);
  GuestWriteU32(base, stream.guest_frame + 24, 0);
  GuestWriteU32(base, stream.guest_frame + 28, 0);
  GuestWriteU32(base, stream.guest_frame + 32, 0);
  GuestWriteU32(base, stream.guest_frame + 36, 0);

  *out_frame_slot = stream.guest_frame;

  if (!stream.logged_first) {
    stream.logged_first = true;
    REXLOG_INFO("First image frame delivered to guest (type={}, {}x{}, frame={})",
                stream.guest_type, stream.width, stream.height, stream.frame_number);
  }
  if (stream.guest_type == 4u && player_pixels > 0 &&
      elapsed_ms - stream.last_player_log_ms >= 5000) {
    stream.last_player_log_ms = elapsed_ms;
    REXLOG_INFO("Depth stream sees player pixels: {} (frame {})", player_pixels,
                stream.frame_number);
  }
  return 0u;
#else
  return kNuiErrFrameNoData;
#endif
}

rex::u32 ReleaseImageFrame(rex::u32 /*guest_handle*/, rex::u32 /*guest_frame*/) {
  // Double-buffered guest frames are recycled by the next GetNextImageFrame; nothing to free.
  return 0u;
}

rex::u32 CurrentDepthPixelsGuestAddr() {
  return State().current_depth_pixels.load(std::memory_order_acquire);
}

rex::u32 CurrentDepthWidth() {
  return State().current_depth_width.load(std::memory_order_acquire);
}

rex::u32 EnableSkeletonTracking(rex::u32 flags) {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);
  st.skeleton_flags = flags;

#ifdef _WIN32
  if (st.mode == NuiMode::kRealKinectV1 && st.fn_skeleton_enable) {
    const HRESULT hr = st.fn_skeleton_enable(nullptr, static_cast<DWORD>(flags));
    if (FAILED(hr)) {
      REXLOG_WARN("Real NuiSkeletonTrackingEnable({:#x}) failed ({:#x}); keeping Virtual fallback",
                  flags, static_cast<rex::u32>(hr));
      st.mode = NuiMode::kVirtualFallback;
      st.using_virtual.store(true, std::memory_order_release);
    }
  }
#endif
  st.skeleton_enabled = true;
  REXLOG_INFO("NuiSkeletonTrackingEnable(flags={:#x}) ready", flags);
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

#ifdef _WIN32
  if (st.mode == NuiMode::kRealKinectV1 && st.fn_set_tracked_skeletons) {
    DWORD ids[2] = {id0, id1};
    const HRESULT hr = st.fn_set_tracked_skeletons(ids);
    if (FAILED(hr)) {
      REXLOG_WARN("NuiSkeletonSetTrackedSkeletons({:#x}, {:#x}) failed ({:#x})", id0, id1,
                  static_cast<rex::u32>(hr));
    } else if (id0 != 0u || id1 != 0u) {
      static std::atomic_flag logged_nonzero;
      if (!logged_nonzero.test_and_set()) {
        REXLOG_INFO("NuiSkeletonSetTrackedSkeletons({:#x}, {:#x}) forwarded to Kinect10.dll", id0,
                    id1);
      }
    }
  }
#endif
  return 0u;
}

rex::u32 GetNextSkeletonFrame([[maybe_unused]] rex::u32 wait_ms, XboxNuiSkeletonFrame* out_frame) {
  if (!out_frame) {
    return 0x80070057u;  // E_INVALIDARG
  }

  auto& st = State();
  std::lock_guard<std::mutex> lock(st.mutex);

  if (st.mode == NuiMode::kUninitialized) {
    return kNuiErrFrameNoData;
  }

  const auto now = std::chrono::steady_clock::now();
  const auto elapsed_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(now - st.init_time).count();

#ifdef _WIN32
  if (st.mode == NuiMode::kVirtualFallback &&
      !st.force_virtual_kinect.load(std::memory_order_relaxed) &&
      elapsed_ms - st.last_hotplug_check_ms >= 2000) {
    st.last_hotplug_check_ms = elapsed_ms;
    TryActivateRealKinectLocked(st, 0u, /*enable_skeleton=*/true);
  }
#endif

  const bool use_virtual = st.force_virtual_kinect.load(std::memory_order_relaxed) ||
                           st.mode != NuiMode::kRealKinectV1;

#ifdef _WIN32
  if (!use_virtual && st.fn_skeleton_get_next_frame) {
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
      REXLOG_WARN("Real Kinect v1 stream lost ({:#x}); switching to Virtual Kinect fallback", hru);
      if (st.fn_shutdown) {
        st.fn_shutdown();
      }
      st.sensor_initialized = false;
      for (auto& entry : st.image_streams) {
        entry.second.host_handle = nullptr;  // invalid after NuiShutdown; re-armed on hot-plug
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
      st.real_detected_count.store(detected, std::memory_order_release);
      st.real_tracked_count.store(tracked, std::memory_order_release);
      if (detected > 0 && !st.logged_real_detected) {
        st.logged_real_detected = true;
        REXLOG_INFO("Real Kinect v1 sees a player: detected={}, tracked={}", detected, tracked);
      }
      if (tracked > 0 && !st.logged_real_tracked) {
        st.logged_real_tracked = true;
        REXLOG_INFO("Real Kinect v1 tracking player skeleton(s): tracked={}, detected={}", tracked,
                    detected);
      }
      ConvertWinFrameToXbox(win_frame, *out_frame, elapsed_ms, ++st.frame_number);
      const ActiveMenuSnapshot menu = QueryActiveButtons(st, now);
      {
        std::lock_guard<std::mutex> hud_lock(st.hud_mutex);
        st.hud_state = {};
        st.hud_state.active_virtual = false;
        st.hud_state.real_kinect_connected = true;
        st.hud_state.real_detected_count = detected;
        st.hud_state.real_tracked_count = tracked;
        st.hud_state.has_menu_buttons = !menu.left_buttons.empty() || !menu.right_buttons.empty();
        st.hud_state.on_main_menu = IsMainMenuSnapshot(menu);
        st.hud_state.active_left_count = static_cast<int>(menu.left_buttons.size());
        st.hud_state.active_right_count = static_cast<int>(menu.right_buttons.size());
      }
      static std::atomic_flag delivered_real;
      if (!delivered_real.test_and_set()) {
        REXLOG_INFO("First NuiSkeletonGetNextFrame delivered to guest (mode=RealKinectV1)");
      }
      return 0u;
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
  static std::atomic_flag delivered_virtual;
  if (!delivered_virtual.test_and_set()) {
    REXLOG_INFO("First NuiSkeletonGetNextFrame delivered to guest (mode=VirtualFallback)");
  }
  return 0u;
}

rex::u32 GetColorPixelCoordinatesFromDepthPixel(rex::u32 color_resolution,
                                                const rex::be_u32* view_area,
                                                rex::i32 depth_x, rex::i32 depth_y,
                                                [[maybe_unused]] rex::u32 depth_value,
                                                rex::be_i32* out_color_x,
                                                rex::be_i32* out_color_y) {
  if (!out_color_x || !out_color_y || color_resolution != 2u) {
    return 0x80070057u;  // E_INVALIDARG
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
  // Manual (HUD Saludar) and automatic (auto_skip_intro / auto_start_title) wave triggers
  // are honored in BOTH modes: in real mode they are the escape hatch when the game's own
  // wave-gesture evaluation does not fire (e.g. stuck on the intro video). Physical
  // key/mouse waving still only applies to Virtual Kinect (see IsUserWavingInput callers).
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
  if (IsUserWavingInput(/*allow_left_click=*/!hud_captured && !has_menu_buttons)) {
    st.last_wave_trigger_ms.store(elapsed_ms, std::memory_order_relaxed);
    return true;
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
  State().force_virtual_kinect.store(enabled, std::memory_order_relaxed);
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

void SetOpenSettingsCallback(std::function<void()> callback) {
  auto& st = State();
  std::lock_guard<std::mutex> lock(st.ui_cb_mutex);
  st.open_settings_cb = std::move(callback);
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

void SetHudPointerCaptured(bool captured) {
  State().hud_pointer_captured.store(captured, std::memory_order_relaxed);
}

void TriggerVirtualWaveNow() {
  auto& st = State();
  st.manual_wave_consume.store(true, std::memory_order_release);
  st.manual_wave_anim.store(true, std::memory_order_release);
  REXLOG_INFO("HUD button: triggered Virtual Wave gesture");
}

void TriggerGuidePauseNow() {
  auto& st = State();
  const rex::i64 init_ms = st.init_epoch_ms.load(std::memory_order_acquire);
  const rex::i64 now_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count();
  const rex::i64 elapsed_ms = (init_ms > 0) ? (now_ms - init_ms) : now_ms;
  const rex::i64 last_guide = st.last_guide_trigger_ms.load(std::memory_order_relaxed);
  if (elapsed_ms - last_guide < 400) {
    return;
  }
  st.last_guide_trigger_ms.store(elapsed_ms, std::memory_order_relaxed);
  if (auto* rt = REX_RUNTIME()) {
    rt->GetNotificationBroadcaster().BroadcastNotification(0x0006001Au, 0u);
    REXLOG_INFO("HUD button: triggered Guide/Pause gesture (XN_SYS_NUIPAUSE 0x0006001a)");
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

}  // namespace applehead::nui
