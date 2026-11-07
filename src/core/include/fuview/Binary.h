#pragma once
// Bounds-checked little-endian reading helpers. Every decoder in fuview runs on
// data of unknown layout, so all reads go through these and throw instead of
// reading past the end.

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace fu93::fuview {

using Bytes = std::vector<uint8_t>;
using ByteView = std::span<const uint8_t>;

class FormatError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

inline uint16_t readU16(ByteView b, size_t off) {
  if (off + 2 > b.size())
    throw FormatError("read past end (u16 at " + std::to_string(off) + ")");
  return static_cast<uint16_t>(b[off] | (b[off + 1] << 8));
}

inline uint32_t readU32(ByteView b, size_t off) {
  if (off + 4 > b.size())
    throw FormatError("read past end (u32 at " + std::to_string(off) + ")");
  return static_cast<uint32_t>(b[off]) |
         (static_cast<uint32_t>(b[off + 1]) << 8) |
         (static_cast<uint32_t>(b[off + 2]) << 16) |
         (static_cast<uint32_t>(b[off + 3]) << 24);
}

inline int16_t readI16(ByteView b, size_t off) {
  return static_cast<int16_t>(readU16(b, off));
}
inline int32_t readI32(ByteView b, size_t off) {
  return static_cast<int32_t>(readU32(b, off));
}

inline ByteView subspan(ByteView b, size_t off, size_t len) {
  if (off > b.size() || len > b.size() - off)
    throw FormatError("range past end (" + std::to_string(off) + "+" +
                      std::to_string(len) + " > " + std::to_string(b.size()) +
                      ")");
  return b.subspan(off, len);
}

Bytes readFile(const std::string &path);
void writeFile(const std::string &path, ByteView data);

} // namespace fu93::fuview
