#include "webcam_tracker.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <rex/logging/log_category.h>

#include <onnxruntime_c_api.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#elif defined(__linux__)
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <dlfcn.h>
#endif

namespace applehead::nui::webcam {

namespace {

constexpr int kCamW = 640;
constexpr int kCamH = 480;
constexpr int kMaskW = 320;
constexpr int kMaskH = 240;

#ifdef _WIN32
constexpr GUID kMfDevSourceType = {
    0xc60ac5fe, 0x252a, 0x478f, {0xa0, 0xef, 0xbc, 0x8f, 0xa5, 0xf7, 0xca, 0xd3}};
constexpr GUID kMfVidCapGuid = {
    0x8ac3587a, 0x4ae7, 0x42d8, {0x99, 0xe0, 0x0a, 0x60, 0x13, 0xee, 0xf9, 0x0f}};
constexpr GUID kMfFriendlyName = {
    0x60d0e559, 0x52f8, 0x4fa2, {0xbb, 0xce, 0xac, 0xdb, 0x34, 0xa8, 0xec, 0x01}};
constexpr GUID kMfMediaTypeVideo = {
    0x73646976, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
constexpr GUID kMfMtMajorType = {
    0x48eba18e, 0xf8c9, 0x4687, {0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f}};
constexpr GUID kMfMtSubtype = {
    0xf7e34c9a, 0x42e8, 0x4714, {0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5}};
constexpr GUID kMfMtFrameSize = {
    0x1652c33d, 0xd6b2, 0x4012, {0xb8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xa3, 0x7d}};
constexpr GUID kMfFmtRgb32 = {
    22u, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
constexpr GUID kMfFmtYuy2 = {
    0x32595559u, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
constexpr GUID kMfFmtNv12 = {
    0x3231564Eu, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
constexpr GUID kMfEnableVidProc = {
    0xfb394f3d, 0xccf1, 0x42ee, {0xbb, 0xb3, 0xf9, 0xb8, 0x45, 0xd5, 0x68, 0x1d}};
constexpr GUID kMfMtDefaultStride = {
    0x644b4e48, 0x1e02, 0x4516, {0xb0, 0xeb, 0xc0, 0x1c, 0xa9, 0xd4, 0x9a, 0xc6}};

using FnMFStartup = HRESULT(STDAPICALLTYPE*)(ULONG, DWORD);
using FnMFShutdown = HRESULT(STDAPICALLTYPE*)();
using FnMFCreateAttributes = HRESULT(STDAPICALLTYPE*)(IMFAttributes**, UINT32);
using FnMFEnumDeviceSources = HRESULT(STDAPICALLTYPE*)(IMFAttributes*, IMFActivate***, UINT32*);
using FnMFCreateSourceReaderFromMediaSource =
    HRESULT(STDAPICALLTYPE*)(IMFMediaSource*, IMFAttributes*, IMFSourceReader**);

struct LegacyJoint {
  float x;
  float y;
  float z;
  float confidence;
};

#pragma pack(push, 4)
struct LegacyPoseHeader {
  std::uint32_t magic;
  std::uint32_t version;
  volatile std::uint32_t seq;
  std::uint32_t tracked;
  std::uint64_t timestamp_ms;
};
struct LegacyPoseV1 {
  LegacyPoseHeader hdr;
  LegacyJoint joints[20];
};
struct LegacyPoseV2 {
  LegacyPoseHeader hdr;
  LegacyJoint joints[2][20];
};
struct LegacyImageHeader {
  std::uint32_t magic;
  std::uint32_t version;
  volatile std::uint32_t seq;
  std::uint32_t tracked;
  std::uint32_t width;
  std::uint32_t height;
  std::uint64_t timestamp_ms;
};
#pragma pack(pop)

static_assert(sizeof(LegacyPoseV1) == 344);
static_assert(sizeof(LegacyPoseV2) == 664);

constexpr std::uint32_t kLegacyPoseMagicV1 = 0x3150444Au;
constexpr std::uint32_t kLegacyPoseMagicV2 = 0x3250444Au;
constexpr std::uint32_t kLegacyImgMagicV1 = 0x31494D4Au;
constexpr std::uint32_t kLegacyImgMagicV2 = 0x32494D4Au;
#endif

struct OnnxState {
  bool load_attempted = false;
  bool ready = false;
#ifdef _WIN32
  HMODULE dll = nullptr;
#else
  void* dll = nullptr;
#endif
  const OrtApi* api = nullptr;
  OrtEnv* env = nullptr;
  OrtSessionOptions* opts = nullptr;
  OrtSession* session = nullptr;
  OrtMemoryInfo* mem_info = nullptr;
  OrtAllocator* allocator = nullptr;
  std::string input_name;
  std::string output_name;
  ONNXTensorElementDataType input_elem_type = ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32;
  int input_h = 256;
  int input_w = 256;
  bool input_nchw = false;
};

struct PlayerSmoothedPose {
  bool valid = false;
  std::chrono::steady_clock::time_point last_valid_tp{};
  std::array<std::array<float, 3>, 20> joints{};
  std::array<std::uint8_t, 20> tracked{};
  float torso_x = 0.0f;
  float torso_y = 0.0f;
};

struct TrackerState {
  std::mutex cfg_mtx;
  std::filesystem::path data_root;
  std::filesystem::path exe_dir;
  int preferred_camera_index = 0;

  std::mutex cam_list_mtx;
  std::chrono::steady_clock::time_point last_cam_probe_tp{};
  std::vector<std::string> cached_cameras;

  std::atomic<bool> running{false};
  std::atomic<bool> ai_ready{false};
  std::atomic<bool> legacy_active{false};
  std::atomic<int> active_backend{static_cast<int>(WebcamBackendKind::kNone)};
  std::thread worker;

  std::mutex ai_mtx;
  OnnxState ort{};

  std::mutex frame_mtx;
  std::vector<std::uint8_t> latest_color_bgra;
  std::vector<std::uint16_t> latest_depth_packed;
  WinNuiSkeletonFrame latest_skel{};
  int latest_detected = 0;
  int latest_tracked = 0;
  bool has_color = false;
  bool has_depth = false;
  bool has_skel = false;
  std::uint32_t frame_num = 0;

  std::array<PlayerSmoothedPose, 2> smoothed{};
  std::vector<float> bg_luma;
  std::uint32_t motion_frames = 0;

#ifdef _WIN32
  HANDLE legacy_pose_map = nullptr;
  const void* legacy_pose_view = nullptr;
  bool legacy_pose_is_v2 = false;
  std::uint32_t last_legacy_pose_seq = 0;
  std::chrono::steady_clock::time_point last_legacy_seen_tp{};

  HANDLE legacy_img_map = nullptr;
  const void* legacy_img_view = nullptr;
  bool legacy_img_is_v2 = false;
  std::uint32_t last_legacy_img_seq = 0;
#endif
};

TrackerState& State() {
  static TrackerState s;
  return s;
}

inline std::uint8_t ClampByte(int v) {
  return static_cast<std::uint8_t>(std::clamp(v, 0, 255));
}

inline void YuvToBgr(int y, int u, int v, std::uint8_t* dst_bgra) {
  const int c = y - 16;
  const int d = u - 128;
  const int e = v - 128;
  const int r = (298 * c + 409 * e + 128) >> 8;
  const int g = (298 * c - 100 * d - 208 * e + 128) >> 8;
  const int b = (298 * c + 516 * d + 128) >> 8;
  dst_bgra[0] = ClampByte(b);
  dst_bgra[1] = ClampByte(g);
  dst_bgra[2] = ClampByte(r);
  dst_bgra[3] = 255u;
}

void ReleaseOnnxLocked(OnnxState& ort) {
  if (ort.api) {
    if (ort.mem_info) {
      ort.api->ReleaseMemoryInfo(ort.mem_info);
      ort.mem_info = nullptr;
    }
    if (ort.session) {
      ort.api->ReleaseSession(ort.session);
      ort.session = nullptr;
    }
    if (ort.opts) {
      ort.api->ReleaseSessionOptions(ort.opts);
      ort.opts = nullptr;
    }
    if (ort.env) {
      ort.api->ReleaseEnv(ort.env);
      ort.env = nullptr;
    }
  }
  if (ort.dll) {
#ifdef _WIN32
    FreeLibrary(ort.dll);
#else
    dlclose(ort.dll);
#endif
    ort.dll = nullptr;
  }
  ort.api = nullptr;
  ort.allocator = nullptr;
  ort.ready = false;
}

std::filesystem::path FindFirstExisting(const std::vector<std::filesystem::path>& candidates) {
  std::error_code ec;
  for (const auto& p : candidates) {
    if (!p.empty() && std::filesystem::is_regular_file(p, ec)) {
      return p;
    }
  }
  return {};
}

bool EnsureOnnxLoadedLocked(TrackerState& st) {
  if (st.ort.ready) {
    return true;
  }
  if (st.ort.load_attempted) {
    return false;
  }
  st.ort.load_attempted = true;

  std::filesystem::path data_dir;
  std::filesystem::path exe_dir;
  {
    std::lock_guard<std::mutex> lk(st.cfg_mtx);
    data_dir = st.data_root;
    exe_dir = st.exe_dir;
  }

#ifdef _WIN32
  const char* lib_base = "onnxruntime.dll";
#elif defined(__APPLE__)
  const char* lib_base = "libonnxruntime.dylib";
#else
  const char* lib_base = "libonnxruntime.so";
#endif

  const std::filesystem::path lib_path = FindFirstExisting({
      data_dir / "webcam_ai" / lib_base,
      exe_dir / "webcam_ai" / lib_base,
      exe_dir / lib_base,
  });
  const std::filesystem::path model_path = FindFirstExisting({
      data_dir / "webcam_ai" / "movenet_multipose_lightning.onnx",
      data_dir / "webcam_ai" / "MoveNet_MultiPose_Lightning_256.onnx",
      exe_dir / "webcam_ai" / "movenet_multipose_lightning.onnx",
      exe_dir / "webcam_ai" / "MoveNet_MultiPose_Lightning_256.onnx",
  });

  if (model_path.empty()) {
    return false;
  }

#ifdef _WIN32
  st.ort.dll = lib_path.empty() ? LoadLibraryW(L"onnxruntime.dll")
                                : LoadLibraryW(lib_path.c_str());
  auto get_api_base =
      st.ort.dll ? reinterpret_cast<const OrtApiBase*(ORT_API_CALL*)(void)>(
                       reinterpret_cast<void*>(GetProcAddress(st.ort.dll, "OrtGetApiBase")))
                 : nullptr;
#else
  st.ort.dll = dlopen(lib_path.empty() ? lib_base : lib_path.c_str(), RTLD_LAZY);
  auto get_api_base =
      st.ort.dll ? reinterpret_cast<const OrtApiBase*(ORT_API_CALL*)(void)>(
                       dlsym(st.ort.dll, "OrtGetApiBase"))
                 : nullptr;
#endif
  if (!get_api_base) {
    ReleaseOnnxLocked(st.ort);
    return false;
  }

  const OrtApiBase* base = get_api_base();
  if (!base) {
    ReleaseOnnxLocked(st.ort);
    return false;
  }
  const OrtApi* api = base->GetApi(ORT_API_VERSION);
  if (!api) {
    for (uint32_t ver = 20; ver >= 16; --ver) {
      api = base->GetApi(ver);
      if (api) {
        break;
      }
    }
  }
  if (!api) {
    ReleaseOnnxLocked(st.ort);
    return false;
  }
  st.ort.api = api;

  auto check_status = [&](OrtStatus* s) -> bool {
    if (!s) {
      return true;
    }
    const char* msg = api->GetErrorMessage(s);
    REXLOG_WARN("ONNX Runtime error: {}", msg ? msg : "unknown");
    api->ReleaseStatus(s);
    return false;
  };

  if (!check_status(api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "AppleheadWebcam", &st.ort.env)) ||
      !check_status(api->CreateSessionOptions(&st.ort.opts))) {
    ReleaseOnnxLocked(st.ort);
    return false;
  }
  (void)check_status(api->SetIntraOpNumThreads(st.ort.opts, 2));

#ifdef _WIN32
  const std::wstring wmodel = model_path.wstring();
  if (!check_status(api->CreateSession(st.ort.env, wmodel.c_str(), st.ort.opts, &st.ort.session))) {
    ReleaseOnnxLocked(st.ort);
    return false;
  }
#else
  const std::string smodel = model_path.string();
  if (!check_status(api->CreateSession(st.ort.env, smodel.c_str(), st.ort.opts, &st.ort.session))) {
    ReleaseOnnxLocked(st.ort);
    return false;
  }
#endif

  if (!check_status(api->GetAllocatorWithDefaultOptions(&st.ort.allocator)) ||
      !check_status(api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault,
                                             &st.ort.mem_info))) {
    ReleaseOnnxLocked(st.ort);
    return false;
  }

  char* in_name = nullptr;
  char* out_name = nullptr;
  if (!check_status(api->SessionGetInputName(st.ort.session, 0, st.ort.allocator, &in_name)) ||
      !check_status(api->SessionGetOutputName(st.ort.session, 0, st.ort.allocator, &out_name))) {
    if (in_name) (void)api->AllocatorFree(st.ort.allocator, in_name);
    if (out_name) (void)api->AllocatorFree(st.ort.allocator, out_name);
    ReleaseOnnxLocked(st.ort);
    return false;
  }
  st.ort.input_name = in_name ? in_name : "input";
  st.ort.output_name = out_name ? out_name : "output_0";
  if (in_name) (void)api->AllocatorFree(st.ort.allocator, in_name);
  if (out_name) (void)api->AllocatorFree(st.ort.allocator, out_name);

  OrtTypeInfo* tinfo = nullptr;
  if (check_status(api->SessionGetInputTypeInfo(st.ort.session, 0, &tinfo)) && tinfo) {
    const OrtTensorTypeAndShapeInfo* tshape = nullptr;
    if (check_status(api->CastTypeInfoToTensorInfo(tinfo, &tshape)) && tshape) {
      ONNXTensorElementDataType etype = ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32;
      if (check_status(api->GetTensorElementType(tshape, &etype))) {
        st.ort.input_elem_type = etype;
      }
      size_t ndims = 0;
      if (check_status(api->GetDimensionsCount(tshape, &ndims)) && ndims == 4) {
        std::array<int64_t, 4> dims{};
        if (check_status(api->GetDimensions(tshape, dims.data(), 4))) {
          if (dims[1] == 3) {
            st.ort.input_nchw = true;
            st.ort.input_h = (dims[2] > 32) ? static_cast<int>(dims[2]) : 256;
            st.ort.input_w = (dims[3] > 32) ? static_cast<int>(dims[3]) : 256;
          } else {
            st.ort.input_nchw = false;
            st.ort.input_h = (dims[1] > 32) ? static_cast<int>(dims[1]) : 256;
            st.ort.input_w = (dims[2] > 32) ? static_cast<int>(dims[2]) : 256;
          }
        }
      }
    }
    api->ReleaseTypeInfo(tinfo);
  }

  st.ort.ready = true;
  st.ai_ready.store(true, std::memory_order_release);
  REXLOG_INFO("Webcam MoveNet AI active (type={}, {}x{}, {})",
              static_cast<int>(st.ort.input_elem_type), st.ort.input_w, st.ort.input_h,
              st.ort.input_nchw ? "NCHW" : "NHWC");
  return true;
}

void DrawThickDisk(std::vector<std::uint8_t>& mask, int w, int h, float cx, float cy, float r,
                   std::uint8_t val) {
  const int x0 = std::max(0, static_cast<int>(std::floor(cx - r)));
  const int x1 = std::min(w - 1, static_cast<int>(std::ceil(cx + r)));
  const int y0 = std::max(0, static_cast<int>(std::floor(cy - r)));
  const int y1 = std::min(h - 1, static_cast<int>(std::ceil(cy + r)));
  const float r2 = r * r;
  for (int y = y0; y <= y1; ++y) {
    const float dy = static_cast<float>(y) - cy;
    for (int x = x0; x <= x1; ++x) {
      const float dx = static_cast<float>(x) - cx;
      if (dx * dx + dy * dy <= r2) {
        mask[static_cast<size_t>(y * w + x)] = val;
      }
    }
  }
}

void DrawCapsule(std::vector<std::uint8_t>& mask, int w, int h, float x0, float y0, float x1,
                 float y1, float r, std::uint8_t val) {
  const float dist = std::hypot(x1 - x0, y1 - y0);
  const int steps = std::max(1, static_cast<int>(std::ceil(dist / std::max(1.5f, r * 0.45f))));
  for (int i = 0; i <= steps; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(steps);
    DrawThickDisk(mask, w, h, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, r, val);
  }
}

void RasterizeSkeletonMask(const std::array<std::array<float, 2>, 17>& kp_norm,
                           const std::array<float, 17>& kp_score, bool mirror_display,
                           std::vector<std::uint8_t>& mask, std::uint8_t player_val) {
  auto pt = [&](int idx, float& ox, float& oy) -> bool {
    if (kp_score[static_cast<size_t>(idx)] < 0.14f) {
      return false;
    }
    const float nx = mirror_display ? (1.0f - kp_norm[static_cast<size_t>(idx)][0])
                                    : kp_norm[static_cast<size_t>(idx)][0];
    const float ny = kp_norm[static_cast<size_t>(idx)][1];
    ox = nx * static_cast<float>(kMaskW);
    oy = ny * static_cast<float>(kMaskH);
    return true;
  };

  float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
  constexpr std::array<std::pair<int, int>, 14> bones = {{
      {5, 6}, {5, 11}, {6, 12}, {11, 12}, {5, 7}, {7, 9}, {6, 8},
      {8, 10}, {11, 13}, {13, 15}, {12, 14}, {14, 16}, {5, 12}, {6, 11},
  }};
  for (const auto& [a, b] : bones) {
    if (pt(a, x0, y0) && pt(b, x1, y1)) {
      const float r = (a >= 5 && b <= 12 && a <= 6) ? 14.0f : 8.5f;
      DrawCapsule(mask, kMaskW, kMaskH, x0, y0, x1, y1, r, player_val);
    }
  }
  if (pt(0, x0, y0)) {
    DrawThickDisk(mask, kMaskW, kMaskH, x0, y0 - 4.0f, 16.0f, player_val);
  }
}

void MapMoveNetToKinect20(const std::array<std::array<float, 2>, 17>& kp_xy,
                          const std::array<float, 17>& kp_sc, PlayerSmoothedPose& smooth,
                          WinNuiSkeletonData& out_skel, int slot_idx) {
  float sh_lx = kp_xy[5][0], sh_ly = kp_xy[5][1];
  float sh_rx = kp_xy[6][0], sh_ry = kp_xy[6][1];
  float hip_lx = kp_xy[11][0], hip_ly = kp_xy[11][1];
  float hip_rx = kp_xy[12][0], hip_ry = kp_xy[12][1];

  const float sh_cx = 0.5f * (sh_lx + sh_rx);
  const float sh_cy = 0.5f * (sh_ly + sh_ry);
  const float hip_cx = 0.5f * (hip_lx + hip_rx);
  const float hip_cy = 0.5f * (hip_ly + hip_ry);
  const float torso_px = std::max(0.06f, std::hypot(sh_cx - hip_cx, sh_cy - hip_cy));
  const float scale_m = 0.50f / torso_px;
  const float origin_x = hip_cx;
  const float origin_y = hip_cy;

  auto to_kinect = [&](float nx, float ny, float& ox, float& oy, float& oz) {
    ox = (origin_x - nx) * scale_m + ((origin_x - 0.5f) * -1.4f);
    oy = (origin_y - ny) * scale_m - 0.12f;
    oz = 2.45f;
  };

  std::array<std::array<float, 3>, 20> raw{};
  std::array<std::uint8_t, 20> raw_tr{};

  auto set_from_kp = [&](int dst_idx, int src_kp) {
    to_kinect(kp_xy[src_kp][0], kp_xy[src_kp][1], raw[dst_idx][0], raw[dst_idx][1],
              raw[dst_idx][2]);
    raw_tr[dst_idx] = (kp_sc[src_kp] >= 0.28f) ? 2u : ((kp_sc[src_kp] >= 0.10f) ? 1u : 0u);
  };

  auto set_mid = [&](int dst_idx, float nx, float ny, float min_sc) {
    to_kinect(nx, ny, raw[dst_idx][0], raw[dst_idx][1], raw[dst_idx][2]);
    raw_tr[dst_idx] = (min_sc >= 0.22f) ? 2u : ((min_sc >= 0.08f) ? 1u : 0u);
  };

  set_mid(0, hip_cx, hip_cy, std::min(kp_sc[11], kp_sc[12]));
  set_mid(2, sh_cx, sh_cy, std::min(kp_sc[5], kp_sc[6]));
  set_mid(1, hip_cx + (sh_cx - hip_cx) * 0.52f, hip_cy + (sh_cy - hip_cy) * 0.52f,
          std::min(kp_sc[5], kp_sc[11]));
  if (kp_sc[3] >= 0.15f && kp_sc[4] >= 0.15f) {
    const float ex = 0.5f * (kp_xy[3][0] + kp_xy[4][0]);
    const float ey = 0.5f * (kp_xy[3][1] + kp_xy[4][1]);
    set_mid(3, 0.5f * (ex + kp_xy[0][0]), 0.5f * (ey + kp_xy[0][1]), kp_sc[0]);
  } else {
    set_from_kp(3, 0);
  }

  set_from_kp(4, 5);
  set_from_kp(5, 7);
  set_from_kp(6, 9);
  for (int c = 0; c < 3; ++c) {
    raw[7][c] = raw[6][c] + (raw[6][c] - raw[5][c]) * 0.24f;
  }
  raw_tr[7] = raw_tr[6];

  set_from_kp(8, 6);
  set_from_kp(9, 8);
  set_from_kp(10, 10);
  for (int c = 0; c < 3; ++c) {
    raw[11][c] = raw[10][c] + (raw[10][c] - raw[9][c]) * 0.24f;
  }
  raw_tr[11] = raw_tr[10];

  set_from_kp(12, 11);
  set_from_kp(13, 13);
  set_from_kp(14, 15);
  raw[15] = {raw[14][0], raw[14][1] - 0.05f, raw[14][2] - 0.06f};
  raw_tr[15] = raw_tr[14];

  set_from_kp(16, 12);
  set_from_kp(17, 14);
  set_from_kp(18, 16);
  raw[19] = {raw[18][0], raw[18][1] - 0.05f, raw[18][2] - 0.06f};
  raw_tr[19] = raw_tr[18];

  for (int j = 0; j < 20; ++j) {
    const bool fast_joint = (j == 6 || j == 7 || j == 10 || j == 11 || j == 14 || j == 15 ||
                             j == 18 || j == 19);
    const float alpha = fast_joint ? 0.65f : 0.42f;
    if (!smooth.valid) {
      smooth.joints[j] = raw[j];
      smooth.tracked[j] = raw_tr[j];
    } else if (raw_tr[j] > 0u) {
      for (int c = 0; c < 3; ++c) {
        smooth.joints[j][c] = smooth.joints[j][c] * (1.0f - alpha) + raw[j][c] * alpha;
      }
      smooth.tracked[j] = raw_tr[j];
    } else {
      smooth.tracked[j] = 1u;
    }
  }
  smooth.valid = true;
  smooth.last_valid_tp = std::chrono::steady_clock::now();
  smooth.torso_x = smooth.joints[0][0];
  smooth.torso_y = smooth.joints[0][1];

  out_skel = {};
  out_skel.eTrackingState = 2u;
  out_skel.dwTrackingID = static_cast<rex::u32>(slot_idx + 101);
  out_skel.dwEnrollmentIndex = 0u;
  out_skel.dwUserIndex = static_cast<rex::u32>(slot_idx);
  out_skel.Position = {smooth.joints[0][0], smooth.joints[0][1], smooth.joints[0][2], 1.0f};
  for (int j = 0; j < 20; ++j) {
    out_skel.SkeletonPositions[j] = {smooth.joints[j][0], smooth.joints[j][1],
                                     smooth.joints[j][2], 1.0f};
    out_skel.eSkeletonPositionTrackingState[j] = smooth.tracked[j];
  }
}

bool RunMoveNetOnFrame(TrackerState& st, const std::vector<std::uint8_t>& bgra_unmirrored,
                       WinNuiSkeletonFrame& out_frame, int& out_detected, int& out_tracked,
                       std::vector<std::uint16_t>& out_depth_packed) {
  OnnxState ort_copy{};
  {
    std::lock_guard<std::mutex> lk(st.ai_mtx);
    if (!EnsureOnnxLoadedLocked(st)) {
      return false;
    }
    ort_copy = st.ort;
  }

  const int ih = ort_copy.input_h;
  const int iw = ort_copy.input_w;
  const size_t npx = static_cast<size_t>(ih) * iw;
  const size_t elem_count = npx * 3u;

  std::vector<int32_t> buf_i32;
  std::vector<uint8_t> buf_u8;
  std::vector<float> buf_f32;
  void* raw_in_ptr = nullptr;
  size_t raw_in_bytes = 0;

  if (ort_copy.input_elem_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8) {
    buf_u8.resize(elem_count);
    raw_in_ptr = buf_u8.data();
    raw_in_bytes = elem_count;
  } else if (ort_copy.input_elem_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) {
    buf_f32.resize(elem_count);
    raw_in_ptr = buf_f32.data();
    raw_in_bytes = elem_count * sizeof(float);
  } else {
    buf_i32.resize(elem_count);
    raw_in_ptr = buf_i32.data();
    raw_in_bytes = elem_count * sizeof(int32_t);
  }

  for (int y = 0; y < ih; ++y) {
    const int sy = (y * kCamH) / ih;
    const uint8_t* srow = bgra_unmirrored.data() + static_cast<size_t>(sy) * kCamW * 4u;
    for (int x = 0; x < iw; ++x) {
      const int sx = (x * kCamW) / iw;
      const uint8_t* p = srow + static_cast<size_t>(sx) * 4u;
      const uint8_t r = p[2];
      const uint8_t g = p[1];
      const uint8_t b = p[0];
      if (!ort_copy.input_nchw) {
        const size_t base = (static_cast<size_t>(y) * iw + x) * 3u;
        if (ort_copy.input_elem_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8) {
          buf_u8[base + 0] = r;
          buf_u8[base + 1] = g;
          buf_u8[base + 2] = b;
        } else if (ort_copy.input_elem_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) {
          buf_f32[base + 0] = static_cast<float>(r);
          buf_f32[base + 1] = static_cast<float>(g);
          buf_f32[base + 2] = static_cast<float>(b);
        } else {
          buf_i32[base + 0] = r;
          buf_i32[base + 1] = g;
          buf_i32[base + 2] = b;
        }
      } else {
        const size_t idx = static_cast<size_t>(y) * iw + x;
        if (ort_copy.input_elem_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8) {
          buf_u8[0 * npx + idx] = r;
          buf_u8[1 * npx + idx] = g;
          buf_u8[2 * npx + idx] = b;
        } else if (ort_copy.input_elem_type == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) {
          buf_f32[0 * npx + idx] = static_cast<float>(r);
          buf_f32[1 * npx + idx] = static_cast<float>(g);
          buf_f32[2 * npx + idx] = static_cast<float>(b);
        } else {
          buf_i32[0 * npx + idx] = r;
          buf_i32[1 * npx + idx] = g;
          buf_i32[2 * npx + idx] = b;
        }
      }
    }
  }

  const std::array<int64_t, 4> in_shape = ort_copy.input_nchw
                                              ? std::array<int64_t, 4>{1, 3, ih, iw}
                                              : std::array<int64_t, 4>{1, ih, iw, 3};
  OrtValue* in_tensor = nullptr;
  OrtStatus* st_in = ort_copy.api->CreateTensorWithDataAsOrtValue(
      ort_copy.mem_info, raw_in_ptr, raw_in_bytes, in_shape.data(), in_shape.size(),
      ort_copy.input_elem_type, &in_tensor);
  if (st_in) {
    ort_copy.api->ReleaseStatus(st_in);
    return false;
  }

  const char* in_names[1] = {ort_copy.input_name.c_str()};
  const char* out_names[1] = {ort_copy.output_name.c_str()};
  OrtValue* out_tensor = nullptr;
  OrtStatus* st_run = ort_copy.api->Run(ort_copy.session, nullptr, in_names, &in_tensor, 1,
                                        out_names, 1, &out_tensor);
  ort_copy.api->ReleaseValue(in_tensor);
  if (st_run || !out_tensor) {
    if (st_run) ort_copy.api->ReleaseStatus(st_run);
    if (out_tensor) ort_copy.api->ReleaseValue(out_tensor);
    return false;
  }

  float* out_data = nullptr;
  OrtStatus* st_ptr =
      ort_copy.api->GetTensorMutableData(out_tensor, reinterpret_cast<void**>(&out_data));

  struct DetInst {
    float score = 0.0f;
    float center_x = 0.5f;
    std::array<std::array<float, 2>, 17> kp_xy{};
    std::array<float, 17> kp_sc{};
  };
  std::vector<DetInst> insts;

  if (!st_ptr && out_data) {
    for (int i = 0; i < 6; ++i) {
      const float* row = out_data + i * 56;
      const float iscore = row[55];
      if (iscore < 0.22f) {
        continue;
      }
      DetInst d;
      d.score = iscore;
      for (int k = 0; k < 17; ++k) {
        d.kp_xy[k][0] = row[k * 3 + 1];
        d.kp_xy[k][1] = row[k * 3 + 0];
        d.kp_sc[k] = row[k * 3 + 2];
      }
      d.center_x = 0.5f * (d.kp_xy[11][0] + d.kp_xy[12][0]);
      insts.push_back(d);
    }
  } else if (st_ptr) {
    ort_copy.api->ReleaseStatus(st_ptr);
  }
  ort_copy.api->ReleaseValue(out_tensor);

  std::sort(insts.begin(), insts.end(),
            [](const DetInst& a, const DetInst& b) { return a.score > b.score; });
  if (insts.size() > 2u) {
    insts.resize(2u);
  }
  std::sort(insts.begin(), insts.end(),
            [](const DetInst& a, const DetInst& b) { return a.center_x > b.center_x; });

  std::vector<std::uint8_t> player_mask(static_cast<size_t>(kMaskW) * kMaskH, 0u);
  out_frame = {};
  out_frame.vFloorClipPlane = {0.0f, 1.0f, 0.0f, 1.05f};
  out_frame.vNormalToGravity = {0.0f, 1.0f, 0.0f, 0.0f};
  out_detected = static_cast<int>(insts.size());
  out_tracked = static_cast<int>(insts.size());

  const auto now = std::chrono::steady_clock::now();
  for (size_t i = 0; i < 2u; ++i) {
    if (i < insts.size()) {
      MapMoveNetToKinect20(insts[i].kp_xy, insts[i].kp_sc, st.smoothed[i],
                           out_frame.SkeletonData[i], static_cast<int>(i));
      RasterizeSkeletonMask(insts[i].kp_xy, insts[i].kp_sc, true, player_mask,
                            static_cast<uint8_t>(i + 1u));
    } else if (st.smoothed[i].valid &&
               std::chrono::duration_cast<std::chrono::milliseconds>(
                   now - st.smoothed[i].last_valid_tp)
                       .count() <= 220) {
      WinNuiSkeletonData& skel = out_frame.SkeletonData[i];
      skel.eTrackingState = 2u;
      skel.dwTrackingID = static_cast<rex::u32>(i + 101u);
      skel.dwUserIndex = static_cast<rex::u32>(i);
      skel.Position = {st.smoothed[i].joints[0][0], st.smoothed[i].joints[0][1],
                       st.smoothed[i].joints[0][2], 1.0f};
      for (int j = 0; j < 20; ++j) {
        skel.SkeletonPositions[j] = {st.smoothed[i].joints[j][0], st.smoothed[i].joints[j][1],
                                     st.smoothed[i].joints[j][2], 1.0f};
        skel.eSkeletonPositionTrackingState[j] = st.smoothed[i].tracked[j];
      }
      if (i == 0) {
        out_detected = 1;
        out_tracked = 1;
      }
    } else {
      st.smoothed[i].valid = false;
    }
  }

  out_depth_packed.resize(static_cast<size_t>(kMaskW) * kMaskH);
  for (size_t idx = 0; idx < out_depth_packed.size(); ++idx) {
    const uint8_t m = player_mask[idx];
    out_depth_packed[idx] = m ? static_cast<uint16_t>((2400u << 3) | (m & 7u))
                              : static_cast<uint16_t>(4000u << 3);
  }
  return true;
}

void RunMotionFallback(TrackerState& st, const std::vector<std::uint8_t>& bgra_mirrored,
                       WinNuiSkeletonFrame& out_frame, int& out_detected, int& out_tracked,
                       std::vector<std::uint16_t>& out_depth_packed) {
  constexpr int cw = kMaskW;
  constexpr int ch = kMaskH;
  if (st.bg_luma.size() != static_cast<size_t>(cw) * ch) {
    st.bg_luma.assign(static_cast<size_t>(cw) * ch, 0.0f);
    st.motion_frames = 0;
  }

  ++st.motion_frames;
  float sum_x = 0.0f;
  float sum_y = 0.0f;
  int motion_px = 0;
  int left_up_px = 0;
  int left_dn_px = 0;
  int right_up_px = 0;
  int right_dn_px = 0;

  out_depth_packed.resize(static_cast<size_t>(cw) * ch);
  for (int y = 0; y < ch; ++y) {
    const int sy = (y * kCamH) / ch;
    const uint8_t* srow = bgra_mirrored.data() + static_cast<size_t>(sy) * kCamW * 4u;
    for (int x = 0; x < cw; ++x) {
      const int sx = (x * kCamW) / cw;
      const uint8_t* p = srow + static_cast<size_t>(sx) * 4u;
      const float lum =
          0.114f * static_cast<float>(p[0]) + 0.587f * static_cast<float>(p[1]) +
          0.299f * static_cast<float>(p[2]);
      const size_t idx = static_cast<size_t>(y * cw + x);
      if (st.motion_frames == 1u) {
        st.bg_luma[idx] = lum;
      }
      const float diff = std::fabs(lum - st.bg_luma[idx]);
      st.bg_luma[idx] = st.bg_luma[idx] * 0.96f + lum * 0.04f;

      const bool hit = (st.motion_frames > 3u && diff > 18.0f);
      if (hit) {
        ++motion_px;
        sum_x += static_cast<float>(x) / static_cast<float>(cw);
        sum_y += static_cast<float>(y) / static_cast<float>(ch);
        if (x < cw / 2) {
          if (y < ch / 2) ++left_up_px;
          else ++left_dn_px;
        } else {
          if (y < ch / 2) ++right_up_px;
          else ++right_dn_px;
        }
        out_depth_packed[idx] = static_cast<uint16_t>((2400u << 3) | 1u);
      } else {
        out_depth_packed[idx] = static_cast<uint16_t>(4000u << 3);
      }
    }
  }

  out_frame = {};
  out_frame.vFloorClipPlane = {0.0f, 1.0f, 0.0f, 1.05f};
  out_frame.vNormalToGravity = {0.0f, 1.0f, 0.0f, 0.0f};
  out_detected = 1;
  out_tracked = 1;

  WinNuiSkeletonData& skel = out_frame.SkeletonData[0];
  skel.eTrackingState = 2u;
  skel.dwTrackingID = 101u;
  skel.dwUserIndex = 0u;
  const float cx = (motion_px > 200) ? ((sum_x / static_cast<float>(motion_px)) - 0.5f) * 1.4f
                                     : 0.0f;
  const float cy = (motion_px > 200) ? (0.5f - (sum_y / static_cast<float>(motion_px))) * 0.4f
                                     : 0.0f;
  skel.Position = {cx, cy, 2.50f, 1.0f};
  auto sv = [&](int idx, float x, float y, float z) {
    skel.SkeletonPositions[idx] = {x + cx * 0.4f, y, z, 1.0f};
    skel.eSkeletonPositionTrackingState[idx] = 2u;
  };
  sv(0, 0.00f, -0.10f, 2.55f);
  sv(1, 0.00f, 0.08f, 2.55f);
  sv(2, 0.00f, 0.42f, 2.53f);
  sv(3, 0.00f, 0.65f, 2.51f);
  const float l_y = (left_up_px > left_dn_px + 60) ? 0.54f : -0.12f;
  const float r_y = (right_up_px > right_dn_px + 60) ? 0.54f : -0.12f;
  sv(4, -0.20f, 0.38f, 2.53f);
  sv(5, -0.34f, 0.20f + 0.4f * l_y, 2.45f);
  sv(6, -0.48f, l_y, 2.35f);
  sv(7, -0.56f, l_y + 0.05f, 2.30f);
  sv(8, 0.20f, 0.38f, 2.53f);
  sv(9, 0.34f, 0.20f + 0.4f * r_y, 2.45f);
  sv(10, 0.48f, r_y, 2.35f);
  sv(11, 0.56f, r_y + 0.05f, 2.30f);
  sv(12, -0.11f, -0.15f, 2.55f);
  sv(13, -0.12f, -0.52f, 2.57f);
  sv(14, -0.13f, -0.88f, 2.59f);
  sv(15, -0.14f, -0.96f, 2.51f);
  sv(16, 0.11f, -0.15f, 2.55f);
  sv(17, 0.12f, -0.52f, 2.57f);
  sv(18, 0.13f, -0.88f, 2.59f);
  sv(19, 0.14f, -0.96f, 2.51f);
}

#ifdef _WIN32

bool PollLegacyPoseShared(TrackerState& st, WinNuiSkeletonFrame& out_frame, int& out_detected,
                          int& out_tracked) {
  const auto now = std::chrono::steady_clock::now();
  if (!st.legacy_pose_view) {
    st.legacy_pose_map = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\LegacyWebcamKinectPoseV2");
    if (st.legacy_pose_map) {
      st.legacy_pose_view =
          MapViewOfFile(st.legacy_pose_map, FILE_MAP_READ, 0, 0, sizeof(LegacyPoseV2));
      if (st.legacy_pose_view) {
        const auto* hdr = reinterpret_cast<const LegacyPoseHeader*>(st.legacy_pose_view);
        if (hdr->magic == kLegacyPoseMagicV2 && hdr->version == 2u) {
          st.legacy_pose_is_v2 = true;
          st.last_legacy_seen_tp = now;
        } else {
          UnmapViewOfFile(st.legacy_pose_view);
          CloseHandle(st.legacy_pose_map);
          st.legacy_pose_view = nullptr;
          st.legacy_pose_map = nullptr;
        }
      } else {
        CloseHandle(st.legacy_pose_map);
        st.legacy_pose_map = nullptr;
      }
    }
    if (!st.legacy_pose_view) {
      st.legacy_pose_map =
          OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\LegacyWebcamKinectPose");
      if (st.legacy_pose_map) {
        st.legacy_pose_view =
            MapViewOfFile(st.legacy_pose_map, FILE_MAP_READ, 0, 0, sizeof(LegacyPoseV1));
        if (st.legacy_pose_view) {
          const auto* hdr = reinterpret_cast<const LegacyPoseHeader*>(st.legacy_pose_view);
          if (hdr->magic == kLegacyPoseMagicV1 && hdr->version == 1u) {
            st.legacy_pose_is_v2 = false;
            st.last_legacy_seen_tp = now;
          } else {
            UnmapViewOfFile(st.legacy_pose_view);
            CloseHandle(st.legacy_pose_map);
            st.legacy_pose_view = nullptr;
            st.legacy_pose_map = nullptr;
          }
        } else {
          CloseHandle(st.legacy_pose_map);
          st.legacy_pose_map = nullptr;
        }
      }
    }
  }
  if (!st.legacy_pose_view) {
    return false;
  }

  for (int attempt = 0; attempt < 3; ++attempt) {
    const auto* hdr = reinterpret_cast<const LegacyPoseHeader*>(st.legacy_pose_view);
    const std::uint32_t s1 = hdr->seq;
    if ((s1 & 1u) != 0u) {
      Sleep(0);
      continue;
    }
    MemoryBarrier();
    std::uint32_t magic = hdr->magic;
    std::uint32_t tracked_bits = hdr->tracked;
    std::uint64_t ts = hdr->timestamp_ms;
    std::array<std::array<LegacyJoint, 20>, 2> bodies{};
    if (st.legacy_pose_is_v2) {
      const auto* v2 = reinterpret_cast<const LegacyPoseV2*>(st.legacy_pose_view);
      std::memcpy(bodies[0].data(), v2->joints[0], sizeof(LegacyJoint) * 20u);
      std::memcpy(bodies[1].data(), v2->joints[1], sizeof(LegacyJoint) * 20u);
    } else {
      const auto* v1 = reinterpret_cast<const LegacyPoseV1*>(st.legacy_pose_view);
      std::memcpy(bodies[0].data(), v1->joints, sizeof(LegacyJoint) * 20u);
    }
    MemoryBarrier();
    const std::uint32_t s2 = hdr->seq;
    if (s1 == s2 && (s2 & 1u) == 0u &&
        magic == (st.legacy_pose_is_v2 ? kLegacyPoseMagicV2 : kLegacyPoseMagicV1)) {
      if (s2 != st.last_legacy_pose_seq) {
        st.last_legacy_pose_seq = s2;
        st.last_legacy_seen_tp = now;
      }
      if (std::chrono::duration_cast<std::chrono::milliseconds>(now - st.last_legacy_seen_tp)
              .count() > 4000) {
        UnmapViewOfFile(st.legacy_pose_view);
        CloseHandle(st.legacy_pose_map);
        st.legacy_pose_view = nullptr;
        st.legacy_pose_map = nullptr;
        return false;
      }

      out_frame = {};
      out_frame.liTimeStamp = static_cast<rex::i64>(ts);
      out_frame.dwFrameNumber = ++st.frame_num;
      out_frame.vFloorClipPlane = {0.0f, 1.0f, 0.0f, 1.05f};
      out_frame.vNormalToGravity = {0.0f, 1.0f, 0.0f, 0.0f};
      out_detected = 0;
      out_tracked = 0;

      const int max_p = st.legacy_pose_is_v2 ? 2 : 1;
      for (int p = 0; p < max_p; ++p) {
        const bool is_tr = st.legacy_pose_is_v2 ? ((tracked_bits & (1u << p)) != 0u)
                                                : (tracked_bits != 0u);
        if (!is_tr) {
          continue;
        }
        WinNuiSkeletonData& d = out_frame.SkeletonData[out_tracked];
        d.eTrackingState = 2u;
        d.dwTrackingID = static_cast<rex::u32>(p + 201);
        d.dwUserIndex = static_cast<rex::u32>(out_tracked);
        d.Position = {bodies[p][0].x, bodies[p][0].y, bodies[p][0].z, 1.0f};
        for (int j = 0; j < 20; ++j) {
          d.SkeletonPositions[j] = {bodies[p][j].x, bodies[p][j].y, bodies[p][j].z, 1.0f};
          d.eSkeletonPositionTrackingState[j] =
              (bodies[p][j].confidence >= 0.4f) ? 2u
                                                : ((bodies[p][j].confidence >= 0.1f) ? 1u : 0u);
        }
        ++out_detected;
        ++out_tracked;
      }
      return true;
    }
  }
  return false;
}

bool PollLegacyImageShared(TrackerState& st, std::vector<std::uint8_t>& out_bgra,
                           std::vector<std::uint16_t>& out_packed) {
  constexpr size_t kImgBytes = sizeof(LegacyImageHeader) + kCamW * kCamH * 4u + kMaskW * kMaskH;
  if (!st.legacy_img_view) {
    st.legacy_img_map = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\LegacyWebcamKinectImageV2");
    if (st.legacy_img_map) {
      st.legacy_img_view = MapViewOfFile(st.legacy_img_map, FILE_MAP_READ, 0, 0, kImgBytes);
      if (st.legacy_img_view) {
        const auto* hdr = reinterpret_cast<const LegacyImageHeader*>(st.legacy_img_view);
        if (hdr->magic == kLegacyImgMagicV2 && hdr->width == kCamW && hdr->height == kCamH) {
          st.legacy_img_is_v2 = true;
        } else {
          UnmapViewOfFile(st.legacy_img_view);
          CloseHandle(st.legacy_img_map);
          st.legacy_img_view = nullptr;
          st.legacy_img_map = nullptr;
        }
      } else {
        CloseHandle(st.legacy_img_map);
        st.legacy_img_map = nullptr;
      }
    }
    if (!st.legacy_img_view) {
      st.legacy_img_map =
          OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\LegacyWebcamKinectImage");
      if (st.legacy_img_map) {
        st.legacy_img_view = MapViewOfFile(st.legacy_img_map, FILE_MAP_READ, 0, 0, kImgBytes);
        if (st.legacy_img_view) {
          const auto* hdr = reinterpret_cast<const LegacyImageHeader*>(st.legacy_img_view);
          if (hdr->magic == kLegacyImgMagicV1 && hdr->width == kCamW && hdr->height == kCamH) {
            st.legacy_img_is_v2 = false;
          } else {
            UnmapViewOfFile(st.legacy_img_view);
            CloseHandle(st.legacy_img_map);
            st.legacy_img_view = nullptr;
            st.legacy_img_map = nullptr;
          }
        } else {
          CloseHandle(st.legacy_img_map);
          st.legacy_img_map = nullptr;
        }
      }
    }
  }
  if (!st.legacy_img_view) {
    return false;
  }

  out_bgra.resize(static_cast<size_t>(kCamW) * kCamH * 4u);
  std::vector<std::uint8_t> mask_buf(static_cast<size_t>(kMaskW) * kMaskH);
  for (int attempt = 0; attempt < 3; ++attempt) {
    const auto* hdr = reinterpret_cast<const LegacyImageHeader*>(st.legacy_img_view);
    const std::uint32_t s1 = hdr->seq;
    if ((s1 & 1u) != 0u) {
      Sleep(0);
      continue;
    }
    MemoryBarrier();
    const std::uint8_t* base = reinterpret_cast<const std::uint8_t*>(st.legacy_img_view);
    std::memcpy(out_bgra.data(), base + sizeof(LegacyImageHeader), out_bgra.size());
    std::memcpy(mask_buf.data(), base + sizeof(LegacyImageHeader) + out_bgra.size(),
                mask_buf.size());
    MemoryBarrier();
    const std::uint32_t s2 = hdr->seq;
    if (s1 == s2 && (s2 & 1u) == 0u) {
      st.last_legacy_img_seq = s2;
      out_packed.resize(mask_buf.size());
      for (size_t i = 0; i < mask_buf.size(); ++i) {
        const uint8_t m = mask_buf[i];
        const uint16_t pidx = m ? static_cast<uint16_t>((m & 7u) ? (m & 7u) : 1u) : 0u;
        out_packed[i] = pidx ? static_cast<uint16_t>((2400u << 3) | pidx)
                             : static_cast<uint16_t>(4000u << 3);
      }
      return true;
    }
  }
  return false;
}

void CloseLegacyMaps(TrackerState& st) {
  if (st.legacy_pose_view) {
    UnmapViewOfFile(st.legacy_pose_view);
    st.legacy_pose_view = nullptr;
  }
  if (st.legacy_pose_map) {
    CloseHandle(st.legacy_pose_map);
    st.legacy_pose_map = nullptr;
  }
  if (st.legacy_img_view) {
    UnmapViewOfFile(st.legacy_img_view);
    st.legacy_img_view = nullptr;
  }
  if (st.legacy_img_map) {
    CloseHandle(st.legacy_img_map);
    st.legacy_img_map = nullptr;
  }
  st.legacy_active.store(false, std::memory_order_release);
}

void ConvertSampleTo640x480(const std::uint8_t* src, DWORD src_len, int src_w, int src_h,
                            LONG src_stride, const GUID& sub_type,
                            std::vector<std::uint8_t>& out_unmirrored,
                            std::vector<std::uint8_t>& out_mirrored) {
  out_unmirrored.resize(static_cast<size_t>(kCamW) * kCamH * 4u);
  out_mirrored.resize(static_cast<size_t>(kCamW) * kCamH * 4u);
  if (src_w <= 0 || src_h <= 0 || !src) {
    return;
  }

  const bool is_rgb32 = (std::memcmp(&sub_type, &kMfFmtRgb32, sizeof(GUID)) == 0);
  const bool is_yuy2 = (std::memcmp(&sub_type, &kMfFmtYuy2, sizeof(GUID)) == 0);
  const bool is_nv12 = (std::memcmp(&sub_type, &kMfFmtNv12, sizeof(GUID)) == 0);

  for (int y = 0; y < kCamH; ++y) {
    const int sy = (y * src_h) / kCamH;
    uint8_t* d_unm = out_unmirrored.data() + static_cast<size_t>(y) * kCamW * 4u;
    uint8_t* d_mir = out_mirrored.data() + static_cast<size_t>(y) * kCamW * 4u;

    if (is_rgb32) {
      const bool bottom_up = (src_stride < 0);
      const int abs_stride = bottom_up ? -src_stride : src_stride;
      const int row_y = bottom_up ? (src_h - 1 - sy) : sy;
      if (static_cast<size_t>((row_y + 1) * abs_stride) > src_len) {
        continue;
      }
      const uint8_t* srow = src + static_cast<size_t>(row_y) * abs_stride;
      for (int x = 0; x < kCamW; ++x) {
        const int sx = (x * src_w) / kCamW;
        const uint8_t* p = srow + static_cast<size_t>(sx) * 4u;
        uint8_t px[4] = {p[0], p[1], p[2], 255u};
        std::memcpy(d_unm + static_cast<size_t>(x) * 4u, px, 4u);
        std::memcpy(d_mir + static_cast<size_t>(kCamW - 1 - x) * 4u, px, 4u);
      }
    } else if (is_yuy2) {
      const int stride = (src_stride > 0) ? src_stride : (src_w * 2);
      if (static_cast<size_t>((sy + 1) * stride) > src_len) {
        continue;
      }
      const uint8_t* srow = src + static_cast<size_t>(sy) * stride;
      for (int x = 0; x < kCamW; ++x) {
        const int sx = (x * src_w) / kCamW;
        const int pair = (sx & ~1) * 2;
        const int yv = srow[pair + ((sx & 1) ? 2 : 0)];
        const int uv = srow[pair + 1];
        const int vv = srow[pair + 3];
        uint8_t px[4];
        YuvToBgr(yv, uv, vv, px);
        std::memcpy(d_unm + static_cast<size_t>(x) * 4u, px, 4u);
        std::memcpy(d_mir + static_cast<size_t>(kCamW - 1 - x) * 4u, px, 4u);
      }
    } else if (is_nv12) {
      const int stride = (src_stride > 0) ? src_stride : src_w;
      const size_t y_plane_sz = static_cast<size_t>(stride) * src_h;
      if (y_plane_sz + static_cast<size_t>(sy / 2 + 1) * stride > src_len) {
        continue;
      }
      const uint8_t* yrow = src + static_cast<size_t>(sy) * stride;
      const uint8_t* uvrow = src + y_plane_sz + static_cast<size_t>(sy / 2) * stride;
      for (int x = 0; x < kCamW; ++x) {
        const int sx = (x * src_w) / kCamW;
        const int uv_x = (sx & ~1);
        uint8_t px[4];
        YuvToBgr(yrow[sx], uvrow[uv_x], uvrow[uv_x + 1], px);
        std::memcpy(d_unm + static_cast<size_t>(x) * 4u, px, 4u);
        std::memcpy(d_mir + static_cast<size_t>(kCamW - 1 - x) * 4u, px, 4u);
      }
    }
  }
}

#endif

void WorkerLoop(TrackerState& st) {
#ifdef _WIN32
  const HRESULT hr_co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const bool need_co_uninit = (hr_co == S_OK || hr_co == S_FALSE);

  HMODULE mfplat = LoadLibraryW(L"mfplat.dll");
  HMODULE mfreadwrite = LoadLibraryW(L"mfreadwrite.dll");
  auto fn_startup = mfplat ? reinterpret_cast<FnMFStartup>(
                                 reinterpret_cast<void*>(GetProcAddress(mfplat, "MFStartup")))
                           : nullptr;
  auto fn_shutdown = mfplat ? reinterpret_cast<FnMFShutdown>(
                                  reinterpret_cast<void*>(GetProcAddress(mfplat, "MFShutdown")))
                            : nullptr;
  auto fn_attrs = mfplat ? reinterpret_cast<FnMFCreateAttributes>(
                               reinterpret_cast<void*>(GetProcAddress(mfplat, "MFCreateAttributes")))
                         : nullptr;
  auto fn_enum = mfplat ? reinterpret_cast<FnMFEnumDeviceSources>(
                              reinterpret_cast<void*>(GetProcAddress(mfplat, "MFEnumDeviceSources")))
                        : nullptr;
  auto fn_reader =
      mfreadwrite ? reinterpret_cast<FnMFCreateSourceReaderFromMediaSource>(
                        reinterpret_cast<void*>(
                            GetProcAddress(mfreadwrite, "MFCreateSourceReaderFromMediaSource")))
                  : nullptr;

  const bool mf_ok =
      (fn_startup && fn_shutdown && fn_attrs && fn_enum && fn_reader &&
       SUCCEEDED(fn_startup(MF_VERSION, MFSTARTUP_NOSOCKET)));

  IMFSourceReader* reader = nullptr;
  int opened_idx = -1;
  int cam_w = kCamW;
  int cam_h = kCamH;
  LONG cam_stride = kCamW * 4;
  GUID cam_subtype = kMfFmtRgb32;

  auto close_cam = [&]() {
    if (reader) {
      reader->Release();
      reader = nullptr;
    }
    opened_idx = -1;
  };

  auto open_cam = [&](int idx) -> bool {
    close_cam();
    if (!mf_ok) {
      return false;
    }
    IMFAttributes* cfg = nullptr;
    if (FAILED(fn_attrs(&cfg, 1)) || !cfg) {
      return false;
    }
    if (FAILED(cfg->SetGUID(kMfDevSourceType, kMfVidCapGuid))) {
      cfg->Release();
      return false;
    }
    IMFActivate** devs = nullptr;
    UINT32 count = 0;
    const HRESULT hr_enum = fn_enum(cfg, &devs, &count);
    cfg->Release();
    if (FAILED(hr_enum) || count == 0 || !devs) {
      return false;
    }
    const int use_idx = (idx >= 0 && static_cast<UINT32>(idx) < count) ? idx : 0;
    IMFMediaSource* source = nullptr;
    const HRESULT hr_act = devs[use_idx]->ActivateObject(__uuidof(IMFMediaSource),
                                                         reinterpret_cast<void**>(&source));
    for (UINT32 i = 0; i < count; ++i) {
      devs[i]->Release();
    }
    CoTaskMemFree(devs);
    if (FAILED(hr_act) || !source) {
      return false;
    }

    IMFAttributes* rattrs = nullptr;
    if (SUCCEEDED(fn_attrs(&rattrs, 1)) && rattrs) {
      (void)rattrs->SetUINT32(kMfEnableVidProc, TRUE);
    }
    IMFSourceReader* rdr = nullptr;
    const HRESULT hr_rdr = fn_reader(source, rattrs, &rdr);
    if (rattrs) rattrs->Release();
    source->Release();
    if (FAILED(hr_rdr) || !rdr) {
      return false;
    }

    const std::array<GUID, 3> fmts = {kMfFmtRgb32, kMfFmtYuy2, kMfFmtNv12};
    for (const auto& sub : fmts) {
      IMFMediaType* req = nullptr;
      if (SUCCEEDED(rdr->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &req)) && req) {
        req->SetGUID(kMfMtMajorType, kMfMediaTypeVideo);
        req->SetGUID(kMfMtSubtype, sub);
        MFSetAttributeSize(req, kMfMtFrameSize, kCamW, kCamH);
        const HRESULT hr_set =
            rdr->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, req);
        req->Release();
        if (SUCCEEDED(hr_set)) {
          break;
        }
      }
    }

    IMFMediaType* cur = nullptr;
    if (SUCCEEDED(rdr->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur)) && cur) {
      UINT32 mw = kCamW;
      UINT32 mh = kCamH;
      if (SUCCEEDED(MFGetAttributeSize(cur, kMfMtFrameSize, &mw, &mh)) && mw > 0 && mh > 0) {
        cam_w = static_cast<int>(mw);
        cam_h = static_cast<int>(mh);
      }
      (void)cur->GetGUID(kMfMtSubtype, &cam_subtype);
      UINT32 st_val = 0;
      if (SUCCEEDED(cur->GetUINT32(kMfMtDefaultStride, &st_val)) && st_val != 0) {
        cam_stride = static_cast<LONG>(static_cast<int32_t>(st_val));
      } else {
        const bool is_rgb = (std::memcmp(&cam_subtype, &kMfFmtRgb32, sizeof(GUID)) == 0);
        const bool is_yuy2 = (std::memcmp(&cam_subtype, &kMfFmtYuy2, sizeof(GUID)) == 0);
        cam_stride = is_rgb ? (cam_w * 4) : (is_yuy2 ? (cam_w * 2) : cam_w);
      }
      cur->Release();
    }

    reader = rdr;
    opened_idx = idx;
    REXLOG_INFO("Webcam camera opened (index={}, {}x{})", use_idx, cam_w, cam_h);
    return true;
  };

