#include "kinect_v2_backend.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

#include <rex/logging/log_category.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace applehead::nui::v2 {

namespace {

#ifdef _WIN32

struct V2Vector4 {
  float x;
  float y;
  float z;
  float w;
};

struct V2CameraSpacePoint {
  float x;
  float y;
  float z;
};

struct V2Joint {
  int joint_type;
  V2CameraSpacePoint position;
  int tracking_state;
};

static_assert(sizeof(V2Vector4) == 16);
static_assert(sizeof(V2Joint) == 20);

constexpr int kV2JointCount = 25;
constexpr int kV2JointNeck = 2;
constexpr int kV2JointSpineShoulder = 20;
constexpr int kV2BodyCount = 6;
constexpr int kV2ColorFormatBgra = 3;
constexpr int kV2ColorWidth = 1920;
constexpr int kV2ColorHeight = 1080;
constexpr int kV2DepthWidth = 512;
constexpr int kV2DepthHeight = 424;

template <typename Fn>
Fn SlotFn(void* com_obj, size_t slot) {
  auto** vtbl = *reinterpret_cast<void***>(com_obj);
  return reinterpret_cast<Fn>(vtbl[slot]);
}

void SafeRelease(void* com_obj) {
  if (!com_obj) {
    return;
  }
  using FnRelease = ULONG(__stdcall*)(void*);
  SlotFn<FnRelease>(com_obj, 2)(com_obj);
}

HRESULT SensorOpen(void* sensor) {
  using Fn = HRESULT(__stdcall*)(void*);
  return SlotFn<Fn>(sensor, 6)(sensor);
}

HRESULT SensorClose(void* sensor) {
  using Fn = HRESULT(__stdcall*)(void*);
  return SlotFn<Fn>(sensor, 7)(sensor);
}

HRESULT SensorGetIsAvailable(void* sensor, BOOLEAN* out_avail) {
  using Fn = HRESULT(__stdcall*)(void*, BOOLEAN*);
  return SlotFn<Fn>(sensor, 9)(sensor, out_avail);
}

HRESULT SensorGetColorSource(void* sensor, void** out_src) {
  using Fn = HRESULT(__stdcall*)(void*, void**);
  return SlotFn<Fn>(sensor, 10)(sensor, out_src);
}

HRESULT SensorGetDepthSource(void* sensor, void** out_src) {
  using Fn = HRESULT(__stdcall*)(void*, void**);
  return SlotFn<Fn>(sensor, 11)(sensor, out_src);
}

HRESULT SensorGetBodySource(void* sensor, void** out_src) {
  using Fn = HRESULT(__stdcall*)(void*, void**);
  return SlotFn<Fn>(sensor, 12)(sensor, out_src);
}

HRESULT SensorGetBodyIndexSource(void* sensor, void** out_src) {
  using Fn = HRESULT(__stdcall*)(void*, void**);
  return SlotFn<Fn>(sensor, 13)(sensor, out_src);
}

HRESULT SourceOpenReader(void* src, size_t open_slot, void** out_reader) {
  using Fn = HRESULT(__stdcall*)(void*, void**);
  return SlotFn<Fn>(src, open_slot)(src, out_reader);
}

HRESULT ReaderAcquireLatestFrame(void* reader, void** out_frame) {
  using Fn = HRESULT(__stdcall*)(void*, void**);
  return SlotFn<Fn>(reader, 6)(reader, out_frame);
}

HRESULT BodyFrameGetAndRefreshBodyData(void* frame, UINT capacity, void** bodies) {
  using Fn = HRESULT(__stdcall*)(void*, UINT, void**);
  return SlotFn<Fn>(frame, 3)(frame, capacity, bodies);
}

HRESULT BodyFrameGetFloorClipPlane(void* frame, V2Vector4* plane) {
  using Fn = HRESULT(__stdcall*)(void*, V2Vector4*);
  return SlotFn<Fn>(frame, 4)(frame, plane);
}

HRESULT BodyFrameGetRelativeTime(void* frame, INT64* rel_time) {
  using Fn = HRESULT(__stdcall*)(void*, INT64*);
  return SlotFn<Fn>(frame, 5)(frame, rel_time);
}

HRESULT BodyGetJoints(void* body, UINT capacity, V2Joint* joints) {
  using Fn = HRESULT(__stdcall*)(void*, UINT, V2Joint*);
  return SlotFn<Fn>(body, 3)(body, capacity, joints);
}

HRESULT BodyGetClippedEdges(void* body, DWORD* edges) {
  using Fn = HRESULT(__stdcall*)(void*, DWORD*);
  return SlotFn<Fn>(body, 13)(body, edges);
}

HRESULT BodyGetTrackingId(void* body, UINT64* tracking_id) {
  using Fn = HRESULT(__stdcall*)(void*, UINT64*);
  return SlotFn<Fn>(body, 14)(body, tracking_id);
}

HRESULT BodyGetIsTracked(void* body, BOOLEAN* is_tracked) {
  using Fn = HRESULT(__stdcall*)(void*, BOOLEAN*);
  return SlotFn<Fn>(body, 15)(body, is_tracked);
}

HRESULT DepthFrameCopyToArray(void* frame, UINT capacity, UINT16* dst) {
  using Fn = HRESULT(__stdcall*)(void*, UINT, UINT16*);
  return SlotFn<Fn>(frame, 3)(frame, capacity, dst);
}

HRESULT BodyIndexFrameCopyToArray(void* frame, UINT capacity, BYTE* dst) {
  using Fn = HRESULT(__stdcall*)(void*, UINT, BYTE*);
  return SlotFn<Fn>(frame, 3)(frame, capacity, dst);
}

HRESULT ColorFrameCopyConvertedBgra(void* frame, UINT capacity, BYTE* dst) {
  using Fn = HRESULT(__stdcall*)(void*, UINT, BYTE*, int);
  return SlotFn<Fn>(frame, 7)(frame, capacity, dst, kV2ColorFormatBgra);
}

using FnGetDefaultKinectSensor = HRESULT(__stdcall*)(void**);

struct V2State {
  std::mutex mtx;
  HMODULE dll = nullptr;
  bool dll_load_attempted = false;
  FnGetDefaultKinectSensor fn_get_default = nullptr;

