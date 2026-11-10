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

namespace {

constexpr float kDegrees = 57.29578f;

float bankOf(const glm::mat3 &axes) {
  return std::atan2(-axes[0].z, axes[2].z) * kDegrees;
}

// The flight path's angle above the horizon.
float pathOf(const glm::vec3 &v) {
  const float speed = glm::length(v);
  return speed > 1e-3f
             ? std::asin(std::clamp(v.z / speed, -1.f, 1.f)) * kDegrees
             : 0.f;
}

// An angle that keeps counting past +-180 as it turns.
struct Unwrapped {
  float value = 0;
  bool started = false;
  void add(float a) {
    if (!started) {
      value = a, started = true;
      return;
    }
    value += std::remainder(a - value, 360.f);
  }
};

// The game's tests take whole degrees against a tolerance of 8
// ([manager + 0x1B33]): |x| / 8 == 0.
bool within(float degrees) { return std::abs(int(degrees)) < 8; }

} // namespace

LessonTimeline followLesson(const LessonScript &lesson,
                            std::span<const RecordingSample> samples) {
  LessonTimeline out;
  const auto &steps = lesson.segments;
  if (steps.empty() || samples.empty()) return out;
  int step = 0;
  float stepStart = samples.front().time, holdSince = -1;
  bool guessed = false;
  // The references: the loop's angle when the pull began, where the roll
  // started and from which half (0 upright, 180 inverted).
  float loopStart = 0, rollStart = 0, rollBase = 0;
  Unwrapped roll;
  out.events.push_back({samples.front().time, 0});

  auto enter = [&](int next, float t) {
    step = next;
    stepStart = t;
    holdSince = -1;
    LessonEvent e{t, step};
    e.guessed = guessed;
    guessed = false;
    if (step < int(steps.size()) &&
        steps[step].type == uint8_t(SegmentType::Say))
      e.line = steps[step].line();
    out.events.push_back(e);
  };
  // Held for `seconds` while `ok`; the timer restarts when it isn't.
  auto hold = [&](bool ok, float t, float seconds) {
    if (!ok) {
      holdSince = -1;
      return false;
    }
    if (holdSince < 0) holdSince = t;
    return t - holdSince > seconds;
  };

  // The game runs the script every frame on the replay, between samples:
  // step at 20 Hz, the attitude and velocity interpolated.
  constexpr float kFrame = 0.05f;
  size_t i = 0;
  for (float t = samples.front().time; t <= samples.back().time; t += kFrame) {
    while (i + 1 < samples.size() && samples[i + 1].time < t) ++i;
    const RecordingSample &a = samples[i];
    const RecordingSample &b = samples[std::min(i + 1, samples.size() - 1)];
    const float u = b.time > a.time
                        ? std::clamp((t - a.time) / (b.time - a.time), 0.f, 1.f)
                        : 0.f;
    glm::mat3 axes;
    for (int c = 0; c < 3; ++c)
      axes[c] = glm::normalize(glm::mix(a.axes[c], b.axes[c], u));
    const glm::vec3 v = glm::mix(a.velocity, b.velocity, u);
    const float speed = glm::length(v), path = pathOf(v), bank = bankOf(axes);
    // The angle round a loop (the lesson object's +0x12): 0 level, 90 nose
    // up, 180 inverted level, -90 nose down.
    const float loop = std::atan2(axes[1].z, axes[2].z) * kDegrees;
    roll.add(bank);

    // Instant steps run on in the same frame; a guard against a loop.
    for (int guard = 0; guard < 4 * LessonLibrary::kSegments; ++guard) {
      if (step >= int(steps.size())) {
        out.ended = true;
        return out;
      }
      const LessonSegment &g = steps[step];
      const bool first = t - stepStart < 1e-4f;
      const float sign = g.option == 1 ? -1.f : 1.f; // outside: pushed
      bool done = false;
      switch (g.type) {
      case 0:
      case 2:
      case 3:
      case 4:  // climb: the game lifts the airplane before the demo
      case 47: // say: it doesn't wait for the speech
      case 52:
      case 53:
        done = true;
        break;
      case 1:
        if (step > 0) {
          enter(step - 1, t);
          continue;
        }
        done = true;
        break;
      case 41: // dive for speed, in mph
        done = speed * 2.232f >= float(g.param);
        break;
      case 23: // after a hammerhead's pivot: down to `param` mph
        done = speed * 2.232f >= float(g.param);
        break;
      case 22: // up a hammerhead's line until the speed is down to `param` m/s
        done = speed <= float(g.param);
        break;
      case 21: // the pivot: until the path is within 15 of straight down
        done = path <= -75;
        guessed = done;
        break;
      case 7: // fly level for `value` s (0x58B20, 0x56294)
        done = hold(within(path) && within(bank), t, g.seconds());
        break;
      case 16: // up a vertical line for `value` s
      case 17: // down one
        done = hold(g.type == 16 ? path >= 66 : path <= -66, t, g.seconds());
        guessed = done;
        break;
      case 24: // along a line at `param` degrees for `value` s, wings level
               // (option 1: inverted)
        done = hold(within(path - float(g.param)) &&
                        within(std::remainder(
                            bank - (g.option == 1 ? 180.f : 0.f), 360.f)),
                    t, g.seconds());
        break;
      case 46: // wait
        done = t - stepStart >= g.seconds();
        break;
      case 9: // the pull into a loop: 16 degrees round from where it began
        if (first) loopStart = loop;
        done = sign * std::remainder(loop - loopStart, 360.f) >= 16;
        break;
      case 10: // a loop's checkpoint k: past 45 k + 29 degrees round
        done =
            sign * std::remainder(loop - sign * (45.f * g.param + 29), 360.f) >=
            0;
        break;
      case 11: // the start of a roll: 27 degrees
      case 25: // on a 45-degree line
        if (first) {
          rollStart = roll.value;
          rollBase = std::abs(bank) > 90 ? 180.f : 0.f;
        }
        done = std::abs(roll.value - rollStart) >= 27;
        break;
      case 13: // a roll's checkpoint k: past 45 k + 38.5 degrees
      case 26: // on a 45-degree line
        done = rollBase + std::abs(roll.value - rollStart) >=
               45.f * g.param + 38.5f;
        break;
      case 14:
      case 15: // holds (guessed)
        done = t - stepStart >= g.seconds();
        guessed = done;
        break;
      case 42:
      case 43:
      case 44:
      case 45: // the debrief
        out.ended = true;
        return out;
      default:
        out.stoppedAt = step;
        return out;
      }
      if (!done) break;
      enter(step + 1, t);
    }
  }
  return out;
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
