#include "fuview/LeImage.h"

#include <algorithm>

namespace fuview {
namespace {

// Larger than any DOS game's; keeps a damaged header from asking for more.
constexpr uint32_t kMaxObject = 64u << 20;

uint8_t readU8(ByteView b, size_t off) { return subspan(b, off, 1)[0]; }

// The LE header: where the MZ header points, or, behind a bound DOS extender,
// further in. Its two words at +8 say "80386" and "OS/2".
size_t findHeader(ByteView f) {
  auto isHeader = [&](size_t at) {
    return at + 0xAC <= f.size() && f[at] == 'L' && f[at + 1] == 'E' &&
           readU16(f, at + 2) == 0 && readU16(f, at + 8) == 2 &&
           readU16(f, at + 10) == 1;
  };
  if (f.size() >= 0x40 && f[0] == 'M' && f[1] == 'Z') {
    if (const size_t at = readU32(f, 0x3c); isHeader(at)) return at;
    for (size_t at = 0x40; at + 0xAC <= f.size(); ++at)
      if (isHeader(at)) return at;
  }
  throw FormatError("not a 32-bit DOS program (no LE header)");
}

// The data pages' offset counts from the MZ header that points at the LE
// header, which is not the file's first behind a bound extender.
size_t findStub(ByteView f, size_t header) {
  for (size_t at = header >= 0x40 ? header - 0x40 : 0;; --at) {
    if (f[at] == 'M' && f[at + 1] == 'Z' &&
        readU32(f, at + 0x3c) == header - at)
      return at;
    if (at == 0) return 0;
  }
}

} // namespace

LeImage::LeImage(ByteView f) {
  const size_t le = findHeader(f);
  auto field = [&](size_t off) { return readU32(f, le + off); };
  const uint32_t pageSize = field(0x28);
  const size_t objectTable = le + field(0x40), pageTable = le + field(0x48);
  const size_t fixupPages = le + field(0x68), fixupRecords = le + field(0x6c);
  const size_t dataPages = findStub(f, le) + field(0x80);
  const uint32_t count = field(0x44);
  if (pageSize == 0 || pageSize > 0x10000 || count == 0 || count > 64)
    throw FormatError("LE program: unexpected header");

  for (uint32_t i = 0; i < count; ++i) {
    const size_t at = objectTable + 24 * i;
    const uint32_t size = readU32(f, at);
    if (size > kMaxObject) throw FormatError("LE program: object too large");
    Object o;
    o.base = readU32(f, at + 4);
    o.firstPage = readU32(f, at + 12);
    o.pages = readU32(f, at + 16);
    if (o.firstPage == 0 || o.pages > size / pageSize + 1)
      throw FormatError("LE program: unexpected object");
    o.memory.resize(size);
    for (uint32_t k = 0; k < o.pages; ++k) {
      const ByteView entry =
          subspan(f, pageTable + 4 * (size_t(o.firstPage) + k - 1), 4);
      const uint32_t number =
          uint32_t(entry[0]) << 16 | uint32_t(entry[1]) << 8 | entry[2];
      if (number == 0) continue; // nothing in the file: zeros
      const size_t from = dataPages + size_t(number - 1) * pageSize;
      const size_t to = size_t(k) * pageSize;
      // The last page may be cut short, by the object or by the file.
      if (to >= size || from >= f.size()) continue;
      const size_t n = std::min({size_t(pageSize), size - to, f.size() - from});
      std::copy_n(f.begin() + from, n, o.memory.begin() + to);
    }
    objects_.push_back(std::move(o));
  }

  for (Object &o : objects_)
    for (uint32_t k = 0; k < o.pages; ++k) {
      const size_t entry = fixupPages + 4 * (size_t(o.firstPage) + k - 1);
      size_t r = fixupRecords + readU32(f, entry);
      const size_t end = fixupRecords + readU32(f, entry + 4);
      while (r < end) {
        const uint8_t source = readU8(f, r), flags = readU8(f, r + 1);
        r += 2;
        const bool list = source & 0x20;
        std::vector<int16_t> places;
        size_t listed = 0;
        if (list)
          listed = readU8(f, r++);
        else
          places.push_back(readI16(f, r)), r += 2;
        if ((flags & 3) != 0)
          throw FormatError("LE program: fixup to another module");
        uint32_t object = 0;
        if (flags & 0x40)
          object = readU16(f, r), r += 2;
        else
          object = readU8(f, r++);
        uint32_t offset = 0;
        const int kind = source & 0xf;
        if (kind != 2) { // 2: a selector alone, no offset
          if (flags & 0x10)
            offset = readU32(f, r), r += 4;
          else
            offset = readU16(f, r), r += 2;
        }
        for (size_t i = 0; i < listed; ++i)
          places.push_back(readI16(f, r)), r += 2;
        if (object == 0 || object > objects_.size())
          throw FormatError("LE program: fixup to an unknown object");
        if (kind != 7 && kind != 8) continue; // selectors: flat memory
        const uint32_t target = objects_[object - 1].base + offset;
        for (const int16_t place : places) {
          // Negative for one that began on the page before.
          const int64_t at = int64_t(k) * pageSize + place;
          if (at < 0 || at + 4 > int64_t(o.memory.size())) continue;
          const uint32_t value =
              kind == 7 ? target : target - (o.base + uint32_t(at) + 4);
          for (int b = 0; b < 4; ++b)
            o.memory[size_t(at) + b] = uint8_t(value >> (8 * b));
        }
      }
    }
}

ByteView LeImage::at(uint32_t address, size_t size) const {
  for (const Object &o : objects_)
    if (address >= o.base && address - o.base < o.memory.size())
      return subspan(o.memory, address - o.base, size);
  throw FormatError("LE program: nothing at address " +
                    std::to_string(address));
}

} // namespace fuview
