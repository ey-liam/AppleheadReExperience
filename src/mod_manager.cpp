#include "mod_manager.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <string_view>

#include <rex/logging/log_category.h>
#include <rex/string/text.h>

namespace applehead::mods {

namespace {

std::string_view Trim(std::string_view sv) {
  while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' ||
                         sv.front() == '\n')) {
    sv.remove_prefix(1);
  }
  while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' ||
                         sv.back() == '\n')) {
    sv.remove_suffix(1);
  }
  return sv;
}

std::string Unquote(std::string_view sv) {
  sv = Trim(sv);
  if (sv.size() >= 2 &&
      ((sv.front() == '"' && sv.back() == '"') || (sv.front() == '\'' && sv.back() == '\''))) {
    return std::string(sv.substr(1, sv.size() - 2));
  }
  return std::string(sv);
}

std::map<std::string, bool> LoadEnabledMap(const std::filesystem::path& state_path) {
  std::map<std::string, bool> result;
  std::ifstream in(state_path);
  if (!in.is_open()) {
    return result;
  }
  std::string line;
  while (std::getline(in, line)) {
    const std::string_view sv = Trim(line);
    if (sv.empty() || sv.front() == '#' || sv.front() == '[') {
      continue;
    }
    const size_t eq = sv.find('=');
    if (eq == std::string_view::npos) {
      continue;
    }
    const std::string key = Unquote(sv.substr(0, eq));
    const std::string val = Unquote(sv.substr(eq + 1));
    if (!key.empty()) {
      result[key] = (val == "true" || val == "1");
    }
  }
  return result;
}

void ParseModToml(const std::filesystem::path& toml_path, ModEntry& mod) {
  std::ifstream in(toml_path);
  if (!in.is_open()) {
    return;
  }
  std::string line;
  while (std::getline(in, line)) {
    const std::string_view sv = Trim(line);
    if (sv.empty() || sv.front() == '#' || sv.front() == '[') {
      continue;
    }
    const size_t eq = sv.find('=');
    if (eq == std::string_view::npos) {
      continue;
    }
    const std::string_view key = Trim(sv.substr(0, eq));
    const std::string val = Unquote(sv.substr(eq + 1));
    if (key == "name" && !val.empty()) {
      mod.display_name = val;
    } else if (key == "author") {
      mod.author = val;
    } else if (key == "version") {
      mod.version = val;
    } else if (key == "description") {
      mod.description = val;
    }
  }
}

bool DirectoryHasModFiles(const std::filesystem::path& dir) {
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) {
    return false;
  }
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    const std::string name = entry.path().filename().string();
    if (name == "mod.toml" || name == "README.md" || name == "LEEME.txt" || name == "textures") {
      continue;
    }
    return true;
  }
  return false;
}

}

void EnsureModsFolderAndGuide(const std::filesystem::path& docs_root,
                              const std::filesystem::path& data_root) {
  if (data_root.empty()) {
    return;
  }
  std::error_code ec;
  const auto mods_dir = data_root / "mods";
  std::filesystem::create_directories(mods_dir, ec);
  const auto dst = mods_dir / "LEEME-MODS.txt";
  const auto src = docs_root / "docs" / "LEEME-MODS.txt";
  if (!std::filesystem::exists(dst, ec) && std::filesystem::is_regular_file(src, ec)) {
    std::filesystem::copy_file(src, dst, ec);
  }
}

std::vector<ModEntry> ScanMods(const std::filesystem::path& exe_dir) {
  std::vector<ModEntry> mods;
  if (exe_dir.empty()) {
    return mods;
  }
  std::error_code ec;
  const auto mods_dir = exe_dir / "mods";
  if (!std::filesystem::is_directory(mods_dir, ec)) {
    return mods;
  }
  const auto enabled_map = LoadEnabledMap(mods_dir / "mods_state.toml");

  for (const auto& entry : std::filesystem::directory_iterator(mods_dir, ec)) {
    if (!entry.is_directory(ec)) {
      continue;
    }
    const std::string folder = entry.path().filename().string();
    if (folder.empty() || folder.front() == '.') {
      continue;
    }
    ModEntry mod;
    mod.folder_name = folder;
    mod.display_name = folder;
    mod.root_path = entry.path();

    const auto toml_path = mod.root_path / "mod.toml";
    if (std::filesystem::is_regular_file(toml_path, ec)) {
      ParseModToml(toml_path, mod);
    }

    const auto assets_sub = mod.root_path / "assets";
    if (std::filesystem::is_directory(assets_sub, ec)) {
      mod.overlay_path = assets_sub;
      mod.has_overlay_files = true;
    } else {
      mod.overlay_path = mod.root_path;
      mod.has_overlay_files = DirectoryHasModFiles(mod.root_path);
    }

    mod.has_textures = std::filesystem::is_directory(mod.root_path / "textures", ec);

    if (const auto it = enabled_map.find(folder); it != enabled_map.end()) {
      mod.enabled = it->second;
    } else {
      mod.enabled = true;
    }
    mods.push_back(std::move(mod));
  }

  std::sort(mods.begin(), mods.end(), [](const ModEntry& a, const ModEntry& b) {
    return a.folder_name < b.folder_name;
  });
  return mods;
}

void SaveModsState(const std::filesystem::path& exe_dir, const std::vector<ModEntry>& mods) {
  if (exe_dir.empty()) {
    return;
  }
  std::error_code ec;
  const auto mods_dir = exe_dir / "mods";
  std::filesystem::create_directories(mods_dir, ec);
  std::ofstream out(mods_dir / "mods_state.toml");
  if (!out.is_open()) {
    return;
  }
  out << "# Applehead Re-Experience enabled mods\n";
  for (const auto& mod : mods) {
    out << "\"" << mod.folder_name << "\" = " << (mod.enabled ? "true" : "false") << "\n";
  }
}

std::string BuildGameOverlaysValue(const std::vector<ModEntry>& mods) {
  std::string joined;
  for (const auto& mod : mods) {
    if (!mod.enabled || !mod.has_overlay_files) {
      continue;
    }
    if (!joined.empty()) {
      joined.push_back('|');
    }
    joined += rex::string::PathToUTF8(mod.overlay_path);
  }
  return joined;
}

}