  void* sensor = nullptr;
  void* body_reader = nullptr;
  void* depth_reader = nullptr;
  void* body_index_reader = nullptr;
  void* color_reader = nullptr;
  bool active = false;

  std::chrono::steady_clock::time_point last_probe_tp{};
  int cached_probe_count = 0;
  std::chrono::steady_clock::time_point last_open_tp{};
  std::uint32_t frame_counter = 0;

  std::vector<std::uint8_t> raw_color_bgra;
  std::vector<std::uint16_t> raw_depth_mm;
  std::vector<std::uint8_t> raw_body_index;
  bool have_depth = false;
  bool have_body_index = false;
};

V2State& State() {
  static V2State s;
  return s;
}

bool EnsureDllLoadedLocked(V2State& st) {
  if (st.dll_load_attempted) {
    return st.dll != nullptr && st.fn_get_default != nullptr;
  }
  st.dll_load_attempted = true;
  st.dll = LoadLibraryW(L"Kinect20.dll");
  if (!st.dll) {
    return false;
  }
  st.fn_get_default = reinterpret_cast<FnGetDefaultKinectSensor>(
      reinterpret_cast<void*>(GetProcAddress(st.dll, "GetDefaultKinectSensor")));
  if (!st.fn_get_default) {
    FreeLibrary(st.dll);
    st.dll = nullptr;
    return false;
  }
  return true;
}

void ReleaseReadersLocked(V2State& st) {
  SafeRelease(st.body_reader);
  st.body_reader = nullptr;
  SafeRelease(st.depth_reader);
  st.depth_reader = nullptr;
  SafeRelease(st.body_index_reader);
  st.body_index_reader = nullptr;
  SafeRelease(st.color_reader);
  st.color_reader = nullptr;
  if (st.sensor) {
    (void)SensorClose(st.sensor);
    SafeRelease(st.sensor);
    st.sensor = nullptr;
  }
  st.active = false;
  st.have_depth = false;
  st.have_body_index = false;
}

bool AcquireAvailableSensorLocked(V2State& st, void** out_sensor) {
  *out_sensor = nullptr;
  if (!EnsureDllLoadedLocked(st)) {
    return false;
  }
  void* s = nullptr;
  if (FAILED(st.fn_get_default(&s)) || !s) {
    return false;
  }
  if (FAILED(SensorOpen(s))) {
    SafeRelease(s);
    return false;
  }
  BOOLEAN avail = FALSE;
  for (int attempt = 0; attempt < 5; ++attempt) {
    if (SUCCEEDED(SensorGetIsAvailable(s, &avail)) && avail) {
      break;
    }
    Sleep(15);
  }
  if (!avail) {
    (void)SensorClose(s);
    SafeRelease(s);
    return false;
  }
  *out_sensor = s;
  return true;
}

#endif

}

