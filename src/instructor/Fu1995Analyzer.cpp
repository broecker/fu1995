#include "fuinstructor/Fu1995Analyzer.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "fufixed/Fixed16.h"

namespace fuinstructor {

namespace {

namespace checks = fu1995;
using fuview::LessonSegment;
using fuview::SegmentType;
using Status = LessonProgress::Status;

constexpr float kDegrees = 57.29578f;
constexpr double kGravity = 9.8; // the game's, 0x9CCCC

int32_t raw(double v) { return fufixed::Fixed16::from(v).raw(); }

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

// The game's tests take whole degrees against a tolerance of 8: |x| / 8 ==
// 0.
bool within(float degrees) { return std::abs(int(degrees)) < 8; }

bool isDebrief(int type) { return type >= 42 && type <= 45; }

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
      "The game's own instructor (FLIGHT.EXE's lesson code): follows the "
      "lesson with the game's checks, shows its panel and grades the "
      "student. Hammerheads and 45-degree lines by fitted rules (no grade "
      "then); not yet spins, snaps or turns.",
      kStep, true};
  return info;
}

fu1995::Sample Fu1995Analyzer::sampleOf(const fuengine::AircraftState &state) {
  checks::Sample s;
  s.time = raw(state.time);
  const glm::vec3 &right = state.axes[0], &forward = state.axes[1],
                  &up = state.axes[2];
  // The acceleration, as the flight model's body holds it; without it, of
  // which the checks read only the part along the up axis, that from the
  // load less gravity (as the game works it out in playback).
  const bool given = state.acceleration != glm::vec3(0.f);
  const double normal = state.load - kGravity * up.z;
  for (int i = 0; i < 3; ++i) {
    s.position[i] = raw(state.position[i]);
    s.velocity[i] = raw(state.velocity[i]);
    s.aft[i] = raw(-forward[i]);
    s.right[i] = raw(right[i]);
    s.up[i] = raw(up[i]);
    s.acceleration[i] =
        raw(given ? double(state.acceleration[i]) : normal * up[i]);
  }
  return s;
}

double Fu1995Analyzer::penalty(int step) const {
  if (step < 0 || step >= 64) return 0;
  int64_t sum = 0;
  for (const auto &table : pen_.tables) sum += table[step];
  return double(sum) / 65536.0;
}

