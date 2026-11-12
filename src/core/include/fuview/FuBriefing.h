#pragma once
// The lessons' briefings: CDROM/ENGPILE/GRSCHOOL.RES (and FRNPILE, GERPILE),
// "ground school". The whiteboard the game shows before a lesson loads, one
// movie a lesson (FuMovie.h), 640 x 480 in 256 colours: the board with the
// lesson's title first, then a frame for each step, which draws that step's
// sketch and text on top of the frames before. See docs/FORMATS.md.

#include <vector>

#include "fuview/FuMovie.h"
#include "fuview/ResFile.h"

namespace fuview {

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
