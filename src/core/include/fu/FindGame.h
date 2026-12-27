#pragma once
// Finds the game without being told where it is: a CD image in the program's
// own folder.

#include <filesystem>
#include <optional>
#include <string>

namespace fu {

// The folder the program is in, as its user sees it: for an AppImage the one
// with the .AppImage file, not the place it is unpacked to. Nothing if the
// system doesn't say.
std::optional<std::filesystem::path> programFolder();

struct GameImage {
  std::string path;
  bool windows95 = false; // the Windows 95 edition's CD, else the DOS one's
};

// The Flight Unlimited CD image (*.iso, in any case) directly in this folder,
// told by its contents, not its name. The Windows 95 edition's goes first,
// then the first by name. Files that can't be read or are something else are
// passed over.
std::optional<GameImage> findGameImage(const std::filesystem::path &folder);

} // namespace fu
