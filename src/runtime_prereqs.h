#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace applehead::prereqs {

enum class PrereqId {
  kVcRedistX64 = 0,
  kVulkanRuntime = 1,
  kKinectSdk18 = 2,
  kKinectSdk20 = 3,
  kWebcamAiPack = 4,
  kLegacySensorBridge = 5,
};

enum class PrereqState {
  kInstalled = 0,
  kMissing = 1,
  kNotApplicable = 2,
  kDownloading = 3,
  kInstalling = 4,
  kError = 5,
};

struct PrereqStatus {
  PrereqId id = PrereqId::kVcRedistX64;
  std::string name;
  std::string category;
  std::string required_note;
  std::string official_url;
  std::string download_url;
  PrereqState state = PrereqState::kMissing;
  int progress_pct = 0;
  std::string detail_msg;
  bool can_auto_install = false;
  bool is_required_core = false;
  bool optional_only = false;
};

void ConfigurePaths(const std::filesystem::path& data_root,
                    const std::filesystem::path& exe_dir);

void RefreshAll(bool spanish = true);
std::vector<PrereqStatus> GetStatuses(bool spanish = true);
PrereqStatus GetStatus(PrereqId id, bool spanish = true);

bool HasMissingRequiredForMode(const std::string& sensor_mode, bool spanish,
                               std::string& out_summary);

bool StartInstallOrDownload(PrereqId id);
bool OpenOfficialPage(PrereqId id);
void Shutdown();

}
