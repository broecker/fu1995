#include "fu/IsoImage.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <optional>
#include <sstream>

namespace fu {
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kSector = 2048;    // of data
constexpr uint32_t kRawSector = 2352; // with all that is around it
constexpr int kMaxDepth = 16;

std::string upper(std::string s) {
  for (char &c : s)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

std::string trimRight(std::string s) {
  while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) s.pop_back();
  return s;
}

// ISO9660 identifiers: d-characters plus the separators; anything else
// (including '/' and
// "..") would be unsafe to turn into a host path, so reject it.
bool safeName(const std::string &n) {
  if (n.empty() || n == "." || n == "..") return false;
  for (char c : n)
    if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' ||
          c == '-' || c == '~' || c == '$'))
      return false;
  return true;
}

// Where the data starts in a raw sector: after 12 bytes to synchronize on, the
// sector's address and its mode, and in mode 2 a header more. 0 if it has none.
uint32_t dataStart(const uint8_t *sector) {
  static constexpr uint8_t kSync[12] = {0,    0xff, 0xff, 0xff, 0xff, 0xff,
                                        0xff, 0xff, 0xff, 0xff, 0xff, 0};
  if (std::memcmp(sector, kSync, sizeof kSync) != 0) return 0;
  return sector[15] == 1 ? 16 : sector[15] == 2 ? 24 : 0;
}

// Whether the file's sectors are raw; nothing if it isn't an image.
std::optional<bool> rawSectors(std::ifstream &file) {
  uint8_t sector[kRawSector];
  const auto isVolume = [&](uint32_t size) {
    file.clear();
    file.seekg(16 * size);
    file.read(reinterpret_cast<char *>(sector), size);
    if (!file) return false;
    const uint32_t start = size == kSector ? 0 : dataStart(sector);
    return (size == kSector || start > 0) &&
           std::memcmp(sector + start + 1, "CD001", 5) == 0;
  };
  if (isVolume(kSector)) return false;
  if (isVolume(kRawSector)) return true;
  return std::nullopt;
}

// The file a CUE sheet has its first data track in, from lines such as
//   FILE "Flight Unlimited.bin" BINARY
//     TRACK 01 MODE1/2352
// Empty without one.
std::string cueFile(std::istream &cue) {
  std::string file;
  for (std::string line; std::getline(cue, line);) {
    std::istringstream in(line);
    std::string word;
    in >> word;
    if (word.starts_with("\xEF\xBB\xBF")) word.erase(0, 3); // UTF-8's mark
    if (upper(word) == "FILE") {
      in >> std::quoted(file, '"', '\0'); // a \ is a folder's
    } else if (upper(word) == "TRACK") {
      in >> word >> word; // the number, then what is in it
      if (upper(word).starts_with("MODE")) return file;
    }
  }
  return "";
}

// The image itself: `path`, or what it names if it is a CUE sheet.
fs::path imageFile(const std::string &path) {
  if (upper(fs::path(path).extension().string()) != ".CUE") return path;
  std::ifstream cue(path, std::ios::binary);
  if (!cue) throw std::runtime_error("cannot open " + path);
  std::string name = cueFile(cue);
  // Next to the sheet, wherever that says it once was, and in any case: the
  // sheet may be from a system that doesn't tell them apart.
  name.erase(0, name.find_last_of("/\\") + 1);
  if (name.empty()) throw FormatError(path + ": names no image with data");
  const fs::path folder = fs::path(path).parent_path();
  std::error_code ec;
  if (fs::is_regular_file(folder / name, ec)) return folder / name;
  for (fs::directory_iterator it(folder.empty() ? "." : folder, ec), end;
       !ec && it != end; it.increment(ec))
    if (upper(it->path().filename().string()) == upper(name)) return it->path();
  throw std::runtime_error(path + ": the image it names, " + name +
                           ", isn't next to it");
}

} // namespace

bool IsoImage::looksLikeIso(const std::string &path) {
  std::ifstream f(imageFile(path), std::ios::binary);
  return f && rawSectors(f);
}

IsoImage::IsoImage(const std::string &path)
    : path_(path), file_(imageFile(path), std::ios::binary) {
  if (!file_) throw std::runtime_error("cannot open " + path);
  raw_ = rawSectors(file_).value_or(false);
  file_.clear();
  file_.seekg(0, std::ios::end);
  fileSize_ = static_cast<uint64_t>(file_.tellg());

  // Find the primary volume descriptor (type 1) among the descriptors from
  // sector 16.
  Bytes pvd;
  for (uint32_t s = 16; s < 32; ++s) {
    Bytes d;
    readSectors(s, kSector, d);
    if (std::memcmp(d.data() + 1, "CD001", 5) != 0) break;
    if (d[0] == 1) {
      pvd = std::move(d);
      break;
    }
    if (d[0] == 255) break;
  }
  if (pvd.empty())
    throw FormatError(path + ": no ISO9660 primary volume descriptor");
  if (readU16(pvd, 128) != kSector)
    throw FormatError(path + ": unsupported logical block size");
  volumeId_ = trimRight(
      std::string(reinterpret_cast<const char *>(pvd.data()) + 40, 32));

  const ByteView root = subspan(pvd, 156, 34);
  walk(readU32(root, 2), readU32(root, 10), "", 0);
  std::sort(
      entries_.begin(), entries_.end(),
      [](const IsoEntry &a, const IsoEntry &b) { return a.path < b.path; });
}