  std::vector<uint8_t> unmirrored;
  std::vector<uint8_t> mirrored;
  std::vector<uint16_t> depth_packed;
  auto last_cam_retry = std::chrono::steady_clock::now() - std::chrono::seconds(5);

  while (st.running.load(std::memory_order_acquire)) {
    WinNuiSkeletonFrame leg_frame{};
    int leg_det = 0;
    int leg_tr = 0;
    if (PollLegacyPoseShared(st, leg_frame, leg_det, leg_tr)) {
      close_cam();
      st.legacy_active.store(true, std::memory_order_release);
      st.active_backend.store(static_cast<int>(WebcamBackendKind::kLegacySensorBridge),
                              std::memory_order_release);
      std::vector<uint8_t> leg_bgra;
      std::vector<uint16_t> leg_depth;
      const bool got_img = PollLegacyImageShared(st, leg_bgra, leg_depth);
      {
        std::lock_guard<std::mutex> lk(st.frame_mtx);
        st.latest_skel = leg_frame;
        st.latest_detected = leg_det;
        st.latest_tracked = leg_tr;
        st.has_skel = true;
        if (got_img) {
          st.latest_color_bgra = std::move(leg_bgra);
          st.latest_depth_packed = std::move(leg_depth);
          st.has_color = true;
          st.has_depth = true;
        }
      }
      Sleep(16);
      continue;
    }

    if (st.legacy_active.exchange(false, std::memory_order_release)) {
      REXLOG_INFO("Legacy Sensor shared bridge disconnected; using native webcam capture");
    }

    int want_idx = 0;
    {
      std::lock_guard<std::mutex> lk(st.cfg_mtx);
      want_idx = st.preferred_camera_index;
    }
    if (!reader || opened_idx != want_idx) {
      const auto now = std::chrono::steady_clock::now();
      if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last_cam_retry).count() >=
          2000) {
        last_cam_retry = now;
        (void)open_cam(want_idx);
      }
      if (!reader) {
        st.active_backend.store(static_cast<int>(WebcamBackendKind::kNone),
                                std::memory_order_release);
        Sleep(50);
        continue;
      }
    }

