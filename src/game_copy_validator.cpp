#include "game_copy_validator.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <format>
#include <fstream>
#include <span>
#include <system_error>
#include <unordered_set>
#include <vector>

namespace applehead::copy {

namespace {

uint32_t ReadBE32(std::span<const uint8_t> d, size_t off) {
  return (static_cast<uint32_t>(d[off]) << 24) |
         (static_cast<uint32_t>(d[off + 1]) << 16) |
         (static_cast<uint32_t>(d[off + 2]) << 8) |
         static_cast<uint32_t>(d[off + 3]);
}

uint16_t ReadLE16(std::span<const uint8_t> d, size_t off) {
  return static_cast<uint16_t>(d[off]) |
         (static_cast<uint16_t>(d[off + 1]) << 8);
}

uint32_t ReadLE32(std::span<const uint8_t> d, size_t off) {
  return static_cast<uint32_t>(d[off]) |
         (static_cast<uint32_t>(d[off + 1]) << 8) |
         (static_cast<uint32_t>(d[off + 2]) << 16) |
         (static_cast<uint32_t>(d[off + 3]) << 24);
}

std::string ToLowerAscii(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for (unsigned char c : sv) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

bool EndsWithIgnoreCase(std::string_view s, std::string_view suffix) {
  if (s.size() < suffix.size()) return false;
  return EqualsIgnoreCase(s.substr(s.size() - suffix.size()), suffix);
}

bool IsCompressedExtension(const std::string& low_ext) {
  return low_ext == ".zip" || low_ext == ".rar" || low_ext == ".7z" ||
         low_ext == ".tar" || low_ext == ".gz" || low_ext == ".bz2" ||
         low_ext == ".xz";
}

bool IsXContentMagic(std::span<const uint8_t> d) {
  if (d.size() < 4) return false;
  const uint32_t m = ReadBE32(d, 0);
  return m == 0x4C495645u || m == 0x50495253u || m == 0x434F4E20u;
}

bool ParseXex2Header(std::span<const uint8_t> data, rex::u32& out_title_id,
                     rex::u32& out_media_id) {
  if (data.size() < 0x18) return false;
  const uint32_t magic = ReadBE32(data, 0);
  if (magic != 0x58455832u) return false;
  const uint32_t count = std::min<uint32_t>(ReadBE32(data, 0x14), 256u);
  for (uint32_t i = 0; i < count; ++i) {
    const size_t entry_off = 0x18 + static_cast<size_t>(i) * 8u;
    if (entry_off + 8u > data.size()) break;
    const uint32_t key = ReadBE32(data, entry_off);
    const uint32_t val = ReadBE32(data, entry_off + 4u);
    if (key == 0x00040006u) {
      if (static_cast<uint64_t>(val) + 0x18u > data.size()) return false;
      out_media_id = ReadBE32(data, val);
      out_title_id = ReadBE32(data, static_cast<size_t>(val) + 0x0Cu);
      return true;
    }
  }
  return false;
}

bool IsGameAssetFilename(std::string_view name) {
  return EqualsIgnoreCase(name, "ww.sku") ||
         EqualsIgnoreCase(name, "NuiIdentity.bin.be") ||
         EndsWithIgnoreCase(name, "_L.LIN");
}

bool ReadFilePrefix(const std::filesystem::path& file, size_t max_bytes,
                    std::vector<uint8_t>& out) {
  std::ifstream in(file, std::ios::binary);
  if (!in.is_open()) return false;
  out.assign(max_bytes, 0);
  in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(max_bytes));
  const std::streamsize got = in.gcount();
  if (got <= 0) {
    out.clear();
    return false;
  }
  out.resize(static_cast<size_t>(got));
  return true;
}

bool HasEntryCaseInsensitive(const std::filesystem::path& dir, std::string_view name,
                             bool expect_dir, std::filesystem::path& out_path) {
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) return false;
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if (ec) break;
    if (EqualsIgnoreCase(entry.path().filename().string(), name)) {
      if (expect_dir ? entry.is_directory(ec) : entry.is_regular_file(ec)) {
        out_path = entry.path();
        return true;
      }
    }
  }
  return false;
}

