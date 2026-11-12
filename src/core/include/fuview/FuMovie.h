#pragma once
// Looking Glass movies with a picture (`MOVI`, the container System Shock
// used; FuSound.h reads the ones that only hold sound): 8-bit frames in the
// "4x4" codec, each drawn on top of the one before. The lessons' briefings
// are such movies (FuBriefing.h). See docs/FORMATS.md.

#include <vector>

#include "fuview/Binary.h"
#include "fuview/LgImage.h"

namespace fuview {

struct MovieFrame {
  float time = 0;     // seconds from the start
  IndexedImage image; // the whole picture at that time, not just the change
};

struct Movie {
  int width = 0, height = 0;
  float seconds = 0;
  Palette palette{};
  std::vector<MovieFrame> frames;
};

// Decodes a movie's picture: the "4x4" codec, as FLIGHT.EXE draws it
// (0xD517C). Throws FormatError if it isn't a movie, has no picture, or is
// damaged.
Movie decodeMovie(ByteView data);

} // namespace fuview
