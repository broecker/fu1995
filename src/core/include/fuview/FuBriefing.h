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

// Where the FLY sign is on a board, as parts of its width and height (measured
// on lesson 1's, to a pixel or two; its place in the game's data isn't known).
struct FlySign {
  float left = 343 / 640.f, top = 433 / 480.f;
  float right = 402 / 640.f, bottom = 457 / 480.f;
  bool contains(float x, float y) const {
    return x >= left && x < right && y >= top && y < bottom;
  }
};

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

// A briefing being shown: the steps come at the movie's own pace until the
// board is full, and it stays until the reader goes on to the next one.
class BriefingPlayer {
public:
  explicit BriefingPlayer(Movie movie, std::vector<int> pageStarts = {});

  void update(float seconds); // since the last call
  void next();                // the next step at once, or the next board
  void back();                // a step back; it then waits for next()

  int step() const { return step_; }
  int steps() const { return static_cast<int>(movie_.frames.size()); }
  bool atEnd() const { return step_ + 1 >= steps(); }
  int board() const; // 0 for the first
  int boards() const { return static_cast<int>(pageStarts_.size()) + 1; }
  // Nothing more comes by itself, but there is another board.
  bool waits() const { return !atEnd() && step_ == lastOfBoard(); }
  const Movie &movie() const { return movie_; }

private:
  int lastOfBoard() const;

  Movie movie_;
  std::vector<int> pageStarts_; // without the first board's
  int step_ = 0;
  float time_ = 0; // in the movie
  bool playing_ = true;
};

} // namespace fuview
