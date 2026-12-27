#include "fu/PeImage.h"

namespace fu {

PeImage::PeImage(ByteView f) {
  if (f.size() < 0x40 || f[0] != 'M' || f[1] != 'Z')
    throw FormatError("not a Windows program (no MZ header)");
  const size_t pe = readU32(f, 0x3c);
  if (pe >= f.size() || readU32(f, pe) != 0x4550) // "PE"
    throw FormatError("not a 32-bit Windows program (no PE header)");
  const size_t optional = pe + 24;
  if (readU16(f, pe + 4) != 0x14C || readU16(f, optional) != 0x10B)
    throw FormatError("Windows program: not for the 80386");
  const uint32_t base = readU32(f, optional + 28);
  const uint16_t count = readU16(f, pe + 6);
  const size_t table = optional + readU16(f, pe + 20);
  for (uint16_t i = 0; i < count; ++i) {
    const size_t at = table + 40 * size_t(i);
    // Not the size in memory: Watcom's linker leaves it 0.
    const uint32_t size = readU32(f, at + 16);
    if (size == 0) continue;
    const ByteView data = subspan(f, readU32(f, at + 20), size);
    sections_.push_back(
        {base + readU32(f, at + 12), Bytes(data.begin(), data.end())});
  }
}

ByteView PeImage::at(uint32_t address, size_t size) const {
  for (const Section &s : sections_)
    if (address >= s.base && address - s.base < s.memory.size())
      return subspan(s.memory, address - s.base, size);
  throw FormatError("Windows program: nothing at the address");
}

} // namespace fu
