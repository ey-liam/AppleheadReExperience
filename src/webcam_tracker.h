#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "kinect_nui_bridge.h"

namespace applehead::nui::webcam {

enum class WebcamBackendKind {
  kNone = 0,
  kLegacySensorBridge = 1,
  kNativeOnnxMoveNet = 2,
  kNativeMotionFallback = 3,
};

void SetDataRoot(const std::filesystem::path& data_root,
                 const std::filesystem::path& exe_dir);

std::vector<std::string> ListCameras();
void SetPreferredCameraIndex(int index);
int GetPreferredCameraIndex();

bool Start();
void Stop();
bool IsRunning();

bool IsAiModelReady();
void ReloadAiModel();
bool IsLegacySensorBridgeActive();
WebcamBackendKind ActiveBackendKind();
std::string ActiveStatusLabel(bool spanish);

bool PollSkeletonFrame(WinNuiSkeletonFrame& out_frame, int& out_detected, int& out_tracked);
bool CopyLatestColor640x480Bgra(std::vector<std::uint8_t>& out_bgra);
bool CopyLatestDepth320x240Packed(std::vector<std::uint16_t>& out_packed);

}
