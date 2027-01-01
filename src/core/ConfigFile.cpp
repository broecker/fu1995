#include "fu/ConfigFile.h"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h, whose types they need.
#include <knownfolders.h>
#include <shlobj.h>
#endif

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

#ifdef _WIN32
// This project's folder in one of the user's folders that Windows knows.
std::optional<fs::path> knownFolder(const KNOWNFOLDERID &id) {
  PWSTR path = nullptr;
  std::optional<fs::path> out;
  if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)))
    out = fs::path(path) / "fu1995";
  CoTaskMemFree(path); // also if it failed
  return out;
}
#else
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
  return knownFolder(FOLDERID_RoamingAppData);
#else
  return xdgFolder("XDG_CONFIG_HOME", ".config");
#endif
}

std::optional<fs::path> dataFolder() {
#ifdef _WIN32
  // Not the roaming one, which may be copied over the network at each login:
  // an area takes many megabytes.
  return knownFolder(FOLDERID_LocalAppData);
#else
  return xdgFolder("XDG_DATA_HOME", ".local/share");
#endif
}

std::optional<fs::path> flightsFolder() {
  if (const char *own = std::getenv("FU1995_FLIGHTS"); own && *own) return fs::path(own);
  const auto folder = dataFolder();
  return folder ? std::optional(*folder / "flights") : std::nullopt;
}

std::vector<fs::path> flightFiles() {
  std::vector<fs::path> files;
  const auto folder = flightsFolder();
  if (!folder) return files;
  std::error_code error;
  for (fs::directory_iterator i(*folder, error), end; !error && i != end;
       i.increment(error)) {
    std::string kind = i->path().extension().string();
    for (char &c : kind)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (kind == ".rec") files.push_back(i->path());
  }
  return files;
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
