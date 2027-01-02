#pragma once

#include <array>
#include <cstdint>
#include <functional>

#include <rex/types.h>

namespace applehead::nui {

#pragma pack(push, 8)
struct WinNuiVector4 {
  float x;
  float y;
  float z;
  float w;
};
static_assert(sizeof(WinNuiVector4) == 16);

struct WinNuiSkeletonData {
  rex::u32 eTrackingState;
  rex::u32 dwTrackingID;
  rex::u32 dwEnrollmentIndex;
  rex::u32 dwUserIndex;
  WinNuiVector4 Position;
  WinNuiVector4 SkeletonPositions[20];
  rex::u32 eSkeletonPositionTrackingState[20];
  rex::u32 dwQualityFlags;
};
static_assert(sizeof(WinNuiSkeletonData) == 436);

struct WinNuiSkeletonFrame {
  rex::i64 liTimeStamp;
  rex::u32 dwFrameNumber;
  rex::u32 dwFlags;
  WinNuiVector4 vFloorClipPlane;
  WinNuiVector4 vNormalToGravity;
  WinNuiSkeletonData SkeletonData[6];
};
static_assert(sizeof(WinNuiSkeletonFrame) == 2664);
#pragma pack(pop)

struct XboxNuiVector4 {
  rex::be_f32 x;
  rex::be_f32 y;
  rex::be_f32 z;
  rex::be_f32 w;
};
static_assert(sizeof(XboxNuiVector4) == 16);

struct XboxNuiSkeletonData {
  rex::be_u32 eTrackingState;
  rex::be_u32 dwTrackingID;
  rex::be_u32 dwEnrollmentIndex;
  rex::be_u32 dwUserIndex;
  XboxNuiVector4 Position;
  XboxNuiVector4 SkeletonPositions[20];
  rex::be_u32 eSkeletonPositionTrackingState[20];
  rex::be_u32 dwQualityFlags;
  rex::u32 pad[3];
};
static_assert(sizeof(XboxNuiSkeletonData) == 448);

struct XboxNuiSkeletonFrame {
  rex::be_i64 liTimeStamp;
  rex::be_u32 dwFrameNumber;
  rex::be_u32 dwFlags;
  XboxNuiVector4 vFloorClipPlane;
  XboxNuiVector4 vNormalToGravity;
  XboxNuiSkeletonData SkeletonData[6];
};
static_assert(sizeof(XboxNuiSkeletonFrame) == 2736);

enum class SensorModePreference : rex::u8 {
  kKinectV1 = 0,
  kKinectV2 = 1,
  kWebcam = 2,
  kVirtual = 3,
};

enum class ActiveSensorKind : rex::u8 {
  kVirtual = 0,
  kKinectV1 = 1,
  kKinectV2 = 2,
  kWebcamAi = 3,
  kWebcamLegacyBridge = 4,
  kWebcamBasic = 5,
};

struct VirtualHudState {
  bool active_virtual = false;
  bool real_kinect_connected = false;
  ActiveSensorKind active_kind = ActiveSensorKind::kVirtual;
  int real_detected_count = 0;
  int real_tracked_count = 0;
  bool has_menu_buttons = false;
  bool on_main_menu = false;
  bool aiming = false;
  bool hovered = false;
  bool is_right_arm = false;
  bool confirm_glove_ready = false;
  bool opciones_hover = false;
  float opciones_progress = 0.0f;
  float cursor_nx = 0.5f;
  float cursor_ny = 0.5f;
  int active_left_count = 0;
  int active_right_count = 0;
};

enum class ControllerGlyphFamily : rex::u8 {
  kKeyboard = 0,
  kXbox = 1,
  kPlayStation = 2,
  kNintendo = 3,
  kGeneric = 4,
};

constexpr int kPreviewWidth = 80;
constexpr int kPreviewHeight = 60;
constexpr int kPreviewCellCount = kPreviewWidth * kPreviewHeight;

struct KinectPreviewSnapshot {
  bool real_sensor_active = false;
  bool physical_sensor_present = false;
  ActiveSensorKind active_kind = ActiveSensorKind::kVirtual;
  bool kinect_v1_present = false;
  bool kinect_v2_present = false;
  bool webcam_present = false;
  bool webcam_ai_ready = false;
  bool legacy_sensor_active = false;
  bool has_color_feed = false;
  bool has_depth_feed = false;
  bool has_skeleton = false;
  int detected_count = 0;
  int tracked_count = 0;
  rex::u32 player_pixels = 0;
  float player_distance_m = 0.0f;
  int elevation_deg = 0;
  std::array<std::uint32_t, kPreviewCellCount> color_abgr{};
  std::array<std::uint16_t, kPreviewCellCount> depth_mm{};
  std::array<std::uint8_t, kPreviewCellCount> player_mask{};
  std::array<std::array<float, 3>, 20> joints{};
  std::array<std::uint8_t, 20> joint_tracked{};
};

constexpr rex::u32 kNuiErrFrameNoData = 0x83010001u;
constexpr rex::u32 kNuiDeviceStatusReady = 3u;

rex::u32 Initialize(rex::u32 flags);
void Shutdown();
void StopTicker();

struct NativeImageStreamDesc {
  rex::u32 image_type = 0;
  rex::u32 resolution = 0;
  rex::u32 flags = 0;
  rex::u32 stream_kind = 0;
  rex::u32 bytes_per_frame = 0;
  rex::u32 width = 0;
  rex::u32 height = 0;
  rex::u32 pitch_div = 0;
  rex::u32 d3dfmt_array = 0;
  rex::u32 d3dfmt_single = 0;
  rex::u32 frame_count = 0;
  rex::u32 ring_base = 0;
  rex::u32 phys_base = 0;
};

rex::u32 SetFrameEndEvent(rex::u32 event_handle, rex::u32 flags);
rex::u32 OpenImageStream(rex::u32 image_type, rex::u32 resolution, rex::u32 flags,
                         rex::u32 frame_limit, rex::be_u32* out_handle);
rex::u32 OpenNativeImageStream(const NativeImageStreamDesc& desc, rex::be_u32* out_handle);
rex::u32 GetNextImageFrame(rex::u32 guest_handle, rex::u32 wait_ms, rex::be_u32* out_frame_slot);
rex::u32 ReleaseImageFrame(rex::u32 guest_handle, rex::u32 guest_frame);

rex::u32 CurrentDepthPixelsGuestAddr();
rex::u32 CurrentDepthWidth();
rex::u32 CurrentDepthStridePixels();
bool HasRealDepthFrame();

int ProbePhysicalKinectCount();
int ProbePhysicalKinectV2Count();
int ProbeWebcamCount();

void SetSensorModePreference(SensorModePreference pref);
SensorModePreference GetSensorModePreference();
ActiveSensorKind GetActiveSensorKind();

struct HostInputSnapshot {
  bool focused = false;
  bool f2_down = false;
  bool y_down = false;
  bool p_down = false;
  bool space_down = false;
  bool enter_down = false;
  bool w_down = false;
  bool left_mouse_down = false;
  bool left_down = false;
  bool right_down = false;
  bool up_down = false;
  bool down_down = false;
  bool a_down = false;
  bool d_down = false;
  bool k1_down = false;
  bool k2_down = false;
  bool k3_down = false;
  bool k4_down = false;
  bool q_down = false;
  bool e_down = false;
  bool has_cursor = false;
  float cursor_nx = 0.5f;
  float cursor_ny = 0.5f;
};
void UpdateHostInputSnapshot(const HostInputSnapshot& snap);

rex::u32 EnableSkeletonTracking(rex::u32 flags);
rex::u32 SetTrackedSkeletons(const rex::be_u32* tracking_ids);
rex::u32 GetNextSkeletonFrame(rex::u32 wait_ms, XboxNuiSkeletonFrame* out_frame);
rex::u32 GetColorPixelCoordinatesFromDepthPixel(rex::u32 color_resolution,
                                                const rex::be_u32* view_area,
                                                rex::i32 depth_x, rex::i32 depth_y,
                                                rex::u32 depth_value,
                                                rex::be_i32* out_color_x,
                                                rex::be_i32* out_color_y);
rex::u32 GetElevationAngle(rex::be_i32* out_angle, rex::be_u32* out_flags);
bool IsReady();
bool IsUsingVirtualKinect();

bool HasRealDetectedSkeleton();
bool HasRealTrackedSkeleton();
bool ConsumeVirtualWaveTrigger();

void SetForceVirtualKinect(bool enabled);
void SetAutoSkipIntro(bool enabled);
void SetAutoStartTitle(bool enabled);
void SetMouseCursorControl(bool enabled);
void SetLogMenuButtons(bool enabled);
bool GetLogMenuButtons();
void SetTestCameraSilhouette(bool enabled);

void SetControllerGlyphFamily(ControllerGlyphFamily family);
ControllerGlyphFamily GetControllerGlyphFamily();

void SetOpenSettingsCallback(std::function<void()> callback);
void SetOpenKinectTunerCallback(std::function<void(bool)> callback);
void SetOverlayOpenQuery(std::function<bool()> query);
void OpenSettingsMenu();
void OpenKinectTuner(bool from_game_guide = false);

void SetHudPointerCaptured(bool captured);
void SetPreviewCaptureEnabled(bool enabled);
void TriggerVirtualWaveNow();
void TriggerGuidePauseNow();

void SetNintendoSwapAB(bool swap);
bool GetNintendoSwapAB();
void SetStickDeadzone(float dz);
float GetStickDeadzone();
void UpdateGamepadSnapshot(float lx, float ly, float rx, float ry, rex::u8 lt, rex::u8 rt, rex::u16 buttons, bool nintendo_family);
inline void UpdateGamepadSnapshot(float lx, float ly, rex::u16 buttons, bool nintendo_family) {
  UpdateGamepadSnapshot(lx, ly, 0.0f, 0.0f, 0, 0, buttons, nintendo_family);
}
bool IsGamepadBackDown();
bool IsGamepadConfirmDown();
void GetGamepadUiAxes(float& out_lx, float& out_ly, rex::u16& out_buttons);

void ReportMenuButtonSample(rex::u32 btn_addr, bool is_right, float start_ang, float end_ang,
                            float min_r, float max_r, bool state5, bool hovered);
VirtualHudState GetVirtualHudState();
KinectPreviewSnapshot GetKinectPreviewSnapshot();

}