    DWORD stream_idx = 0;
    DWORD flags = 0;
    LONGLONG ts = 0;
    IMFSample* sample = nullptr;
    const HRESULT hr = reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &stream_idx,
                                          &flags, &ts, &sample);
    if (FAILED(hr)) {
      close_cam();
      Sleep(50);
      continue;
    }
    if (!sample) {
      Sleep(8);
      continue;
    }

    IMFMediaBuffer* buf = nullptr;
    if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf) {
      BYTE* bits = nullptr;
      DWORD cur_len = 0;
      if (SUCCEEDED(buf->Lock(&bits, nullptr, &cur_len)) && bits && cur_len > 0) {
        ConvertSampleTo640x480(bits, cur_len, cam_w, cam_h, cam_stride, cam_subtype, unmirrored,
                               mirrored);
        buf->Unlock();

        WinNuiSkeletonFrame skel{};
        int det = 0;
        int tr = 0;
        const bool used_ai = RunMoveNetOnFrame(st, unmirrored, skel, det, tr, depth_packed);
        if (!used_ai) {
          RunMotionFallback(st, mirrored, skel, det, tr, depth_packed);
          st.active_backend.store(static_cast<int>(WebcamBackendKind::kNativeMotionFallback),
                                  std::memory_order_release);
        } else {
          st.active_backend.store(static_cast<int>(WebcamBackendKind::kNativeOnnxMoveNet),
                                  std::memory_order_release);
        }
        skel.liTimeStamp =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count();
        skel.dwFrameNumber = ++st.frame_num;

        {
          std::lock_guard<std::mutex> lk(st.frame_mtx);
          st.latest_color_bgra = mirrored;
          st.latest_depth_packed = depth_packed;
          st.latest_skel = skel;
          st.latest_detected = det;
          st.latest_tracked = tr;
          st.has_color = true;
          st.has_depth = true;
          st.has_skel = true;
        }
      }
      buf->Release();
    }
    sample->Release();
    Sleep(4);
  }

  close_cam();
  CloseLegacyMaps(st);
  if (mf_ok) {
    fn_shutdown();
  }
  if (mfreadwrite) FreeLibrary(mfreadwrite);
  if (mfplat) FreeLibrary(mfplat);
  if (need_co_uninit) {
    CoUninitialize();
  }
