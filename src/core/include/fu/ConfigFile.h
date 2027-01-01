#pragma once
// Where a program keeps what its user has set, and the file it is kept in:
// text, a "key = value" on each line, and lines starting with # for notes.

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fu {

using ConfigValues = std::map<std::string, std::string>;

// This project's folder in the place the system has for settings, which may
// not exist yet; nothing if the system names none.
//   Linux     $XDG_CONFIG_HOME/fu1995, or ~/.config/fu1995
//   Windows   %APPDATA%\fu1995
std::optional<std::filesystem::path> configFolder();

// The same for the data its user adds, such as areas; it may not exist either.
//   Linux     $XDG_DATA_HOME/fu1995, or ~/.local/share/fu1995
//   Windows   %LOCALAPPDATA%\fu1995
std::optional<std::filesystem::path> dataFolder();

// The flights recorded by flight_unlimited, in the data folder's "flights",
// or the folder that $FU1995_FLIGHTS names.
std::optional<std::filesystem::path> flightsFolder();
// The recordings in it (*.rec), in no order; empty if there is no folder.
std::vector<std::filesystem::path> flightFiles();

// The values in a text of this form. Lines that aren't "key = value" are left
// out.
ConfigValues parseConfig(const std::string &text);

// Empty without a file. Lines that aren't "key = value" are left out. Throws if
// it is there and can't be read.
ConfigValues readConfig(const std::filesystem::path &file);
// Puts these values into the file, which keeps its other lines, and makes it
// (and its folder) if need be. It is replaced in one go, never left half
// written. Throws if it can't be.
void updateConfig(const std::filesystem::path &file,
                  const ConfigValues &changes);

} // namespace fu
