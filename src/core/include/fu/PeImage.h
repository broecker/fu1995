#pragma once
// A 32-bit Windows program (a "PE" executable, such as FLIGHT.EXE of the
// game's Windows 95 edition) as it would lie in memory at the address it asks
// for, so its code and data hold real addresses. LeImage is the same for the
// DOS edition's.

#include <cstdint>
#include <vector>

#include "fu/Binary.h"

namespace fu {

class PeImage {
public:
  // Throws FormatError if the file is no such program.
  explicit PeImage(ByteView file);

  // `size` bytes at an address; throws FormatError outside what the file
  // holds (memory that is only reserved counts as outside).
  ByteView at(uint32_t address, size_t size) const;

private:
  struct Section {
    uint32_t base = 0;
    Bytes memory;
  };
  std::vector<Section> sections_;
};

} // namespace fu