#elif defined(__linux__)
  int fd = -1;
  int opened_idx = -1;
  struct MappedBuf {
    void* start = nullptr;
    size_t length = 0;
  };
  std::vector<MappedBuf> bufs;
  auto close_v4l2 = [&]() {
    if (fd >= 0) {
      enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
      ioctl(fd, VIDIOC_STREAMOFF, &type);
      for (auto& b : bufs) {
        if (b.start && b.start != MAP_FAILED) munmap(b.start, b.length);
      }
      bufs.clear();
      close(fd);
      fd = -1;
    }
    opened_idx = -1;
  };
  auto open_v4l2 = [&](int want_idx) -> bool {
    close_v4l2();
    int valid_seen = 0;
    for (int d = 0; d < 8; ++d) {
      char path[32];
      std::snprintf(path, sizeof(path), "/dev/video%d", d);
      int cfd = open(path, O_RDWR | O_NONBLOCK);
      if (cfd < 0) continue;
      v4l2_capability cap{};
      if (ioctl(cfd, VIDIOC_QUERYCAP, &cap) < 0 ||
          !(cap.device_caps & V4L2_CAP_VIDEO_CAPTURE)) {
        close(cfd);
        continue;
      }
      if (valid_seen++ != want_idx) {
        close(cfd);
        continue;
      }
      v4l2_format fmt{};
      fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
      fmt.fmt.pix.width = kCamW;
      fmt.fmt.pix.height = kCamH;
      fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
      fmt.fmt.pix.field = V4L2_FIELD_NONE;
      if (ioctl(cfd, VIDIOC_S_FMT, &fmt) < 0 || fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_YUYV) {
        close(cfd);
        return false;
      }
      v4l2_requestbuffers req{};
      req.count = 4;
      req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
      req.memory = V4L2_MEMORY_MMAP;
      if (ioctl(cfd, VIDIOC_REQBUFS, &req) < 0 || req.count == 0) {
        close(cfd);
        return false;
      }
      bufs.resize(req.count);
      for (uint32_t i = 0; i < req.count; ++i) {
        v4l2_buffer buf{};
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;
        if (ioctl(cfd, VIDIOC_QUERYBUF, &buf) < 0) {
          close(cfd);
          bufs.clear();
          return false;
        }
        bufs[i].length = buf.length;
        bufs[i].start = mmap(nullptr, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED, cfd, buf.m.offset);
        if (bufs[i].start == MAP_FAILED) {
          close(cfd);
          bufs.clear();
          return false;
        }
        ioctl(cfd, VIDIOC_QBUF, &buf);
      }
      enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
      if (ioctl(cfd, VIDIOC_STREAMON, &type) < 0) {
        for (auto& b : bufs) munmap(b.start, b.length);
        bufs.clear();
        close(cfd);
        return false;
      }
      fd = cfd;
      opened_idx = want_idx;
      return true;
    }
    return false;
  };

  std::vector<uint8_t> unmirrored(static_cast<size_t>(kCamW) * kCamH * 4u);
  std::vector<uint8_t> mirrored(static_cast<size_t>(kCamW) * kCamH * 4u);
  std::vector<uint16_t> depth_packed;
  auto last_retry = std::chrono::steady_clock::now() - std::chrono::seconds(5);
  while (st.running.load(std::memory_order_acquire)) {
    int want_idx = 0;
    {
      std::lock_guard<std::mutex> lk(st.cfg_mtx);
      want_idx = st.preferred_camera_index;
    }
    if (fd < 0 || opened_idx != want_idx) {
      const auto now = std::chrono::steady_clock::now();
      if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last_retry).count() >= 2000) {
        last_retry = now;
        (void)open_v4l2(want_idx);
      }
      if (fd < 0) {
        st.active_backend.store(static_cast<int>(WebcamBackendKind::kNone),
                                std::memory_order_release);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        continue;
      }
    }
    v4l2_buffer buf{};
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;
    if (ioctl(fd, VIDIOC_DQBUF, &buf) < 0) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      continue;
    }
    const uint8_t* yuyv = static_cast<const uint8_t*>(bufs[buf.index].start);
    for (int y = 0; y < kCamH; ++y) {
      const uint8_t* srow = yuyv + static_cast<size_t>(y) * kCamW * 2u;
      uint8_t* d_unm = unmirrored.data() + static_cast<size_t>(y) * kCamW * 4u;
      uint8_t* d_mir = mirrored.data() + static_cast<size_t>(y) * kCamW * 4u;
      for (int x = 0; x + 1 < kCamW; x += 2) {
        const uint8_t y0 = srow[x * 2 + 0];
        const uint8_t u = srow[x * 2 + 1];
        const uint8_t y1 = srow[x * 2 + 2];
        const uint8_t v = srow[x * 2 + 3];
        uint8_t p0[4], p1[4];
        YuvToBgr(y0, u, v, p0);
        YuvToBgr(y1, u, v, p1);
        std::memcpy(d_unm + static_cast<size_t>(x) * 4u, p0, 4u);
        std::memcpy(d_unm + static_cast<size_t>(x + 1) * 4u, p1, 4u);
        std::memcpy(d_mir + static_cast<size_t>(kCamW - 1 - x) * 4u, p0, 4u);
        std::memcpy(d_mir + static_cast<size_t>(kCamW - 2 - x) * 4u, p1, 4u);
      }
    }
    ioctl(fd, VIDIOC_QBUF, &buf);

    WinNuiSkeletonFrame skel{};
    int det = 0;
    int tr = 0;
    const bool used_ai = RunMoveNetOnFrame(st, unmirrored, skel, det, tr, depth_packed);
    if (!used_ai) {
      RunMotionFallback(st, mirrored, skel, det, tr, depth_packed);
      st.active_backend.store(static_cast<int>(WebcamBackendKind::kNativeMotionFallback),
                              std::memory_order_release);
    } else {
      st.active_backend.store(static_cast<int>(WebcamBackendKind::kNativeOnnxMoveNet),
                              std::memory_order_release);
    }
    skel.liTimeStamp =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count();
    skel.dwFrameNumber = ++st.frame_num;
    {
      std::lock_guard<std::mutex> lk(st.frame_mtx);
      st.latest_color_bgra = mirrored;
      st.latest_depth_packed = depth_packed;
      st.latest_skel = skel;
      st.latest_detected = det;
      st.latest_tracked = tr;
      st.has_color = true;
      st.has_depth = true;
      st.has_skel = true;
    }
  }
  close_v4l2();