bool IsDllInstalled() {
#ifdef _WIN32
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  return EnsureDllLoadedLocked(st);
#else
  return false;
#endif
}

int ProbeSensorCount() {
#ifdef _WIN32
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  if (!EnsureDllLoadedLocked(st)) {
    return 0;
  }
  if (st.active && st.sensor) {
    BOOLEAN avail = FALSE;
    if (SUCCEEDED(SensorGetIsAvailable(st.sensor, &avail)) && avail) {
      st.cached_probe_count = 1;
      return 1;
    }
    st.cached_probe_count = 0;
    return 0;
  }
  const auto now = std::chrono::steady_clock::now();
  if (st.last_probe_tp.time_since_epoch().count() != 0 &&
      std::chrono::duration_cast<std::chrono::milliseconds>(now - st.last_probe_tp).count() < 2500) {
    return st.cached_probe_count;
  }
  st.last_probe_tp = now;

  void* s = nullptr;
  const bool ok = AcquireAvailableSensorLocked(st, &s);
  if (s) {
    (void)SensorClose(s);
    SafeRelease(s);
  }
  st.cached_probe_count = ok ? 1 : 0;
  return st.cached_probe_count;
#else
  return 0;
#endif
}

bool Initialize() {
#ifdef _WIN32
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  if (st.active) {
    return true;
  }
  const auto now = std::chrono::steady_clock::now();
  if (st.last_open_tp.time_since_epoch().count() != 0 &&
      std::chrono::duration_cast<std::chrono::milliseconds>(now - st.last_open_tp).count() < 2000) {
    return false;
  }
  st.last_open_tp = now;

  void* s = nullptr;
  if (!AcquireAvailableSensorLocked(st, &s)) {
    return false;
  }

  void* body_src = nullptr;
  void* body_reader = nullptr;
  if (SUCCEEDED(SensorGetBodySource(s, &body_src)) && body_src) {
    (void)SourceOpenReader(body_src, 8, &body_reader);
    SafeRelease(body_src);
  }
  if (!body_reader) {
    (void)SensorClose(s);
    SafeRelease(s);
    return false;
  }

  void* depth_src = nullptr;
  void* depth_reader = nullptr;
  if (SUCCEEDED(SensorGetDepthSource(s, &depth_src)) && depth_src) {
    (void)SourceOpenReader(depth_src, 7, &depth_reader);
    SafeRelease(depth_src);
  }

  void* bi_src = nullptr;
  void* bi_reader = nullptr;
  if (SUCCEEDED(SensorGetBodyIndexSource(s, &bi_src)) && bi_src) {
    (void)SourceOpenReader(bi_src, 7, &bi_reader);
    SafeRelease(bi_src);
  }

  void* color_src = nullptr;
  void* color_reader = nullptr;
  if (SUCCEEDED(SensorGetColorSource(s, &color_src)) && color_src) {
    (void)SourceOpenReader(color_src, 7, &color_reader);
    SafeRelease(color_src);
  }

  st.sensor = s;
  st.body_reader = body_reader;
  st.depth_reader = depth_reader;
  st.body_index_reader = bi_reader;
  st.color_reader = color_reader;
  st.active = true;
  st.frame_counter = 0;
  st.have_depth = false;
  st.have_body_index = false;
  st.cached_probe_count = 1;
  REXLOG_INFO("Kinect v2 sensor active (Kinect20.dll)");
  return true;
#else
  return false;
#endif
}

void Shutdown() {
#ifdef _WIN32
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  const bool was_active = st.active;
  ReleaseReadersLocked(st);
  if (was_active) {
    REXLOG_INFO("Kinect v2 sensor shut down");
  }
#endif
}

