#include "fuinstructor/Fu1995Analyzer.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fuinstructor {

namespace {

using fuview::LessonSegment;
using fuview::SegmentType;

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

// The game's tests take whole degrees against a tolerance of 8
// ([manager + 0x1B33]): |x| / 8 == 0.
bool within(float degrees) { return std::abs(int(degrees)) < 8; }

bool isDebrief(uint8_t type) { return type >= 42 && type <= 45; }

// The run of lines the instructor speaks: the student's (0, 1) or the
// demonstration's (2).
int runOf(const LessonSetup &setup) {
  return setup.flyer == LessonSetup::Flyer::Instructor
             ? fuview::InstructorScript::kSayRuns - 1
             : std::clamp(setup.run, 0, 1);
}

} // namespace

void Fu1995Analyzer::Unwrapped::add(float a) {
  if (!started) {
    value = a, started = true;
    return;
  }
  value += std::remainder(a - value, 360.f);
}

const AnalyzerInfo &Fu1995Analyzer::info() const {
  static const AnalyzerInfo info{
      "fu1995", "Flight Unlimited",
      "The game's own instructor (FLIGHT.EXE's lesson code), as far as it is "
      "decoded: follows the lesson's steps; no penalties or grade yet.",
      kStep, false};
  return info;
}

void Fu1995Analyzer::reset(const LessonSetup &setup) {
  if (!setup.script)
    throw std::invalid_argument("Fu1995Analyzer: no lesson script");
  setup_ = setup;
  events_.clear();
  progress_ = {};
  begin_ = debrief_ = -1;
  const auto &steps = setup_.script->segments;
  for (int i = 0; i < int(steps.size()); ++i) {
    if (begin_ < 0 && steps[i].type == uint8_t(SegmentType::Begin)) begin_ = i;
    if (debrief_ < 0 && isDebrief(steps[i].type)) debrief_ = i;
  }
  if (debrief_ < 0) debrief_ = int(steps.size());
  stepStart_ = 0;
  holdSince_ = -1;
  guessed_ = false;
  loopStart_ = rollStart_ = rollBase_ = 0;
  roll_ = {};
}

void Fu1995Analyzer::updateManeuver() {
  const int step = progress_.step;
  if (begin_ < 0 || step < begin_ || debrief_ <= begin_) {
    progress_.maneuver = -1;
    return;
  }
  progress_.maneuver =
      std::min(1.f, float(step - begin_) / float(debrief_ - begin_));
}

void Fu1995Analyzer::enter(int step, float t) {
  progress_.step = step;
  stepStart_ = t;
  holdSince_ = -1;
  LessonEvent e;
  e.kind = LessonEvent::Kind::Step;
  e.time = t;
  e.step = step;
  e.guessed = guessed_;
  guessed_ = false;
  events_.push_back(e);
  updateManeuver();

  const auto &steps = setup_.script->segments;
  if (step >= int(steps.size()) ||
      steps[step].type != uint8_t(SegmentType::Say))
    return;
  // Lines marked for the demonstration are only said in its run.
  const LessonSegment &g = steps[step];
  const bool instructor = setup_.flyer == LessonSetup::Flyer::Instructor;
  if (g.demoOnly() && !instructor) return;
  LessonEvent say;
  say.kind = LessonEvent::Kind::Say;
  say.time = t;
  say.step = step;
  say.line = g.line();
  say.run = runOf(setup_);
  events_.push_back(say);
}

// Held for `seconds` while `ok`; the timer restarts when it isn't.
bool Fu1995Analyzer::hold(bool ok, float t, float seconds) {
  if (!ok) {
    holdSince_ = -1;
    return false;
  }
  if (holdSince_ < 0) holdSince_ = t;
  return t - holdSince_ > seconds;
}

void Fu1995Analyzer::finish(LessonProgress::Status status, float t) {
  progress_.status = status;
  if (status != LessonProgress::Status::Ended) return;
  progress_.maneuver = begin_ >= 0 ? 1.f : -1.f;
  LessonEvent e;
  e.kind = LessonEvent::Kind::Debrief;
  e.time = t;
  e.step = progress_.step;
  events_.push_back(e);
}

