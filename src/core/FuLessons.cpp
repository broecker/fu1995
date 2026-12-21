#include "fuview/FuLessons.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>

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

namespace {

// The game's 16.16 arithmetic: a product keeps bits 16..47 (imul, shrd),
// a quotient is truncated toward zero (idiv), and a quotient that doesn't
// fit, or a division by zero, saturates as the game's divide-error handler
// makes it (0xC8449): 0x7FFFFFFF when the dividend and divisor have the same
// sign (0 counting as positive), else 0x80000001.
int32_t fixMul(int32_t a, int32_t b) {
  return static_cast<int32_t>(
      static_cast<uint32_t>(static_cast<uint64_t>(int64_t(a) * b) >> 16));
}
int32_t fixDiv(int32_t a, int32_t b) {
  const int64_t q = b != 0 ? (int64_t(a) * 65536) / b : 0;
  if (b == 0 || q > INT32_MAX || q < INT32_MIN)
    return (a < 0) == (b < 0) ? INT32_MAX : INT32_MIN + 1;
  return static_cast<int32_t>(q);
}
int32_t wrapAdd(int32_t a, int32_t b) {
  return static_cast<int32_t>(uint32_t(a) + uint32_t(b));
}

} // namespace

LessonGrade gradeLesson(const LessonScript &lesson,
                        std::span<const double> penalties, int extra,
                        double altitude, double heading) {
  // As the game computes it, in 16.16 (0x4F750, then 0x4F2A8 or 0x4F09C).
  LessonGrade g;
  int32_t total = 0, weights = 0;
  std::array<int32_t, LessonGrade::kItems> items{};
  // Every step before the debrief counts with its weight, scored or not:
  // the three penalties summed, times the weight.
  const size_t steps = lesson.segments.empty() ? 0 : lesson.segments.size() - 1;
  for (size_t i = 0; i < steps; ++i) {
    const LessonSegment &s = lesson.segments[i];
    const double sum = i < penalties.size() ? penalties[i] : 0.0;
    const int32_t raw = static_cast<int32_t>(std::llround(sum * 65536));
    const int32_t p = fixMul(raw, s.weight);
    total = wrapAdd(total, p);
    weights = wrapAdd(weights, s.weight);
    if (s.score >= 0 && s.score < LessonGrade::kItems)
      items[s.score] = wrapAdd(items[s.score], p);
  }
  // The debrief: the item that lost the most (the later one of equals).
  int32_t worst = 0;
  for (int k = 0; k < LessonGrade::kItems; ++k) {
    if (items[k] != 0 && items[k] >= worst) {
      worst = items[k];
      g.debrief = k;
    }
    g.items[k] = items[k] != 0 ? fixDiv(items[k], weights) / 65536.0 : 0.0;
  }
  const int32_t d = fixDiv(total, weights);
  int32_t maneuver =
      wrapAdd(wrapAdd(0x640000, -fixMul(d, 0x30000)), -(extra << 16));
  if (maneuver < 0) maneuver = 0;
  // The exit, in whole metres and degrees: debrief type 45 (0x4F09C) judges
  // the heading alone, four points a degree; the others (42-44, 0x4F2A8)
  // two points a degree and a point every whole 5 m of altitude.
  const bool headingOnly =
      !lesson.segments.empty() && lesson.segments.back().type == 45;
  const int alt = std::min(std::abs(static_cast<int>(altitude)), 250);
  const int turnDegrees = std::min(std::abs(static_cast<int>(heading)), 25);
  const int32_t off = headingOnly ? 0 : (alt / 5) << 16;
  const int32_t turn = turnDegrees << (headingOnly ? 18 : 17);
  const int32_t exit = 0x640000 - (turn + off);
  // Three quarters the maneuver, a quarter the exit.
  const int32_t m = fixDiv(fixMul(maneuver, 0x30000), 0x40000);
  const int32_t e = fixDiv(exit, 0x40000);
  if (0x4B0000 - m < 0x190000 - e)
    g.debrief = headingOnly || off <= turn ? LessonGrade::kHeading
                                           : LessonGrade::kAltitude;
  g.score = wrapAdd(m, e) >> 16;
  g.maneuver = maneuver / 65536.0;
  g.exit = exit / 65536.0;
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
