#pragma once
// The 32-bit part of a DOS/4GW program (an "LE" executable, such as
// FLIGHT.EXE) as it would lie in memory: every object at the address the file
// asks for, with its fixups applied, so code and data hold real addresses.
// These are the addresses docs/ and the comments give ("file addresses").

#include <cstdint>
#include <vector>

#include "fuview/Binary.h"

namespace fuview {

class LeImage {
public:
  // Throws FormatError if the file is no such program.
  explicit LeImage(ByteView file);

  // `size` bytes at an address; throws FormatError outside the objects.
  ByteView at(uint32_t address, size_t size) const;

private:
  struct Object {
    uint32_t base = 0, firstPage = 0, pages = 0;
    Bytes memory;
  };
  std::vector<Object> objects_;
};

} // namespace fuview
