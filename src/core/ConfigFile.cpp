#include "fu/ConfigFile.h"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace fs = std::filesystem;

namespace fu {
namespace {

std::string trimmed(const std::string &s) {
  constexpr const char *kSpace = " \t\r";
  const size_t first = s.find_first_not_of(kSpace);
  if (first == std::string::npos) return "";
  return s.substr(first, s.find_last_not_of(kSpace) - first + 1);
}

// The key and the value of a line; an empty key if it has none.
std::pair<std::string, std::string> parsed(const std::string &line) {
  const std::string text = trimmed(line);
  const size_t equals = text.find('=');
  if (text.empty() || text[0] == '#' || equals == std::string::npos) return {};
  return {trimmed(text.substr(0, equals)), trimmed(text.substr(equals + 1))};
}

std::vector<std::string> readLines(const fs::path &file) {
  std::vector<std::string> lines;
  if (!fs::exists(file)) return lines;
  std::ifstream in(file);
  for (std::string line; std::getline(in, line);) lines.push_back(line);
  if (!in.eof()) throw std::runtime_error("can't read " + file.string());
  return lines;
}

#ifndef _WIN32
// The XDG base directory specification: an absolute path, or it is ignored.
std::optional<fs::path> xdgFolder(const char *variable, const char *inHome) {
  if (const char *xdg = std::getenv(variable); xdg && xdg[0] == '/')
    return fs::path(xdg) / "fu1995";
  if (const char *home = std::getenv("HOME"); home && home[0] == '/')
    return fs::path(home) / inHome / "fu1995";
  return std::nullopt;
}
#endif

} // namespace

std::optional<fs::path> configFolder() {
#ifdef _WIN32
  // TODO(windows): the user's roaming application data, %APPDATA%\fu1995, by
  // SHGetKnownFolderPath(FOLDERID_RoamingAppData). The rest of this file is
  // standard C++. Until then nothing is stored there.
  return std::nullopt;
#else
  return xdgFolder("XDG_CONFIG_HOME", ".config");
#endif
}

std::optional<fs::path> dataFolder() {
#ifdef _WIN32
  return std::nullopt; // TODO(windows): as above
#else
  return xdgFolder("XDG_DATA_HOME", ".local/share");
#endif
}

ConfigValues parseConfig(const std::string &text) {
  ConfigValues values;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);)
    if (auto [key, value] = parsed(line); !key.empty())
      values[key] = std::move(value);
  return values;
}

ConfigValues readConfig(const fs::path &file) {
  ConfigValues values;
  for (const std::string &line : readLines(file))
    if (auto [key, value] = parsed(line); !key.empty())
      values[key] = std::move(value);
  return values;
}

void updateConfig(const fs::path &file, const ConfigValues &changes) {
  // A link stays one: what it points to is replaced.
  const fs::path target = fs::exists(file) ? fs::canonical(file) : file;
  std::vector<std::string> lines = readLines(target);
  ConfigValues left = changes;
  for (std::string &line : lines) {
    const std::string key = parsed(line).first;
    const auto change = changes.find(key);
    if (key.empty() || change == changes.end()) continue;
    line = key + " = " + change->second;
    left.erase(key);
  }
  for (const auto &[key, value] : left) lines.push_back(key + " = " + value);

  if (target.has_parent_path()) fs::create_directories(target.parent_path());
  fs::path fresh = target;
  fresh += ".new";
  {
    std::ofstream out(fresh, std::ios::trunc);
    for (const std::string &line : lines) out << line << '\n';
    out.close();
    if (!out) throw std::runtime_error("can't write " + fresh.string());
  }
  fs::rename(fresh, target);
}

} // namespace fu
