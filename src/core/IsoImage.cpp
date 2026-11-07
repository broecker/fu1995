#include "fuview/IsoImage.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>

namespace fu93::fuview {
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kSector = 2048;
constexpr int kMaxDepth = 16;

std::string upper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::toupper);
    return s;
}

std::string trimRight(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) s.pop_back();
    return s;
}

// ISO9660 identifiers: d-characters plus the separators; anything else (including '/' and
// "..") would be unsafe to turn into a host path, so reject it.
bool safeName(const std::string &n) {
    if (n.empty() || n == "." || n == "..") return false;
    for (char c : n)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '-' || c == '~' || c == '$'))
            return false;
    return true;
}

} // namespace

bool IsoImage::looksLikeIso(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    char magic[6] = {};
    f.seekg(16 * kSector);
    f.read(magic, 6);
    return f && std::memcmp(magic + 1, "CD001", 5) == 0;
}

IsoImage::IsoImage(const std::string &path) : path_(path), file_(path, std::ios::binary) {
    if (!file_) throw std::runtime_error("cannot open " + path);
    file_.seekg(0, std::ios::end);
    fileSize_ = static_cast<uint64_t>(file_.tellg());

    // Find the primary volume descriptor (type 1) among the descriptors from sector 16.
    Bytes pvd;
    for (uint32_t s = 16; s < 32; ++s) {
        Bytes d;
        readSectors(s, kSector, d);
        if (std::memcmp(d.data() + 1, "CD001", 5) != 0) break;
        if (d[0] == 1) { pvd = std::move(d); break; }
        if (d[0] == 255) break;
    }
    if (pvd.empty()) throw FormatError(path + ": no ISO9660 primary volume descriptor");
    if (readU16(pvd, 128) != kSector) throw FormatError(path + ": unsupported logical block size");
    volumeId_ = trimRight(std::string(reinterpret_cast<const char *>(pvd.data()) + 40, 32));

    const ByteView root = subspan(pvd, 156, 34);
    walk(readU32(root, 2), readU32(root, 10), "", 0);
    std::sort(entries_.begin(), entries_.end(), [](const IsoEntry &a, const IsoEntry &b) { return a.path < b.path; });
}

void IsoImage::readSectors(uint32_t sector, uint32_t bytes, Bytes &out) const {
    const uint64_t offset = static_cast<uint64_t>(sector) * kSector;
    if (offset + bytes > fileSize_) throw FormatError(path_ + ": extent past end of image");
    out.resize(bytes);
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(offset));
    file_.read(reinterpret_cast<char *>(out.data()), bytes);
    if (!file_) throw std::runtime_error(path_ + ": read failed");
}

void IsoImage::walk(uint32_t sector, uint32_t size, const std::string &prefix, int depth) {
    if (depth > kMaxDepth) throw FormatError(path_ + ": directory tree too deep");
    if (std::find(visited_.begin(), visited_.end(), sector) != visited_.end()) return; // cycle
    visited_.push_back(sector);

    Bytes dir;
    readSectors(sector, size, dir);
    for (uint32_t pos = 0; pos < dir.size();) {
        const uint8_t len = dir[pos];
        if (len == 0) { // records never cross sectors; zero means "skip to the next sector"
            pos = (pos / kSector + 1) * kSector;
            continue;
        }
        const ByteView rec = subspan(dir, pos, len);
        pos += len;
        if (len < 34) continue;
        const uint8_t nameLen = rec[32];
        if (nameLen == 1 && (rec[33] == 0 || rec[33] == 1)) continue; // "." and ".."
        const ByteView rawName = subspan(rec, 33, nameLen);
        std::string name(rawName.begin(), rawName.end());
        if (auto semi = name.find(';'); semi != std::string::npos) name.resize(semi);
        if (!name.empty() && name.back() == '.') name.pop_back();
        if (!safeName(name)) throw FormatError(path_ + ": unsafe file name in image: " + name);

        IsoEntry e;
        e.path = prefix + "/" + name;
        e.sector = readU32(rec, 2);
        e.size = readU32(rec, 10);
        e.directory = rec[25] & 0x02;
        if (rec[25] & 0x80) throw FormatError(path_ + ": multi-extent files are not supported: " + e.path);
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

void IsoImage::extractAll(const std::string &outDir, const std::function<void(const IsoEntry &)> &progress) const {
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

} // namespace fu93::fuview
