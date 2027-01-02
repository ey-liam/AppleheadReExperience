#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace applehead::updater {

enum class UpdatePhase {
  kIdle = 0,
  kManagedByLauncher,
  kChecking,
  kUpToDate,
  kUpdateAvailable,
  kDownloading,
  kReadyToRestart,
  kError,
};

struct UpdateSnapshot {
  UpdatePhase phase = UpdatePhase::kIdle;
  std::string latest_tag;
  std::string release_url;
  std::string asset_url;
  std::string asset_name;
  std::string error_message;
  int progress_percent = 0;
};

bool IsManagedByRecompLauncher();
bool ShouldSkipOwnLauncherByEnv();

class AutoUpdater {
 public:
  AutoUpdater();
  ~AutoUpdater();

  void StartBackgroundCheck();
  void StartDownloadAndStage(const std::filesystem::path& exe_dir);
  bool LaunchStagedUpdateAndQuit(const std::filesystem::path& exe_dir);
  UpdateSnapshot GetSnapshot() const;

 private:
  void JoinWorker();

  mutable std::mutex mtx_;
  UpdateSnapshot snap_{};
  std::atomic<bool> cancel_{false};
  std::thread worker_;
};

}