GameCopyValidation ValidateExtractedDir(const std::filesystem::path& dir, bool* out_had_xex) {
  if (out_had_xex) *out_had_xex = false;
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) return {};

  std::filesystem::path xex_path;
  bool has_data = false;
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if (ec) break;
    const std::string fn = entry.path().filename().string();
    if (entry.is_regular_file(ec)) {
      if (EqualsIgnoreCase(fn, "Default.xex")) {
        xex_path = entry.path();
      } else if (IsGameAssetFilename(fn)) {
        has_data = true;
      }
    }
  }
  if (xex_path.empty()) return {};
  if (out_had_xex) *out_had_xex = true;

  std::vector<uint8_t> bytes;
  if (!ReadFilePrefix(xex_path, 262144u, bytes)) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "Could not read Default.xex in selected folder.",
            "No se pudo leer Default.xex en la carpeta seleccionada."};
  }
  rex::u32 tid = 0u;
  rex::u32 mid = 0u;
  if (!ParseXex2Header(bytes, tid, mid)) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "Default.xex is not a valid Xbox 360 XEX2 executable.",
            "Default.xex no es un ejecutable valido XEX2 de Xbox 360."};
  }
  if (tid != kExpectedTitleId) {
    return {false, GameCopyFormat::kInvalid, {}, tid, mid,
            std::format("Wrong Xbox 360 game (TitleID {:08X}, expected 55530851).", tid),
            std::format("Juego incorrecto de Xbox 360 (TitleID {:08X}, se esperaba 55530851).", tid)};
  }
  if (!has_data) {
    return {false, GameCopyFormat::kInvalid, {}, tid, mid,
            "Extracted folder only contains Default.xex and is missing game data (.LIN / ww.sku / NuiIdentity.bin.be).",
            "La carpeta solo contiene Default.xex y le faltan archivos del juego (.LIN / ww.sku / NuiIdentity.bin.be)."};
  }
  return {true,
          GameCopyFormat::kExtractedFolder,
          dir,
          tid,
          mid,
          "Extracted folder verified (TitleID 55530851).",
          "Carpeta extraida verificada (TitleID 55530851)."};
}

GameCopyValidation ValidateGodHeaderFile(const std::filesystem::path& file) {
  std::vector<uint8_t> hdr;
  if (!ReadFilePrefix(file, 0x400u, hdr) || hdr.size() < 0x3B0u || !IsXContentMagic(hdr)) {
    return {};
  }
  const rex::u32 content_type = ReadBE32(hdr, 0x344u);
  const rex::u32 tid = ReadBE32(hdr, 0x360u);
  const rex::u32 vol_type = ReadBE32(hdr, 0x3A9u);
  if (tid != kExpectedTitleId) {
    return {false, GameCopyFormat::kInvalid, {}, tid, 0u,
            std::format("Wrong Xbox 360 package (TitleID {:08X}, expected 55530851).", tid),
            std::format("Paquete de Xbox 360 incorrecto (TitleID {:08X}, se esperaba 55530851).", tid)};
  }
  if (content_type == 0x00000002u) {
    return {false, GameCopyFormat::kInvalid, {}, tid, 0u,
            "Selected file is a DLC add-on package, not the full base game.",
            "El archivo seleccionado es un complemento DLC, no el juego base completo."};
  }
  if (vol_type == 1u) {
    const std::string data_dir_name = file.filename().string() + ".data";
    std::filesystem::path data_dir;
    std::filesystem::path data0;
    if (!HasEntryCaseInsensitive(file.parent_path(), data_dir_name, true, data_dir) ||
        !HasEntryCaseInsensitive(data_dir, "Data0000", false, data0)) {
      return {false, GameCopyFormat::kInvalid, {}, tid, 0u,
              "Incomplete GOD package: missing companion .data/Data0000 folder.",
              "Paquete GOD incompleto: falta la carpeta adjunta .data/Data0000."};
    }
  }
  return {true,
          GameCopyFormat::kGodPackage,
          file,
          tid,
          0u,
          "Xbox 360 GOD/SVOD package verified (TitleID 55530851).",
          "Paquete Xbox 360 GOD/SVOD verificado (TitleID 55530851)."};
}

