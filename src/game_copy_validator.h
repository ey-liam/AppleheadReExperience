#pragma once

#include <filesystem>
#include <string>

#include <rex/types.h>

namespace applehead::copy {

constexpr rex::u32 kExpectedTitleId = 0x55530851u;
constexpr rex::u32 kExpectedMediaId = 0x7E956E6Du;

enum class GameCopyFormat {
  kInvalid = 0,
  kExtractedFolder,
  kDiscImageIso,
  kGodPackage,
};

struct GameCopyValidation {
  bool ok = false;
  GameCopyFormat format = GameCopyFormat::kInvalid;
  std::filesystem::path resolved_mount_path;
  rex::u32 title_id = 0u;
  rex::u32 media_id = 0u;
  std::string reason_en;
  std::string reason_es;
};

GameCopyValidation ValidateAndResolveGameCopy(const std::filesystem::path& input_path);
const char* GameCopyFormatLabel(GameCopyFormat fmt, bool spanish);

}