void IsoImage::readSectors(uint32_t sector, uint32_t bytes, Bytes &out) const {
  const uint64_t stride = raw_ ? kRawSector : kSector, offset = sector * stride;
  const uint64_t sectors = (uint64_t{bytes} + kSector - 1) / kSector;
  if (offset + (raw_ ? sectors * stride : bytes) > fileSize_)
    throw FormatError(path_ + ": extent past end of image");
  out.resize(bytes);
  file_.clear();
  file_.seekg(static_cast<std::streamoff>(offset));
  if (!raw_) {
    file_.read(reinterpret_cast<char *>(out.data()), bytes);
    if (!file_) throw std::runtime_error(path_ + ": read failed");
    return;
  }
  constexpr uint64_t kAtOnce = 64;
  Bytes raw(std::min(sectors, kAtOnce) * kRawSector);
  for (uint64_t done = 0; done < sectors; done += kAtOnce) {
    const uint64_t count = std::min(sectors - done, kAtOnce);
    file_.read(reinterpret_cast<char *>(raw.data()),
               static_cast<std::streamsize>(count * kRawSector));
    if (!file_) throw std::runtime_error(path_ + ": read failed");
    for (uint64_t i = 0; i < count; ++i) {
      const uint8_t *from = &raw[i * kRawSector];
      const uint32_t start = dataStart(from);
      if (start == 0)
        throw FormatError(path_ + ": sector " +
                          std::to_string(sector + done + i) + " has no data");
      const uint64_t at = (done + i) * kSector;
      std::copy_n(from + start, std::min<uint64_t>(kSector, bytes - at),
                  out.begin() + static_cast<std::ptrdiff_t>(at));
    }
  }
}

void IsoImage::walk(uint32_t sector, uint32_t size, const std::string &prefix,
                    int depth) {
  if (depth > kMaxDepth) throw FormatError(path_ + ": directory tree too deep");
  if (std::find(visited_.begin(), visited_.end(), sector) != visited_.end())
    return; // cycle
  visited_.push_back(sector);

  Bytes dir;
  readSectors(sector, size, dir);
  for (uint32_t pos = 0; pos < dir.size();) {
    const uint8_t len = dir[pos];
    if (len == 0) { // records never cross sectors; zero means "skip to the next
                    // sector"
      pos = (pos / kSector + 1) * kSector;
      continue;
    }
    const ByteView rec = subspan(dir, pos, len);
    pos += len;
    if (len < 34) continue;
    const uint8_t nameLen = rec[32];
    if (nameLen == 1 && (rec[33] == 0 || rec[33] == 1))
      continue; // "." and ".."
    const ByteView rawName = subspan(rec, 33, nameLen);
    std::string name(rawName.begin(), rawName.end());
    if (auto semi = name.find(';'); semi != std::string::npos)
      name.resize(semi);
    if (!name.empty() && name.back() == '.') name.pop_back();
    if (!safeName(name))
      throw FormatError(path_ + ": unsafe file name in image: " + name);

    IsoEntry e;
    e.path = prefix + "/" + name;
    e.sector = readU32(rec, 2);
    e.size = readU32(rec, 10);
    e.directory = rec[25] & 0x02;
    if (rec[25] & 0x80)
      throw FormatError(path_ +
                        ": multi-extent files are not supported: " + e.path);
    entries_.push_back(e);
    if (e.directory) walk(e.sector, e.size, e.path, depth + 1);
  }
}

const IsoEntry *IsoImage::find(const std::string &path) const {
  std::string want = upper(path);
  if (want.empty() || want[0] != '/') want = "/" + want;
  for (const auto &e : entries_)
    if (upper(e.path) == want) return &e;
  return nullptr;
}

Bytes IsoImage::read(const IsoEntry &entry) const {
  Bytes out;
  if (!entry.directory) readSectors(entry.sector, entry.size, out);
  return out;
}

void IsoImage::extractAll(
    const std::string &outDir,
    const std::function<void(const IsoEntry &)> &progress) const {
  for (const auto &e : entries_) {
    const fs::path target = fs::path(outDir) / e.path.substr(1);
    if (e.directory) {
      fs::create_directories(target);
      continue;
    }
    fs::create_directories(target.parent_path());
    writeFile(target.string(), read(e));
    if (progress) progress(e);
  }
}

} // namespace fu
