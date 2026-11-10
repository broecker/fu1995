#include "fuview/FuLessons.h"

#include <algorithm>
#include <cmath>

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
  LessonGrade g;
  // Every step before the debrief counts with its weight, scored or not.
  double weights = 0, total = 0;
  const size_t steps = lesson.segments.empty() ? 0 : lesson.segments.size() - 1;
  for (size_t i = 0; i < steps; ++i) {
    const LessonSegment &s = lesson.segments[i];
    const double p =
        (i < penalties.size() ? penalties[i] : 0.0) * s.weightValue();
    weights += s.weightValue();
    total += p;
    if (s.score >= 0 && s.score < LessonGrade::kItems) g.items[s.score] += p;
  }
  if (weights > 0) {
    total /= weights;
    for (double &v : g.items) v /= weights;
  }
  double worst = 0;
  for (int k = 0; k < LessonGrade::kItems; ++k)
    if (g.items[k] != 0 && g.items[k] >= worst) {
      worst = g.items[k];
      g.debrief = k;
    }
  g.maneuver = std::max(0.0, 100 - 3 * total - extra);
  // Debrief type 45 (0x4F09C) judges the heading alone, twice as hard; the
  // others (42-44, 0x4F2A8) the altitude too.
  const bool headingOnly =
      !lesson.segments.empty() && lesson.segments.back().type == 45;
  const double off =
      headingOnly ? 0.0 : std::min(std::abs(altitude), 250.0) / 5;
  const double turn = (headingOnly ? 4 : 2) * std::min(std::abs(heading), 25.0);
  g.exit = 100 - off - turn;
  const double maneuver = 0.75 * g.maneuver, exit = 0.25 * g.exit;
  if (75 - maneuver < 25 - exit)
    g.debrief = off > turn ? LessonGrade::kAltitude : LessonGrade::kHeading;
  g.score = static_cast<int>(std::floor(maneuver + exit));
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