void Fu1995Analyzer::update(const fuengine::AircraftState &state,
                            const fuengine::Controls & /*controls*/) {
  events_.clear();
  using Status = LessonProgress::Status;
  // The game keeps its lesson clock in the frame's float seconds.
  const float t = static_cast<float>(state.time);
  if (progress_.status == Status::Waiting) {
    progress_.status = Status::Running;
    enter(0, t);
  }
  if (progress_.status != Status::Running) return;

  const auto &steps = setup_.script->segments;
  const bool instructor = setup_.flyer == LessonSetup::Flyer::Instructor;
  const glm::mat3 &axes = state.axes;
  const glm::vec3 &v = state.velocity;
  const float speed = glm::length(v), path = pathOf(v), bank = bankOf(axes);
  // The angle round a loop (the lesson object's +0x12): 0 level, 90 nose
  // up, 180 inverted level, -90 nose down.
  const float loop = std::atan2(axes[1].z, axes[2].z) * kDegrees;
  roll_.add(bank);

  // Instant steps run on in the same frame; a guard against a loop.
  for (int guard = 0; guard < 4 * fuview::LessonLibrary::kSegments; ++guard) {
    const int step = progress_.step;
    if (step >= int(steps.size())) {
      finish(Status::Ended, t);
      return;
    }
    const LessonSegment &g = steps[step];
    const bool first = t - stepStart_ < 1e-4f;
    const float sign = g.option == 1 ? -1.f : 1.f; // outside: pushed
    bool done = false;
    switch (g.type) {
    case 0:
    case 2:
    case 3:
    case 47: // say: it doesn't wait for the speech
    case 52:
    case 53:
      done = true;
      break;
    case 4: // climb to the lesson's altitude above the highest ground
      if (instructor) {
        done = true; // the game lifts the airplane before the demo
      } else {
        done = state.position.z >=
               setup_.highestGround + setup_.script->minAltitude + 100.0;
        guessed_ = done;
      }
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
      guessed_ = done;
      break;
    case 7: // fly level for `value` s (0x58B20, 0x56294)
      done = hold(within(path) && within(bank), t, g.seconds());
      break;
    case 16: // up a vertical line for `value` s
    case 17: // down one
      done = hold(g.type == 16 ? path >= 66 : path <= -66, t, g.seconds());
      guessed_ = done;
      break;
    case 24: // along a line at `param` degrees for `value` s, wings level
             // (option 1: inverted)
      done = hold(within(path - float(g.param)) &&
                      within(std::remainder(
                          bank - (g.option == 1 ? 180.f : 0.f), 360.f)),
                  t, g.seconds());
      break;
    case 46: // wait
      done = t - stepStart_ >= g.seconds();
      break;
    case 9: // the pull into a loop: 16 degrees round from where it began
      if (first) loopStart_ = loop;
      done = sign * std::remainder(loop - loopStart_, 360.f) >= 16;
      break;
    case 10: // a loop's checkpoint k: past 45 k + 29 degrees round
      done =
          sign * std::remainder(loop - sign * (45.f * g.param + 29), 360.f) >=
          0;
      break;
    case 11: // the start of a roll: 27 degrees
    case 25: // on a 45-degree line
      if (first) {
        rollStart_ = roll_.value;
        rollBase_ = std::abs(bank) > 90 ? 180.f : 0.f;
      }
      done = std::abs(roll_.value - rollStart_) >= 27;
      break;
    case 13: // a roll's checkpoint k: past 45 k + 38.5 degrees
    case 26: // on a 45-degree line
      done = rollBase_ + std::abs(roll_.value - rollStart_) >=
             45.f * g.param + 38.5f;
      break;
    case 14:
    case 15: // holds (guessed)
      done = t - stepStart_ >= g.seconds();
      guessed_ = done;
      break;
    case 42:
    case 43:
    case 44:
    case 45: // the debrief
      finish(Status::Ended, t);
      return;
    default:
      finish(Status::Unsupported, t);
      return;
    }
    if (!done) break;
    enter(step + 1, t);
  }
}

} // namespace fuinstructor
