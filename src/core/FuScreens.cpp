#include "fu/FuScreens.h"

#include <algorithm>
#include <stdexcept>
#include <string>

#include "fu/FuTerrain.h"

namespace fu {
namespace {

constexpr size_t kPictureHeader = 28;
constexpr int kFlat = 2, kRuns = 4; // kinds of bitmap

const ResEntry &entry(const ResFile &screens, uint16_t id) {
  const ResEntry *e = screens.find(id);
  if (!e)
    throw std::runtime_error(screens.name() + ": no picture " +
                             std::to_string(id));
  return *e;
}

// Where the picture starts.
size_t pictureAt(ByteView all) {
  if (readU16(all, 0) == 0) throw FormatError("a screen without a picture");
  const size_t at = readU32(all, 2);
  if (at > all.size() || all.size() - at < kPictureHeader)
    throw FormatError("not a screen's picture");
  return at;
}

uint8_t readU8(ByteView in, size_t at) { return subspan(in, at, 1)[0]; }

// Looking Glass's run-length pictures ("RSD8", as in System Shock; 0xFD587).
// What goes past the end is dropped, what is missing stays see-through.
std::vector<int> runs(ByteView in, size_t count) {
  std::vector<int> out;
  size_t at = 0;
  const auto add = [&](size_t n, int value) {
    out.insert(out.end(), std::min(n, count - out.size()), value);
  };
  const auto copy = [&](size_t n) {
    n = std::min({n, count - out.size(), in.size() - at});
    const ByteView from = in.subspan(at, n);
    out.insert(out.end(), from.begin(), from.end());
    at += n;
  };
  while (out.size() < count && at < in.size()) {
    const uint8_t code = readU8(in, at++);
    if (code == 0) { // n times a colour
      const uint8_t n = readU8(in, at), value = readU8(in, at + 1);
      at += 2;
      add(n, value);
    } else if (code < 0x80) {
      copy(code);
    } else if (code > 0x80) { // see-through
      add(code & 0x7f, -1);
    } else { // the same three, longer
      const uint16_t n = readU16(in, at);
      at += 2;
      if (n == 0) break; // the end; the rest is see-through
      if (n < 0x8000)
        add(n, -1);
      else if (n < 0xc000)
        copy(n & 0x3fff);
      else
        add(n & 0x3fff, readU8(in, at++));
    }
  }
  out.resize(count, -1);
  return out;
}

} // namespace

Palette screenPalette(ByteView all) {
  return colourTable(all, readU32(all, pictureAt(all) + 24));
}

Palette colourTable(ByteView all, size_t palette) {
  const int first = readU16(all, palette), count = readU16(all, palette + 2);
  const ByteView colours = subspan(all, palette + 4, size_t(count) * 3);
  Palette out;
  out.fill({0, 0, 0, 255});
  for (int i = 0; i < count && first + i < int(out.size()); ++i)
    out[first + i] = {colours[3 * i], colours[3 * i + 1], colours[3 * i + 2],
                      255};
  return out;
}

Image screenBitmap(ByteView all, const Palette &palette) {
  const int w = readI16(all, 8), h = readI16(all, 10);
  const int type = all[4];
  // Drawing runs whole doesn't need the row's length.
  const int row = type == kRuns ? w : readU16(all, 12);
  if ((type != kFlat && type != kRuns) || w <= 0 || h <= 0 || w > 1024 ||
      h > 1024 || row < w)
    throw FormatError("not a screen's picture: type " + std::to_string(type) +
                      ", " + std::to_string(w) + " x " + std::to_string(h) +
                      ", row " + std::to_string(row));
  const size_t count = size_t(row) * (h - 1) + w;
  // Colour 0 is see-through in some.
  const bool holes = readU16(all, 6) & 1;
  std::vector<int> pixels; // -1: see-through
  if (type == kRuns) {
    pixels =
        runs(subspan(all, kPictureHeader, all.size() - kPictureHeader), count);
  } else {
    const ByteView flat = subspan(all, kPictureHeader, count);
    pixels.assign(flat.begin(), flat.end());
    if (holes) std::replace(pixels.begin(), pixels.end(), 0, -1);
  }
  Image img(w, h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int i = pixels[size_t(y) * row + x];
      const Rgba c = i < 0 ? Rgba{0, 0, 0, 0} : palette[i];
      uint8_t *p = img.pixel(x, y);
      p[0] = c.r, p[1] = c.g, p[2] = c.b, p[3] = i < 0 ? 0 : 255;
    }
  return img;
}

Image screenPicture(ByteView all) {
  const Palette palette = screenPalette(all);
  Image img = screenBitmap(all.subspan(pictureAt(all)), palette);
  for (size_t i = 3; i < img.rgba.size(); i += 4) img.rgba[i] = 255;
  return img;
}

Image screenPicture(const ResFile &screens, uint16_t id) {
  return screenPicture(screens.load(entry(screens, id)));
}

Image greetingsPicture(const ResFile &screens, int area) {
  return screenPicture(screens, static_cast<uint16_t>(kGreetings + area));
}

Image greetingsPicture(const GameFiles &files, int area) {
  if (files.find(sceneryFileName("6")) && area < kDosSceneryCount)
    if (const auto path = files.find("FRNPILE", kScreensFile))
      return greetingsPicture(ResFile::fromBytes(files.read(*path), *path),
                              area);
  return greetingsPicture(files.openRes(kScreensFile), area);
}

Image airplanePhoto(const ResFile &screens, Aircraft which, bool windows95) {
  constexpr uint16_t kPhotos[kAircraftCount] = {0x613, 0x617, 0x61b, 0x624,
                                                0x62a};
  return screenPicture(screens,
                       static_cast<uint16_t>(kPhotos[aircraftIndex(which)] +
                                             (windows95 ? 5 : 0)));
}

Image firstPicture(const ResFile &screens, FirstScreen which) {
  const auto id = static_cast<uint16_t>(which);
  return toRgba(decodeLgBitmap(screens.load(entry(screens, id))),
                decodePalette(screens.load(entry(screens, id - 1))));
}

} // namespace fu
