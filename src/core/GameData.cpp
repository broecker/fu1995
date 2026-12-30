#include "fu/GameData.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace fu {
namespace fs = std::filesystem;

namespace {

std::string upper(std::string s) {
  for (auto &c : s)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

std::string baseName(const std::string &path) {
  const auto slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

} // namespace

GameFiles::GameFiles(const std::string &path) : source_(path) {
  auto add = [&](const std::string &p) {
    paths_.push_back(p);
    const std::string key = upper(baseName(p));
    auto it = byName_.find(key);
    if (it == byName_.end() || p.size() < it->second.size()) byName_[key] = p;
  };
  std::error_code ec;
  if (fs::is_directory(path, ec)) {
    constexpr int kMaxDepth = 8;
    fs::recursive_directory_iterator it(
        path, fs::directory_options::skip_permission_denied, ec),
        end;
    for (; !ec && it != end; it.increment(ec)) {
      if (it.depth() > kMaxDepth) it.disable_recursion_pending();
      if (it->is_regular_file(ec)) add(it->path().string());
    }
  } else if (fs::is_regular_file(path, ec) && IsoImage::looksLikeIso(path)) {
    iso_ = std::make_unique<IsoImage>(path);
    for (const auto &e : iso_->entries())
      if (!e.directory) add(e.path);
  } else {
    throw std::runtime_error(
        path + ": not a folder or a CD image (.iso, .bin or .cue)");
  }
}

std::optional<std::string> GameFiles::find(const std::string &name) const {
  auto it = byName_.find(upper(name));
  if (it == byName_.end()) return std::nullopt;
  return it->second;
}

std::optional<std::string> GameFiles::find(const std::string &folder,
                                           const std::string &name) const {
  const std::string wantDir = upper(folder), wantName = upper(name);
  for (const std::string &p : paths_) {
    if (upper(baseName(p)) != wantName) continue;
    const auto slash = p.find_last_of("/\\");
    if (slash != std::string::npos &&
        upper(baseName(p.substr(0, slash))) == wantDir)
      return p;
  }
  return std::nullopt;
}

std::vector<std::string> GameFiles::findAll(const std::string &name) const {
  std::vector<std::string> out;
  for (const std::string &p : paths_)
    if (upper(baseName(p)) == upper(name)) out.push_back(p);
  return out;
}

Bytes GameFiles::read(const std::string &path) const {
  if (iso_) {
    const IsoEntry *e = iso_->find(path);
    if (!e) throw std::runtime_error(path + ": not on the CD image");
    return iso_->read(*e);
  }
  return readFile(path);
}

Bytes GameFiles::head(const std::string &path, size_t count) const {
  if (iso_) {
    const IsoEntry *e = iso_->find(path);
    if (!e) throw std::runtime_error(path + ": not on the CD image");
    IsoEntry start = *e;
    start.size = static_cast<uint32_t>(std::min<size_t>(e->size, count));
    return iso_->read(start);
  }
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("cannot open " + path);
  Bytes out(count);
  file.read(reinterpret_cast<char *>(out.data()),
            static_cast<std::streamsize>(count));
  out.resize(static_cast<size_t>(file.gcount()));
  return out;
}

std::string GameFiles::where(const std::string &path) const {
  return iso_ ? path + " in " + source_ : path;
}

std::vector<std::string> GameFiles::list(const std::string &folder) const {
  const std::string want = upper(folder);
  std::vector<std::string> out;
  for (const auto &[name, path] : byName_) {
    const auto slash = path.find_last_of("/\\");
    if (slash == std::string::npos) continue;
    const std::string dir = path.substr(0, slash);
    if (upper(baseName(dir)) == want) out.push_back(path);
  }
  return out; // byName_ is ordered by name
}

ResFile GameFiles::openRes(const std::string &name) const {
  const auto path = find(name);
  if (!path) throw std::runtime_error(name + " not found in " + source_);
  return ResFile::fromBytes(read(*path), *path);
}

} // namespace fu