GameCopyValidation ValidateIsoFile(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary | std::ios::ate);
  if (!in.is_open()) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "Could not open the selected .iso file.",
            "No se pudo abrir el archivo .iso seleccionado."};
  }
  const uint64_t file_size = static_cast<uint64_t>(in.tellg());
  constexpr uint64_t kSectorSize = 2048ULL;
  constexpr std::array<uint64_t, 5> kGameOffsets = {
      0x00000000ULL, 0x0000FB20ULL, 0x00020600ULL, 0x02080000ULL, 0x0FD90000ULL};
  constexpr const char* kMagic = "MICROSOFT*XBOX*MEDIA";

  std::array<uint8_t, 32> sec{};
  uint64_t game_offset = 0;
  bool found_magic = false;
  for (const uint64_t off : kGameOffsets) {
    const uint64_t probe = off + 32ULL * kSectorSize;
    if (probe + sec.size() > file_size) continue;
    in.seekg(static_cast<std::streamoff>(probe), std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(sec.data()), sec.size())) continue;
    if (std::memcmp(sec.data(), kMagic, 20) == 0) {
      game_offset = off;
      found_magic = true;
      break;
    }
  }
  if (!found_magic) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "File is not a valid Xbox 360 XDVDFS disc image (.iso).",
            "El archivo no es una imagen de disco Xbox 360 XDVDFS (.iso) valida."};
  }

  const uint32_t root_sector = ReadLE32(sec, 20);
  const uint32_t root_size = ReadLE32(sec, 24);
  const uint64_t root_off = game_offset + static_cast<uint64_t>(root_sector) * kSectorSize;
  if (root_size < 13u || root_size > 16u * 1024u * 1024u || root_off + root_size > file_size) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "Xbox 360 ISO root directory table is invalid or truncated.",
            "La tabla raiz de la imagen ISO de Xbox 360 es invalida o esta incompleta."};
  }

  std::vector<uint8_t> table(root_size);
  in.seekg(static_cast<std::streamoff>(root_off), std::ios::beg);
  if (!in.read(reinterpret_cast<char*>(table.data()), static_cast<std::streamsize>(root_size))) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "Failed reading Xbox 360 ISO root directory.",
            "No se pudo leer el directorio raiz de la imagen ISO."};
  }

  std::vector<uint32_t> stack;
  std::unordered_set<uint32_t> visited;
  stack.push_back(0u);
  bool found_xex = false;
  uint32_t xex_sector = 0u;
  uint32_t xex_length = 0u;
  bool has_data = false;

  while (!stack.empty() && visited.size() < 4096u) {
    const uint32_t off = stack.back();
    stack.pop_back();
    if (static_cast<uint64_t>(off) + 14u > table.size()) continue;
    if (!visited.insert(off).second) continue;

    const std::span<const uint8_t> node(table.data() + off, table.size() - off);
    const uint16_t left_dw = ReadLE16(node, 0);
    const uint16_t right_dw = ReadLE16(node, 2);
    const uint32_t sector = ReadLE32(node, 4);
    const uint32_t length = ReadLE32(node, 8);
    const uint8_t attr = node[12];
    const uint8_t name_len = node[13];
    if (14u + name_len > node.size()) continue;
    const std::string_view name(reinterpret_cast<const char*>(node.data() + 14), name_len);

    if ((attr & 0x10u) == 0u) {
      if (EqualsIgnoreCase(name, "Default.xex")) {
        found_xex = true;
        xex_sector = sector;
        xex_length = length;
      } else if (IsGameAssetFilename(name)) {
        has_data = true;
      }
    }
    if (left_dw != 0u && left_dw != 0xFFFFu) stack.push_back(static_cast<uint32_t>(left_dw) * 4u);
    if (right_dw != 0u && right_dw != 0xFFFFu) stack.push_back(static_cast<uint32_t>(right_dw) * 4u);
  }

  if (!found_xex) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "ISO image does not contain Default.xex.",
            "La imagen ISO no contiene Default.xex."};
  }

  const uint64_t xex_off = game_offset + static_cast<uint64_t>(xex_sector) * kSectorSize;
  const size_t to_read = static_cast<size_t>(std::min<uint32_t>(xex_length, 262144u));
  if (to_read < 0x18u || xex_off + to_read > file_size) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "Default.xex inside the ISO is truncated or corrupted.",
            "El archivo Default.xex dentro de la ISO esta incompleto o corrupto."};
  }
  std::vector<uint8_t> xex_bytes(to_read);
  in.seekg(static_cast<std::streamoff>(xex_off), std::ios::beg);
  if (!in.read(reinterpret_cast<char*>(xex_bytes.data()), static_cast<std::streamsize>(to_read))) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "Failed reading Default.xex from the ISO image.",
            "No se pudo leer Default.xex desde la imagen ISO."};
  }

  rex::u32 tid = 0u;
  rex::u32 mid = 0u;
  if (!ParseXex2Header(xex_bytes, tid, mid)) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "Default.xex inside the ISO is not a valid XEX2 executable.",
            "El archivo Default.xex dentro de la ISO no es un ejecutable XEX2 valido."};
  }
  if (tid != kExpectedTitleId) {
    return {false, GameCopyFormat::kInvalid, {}, tid, mid,
            std::format("Wrong Xbox 360 ISO game (TitleID {:08X}, expected 55530851).", tid),
            std::format("Imagen ISO de otro juego de Xbox 360 (TitleID {:08X}, se esperaba 55530851).", tid)};
  }
  if (!has_data) {
    return {false, GameCopyFormat::kInvalid, {}, tid, mid,
            "ISO is missing Michael Jackson: The Experience game data files.",
            "A la imagen ISO le faltan los archivos principales del juego."};
  }
  return {true,
          GameCopyFormat::kDiscImageIso,
          file,
          tid,
          mid,
          "Xbox 360 ISO verified (TitleID 55530851).",
          "Imagen ISO de Xbox 360 verificada (TitleID 55530851)."};
}

