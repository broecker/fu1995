#pragma once
// Finds the game without being told where it is: a CD image in the program's
// own folder.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace fu {

// The folder the program is in, as its user sees it: for an AppImage the one
// with the .AppImage file, not the place it is unpacked to. Started through a
// symbolic link, the link's folder comes first, then the program's own. Empty
// if the system doesn't say.
std::vector<std::filesystem::path> programFolders();

struct GameImage {
  std::string path;
  bool windows95 = false; // the Windows 95 edition's CD, else the DOS one's
};

// The Flight Unlimited CD image (*.iso or *.bin, in any case) directly in one of
// these folders, told by its contents, not its name. A link to one will do. The
// Windows 95 edition's goes first, then the first by folder and name. Files that
// can't be read or are something else are passed over.
std::optional<GameImage>
findGameImage(const std::vector<std::filesystem::path> &folders);

} // namespace fu
