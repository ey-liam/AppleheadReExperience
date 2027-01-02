#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace applehead::mods {

struct ModEntry {
  std::string folder_name;
  std::string display_name;
  std::string author;
  std::string version;
  std::string description;
  std::filesystem::path root_path;
  std::filesystem::path overlay_path;
  bool has_textures = false;
  bool has_overlay_files = false;
  bool enabled = true;
};

void EnsureModsFolderAndGuide(const std::filesystem::path& docs_root,
                              const std::filesystem::path& data_root);
inline void EnsureModsFolderAndGuide(const std::filesystem::path& exe_dir) {
  EnsureModsFolderAndGuide(exe_dir, exe_dir);
}

std::vector<ModEntry> ScanMods(const std::filesystem::path& exe_dir);

void SaveModsState(const std::filesystem::path& exe_dir, const std::vector<ModEntry>& mods);

std::string BuildGameOverlaysValue(const std::vector<ModEntry>& mods);

}
