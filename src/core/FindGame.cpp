#include "fu/FindGame.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <vector>

#include "fu/GameData.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace fu {
namespace {

bool namedIso(const fs::path &file) {
  auto extension = file.extension().native();
  for (auto &c : extension)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return extension == fs::path(".iso").native();
}

// Windows programs have a PE header where the DOS one's has an LE header.
bool isWindowsProgram(const Bytes &exe) {
  if (exe.size() < 0x40) return false;
  const uint32_t header = readU32(exe, 0x3c);
  return header <= exe.size() - 4 &&
         std::memcmp(exe.data() + header, "PE\0\0", 4) == 0;
}

// Nothing if this isn't the game's CD. Throws if it can't be read.
std::optional<GameImage> gameImage(const fs::path &file) {
  const std::string path = file.string();
  if (!IsoImage::looksLikeIso(path)) return std::nullopt;
  const GameFiles files(path);
  const auto exe = files.find("FLIGHT.EXE");
  if (!exe || !files.find("CAT00LG.RES")) return std::nullopt;
  return GameImage{path, isWindowsProgram(files.read(*exe))};
}

} // namespace

std::optional<fs::path> programFolder() {
#ifdef _WIN32
  std::wstring path(32768, L'\0'); // the longest there is
  const DWORD length =
      GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  if (length == 0 || length >= path.size()) return std::nullopt;
  path.resize(length);
  return fs::path(path).parent_path();
#else
  std::error_code ec;
  const fs::path program = fs::read_symlink("/proc/self/exe", ec);
  if (ec) return std::nullopt;
  // The AppImage's own start sets both. A program started from some other
  // AppImage inherits them, but isn't inside that one.
  const char *image = std::getenv("APPIMAGE");
  const char *unpacked = std::getenv("APPDIR");
  if (image && image[0] == '/' && unpacked && unpacked[0] == '/') {
    const fs::path inside =
        program.lexically_relative(fs::weakly_canonical(unpacked, ec));
    if (!ec && !inside.empty() && *inside.begin() != "..")
      return fs::path(image).parent_path();
  }
  return program.parent_path();
#endif
}

std::optional<GameImage> findGameImage(const fs::path &folder) {
  std::vector<fs::path> candidates;
  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end;
       it.increment(ec)) {
    std::error_code unreadable;
    if (namedIso(it->path()) && it->is_regular_file(unreadable))
      candidates.push_back(it->path());
  }
  std::sort(candidates.begin(), candidates.end());

  std::optional<GameImage> found;
  for (const fs::path &file : candidates) {
    try {
      auto image = gameImage(file);
      if (!image) continue;
      if (image->windows95) return image;
      if (!found) found = std::move(image);
    } catch (const std::exception &) { // damaged, or no right to read it
    }
  }
  return found;
}

} // namespace fu
