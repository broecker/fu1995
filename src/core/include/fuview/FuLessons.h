#pragma once
// The lessons' scripts: HD/GENPILE/LESSRES.RES ("Lesson segment data for
// flite"). Each of the 35 lessons is a list of up to 64 segments that the
// lesson code (FLIGHT.EXE 0x545E0) steps through, one at a time: climb to the
// lesson's altitude, say a line, dive for speed, fly level, then the checks
// of the maneuver itself, and the debrief. Every field is a resource of its
// own, an i32 per lesson and segment (lesson * 64 + segment). See
// docs/FORMATS.md.

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "fuview/ResFile.h"

namespace fuview {

// Segment types whose handlers are understood; the others check the parts of
// a maneuver (see segmentName()).
enum class SegmentType : uint8_t {
  Next = 0,     // go on
  Back = 1,     // go back one segment
  Begin = 2,    // reset the maneuver's tracking; the scored part starts
  Climb = 4,    // climb to the lesson's altitude ("You need more altitude")
  FlyLevel = 7, // fly level for `value` seconds ("Now level out")
  DiveForSpeed = 41, // dive to `param` mph ("Okay, dive for your airspeed")
  Wait = 46,         // wait `value` seconds
  Say = 47,          // say line `param & 0xff` of the lesson's run
  StartDemo = 52,    // the instructor takes the controls
  EndDemo = 53,
};

struct LessonSegment {
  uint8_t type = 0;   // 0x28A (only its low byte is read)
  int32_t param = 0;  // 0x28B: a line, a speed, an angle, a checkpoint
  int32_t value = 0;  // 0x28C: 16.16 fixed point: seconds, degrees
  int32_t option = 0; // 0x28D: a flag some checks read (only the low byte)
  int32_t score = -1; // 0x292: the score item it counts towards, -1 if none
  int32_t weight = 0; // 0x291: 16.16, its weight in that item

  double seconds() const { return value / 65536.0; }
  double weightValue() const { return weight / 65536.0; }
  // For Say: the line within the lesson's run, and whether it is only spoken
  // in the run used for demonstrations (bit 16).
  int line() const { return param & 0xff; }
  bool demoOnly() const { return (param & 0x10000) != 0; }
};

struct LessonScript {
  // 0x28E: metres above the area's highest ground (Scenery::highestGround)
  // to climb to before it starts.
  int32_t minAltitude = 0;
  std::vector<LessonSegment> segments; // 0x28F + 1 of them
};

class LessonLibrary {
public:
  static constexpr const char *kFile = "LESSRES.RES";
  static constexpr int kLessons = 35, kSegments = 64;

  // Throws FormatError if a resource is missing or has the wrong size.
  explicit LessonLibrary(const ResFile &res);

  const std::vector<LessonScript> &lessons() const { return lessons_; }

private:
  std::vector<LessonScript> lessons_;
};

// How a lesson is graded at its debrief (FLIGHT.EXE 0x4F2A8, 0x4F750). The
// checks record up to three penalties a step (the manager's tables at
// +0x1823, +0x1923 and +0x1A23); each step's sum counts with its weight,
// and the weighted mean D over the steps before the debrief gives the
// maneuver's part, 100 - 3 D - extra. The exit's part takes 2 per degree
// off the entry heading (up to 25) and 1 per 5 m off the entry altitude (up
// to 250 m); after a type-45 debrief (the split-S, for one) only the
// heading counts, 4 per degree. The score is 3/4 of the one and 1/4 of the
// other.
struct LessonGrade {
  static constexpr int kItems = 32;
  // The debrief when the exit lost more than the maneuver.
  static constexpr int kHeading = 100, kAltitude = 101;

  int score = 0;       // 0..100; the game shows score / 10 ("4.0")
  double maneuver = 0; // 0..100
  double exit = 0;     // 0..100
  // Per score item: its steps' weighted penalties over the weights' sum.
  std::array<double, kItems> items{};
  // What the debrief is about: the item that lost the most (the later one
  // of equals), kHeading or kAltitude, or -1 for none.
  int debrief = -1;
};

// `penalties` per step (the three summed; missing ones count as 0),
// `extra` the manager's +0xC1F, the altitude off the entry's in metres
// (+0x1B5B, negative: low; ignored after a type-45 debrief) and the heading
// in degrees (+0x1B4B, positive: left).
LessonGrade gradeLesson(const LessonScript &lesson,
                        std::span<const double> penalties, int extra,
                        double altitude, double heading);

// A lesson followed along a flight (where the pilot is in it, what the
// instructor says, the grade) is a lesson analyzer's job: fuinstructor
// (src/instructor), whose "fu1995" analyzer is the game's own lesson code.

// A short description of a segment type, e.g. "say a line" or, for the
// checks, "check (loops)".
std::string segmentName(uint8_t type);

} // namespace fuview
