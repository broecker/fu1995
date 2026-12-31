#include "fu/FindGame.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <sstream>
#include <system_error>
#include <vector>

#include "fu/GameData.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <sys/auxv.h>
#endif

namespace fs = std::filesystem;

namespace fu {
namespace {

// A CUE sheet would only name one of these.
bool namedAsImage(const fs::path &file) {
  auto extension = file.extension().native();
  for (auto &c : extension)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return extension == fs::path(".iso").native() ||
         extension == fs::path(".bin").native();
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

#ifndef _WIN32
// Where the program was started: `name` as it was typed, with a folder or
// found on the PATH. Nothing if that isn't `program` or a link to it.
std::optional<fs::path> startedAs(const std::string &name,
                                  const fs::path &program) {
  if (name.empty()) return std::nullopt;
  std::vector<fs::path> places;
  if (name.find('/') != std::string::npos) {
    places.push_back(name);
  } else if (const char *path = std::getenv("PATH")) {
    std::istringstream in(path);
    for (std::string folder; std::getline(in, folder, ':');)
      places.push_back(fs::path(folder) / name);
  }
  for (const fs::path &place : places) {
    std::error_code ec;
    if (fs::equivalent(place, program, ec)) {
      fs::path file = fs::absolute(place, ec).lexically_normal();
      if (!ec) return file;
    }
  }
  return std::nullopt;
}
#endif

} // namespace

std::vector<fs::path> programFolders() {
#ifdef _WIN32
  std::wstring path(32768, L'\0'); // the longest there is
  const DWORD length =
      GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  if (length == 0 || length >= path.size()) return {};
  path.resize(length);
  return {fs::path(path).parent_path()};
#else
  std::error_code ec;
  fs::path program = fs::read_symlink("/proc/self/exe", ec);
  if (ec) return {};
  std::string started;
#ifdef __linux__
  // What was executed, before any link was followed.
  if (const auto name = getauxval(AT_EXECFN))
    started = reinterpret_cast<const char *>(name);
#endif
  // The AppImage's own start sets these. A program started from some other
  // AppImage inherits them, but isn't inside that one.
  const char *image = std::getenv("APPIMAGE");
  const char *unpacked = std::getenv("APPDIR");
  if (image && image[0] == '/' && unpacked && unpacked[0] == '/') {
    const fs::path inside =
        program.lexically_relative(fs::weakly_canonical(unpacked, ec));
    if (!ec && !inside.empty() && *inside.begin() != "..") {
      program = image;
      const char *typed = std::getenv("ARGV0");
      started = typed ? typed : "";
    }
  }
  std::vector<fs::path> folders;
  if (const auto link = startedAs(started, program))
    folders.push_back(link->parent_path());
  if (folders.empty() || folders.front() != program.parent_path())
    folders.push_back(program.parent_path());
  return folders;
#endif
}

std::optional<GameImage> findGameImage(const std::vector<fs::path> &folders) {
  std::vector<fs::path> candidates;
  for (const fs::path &folder : folders) {
    const auto before = static_cast<std::ptrdiff_t>(candidates.size());
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end;
         it.increment(ec)) {
      std::error_code unreadable;
      if (it->is_regular_file(unreadable) &&
          (namedAsImage(it->path()) ||
           (it->is_symlink(unreadable) &&
            namedAsImage(fs::canonical(it->path(), unreadable)))))
        candidates.push_back(it->path());
    }
    std::sort(candidates.begin() + before, candidates.end());
  }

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
