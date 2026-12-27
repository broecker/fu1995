#include "fuview/FuScreens.h"

#include <stdexcept>
#include <string>

namespace fuview {
namespace {

constexpr size_t kPictureHeader = 28;

const ResEntry &entry(const ResFile &screens, uint16_t id) {
  const ResEntry *e = screens.find(id);
  if (!e)
    throw std::runtime_error(screens.name() + ": no picture " +
                             std::to_string(id));
  return *e;
}

} // namespace

Image screenPicture(ByteView all) {
  if (readU16(all, 0) != 1) throw FormatError("not a screen's picture");
  const size_t at = readU32(all, 2);
  if (at > all.size() || all.size() - at < kPictureHeader)
    throw FormatError("not a screen's picture");
  const int w = readI16(all, at + 8), h = readI16(all, at + 10);
  const int row = readU16(all, at + 12);
  if (all[at + 4] != 2 || w <= 0 || h <= 0 || w > 1024 || h > 1024 || row < w)
    throw FormatError("not a screen's picture");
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

Image screenPicture(const ResFile &screens, uint16_t id) {
  return screenPicture(screens.load(entry(screens, id)));
}

ScreenRange aircraftPages(Aircraft aircraft) {
  constexpr ScreenRange kPages[kAircraftCount] = {{0x612, 0x614},
                                                  {0x616, 0x618},
                                                  {0x61a, 0x61e},
                                                  {0x620, 0x624},
                                                  {0x626, 0x62a}};
  return kPages[aircraftIndex(aircraft)];
}

std::vector<uint16_t> aircraftPages(const ResFile &screens, Aircraft aircraft) {
  const ScreenRange range = aircraftPages(aircraft);
  std::vector<uint16_t> out;
  for (uint16_t id = range.first; id <= range.last; ++id)
    if (screens.find(id)) out.push_back(id);
  return out;
}

Image startPicture(const ResFile &screens) {
  return toRgba(decodeLgBitmap(screens.load(entry(screens, kStartPicture))),
                decodePalette(screens.load(entry(screens, kStartPalette))));
}

} // namespace fuview