bool IsActive() {
#ifdef _WIN32
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  return st.active;
#else
  return false;
#endif
}

bool PollSkeletonFrame(WinNuiSkeletonFrame& out_frame, int& out_detected, int& out_tracked) {
  out_detected = 0;
  out_tracked = 0;
#ifdef _WIN32
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  if (!st.active || !st.sensor || !st.body_reader) {
    return false;
  }
  BOOLEAN avail = FALSE;
  if (FAILED(SensorGetIsAvailable(st.sensor, &avail)) || !avail) {
    ReleaseReadersLocked(st);
    st.cached_probe_count = 0;
    return false;
  }

  void* bframe = nullptr;
  if (FAILED(ReaderAcquireLatestFrame(st.body_reader, &bframe)) || !bframe) {
    return false;
  }

  out_frame = {};
  INT64 rel_time = 0;
  if (SUCCEEDED(BodyFrameGetRelativeTime(bframe, &rel_time))) {
    out_frame.liTimeStamp = static_cast<rex::i64>(rel_time / 10000);
  }
  out_frame.dwFrameNumber = ++st.frame_counter;
  V2Vector4 floor_plane{0.0f, 1.0f, 0.0f, 1.05f};
  (void)BodyFrameGetFloorClipPlane(bframe, &floor_plane);
  out_frame.vFloorClipPlane = {floor_plane.x, floor_plane.y, floor_plane.z, floor_plane.w};
  const float fl = std::sqrt(floor_plane.x * floor_plane.x + floor_plane.y * floor_plane.y +
                             floor_plane.z * floor_plane.z);
  if (fl > 0.01f) {
    out_frame.vNormalToGravity = {floor_plane.x / fl, floor_plane.y / fl, floor_plane.z / fl,
                                  0.0f};
  } else {
    out_frame.vFloorClipPlane = {0.0f, 1.0f, 0.0f, 1.05f};
    out_frame.vNormalToGravity = {0.0f, 1.0f, 0.0f, 0.0f};
  }

  void* bodies[kV2BodyCount] = {};
  if (SUCCEEDED(BodyFrameGetAndRefreshBodyData(bframe, kV2BodyCount, bodies))) {
    int dst_slot = 0;
    for (int i = 0; i < kV2BodyCount; ++i) {
      if (!bodies[i]) {
        continue;
      }
      BOOLEAN is_tracked = FALSE;
      if (SUCCEEDED(BodyGetIsTracked(bodies[i], &is_tracked)) && is_tracked) {
        V2Joint joints[kV2JointCount] = {};
        if (SUCCEEDED(BodyGetJoints(bodies[i], kV2JointCount, joints))) {
          UINT64 tid = 0;
          (void)BodyGetTrackingId(bodies[i], &tid);
          DWORD clipped = 0;
          (void)BodyGetClippedEdges(bodies[i], &clipped);

          WinNuiSkeletonData& dst = out_frame.SkeletonData[dst_slot];
          dst.eTrackingState = 2u;
          dst.dwTrackingID = static_cast<rex::u32>((tid ^ (tid >> 32)) | 1u);
          dst.dwEnrollmentIndex = 0u;
          dst.dwUserIndex = static_cast<rex::u32>(dst_slot);
          dst.dwQualityFlags = static_cast<rex::u32>(clipped);
          dst.Position = {joints[0].position.x, joints[0].position.y, joints[0].position.z, 1.0f};

          for (int j = 0; j < 20; ++j) {
            const int src_idx =
                (j == 2)
                    ? ((joints[kV2JointSpineShoulder].tracking_state > 0) ? kV2JointSpineShoulder
                                                                         : kV2JointNeck)
                    : j;
            dst.SkeletonPositions[j] = {joints[src_idx].position.x, joints[src_idx].position.y,
                                        joints[src_idx].position.z, 1.0f};
            dst.eSkeletonPositionTrackingState[j] =
                static_cast<rex::u32>(std::clamp(joints[src_idx].tracking_state, 0, 2));
          }
          ++dst_slot;
          ++out_detected;
          ++out_tracked;
        }
      }
      SafeRelease(bodies[i]);
      bodies[i] = nullptr;
    }
  }

  SafeRelease(bframe);
  return true;
#else
  (void)out_frame;
  return false;
#endif
}

