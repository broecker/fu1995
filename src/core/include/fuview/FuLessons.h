#pragma once
// The lessons' scripts: HD/GENPILE/LESSRES.RES ("Lesson segment data for
// flite"). Each of the 35 lessons is a list of up to 64 segments that the
// lesson code (FLIGHT.EXE 0x545F0) steps through, one at a time: climb to the
// lesson's altitude, say a line, dive for speed, fly level, then the checks
// of the maneuver itself, and the debrief. Every field is a resource of its
// own, an i32 per lesson and segment (lesson * 64 + segment). See
// docs/FORMATS.md.

#include <cstdint>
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
  int32_t minAltitude = 0; // 0x28E: feet above the ground before it starts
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

// A short description of a segment type, e.g. "say a line" or, for the
// checks, "check (loops)".
std::string segmentName(uint8_t type);

} // namespace fuview
