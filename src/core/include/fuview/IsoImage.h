#pragma once
// Read-only ISO9660 image reader (2048-byte sectors, the format of 1990s game CDs), so the
// tools can read a Flight Unlimited disc image directly. Rock Ridge/Joliet names are not
// needed for that disc and are ignored; plain ISO9660 names have their ";1" version
// suffix and trailing dot removed.

#include <cstdint>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "fuview/Binary.h"

namespace fu93::fuview {

struct IsoEntry {
    std::string path; // "/DIR/FILE.EXT"
    uint32_t sector = 0;
    uint32_t size = 0;
    bool directory = false;
};

class IsoImage {
public:
    // True if the file has an ISO9660 primary volume descriptor at sector 16.
    static bool looksLikeIso(const std::string &path);

    explicit IsoImage(const std::string &path); // throws FormatError / runtime_error

    const std::string &volumeId() const { return volumeId_; }
    const std::vector<IsoEntry> &entries() const { return entries_; }
    // Case-insensitive lookup by path ("/DATA/FOO.RES" or "data/foo.res").
    const IsoEntry *find(const std::string &path) const;

    Bytes read(const IsoEntry &entry) const;
    // Writes every file below outDir, recreating the directory tree.
    void extractAll(const std::string &outDir, const std::function<void(const IsoEntry &)> &progress = {}) const;

private:
    void readSectors(uint32_t sector, uint32_t bytes, Bytes &out) const;
    void walk(uint32_t sector, uint32_t size, const std::string &prefix, int depth);

    std::string path_;
    mutable std::ifstream file_;
    uint64_t fileSize_ = 0;
    std::string volumeId_;
    std::vector<IsoEntry> entries_;
    std::vector<uint32_t> visited_;
};

} // namespace fu93::fuview