#else
  while (st.running.load(std::memory_order_acquire)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
#endif
}

}

void SetDataRoot(const std::filesystem::path& data_root,
                 const std::filesystem::path& exe_dir) {
  auto& st = State();
  {
    std::lock_guard<std::mutex> lk(st.cfg_mtx);
    st.data_root = data_root;
    st.exe_dir = exe_dir;
  }
  ReloadAiModel();
}

std::vector<std::string> ListCameras() {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.cam_list_mtx);
  const auto now = std::chrono::steady_clock::now();
  if (st.last_cam_probe_tp.time_since_epoch().count() != 0 &&
      std::chrono::duration_cast<std::chrono::milliseconds>(now - st.last_cam_probe_tp).count() <
          3000) {
    return st.cached_cameras;
  }
  st.last_cam_probe_tp = now;
  std::vector<std::string> out;

#ifdef _WIN32
  const HRESULT hr_co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool need_co_uninit = (hr_co == S_OK || hr_co == S_FALSE);
  HMODULE mfplat = LoadLibraryW(L"mfplat.dll");
  if (mfplat) {
    auto fn_startup = reinterpret_cast<FnMFStartup>(
        reinterpret_cast<void*>(GetProcAddress(mfplat, "MFStartup")));
    auto fn_shutdown = reinterpret_cast<FnMFShutdown>(
        reinterpret_cast<void*>(GetProcAddress(mfplat, "MFShutdown")));
    auto fn_attrs = reinterpret_cast<FnMFCreateAttributes>(
        reinterpret_cast<void*>(GetProcAddress(mfplat, "MFCreateAttributes")));
    auto fn_enum = reinterpret_cast<FnMFEnumDeviceSources>(
        reinterpret_cast<void*>(GetProcAddress(mfplat, "MFEnumDeviceSources")));
    if (fn_startup && fn_shutdown && fn_attrs && fn_enum &&
        SUCCEEDED(fn_startup(MF_VERSION, MFSTARTUP_NOSOCKET))) {
      IMFAttributes* cfg = nullptr;
      if (SUCCEEDED(fn_attrs(&cfg, 1)) && cfg) {
        if (SUCCEEDED(cfg->SetGUID(kMfDevSourceType, kMfVidCapGuid))) {
          IMFActivate** devs = nullptr;
          UINT32 count = 0;
          if (SUCCEEDED(fn_enum(cfg, &devs, &count)) && devs) {
            for (UINT32 i = 0; i < count; ++i) {
              WCHAR* wname = nullptr;
              UINT32 wlen = 0;
              std::string label;
              if (SUCCEEDED(devs[i]->GetAllocatedString(kMfFriendlyName, &wname, &wlen)) && wname) {
                const int need = WideCharToMultiByte(CP_UTF8, 0, wname, -1, nullptr, 0, nullptr,
                                                     nullptr);
                if (need > 1) {
                  label.resize(static_cast<size_t>(need - 1));
                  WideCharToMultiByte(CP_UTF8, 0, wname, -1, label.data(), need, nullptr, nullptr);
                }
                CoTaskMemFree(wname);
              }
              if (label.empty()) {
                label = "Webcam " + std::to_string(i + 1);
              }
              out.push_back(std::move(label));
              devs[i]->Release();
            }
            CoTaskMemFree(devs);
          }
        }
        cfg->Release();
      }
      fn_shutdown();
    }
    FreeLibrary(mfplat);
  }
  if (need_co_uninit) {
    CoUninitialize();
  }
