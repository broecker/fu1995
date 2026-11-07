#include "fuview/ResFile.h"

#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>

#include "fuview/Lzw.h"

namespace fu93::fuview {
namespace {

constexpr char kSignature[16] = {'L', 'G', ' ', 'R', 'e', 's', ' ', 'F', 'i', 'l', 'e', ' ', 'v', '2', '\r', '\n'};
constexpr size_t kHeaderSize = 128;
constexpr size_t kDirEntrySize = 10;

} // namespace

Bytes readFile(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path);
    return Bytes(std::istreambuf_iterator<char>(f), {});
}

void writeFile(const std::string &path, ByteView data) {
    std::ofstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot write " + path);
    f.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
}

std::string resTypeName(uint8_t type) {
    static const char *names[] = {"unknown", "string",   "image",    "font",     "anim",   "palette", "shadetable",
                                  "voc",     "shape",    "pict",     "b2extern", "b2reloc", "b2code",  "b2header",
                                  "b2rsrvd", "obj3d",    "stencil",  "movie",    "rect"};
    if (type < std::size(names)) return names[type];
    if (type >= 48) return "app" + std::to_string(type - 48);
    return "type" + std::to_string(type);
}

bool ResFile::hasSignature(ByteView data) {
    return data.size() >= sizeof kSignature && std::memcmp(data.data(), kSignature, sizeof kSignature) == 0;
}

ResFile ResFile::open(const std::string &path) { return fromBytes(readFile(path), path); }

ResFile ResFile::fromBytes(Bytes data, std::string name) {
    if (data.size() < kHeaderSize || !hasSignature(data))
        throw FormatError(name + ": not an LG Res File v2");

    ResFile rf;
    rf.name_ = std::move(name);
    rf.data_ = std::move(data);
    ByteView d = rf.data_;

    // Comment: up to 96 chars, terminated by ^Z or NUL.
    for (size_t i = 16; i < 112 && d[i] != 0x1a && d[i] != 0; ++i) rf.comment_.push_back(static_cast<char>(d[i]));
    while (!rf.comment_.empty() && std::isspace(static_cast<unsigned char>(rf.comment_.back()))) rf.comment_.pop_back();

    const uint32_t dirOffset = readU32(d, 124);
    const uint16_t count = readU16(d, dirOffset);
    uint32_t dataOffset = readU32(d, dirOffset + 2);
    size_t p = dirOffset + 6;

    for (uint16_t i = 0; i < count; ++i, p += kDirEntrySize) {
        ResEntry e;
        e.id = readU16(d, p);
        const uint32_t a = readU32(d, p + 2), b = readU32(d, p + 6);
        e.size = a & 0xFFFFFF;
        e.flags = static_cast<uint8_t>(a >> 24);
        e.diskSize = b & 0xFFFFFF;
        e.type = static_cast<uint8_t>(b >> 24);
        e.offset = dataOffset;
        dataOffset = (dataOffset + e.diskSize + 3) & ~3u;
        if (e.id == 0) continue; // deleted entry; its space is still skipped
        subspan(d, e.offset, e.diskSize); // validate
        rf.entries_.push_back(e);
    }
    return rf;
}

const ResEntry *ResFile::find(uint16_t id) const {
    for (const auto &e : entries_)
        if (e.id == id) return &e;
    return nullptr;
}

ByteView ResFile::raw(const ResEntry &e) const { return subspan(data_, e.offset, e.diskSize); }

Bytes ResFile::load(const ResEntry &e) const {
    ByteView stored = raw(e);
    size_t tableSize = 0;
    if (e.compound()) {
        const uint16_t refs = readU16(stored, 0);
        tableSize = 2 + 4 * (static_cast<size_t>(refs) + 1);
        subspan(stored, 0, tableSize);
    }
    Bytes out(stored.begin(), stored.begin() + static_cast<std::ptrdiff_t>(tableSize));
    ByteView body = stored.subspan(tableSize);
    if (e.compressed()) {
        if (e.size < tableSize) throw FormatError("compressed resource smaller than its ref table");
        Bytes expanded = lzwExpand(body, e.size - tableSize);
        out.insert(out.end(), expanded.begin(), expanded.end());
    } else {
        out.insert(out.end(), body.begin(), body.end());
    }
    return out;
}

size_t ResFile::itemCount(const ResEntry &e) const { return e.compound() ? readU16(raw(e), 0) : 1; }

std::vector<Bytes> ResFile::items(const ResEntry &e) const {
    Bytes blob = load(e);
    if (!e.compound()) return {std::move(blob)};
    const uint16_t refs = readU16(blob, 0);
    std::vector<Bytes> result;
    result.reserve(refs);
    for (uint16_t i = 0; i < refs; ++i) {
        const uint32_t start = readU32(blob, 2 + 4u * i), end = readU32(blob, 2 + 4u * (i + 1));
        if (end < start) throw FormatError("compound ref table not ascending");
        ByteView item = subspan(blob, start, end - start);
        result.emplace_back(item.begin(), item.end());
    }
    return result;
}

} // namespace fu93::fuview