GameCopyValidation TryFindGodInDir(const std::filesystem::path& dir,
                                   GameCopyValidation& out_best_err) {
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) return {};

  auto check_candidate_dir = [&](const std::filesystem::path& cdir) -> GameCopyValidation {
    if (!std::filesystem::is_directory(cdir, ec)) return {};
    for (const auto& entry : std::filesystem::directory_iterator(cdir, ec)) {
      if (ec) break;
      if (!entry.is_regular_file(ec)) continue;
      if (entry.file_size(ec) < 0x400u) continue;
      const GameCopyValidation r = ValidateGodHeaderFile(entry.path());
      if (r.ok) return r;
      if (!r.reason_en.empty() && out_best_err.reason_en.empty()) {
        out_best_err = r;
      }
    }
    return {};
  };

  std::filesystem::path tid_dir;
  if (HasEntryCaseInsensitive(dir, "55530851", true, tid_dir)) {
    std::filesystem::path god_dir;
    if (HasEntryCaseInsensitive(tid_dir, "00007000", true, god_dir)) {
      if (auto r = check_candidate_dir(god_dir); r.ok) return r;
    }
    if (auto r = check_candidate_dir(tid_dir); r.ok) return r;
  }
  std::filesystem::path god_sub;
  if (HasEntryCaseInsensitive(dir, "00007000", true, god_sub)) {
    if (auto r = check_candidate_dir(god_sub); r.ok) return r;
  }
  if (auto r = check_candidate_dir(dir); r.ok) return r;
  return {};
}