#elif defined(__linux__)
  for (int d = 0; d < 8; ++d) {
    char path[32];
    std::snprintf(path, sizeof(path), "/dev/video%d", d);
    int fd = open(path, O_RDWR | O_NONBLOCK);
    if (fd < 0) continue;
    v4l2_capability cap{};
    if (ioctl(fd, VIDIOC_QUERYCAP, &cap) >= 0 && (cap.device_caps & V4L2_CAP_VIDEO_CAPTURE)) {
      std::string card(reinterpret_cast<const char*>(cap.card));
      out.push_back(card.empty() ? std::string(path) : card);
    }
    close(fd);
  }
#endif

  st.cached_cameras = out;
  return out;
}

void SetPreferredCameraIndex(int index) {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.cfg_mtx);
  st.preferred_camera_index = std::max(0, index);
}

int GetPreferredCameraIndex() {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.cfg_mtx);
  return st.preferred_camera_index;
}

bool Start() {
  auto& st = State();
  if (st.running.exchange(true, std::memory_order_acq_rel)) {
    return true;
  }
  {
    std::lock_guard<std::mutex> lk(st.ai_mtx);
    st.ort.load_attempted = false;
  }
  st.worker = std::thread([&st]() { WorkerLoop(st); });
  return true;
}

void Stop() {
  auto& st = State();
  st.running.store(false, std::memory_order_release);
  if (st.worker.joinable()) {
    st.worker.join();
  }
  st.active_backend.store(static_cast<int>(WebcamBackendKind::kNone), std::memory_order_release);
  st.legacy_active.store(false, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lk(st.frame_mtx);
    st.has_color = false;
    st.has_depth = false;
    st.has_skel = false;
  }
}

