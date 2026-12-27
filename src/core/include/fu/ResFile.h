#pragma once
// Reader for Looking Glass "LG Res File v2" resource archives.
//
// Layout (documented from the System Shock source release, src/Libraries/RES):
//   header  128 bytes: signature "LG Res File v2\r\n", comment[96],
//           reserved[12], u32 dirOffset
//   data    resources back to back; each starts on a 4-byte boundary
//   dir     at dirOffset: u16 numEntries, u32 dataOffset, then 10-byte
//           entries:
//             u16 id, u24 size (in memory), u8 flags, u24 diskSize, u8 type
//   flags   0x01 = LZW compressed, 0x02 = compound (a table of sub-items)
//   compound: u16 numRefs, (numRefs+1) x u32 offsets measured from the
//             resource start. When compressed, only the data after this
//             table is LZW-compressed.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "fu/Binary.h"

namespace fu {

constexpr uint8_t kResFlagLzw = 0x01;
constexpr uint8_t kResFlagCompound = 0x02;

struct ResEntry {
  uint16_t id = 0;
  uint32_t size = 0; // uncompressed size, including the ref table for compounds
  uint8_t flags = 0;
  uint32_t diskSize = 0; // bytes stored in the file
  uint8_t type = 0;      // RTYPE_xxx; 48..63 are application specific
  uint32_t offset = 0;   // file offset of the stored data

  bool compressed() const { return flags & kResFlagLzw; }
  bool compound() const { return flags & kResFlagCompound; }
};

// Name of a standard LG resource type ("palette", "obj3d", ..., "app3").
std::string resTypeName(uint8_t type);

class ResFile {
public:
  static bool hasSignature(ByteView data);

  // Throws FormatError if the data isn't a valid LG resource file.
  static ResFile open(const std::string &path);
  static ResFile fromBytes(Bytes data, std::string name = "<memory>");

  const std::string &name() const { return name_; }
  const std::string &comment() const { return comment_; }
  const std::vector<ResEntry> &entries() const { return entries_; }
  const ResEntry *find(uint16_t id) const;

  // The file's bytes, all of which are kept in memory.
  size_t memoryBytes() const { return data_.capacity(); }
  // Bytes exactly as stored on disk.
  ByteView raw(const ResEntry &e) const;
  // The resource as the game holds it in memory: ref table (if compound) +
  // decompressed data.
  Bytes load(const ResEntry &e) const;
  // Number of sub-items of a compound resource (1 for plain resources).
  size_t itemCount(const ResEntry &e) const;
  // Sub-items of a compound resource, or a single item holding the whole
  // resource.
  std::vector<Bytes> items(const ResEntry &e) const;

private:
  std::string name_;
  std::string comment_;
  Bytes data_;
  std::vector<ResEntry> entries_;
};

} // namespace fu