void Fu1995Analyzer::reset(const LessonSetup &setup) {
  if (!setup.script)
    throw std::invalid_argument("Fu1995Analyzer: no lesson script");
  setup_ = setup;
  events_.clear();
  progress_ = {};
  grade_.reset();
  exact_ = true;
  begin_ = debrief_ = -1;
  const auto &steps = setup_.script->segments;
  for (int i = 0; i < int(steps.size()); ++i) {
    if (begin_ < 0 && steps[i].type == uint8_t(SegmentType::Begin)) begin_ = i;
    if (debrief_ < 0 && isDebrief(steps[i].type)) debrief_ = i;
  }
  if (debrief_ < 0) debrief_ = int(steps.size());

  const bool demo = setup_.flyer == LessonSetup::Flyer::Instructor;
  script_.clear();
  for (const LessonSegment &g : steps) {
    checks::ScriptStep s{g.type, g.param, g.value, g.option & 0xff};
    // The game lifts the airplane to the lesson's altitude before its
    // demonstration (mode 12): the climb passes at once.
    if (demo && g.type == uint8_t(SegmentType::Climb)) s.type = 0;
    script_.push_back(s);
  }
  ctx_ = {};
  ctx_.lesson = setup_.lesson;
  ctx_.highestGround = int(std::floor(setup_.highestGround));
  ctx_.altitude = setup_.script->minAltitude;
  ctx_.demo = demo;
  st_ = {};
  pen_ = {};

  roll_ = {};
  rollStart_ = rollBase_ = 0;
  holdSince_ = -1;
  holdStep_ = -1;
  guessedEntries_.clear();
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

void Fu1995Analyzer::emitStep(int step, double t) {
  progress_.step = step;
  LessonEvent e;
  e.kind = LessonEvent::Kind::Step;
  e.time = t;
  e.step = step;
  e.guessed = std::find(guessedEntries_.begin(), guessedEntries_.end(), step) !=
              guessedEntries_.end();
  events_.push_back(e);
  updateManeuver();
}

void Fu1995Analyzer::finish(Status status, double t) {
  progress_.status = status;
  if (status != Status::Ended) return;
  progress_.maneuver = begin_ >= 0 ? 1.f : -1.f;
  LessonEvent e;
  e.kind = LessonEvent::Kind::Debrief;
  e.time = t;
  e.step = progress_.step;
  if (setup_.flyer == LessonSetup::Flyer::Student && !grade_)
    e.text = "not graded: steps followed by fitted rules, without penalties";
  events_.push_back(e);
}

// The steps the port doesn't cover, as fitted to the demonstrations.
bool Fu1995Analyzer::other(fu1995::CheckState &st, int step) {
  const LessonSegment &g = setup_.script->segments[step];
  const float t = float(st.now / 65536.0);
  const bool first = st.started == st.now; // entered this frame
  if (holdStep_ != step) holdStep_ = step, holdSince_ = -1;
  // Held for `seconds` while `ok`; the timer restarts when it isn't.
  auto hold = [&](bool ok, double seconds) {
    if (!ok) {
      holdSince_ = -1;
      return false;
    }
    if (holdSince_ < 0) holdSince_ = t;
    return t - holdSince_ > seconds;
  };
  bool done = false, guessed = false;
  switch (g.type) {
  case 53: // the end of a demonstration: the manager's
    ++st.step;
    return true;
  case 23: // after a hammerhead's pivot: down to `param` mph
    done = speed_ * 2.232f >= float(g.param);
    break;
  case 22: // up a hammerhead's line until the speed is down to `param` m/s
    done = speed_ <= float(g.param);
    break;
  case 21: // the pivot: until the path is within 15 of straight down
    done = path_ <= -75;
    guessed = true;
    break;
  case 16: // up a vertical line for `value` s
  case 17: // down one
    done = hold(g.type == 16 ? path_ >= 66 : path_ <= -66, g.seconds());
    guessed = true;
    break;
  case 24: // along a line at `param` degrees for `value` s, wings level
           // (option 1: inverted)
    done = hold(within(path_ - float(g.param)) &&
                    within(std::remainder(bank_ - (g.option == 1 ? 180.f : 0.f),
                                          360.f)),
                g.seconds());
    break;
  case 25: // the start of a roll on a 45-degree line: 27 degrees
    if (first) {
      rollStart_ = roll_.value;
      rollBase_ = std::abs(bank_) > 90 ? 180.f : 0.f;
    }
    done = std::abs(roll_.value - rollStart_) >= 27;
    break;
  case 26: // its checkpoint k: past 45 k + 38.5 degrees
    done = rollBase_ + std::abs(roll_.value - rollStart_) >=
           45.f * g.param + 38.5f;
    break;
  default:
    return false;
  }
  exact_ = false; // its penalties aren't known
  if (done) {
    ++st.step;
    if (guessed) guessedEntries_.push_back(step + 1);
  }
  return true;
}

void Fu1995Analyzer::update(const fuengine::AircraftState &state,
                            const fuengine::Controls & /*controls*/) {
  events_.clear();
  const double t = state.time;
  if (progress_.status == Status::Waiting) {
    progress_.status = Status::Running;
    st_.now = st_.started = raw(t); // the lesson's start (0x543F4)
    emitStep(0, t);
  }
  if (progress_.status != Status::Running) return;

  // For the steps followed by fitted rules.
  const glm::mat3 &axes = state.axes;
  speed_ = glm::length(state.velocity);
  path_ = pathOf(state.velocity);
  bank_ = bankOf(axes);
  roll_.add(bank_);

  // The manager's frame: the clock and what the lesson reads of the flight
  // model, the interpreter, the penalties.
  const checks::Sample sample = sampleOf(state);
  st_.now = raw(t);
  st_.rollRate = raw(state.angularVelocity.y);
  st_.airspeed = checks::airspeedMph(raw(state.airspeed));
  st_.voiceBusy = ctx_.demo; // the recorder playing
  st_.remark = 0;
  guessedEntries_.clear();
  const int from = st_.step;
  const checks::Frame frame = checks::interpretFrame(
      ctx_, st_, pen_, sample, script_,
      [this](checks::CheckState &st, int step) { return other(st, step); });
  checks::accumulate(pen_, st_.step, st_.slots);

  // The lines said, the steps entered (and the penalties of those left).
  const auto &steps = setup_.script->segments;
  auto say = [&](int step) {
    if (std::find(frame.said.begin(), frame.said.end(), step) ==
        frame.said.end())
      return;
    LessonEvent e;
    e.kind = LessonEvent::Kind::Say;
    e.time = t;
    e.step = step;
    e.line = steps[step].line();
    e.run = runOf(setup_);
    events_.push_back(e);
  };
  say(from);
  int left = from, debrief = -1;
  for (int step : frame.entered) {
    if (const double p = penalty(left); p != 0) {
      LessonEvent e;
      e.kind = LessonEvent::Kind::Penalty;
      e.time = t;
      e.step = left;
      e.value = p;
      events_.push_back(e);
    }
    emitStep(step, t);
    say(step);
    left = step;
    if (step < int(steps.size()) && isDebrief(steps[step].type)) {
      debrief = step;
      break;
    }
  }
  if (st_.remark) {
    LessonEvent e;
    e.kind = LessonEvent::Kind::Remark;
    e.time = t;
    e.step = st_.step;
    e.item = st_.remark;
    events_.push_back(e);
  }
  for (int k = 0; k < kPanelSlots; ++k)
    if (st_.items[k] != progress_.panel[k]) {
      LessonEvent e;
      e.kind = LessonEvent::Kind::Panel;
      e.time = t;
      e.step = progress_.step;
      e.slot = k;
      e.item = st_.items[k];
      events_.push_back(e);
      progress_.panel[k] = st_.items[k];
    }

  if (debrief >= 0) {
    // The exit was taken on the debrief's first frame; the maneuver's part
    // is the steps before it (fuview::gradeLesson). The manager's extra
    // penalty (+0xC1F) has no writer found: 0.
    if (setup_.flyer == LessonSetup::Flyer::Student && exact_) {
      std::vector<double> penalties(steps.size());
      for (int s = 0; s < int(steps.size()); ++s) penalties[s] = penalty(s);
      const auto known = [](int v) {
        return v == checks::CheckState::kUnset ? 0 : v;
      };
      grade_ =
          fuview::gradeLesson(*setup_.script, penalties, 0,
                              known(st_.exitAltitude), known(st_.exitHeading));
    }
    finish(Status::Ended, t);
    return;
  }
  switch (frame.end) {
  case checks::Frame::End::Running:
    break;
  case checks::Frame::End::Aborted: {
    LessonEvent e;
    e.kind = LessonEvent::Kind::Abort;
    e.time = t;
    e.step = progress_.step;
    e.item = st_.abortReason;
    events_.push_back(e);
    finish(Status::Aborted, t);
    break;
  }
  case checks::Frame::End::Over:
    finish(Status::Ended, t);
    break;
  case checks::Frame::End::Unsupported:
    progress_.step = st_.step;
    finish(Status::Unsupported, t);
    break;
  }
}

} // namespace fuinstructor
