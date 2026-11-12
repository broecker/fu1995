#pragma once
// Looking Glass movies with a picture (`MOVI`, the container System Shock
// used; FuSound.h reads the ones that only hold sound), and the lessons'
// briefings, which are such movies: CDROM/ENGPILE/GRSCHOOL.RES (and FRNPILE,
// GERPILE), "ground school". One movie a lesson, 640 x 480 in 256 colours:
// the whiteboard with the lesson's title first, then a frame for each step,
// which draws that step's sketch and text on top of the frames before. See
// docs/FORMATS.md.

#include <memory>
#include <vector>

#include "fuview/Binary.h"
#include "fuview/LgImage.h"
#include "fuview/ResFile.h"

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

class BriefingLibrary {
public:
  static constexpr const char *kFile = "GRSCHOOL.RES";
  static constexpr uint16_t kFirst = 0x640;      // lesson 0's movie
  static constexpr uint16_t kFirstPages = 0x663; // lesson 0's page breaks
  static constexpr int kLessons = 35;

  explicit BriefingLibrary(ResFile res);

  bool has(int lesson) const;
  // Decoded anew each time; throws FormatError if missing or damaged.
  Movie briefing(int lesson) const;
  // The frames that start a board of their own instead of adding to the one
  // before (the two-point roll, the spin and the square loop have a second
  // one, reached by a "click here to go on"); empty for most.
  std::vector<int> pageStarts(int lesson) const;

private:
  ResFile res_;
};

} // namespace fuview
