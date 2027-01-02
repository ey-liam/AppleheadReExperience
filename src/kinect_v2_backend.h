#pragma once

#include <cstdint>
#include <vector>

#include "kinect_nui_bridge.h"

namespace applehead::nui::v2 {

bool IsDllInstalled();
int ProbeSensorCount();
bool Initialize();
void Shutdown();
bool IsActive();

bool PollSkeletonFrame(WinNuiSkeletonFrame& out_frame, int& out_detected, int& out_tracked);
bool PollColorFrame640x480Bgra(std::vector<std::uint8_t>& out_bgra);
bool PollDepthAndPlayer320x240(std::vector<std::uint16_t>& out_packed);

}
