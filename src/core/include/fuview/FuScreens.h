#pragma once
// The game's still screens, from SCRNRES.RES: 640 x 480 pictures in 256
// colours. See docs/FORMATS.md.

#include <cstdint>
#include <vector>

#include "fuview/Aircraft.h"
#include "fuview/LgImage.h"
#include "fuview/ResFile.h"

namespace fuview {

inline constexpr const char *kScreensFile = "SCRNRES.RES";

// A picture that brings its palette, in a compound resource of its own: a
// bitmap header, a rectangle and the offset of the palette in the resource,
// then the pixels. Colours the palette doesn't have are black. Throws
// FormatError.
Image screenPicture(ByteView resource);
// The same by its id. Throws if the file doesn't have it.
Image screenPicture(const ResFile &screens, uint16_t id);

// An aircraft's pages, first and last ([0x139920], [0x13992A]). The game shows
// one of them, picked at random, while it loads a flight (0x5B91C).
struct ScreenRange {
  uint16_t first, last;
};
ScreenRange aircraftPages(Aircraft aircraft);
// Those of them that the file has, in order.
std::vector<uint16_t> aircraftPages(const ResFile &screens, Aircraft aircraft);

// The screen the game starts with (0x102EC): a plain bitmap, with its palette
// in the resource before it. Throws if the file doesn't have it.
inline constexpr uint16_t kStartPalette = 0x1ce8, kStartPicture = 0x1ce9;
Image startPicture(const ResFile &screens);

} // namespace fuview
