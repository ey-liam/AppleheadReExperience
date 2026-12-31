#pragma once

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

struct VirtualHudState {
  bool active_virtual = false;
  bool real_kinect_connected = false;
  int real_detected_count = 0;
  int real_tracked_count = 0;
  bool has_menu_buttons = false;
  bool on_main_menu = false;
  bool aiming = false;
  bool hovered = false;
  bool is_right_arm = false;
  bool confirm_glove_ready = false;
  float cursor_nx = 0.5f;
  float cursor_ny = 0.5f;
  int active_left_count = 0;
  int active_right_count = 0;
};

constexpr rex::u32 kNuiErrFrameNoData = 0x83010001u;
constexpr rex::u32 kNuiDeviceStatusReady = 3u;

rex::u32 Initialize(rex::u32 flags);
void Shutdown();
void StopTicker();

rex::u32 SetFrameEndEvent(rex::u32 event_handle, rex::u32 flags);
rex::u32 OpenImageStream(rex::u32 image_type, rex::u32 resolution, rex::u32 flags,
                         rex::u32 frame_limit, rex::be_u32* out_handle);
rex::u32 GetNextImageFrame(rex::u32 guest_handle, rex::u32 wait_ms, rex::be_u32* out_frame_slot);
rex::u32 ReleaseImageFrame(rex::u32 guest_handle, rex::u32 guest_frame);
// Latest delivered depth buffer (guest address + width), for CamToolsDepthRefine.
rex::u32 CurrentDepthPixelsGuestAddr();
rex::u32 CurrentDepthWidth();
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
// True when the real sensor delivered a detected (state >= 1) / tracked (state 2)
// skeleton in its latest frame.
bool HasRealDetectedSkeleton();
bool HasRealTrackedSkeleton();
bool ConsumeVirtualWaveTrigger();

void SetForceVirtualKinect(bool enabled);
void SetAutoSkipIntro(bool enabled);
void SetAutoStartTitle(bool enabled);
void SetMouseCursorControl(bool enabled);
void SetLogMenuButtons(bool enabled);
bool GetLogMenuButtons();

void SetOpenSettingsCallback(std::function<void()> callback);
void SetOverlayOpenQuery(std::function<bool()> query);
void OpenSettingsMenu();

void SetHudPointerCaptured(bool captured);
void TriggerVirtualWaveNow();
void TriggerGuidePauseNow();

void ReportMenuButtonSample(rex::u32 btn_addr, bool is_right, float start_ang, float end_ang,
                            float min_r, float max_r, bool state5, bool hovered);
VirtualHudState GetVirtualHudState();

}  // namespace applehead::nui
