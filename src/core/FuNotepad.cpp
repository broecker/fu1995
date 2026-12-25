#include "fuview/FuNotepad.h"

#include <stdexcept>
#include <string>

namespace fuview {
namespace {

// The first of an aircraft's four pictures ([0x13ABB8], used at 0x696A8).
constexpr uint16_t kPictures[kAircraftCount] = {0x1D83, 0x1D7F, 0x1D8B, 0x1D8F,
                                                0x1D87};
constexpr int kSizes = 4;
// A bitmap header, a rectangle and the offset of the palette in the resource,
// then the pixels.
constexpr size_t kPictureHeader = 28;

} // namespace

Image notepadPicture(ByteView all) {
  if (readU16(all, 0) != 1) throw FormatError("not a notepad");
  const size_t at = readU32(all, 2);
  if (at > all.size() || all.size() - at < kPictureHeader)
    throw FormatError("not a notepad's picture");
  const int w = readI16(all, at + 8), h = readI16(all, at + 10);
  const int row = readU16(all, at + 12);
  if (all[at + 4] != 2 || w <= 0 || h <= 0 || w > 1024 || h > 1024 || row < w)
    throw FormatError("not a notepad's picture");
  const size_t palette = readU32(all, at + 24);
  const int first = readU16(all, palette), count = readU16(all, palette + 2);
  const ByteView colours = subspan(all, palette + 4, size_t(count) * 3);
  const ByteView pixels =
      subspan(all, at + kPictureHeader, size_t(row) * (h - 1) + w);
  Image img(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int v = pixels[size_t(y) * row + x];
      uint8_t *p = img.pixel(x, y);
      p[3] = 255;
      if (v < first || v >= first + count) continue;
      for (int k = 0; k < 3; ++k) p[k] = colours[size_t(v - first) * 3 + k];
    }
  return img;
}

Image notepadPicture(const ResFile &screens, Aircraft aircraft, int size) {
  if (size < 0 || size >= kSizes) throw FormatError("no such size");
  const auto id =
      static_cast<uint16_t>(kPictures[aircraftIndex(aircraft)] + size);
  const ResEntry *e = screens.find(id);
  if (!e)
    throw std::runtime_error("no picture of the notepad (resource " +
                             std::to_string(id) + ")");
  return notepadPicture(screens.load(*e));
}

} // namespace fuview