GameCopyValidation ValidateInternal(const std::filesystem::path& input_path, int depth) {
  if (input_path.empty()) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "No game file or folder was provided.",
            "No se selecciono ningun archivo o carpeta del juego."};
  }
  std::error_code ec;
  if (!std::filesystem::exists(input_path, ec)) {
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "Selected path does not exist.",
            "La ruta seleccionada no existe."};
  }

  if (std::filesystem::is_regular_file(input_path, ec)) {
    const std::string ext = ToLowerAscii(input_path.extension().string());
    if (IsCompressedExtension(ext)) {
      return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
              "Compressed archive detected (.zip/.rar/.7z). Extract it first and pick the .iso, GOD folder, or extracted folder with Default.xex.",
              "Archivo comprimido detectado (.zip/.rar/.7z). Descomprimelo primero y selecciona la .iso, carpeta GOD o carpeta con Default.xex."};
    }
    if (EqualsIgnoreCase(input_path.filename().string(), "Default.xex")) {
      return ValidateExtractedDir(input_path.parent_path(), nullptr);
    }
    std::vector<uint8_t> head;
    if (ReadFilePrefix(input_path, 0x400u, head) && IsXContentMagic(head)) {
      return ValidateGodHeaderFile(input_path);
    }
    if (ext == ".iso") {
      return ValidateIsoFile(input_path);
    }
    const GameCopyValidation iso_try = ValidateIsoFile(input_path);
    if (iso_try.ok) return iso_try;
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "Unsupported file. Select an Xbox 360 .iso, a GOD package file, or Default.xex inside an extracted folder.",
            "Archivo no compatible. Selecciona una imagen .iso de Xbox 360, un paquete GOD o Default.xex dentro de una carpeta extraida."};
  }

  if (std::filesystem::is_directory(input_path, ec)) {
    bool had_xex = false;
    const GameCopyValidation ext_res = ValidateExtractedDir(input_path, &had_xex);
    if (had_xex) return ext_res;

    GameCopyValidation best_err;
    if (auto god_res = TryFindGodInDir(input_path, best_err); god_res.ok) {
      return god_res;
    }

    std::vector<std::filesystem::path> isos;
    std::vector<std::filesystem::path> subdirs;
    for (const auto& entry : std::filesystem::directory_iterator(input_path, ec)) {
      if (ec) break;
      const std::string fn = entry.path().filename().string();
      if (fn.empty() || fn.front() == '.') continue;
      if (entry.is_regular_file(ec) &&
          EqualsIgnoreCase(entry.path().extension().string(), ".iso")) {
        isos.push_back(entry.path());
      } else if (entry.is_directory(ec) && !EndsWithIgnoreCase(fn, ".data")) {
        subdirs.push_back(entry.path());
      }
    }
    if (isos.size() == 1u) {
      const GameCopyValidation iso_res = ValidateIsoFile(isos.front());
      if (iso_res.ok) return iso_res;
      if (best_err.reason_en.empty()) best_err = iso_res;
    }
    if (depth == 0 && subdirs.size() == 1u) {
      const GameCopyValidation sub_res = ValidateInternal(subdirs.front(), 1);
      if (sub_res.ok) return sub_res;
      if (best_err.reason_en.empty() && !sub_res.reason_en.empty()) best_err = sub_res;
    }
    if (!best_err.reason_en.empty()) {
      return best_err;
    }
    return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
            "No valid copy of Michael Jackson: The Experience (TitleID 55530851) found. Provide an extracted folder with Default.xex, a GOD package (55530851/00007000), or an .iso.",
            "No se encontro una copia valida de Michael Jackson: The Experience (TitleID 55530851). Usa una carpeta extraida con Default.xex, paquete GOD (55530851/00007000) o una .iso."};
  }

  return {false, GameCopyFormat::kInvalid, {}, 0u, 0u,
          "Selected path is neither a file nor a directory.",
          "La ruta seleccionada no es un archivo ni una carpeta."};
}

}

GameCopyValidation ValidateAndResolveGameCopy(const std::filesystem::path& input_path) {
  return ValidateInternal(input_path, 0);
}

const char* GameCopyFormatLabel(GameCopyFormat fmt, bool spanish) {
  switch (fmt) {
    case GameCopyFormat::kExtractedFolder:
      return spanish ? "Carpeta extraida (Default.xex)" : "Extracted folder (Default.xex)";
    case GameCopyFormat::kDiscImageIso:
      return spanish ? "Imagen de disco ISO (XDVDFS)" : "Disc image ISO (XDVDFS)";
    case GameCopyFormat::kGodPackage:
      return spanish ? "Paquete Xbox 360 GOD/SVOD" : "Xbox 360 GOD/SVOD package";
    default:
      return spanish ? "No verificada" : "Unverified";
  }
}

}
