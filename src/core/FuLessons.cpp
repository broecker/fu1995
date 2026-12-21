#include "fuview/FuLessons.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "fufixed/Fixed16.h"

namespace fuview {

namespace {

constexpr uint16_t kTypes = 0x28a, kParams = 0x28b, kValues = 0x28c,
                   kOptions = 0x28d, kAltitudes = 0x28e, kCounts = 0x28f,
                   kWeights = 0x291, kScores = 0x292;

Bytes table(const ResFile &res, uint16_t id, size_t count) {
  const ResEntry *e = res.find(id);
  if (!e) throw FormatError(res.name() + ": no resource " + std::to_string(id));
  Bytes b = res.load(*e);
  if (b.size() != 4 * count)
    throw FormatError(res.name() + ": resource " + std::to_string(id) +
                      " has the wrong size");
  return b;
}

} // namespace

LessonLibrary::LessonLibrary(const ResFile &res) {
  constexpr size_t kAll = kLessons * kSegments;
  const Bytes types = table(res, kTypes, kAll),
              params = table(res, kParams, kAll),
              values = table(res, kValues, kAll),
              options = table(res, kOptions, kAll),
              weights = table(res, kWeights, kAll),
              scores = table(res, kScores, kAll),
              altitudes = table(res, kAltitudes, kLessons),
              counts = table(res, kCounts, kLessons);
  for (int l = 0; l < kLessons; ++l) {
    LessonScript s;
    s.minAltitude = readI32(altitudes, 4 * l);
    // The last segment's index: the lesson ends when it steps past it.
    const int32_t last = readI32(counts, 4 * l);
    if (last < 0 || last >= kSegments)
      throw FormatError(res.name() + ": a lesson with " +
                        std::to_string(last + 1) + " segments");
    for (int i = 0; i <= last; ++i) {
      const size_t o = 4 * (l * kSegments + i);
      LessonSegment g;
      g.type = static_cast<uint8_t>(readU32(types, o));
      g.param = readI32(params, o);
      g.value = readI32(values, o);
      g.option = readI32(options, o);
      g.score = readI32(scores, o);
      g.weight = readI32(weights, o);
      s.segments.push_back(g);
    }
    lessons_.push_back(std::move(s));
  }
}

LessonGrade gradeLesson(const LessonScript &lesson,
                        std::span<const double> penalties, int extra,
                        double altitude, double heading) {
  // As the game computes it, in 16.16 (0x4F750, then 0x4F2A8 or 0x4F09C),
  // whose divisions saturate as its divide-error handler makes them.
  using fufixed::Fixed16;
  constexpr auto points = &Fixed16::fromInt;
  LessonGrade g;
  Fixed16 total, weights;
  std::array<Fixed16, LessonGrade::kItems> items{};
  // Every step before the debrief counts with its weight, scored or not:
  // the three penalties summed, times the weight.
  const size_t steps = lesson.segments.empty() ? 0 : lesson.segments.size() - 1;
  for (size_t i = 0; i < steps; ++i) {
    const LessonSegment &s = lesson.segments[i];
    const double sum = i < penalties.size() ? penalties[i] : 0.0;
    const Fixed16 weight = Fixed16::fromRaw(s.weight);
    const Fixed16 p =
        Fixed16::fromRaw(static_cast<int32_t>(std::llround(sum * 65536))) *
        weight;
    total += p;
    weights += weight;
    if (s.score >= 0 && s.score < LessonGrade::kItems) items[s.score] += p;
  }
  // The debrief: the item that lost the most (the later one of equals).
  Fixed16 worst;
  for (int k = 0; k < LessonGrade::kItems; ++k) {
    if (items[k] != Fixed16() && items[k] >= worst) {
      worst = items[k];
      g.debrief = k;
    }
    g.items[k] = items[k] != Fixed16() ? (items[k] / weights).value() : 0.0;
  }
  const Fixed16 d = total / weights;
  Fixed16 maneuver = points(100) - d * points(3) - points(extra);
  if (maneuver < Fixed16()) maneuver = Fixed16();
  // The exit, in whole metres and degrees: debrief type 45 (0x4F09C) judges
  // the heading alone, four points a degree; the others (42-44, 0x4F2A8)
  // two points a degree and a point every whole 5 m of altitude.
  const bool headingOnly =
      !lesson.segments.empty() && lesson.segments.back().type == 45;
  const int alt = std::min(std::abs(static_cast<int>(altitude)), 250);
  const int turnDegrees = std::min(std::abs(static_cast<int>(heading)), 25);
  const Fixed16 off = headingOnly ? Fixed16() : points(alt / 5);
  const Fixed16 turn = points((headingOnly ? 4 : 2) * turnDegrees);
  const Fixed16 exit = points(100) - (turn + off);
  // Three quarters the maneuver, a quarter the exit.
  const Fixed16 m = maneuver * points(3) / points(4);
  const Fixed16 e = exit / points(4);
  if (points(75) - m < points(25) - e)
    g.debrief = headingOnly || off <= turn ? LessonGrade::kHeading
                                           : LessonGrade::kAltitude;
  g.score = (m + e).floor();
  g.maneuver = maneuver.value();
  g.exit = exit.value();
  return g;
}

std::string segmentName(uint8_t type) {
  switch (type) {
  case 0:
  case 3:
    return "go on";
  case 1:
    return "go back";
  case 2:
    return "begin";
  case 4:
    return "climb to altitude";
  case 5:
    return "start the level game";
  case 6:
    return "end the level game";
  case 7:
    return "fly level";
  case 41:
    return "dive for speed";
  case 42:
  case 43:
  case 44:
  case 45:
    return "debrief";
  case 46:
    return "wait";
  case 47:
    return "say a line";
  case 52:
    return "start the demo";
  case 53:
    return "end the demo";
  // The checks, named after the lessons they are used in.
  case 9:
  case 10:
    return "check (loops)";
  case 11:
  case 13:
  case 14:
  case 15:
    return "check (rolls)";
  case 12:
    return "check (point rolls)";
  case 16:
  case 17:
    return "check (vertical lines)";
  case 20:
    return "check (tail slide)";
  case 21:
  case 22:
  case 23:
    return "check (hammerheads)";
  case 24:
  case 25:
  case 26:
    return "check (45° lines)";
  case 27:
  case 28:
  case 29:
    return "check (turns)";
  case 30:
  case 31:
    return "check (snaps)";
  case 32:
  case 34:
  case 35:
  case 36:
    return "check (spins)";
  case 37:
  case 38:
    return "check (vertical roll)";
  case 39:
  case 40:
    return "check (rolling turn)";
  default:
    return "segment " + std::to_string(type);
  }
}

} // namespace fuview