bool PollColorFrame640x480Bgra(std::vector<std::uint8_t>& out_bgra) {
#ifdef _WIN32
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  if (!st.active || !st.color_reader) {
    return false;
  }
  void* cframe = nullptr;
  if (FAILED(ReaderAcquireLatestFrame(st.color_reader, &cframe)) || !cframe) {
    return false;
  }
  const size_t full_bytes = static_cast<size_t>(kV2ColorWidth) * kV2ColorHeight * 4u;
  if (st.raw_color_bgra.size() != full_bytes) {
    st.raw_color_bgra.resize(full_bytes);
  }
  const HRESULT hr = ColorFrameCopyConvertedBgra(
      cframe, static_cast<UINT>(full_bytes), st.raw_color_bgra.data());
  SafeRelease(cframe);
  if (FAILED(hr)) {
    return false;
  }

  out_bgra.resize(640u * 480u * 4u);
  constexpr int crop_x0 = (kV2ColorWidth - 1440) / 2;
  for (int dy = 0; dy < 480; ++dy) {
    const int sy = (dy * kV2ColorHeight) / 480;
    const uint8_t* srow = st.raw_color_bgra.data() + static_cast<size_t>(sy) * kV2ColorWidth * 4u;
    uint8_t* drow = out_bgra.data() + static_cast<size_t>(dy) * 640u * 4u;
    for (int dx = 0; dx < 640; ++dx) {
      const int sx = crop_x0 + (dx * 1440) / 640;
      std::memcpy(drow + static_cast<size_t>(dx) * 4u,
                  srow + static_cast<size_t>(sx) * 4u, 4u);
    }
  }
  return true;
#else
  (void)out_bgra;
  return false;
#endif
}

bool PollDepthAndPlayer320x240(std::vector<std::uint16_t>& out_packed) {
#ifdef _WIN32
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  if (!st.active || !st.depth_reader) {
    return false;
  }
  const size_t px_count = static_cast<size_t>(kV2DepthWidth) * kV2DepthHeight;
  if (st.raw_depth_mm.size() != px_count) {
    st.raw_depth_mm.assign(px_count, 0u);
  }
  if (st.raw_body_index.size() != px_count) {
    st.raw_body_index.assign(px_count, 0xFFu);
  }

  bool got_new = false;
  void* dframe = nullptr;
  if (SUCCEEDED(ReaderAcquireLatestFrame(st.depth_reader, &dframe)) && dframe) {
    if (SUCCEEDED(DepthFrameCopyToArray(dframe, static_cast<UINT>(px_count),
                                        st.raw_depth_mm.data()))) {
      st.have_depth = true;
      got_new = true;
    }
    SafeRelease(dframe);
  }

  if (st.body_index_reader) {
    void* biframe = nullptr;
    if (SUCCEEDED(ReaderAcquireLatestFrame(st.body_index_reader, &biframe)) && biframe) {
      if (SUCCEEDED(BodyIndexFrameCopyToArray(biframe, static_cast<UINT>(px_count),
                                              st.raw_body_index.data()))) {
        st.have_body_index = true;
      }
      SafeRelease(biframe);
    }
  }

  if (!got_new || !st.have_depth) {
    return false;
  }

  out_packed.resize(320u * 240u);
  for (int dy = 0; dy < 240; ++dy) {
    const int sy = (dy * kV2DepthHeight) / 240;
    const size_t sbase = static_cast<size_t>(sy) * kV2DepthWidth;
    for (int dx = 0; dx < 320; ++dx) {
      const int sx = (dx * kV2DepthWidth) / 320;
      const uint16_t dmm = st.raw_depth_mm[sbase + static_cast<size_t>(sx)];
      const uint8_t bidx = st.have_body_index ? st.raw_body_index[sbase + static_cast<size_t>(sx)]
                                              : 0xFFu;
      const uint16_t player = (bidx < 6u) ? static_cast<uint16_t>(bidx + 1u) : 0u;
      const uint16_t clamped = static_cast<uint16_t>(std::min<uint16_t>(dmm, 8191u));
      out_packed[static_cast<size_t>(dy * 320 + dx)] =
          static_cast<uint16_t>((clamped << 3) | (player & 7u));
    }
  }
  return true;
#else
  (void)out_packed;
  return false;
#endif
}

}