bool IsRunning() {
  return State().running.load(std::memory_order_acquire);
}

bool IsAiModelReady() {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.ai_mtx);
  return EnsureOnnxLoadedLocked(st);
}

void ReloadAiModel() {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.ai_mtx);
  ReleaseOnnxLocked(st.ort);
  st.ort.load_attempted = false;
  st.ai_ready.store(EnsureOnnxLoadedLocked(st), std::memory_order_release);
}

bool IsLegacySensorBridgeActive() {
  auto& st = State();
  if (st.legacy_active.load(std::memory_order_acquire)) {
    return true;
  }
#ifdef _WIN32
  for (const wchar_t* name : {L"Local\\LegacyWebcamKinectPoseV2", L"Local\\LegacyWebcamKinectPose"}) {
    HANDLE h = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
    if (h) {
      CloseHandle(h);
      return true;
    }
  }
#endif
  return false;
}

WebcamBackendKind ActiveBackendKind() {
  return static_cast<WebcamBackendKind>(State().active_backend.load(std::memory_order_acquire));
}

std::string ActiveStatusLabel(bool spanish) {
  switch (ActiveBackendKind()) {
    case WebcamBackendKind::kLegacySensorBridge:
      return spanish ? "Webcam via Legacy Sensor" : "Webcam via Legacy Sensor";
    case WebcamBackendKind::kNativeOnnxMoveNet:
      return spanish ? "Webcam IA (MoveNet 20 art.)" : "AI Webcam (MoveNet 20 joints)";
    case WebcamBackendKind::kNativeMotionFallback:
      return spanish ? "Webcam (Movimiento basico)" : "Webcam (Basic Motion)";
    default:
      return spanish ? "Webcam sin senal" : "Webcam no signal";
  }
}

bool PollSkeletonFrame(WinNuiSkeletonFrame& out_frame, int& out_detected, int& out_tracked) {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.frame_mtx);
  if (!st.has_skel) {
    out_detected = 0;
    out_tracked = 0;
    return false;
  }
  out_frame = st.latest_skel;
  out_detected = st.latest_detected;
  out_tracked = st.latest_tracked;
  return true;
}

bool CopyLatestColor640x480Bgra(std::vector<std::uint8_t>& out_bgra) {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.frame_mtx);
  if (!st.has_color || st.latest_color_bgra.size() != static_cast<size_t>(kCamW) * kCamH * 4u) {
    return false;
  }
  out_bgra = st.latest_color_bgra;
  return true;
}

bool CopyLatestDepth320x240Packed(std::vector<std::uint16_t>& out_packed) {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.frame_mtx);
  if (!st.has_depth || st.latest_depth_packed.size() != static_cast<size_t>(kMaskW) * kMaskH) {
    return false;
  }
  out_packed = st.latest_depth_packed;
  return true;
}

}
