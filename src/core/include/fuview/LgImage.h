#pragma once
// Looking Glass 2D-library bitmaps and palettes, as stored in Flight
// Unlimited's resources.
//
// Bitmap = 16-byte grs_bitmap header + pixels:
//   u32 bits (0 on disk), u8 type (2 = 8-bit flat), u8 align, u16 flags,
//   i16 width, i16 height, u16 row (bytes per row), u8 log2 width,
//   u8 log2 height
// Palette = 256 x RGB, 8 bits per channel (768 bytes).

#include <array>
#include <cstdint>
#include <vector>

#include "fuview/Binary.h"
#include "fuview/Mesh.h"

namespace fu93::fuview {

struct IndexedImage {
  int width = 0, height = 0;
  std::vector<uint8_t>
      pixels; // width * height palette indices, row 0 at the top
};

using Palette = std::array<Rgba, 256>;

bool isLgBitmap(ByteView data);
IndexedImage decodeLgBitmap(ByteView data); // throws FormatError
Palette decodePalette(ByteView data);       // throws FormatError
Image toRgba(const IndexedImage &img, const Palette &palette);
Rgba averageColor(const Image &img);

} // namespace fu93::fuview
