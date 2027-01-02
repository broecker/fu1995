#include "fuinstructor/Fu1995Analyzer.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "fufixed/Fixed16.h"

namespace fuinstructor {

namespace {

namespace checks = fu1995;
using fu::LessonSegment;
using fu::SegmentType;
using Status = LessonProgress::Status;

constexpr double kGravity = 9.8; // the game's, 0x9CCCC

int32_t raw(double v) { return fufixed::Fixed16::from(v).raw(); }

// Where the maneuver is graded: the debriefs, and the level game's end.
constexpr int kLevelGameOver = 6;
bool isDebrief(int type) {
  return (type >= 42 && type <= 45) || type == kLevelGameOver;
}

// The run of lines the instructor speaks: the student's (0, 1) or the
// demonstration's (2).
int runOf(const LessonSetup &setup) {
  return setup.flyer == LessonSetup::Flyer::Instructor
             ? fu::InstructorScript::kSayRuns - 1
             : std::clamp(setup.run, 0, 1);
}

} // namespace

const AnalyzerInfo &Fu1995Analyzer::info() const {
  static const AnalyzerInfo info{
      "fu1995", "Flight Unlimited",
      "The game's own instructor (FLIGHT.EXE's lesson code): follows the "
      "lesson with the game's checks, shows its panel and grades the "
      "student.",
      kStep, true};
  return info;
}

fu1995::Sample Fu1995Analyzer::sampleOf(const fuengine::AircraftState &state) {
  checks::Sample s;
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
  begin_ = debrief_ = -1;
  voiceBusy_ = false;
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
  ctx_.altimeterOffset = raw(setup_.altimeterOffset);
  ctx_.demo = demo;
  st_ = {};
  st_.random = setup_.seed;
  pen_ = {};
  history_ = {};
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

// The errors of the step's check in plain words. The signs hold for every
// check: slot 2 > 0 is too much nose up in the aircraft's own frame (split by
// the bank, so inverted it is the other way round for the ground), slot 1 > 0
// rolled too far right, slot 3 > 0 the nose too far to the aircraft's right.
// Up to 3 the manager counts an error as none (0x4D6A4), and so does this.
void Fu1995Analyzer::updateHints() {
  auto &hints = progress_.hints;
  hints.clear();
  progress_.guidance.reset();
  progress_.targets.reset();
  progress_.worstError = 0;
  const int step = st_.step;
  if (progress_.status != Status::Running || step < 0 ||
      step >= int(script_.size()))
    return;
  for (const int32_t e : st_.slots)
    progress_.worstError = std::max(progress_.worstError, std::abs(e));
  const int type = script_[step].type;
  auto hint = [&](int error, const char *over, const char *under) {
    if (std::abs(error) > 3)
      hints.push_back({error > 0 ? over : under, float(std::abs(error))});
  };
  // The level game. A speed under 100 is picked again the next frame.
  if (type == 5 && st_.gameSpeed >= 100) {
    LevelGameTargets t;
    t.airspeed = st_.gameSpeed;
    t.altitude = st_.gameAltitude;
    t.heading = ((st_.heading - st_.gameHeading) % 360 + 360) % 360;
    t.turnRight = st_.slots[3];
    t.tooFast = st_.slots[4];
    t.tooHigh = st_.slots[2];
    t.headingHeld = std::abs(t.turnRight) < checks::kGameHeadingRange;
    t.airspeedHeld = std::abs(t.tooFast) < checks::kGameSpeedRange;
    t.altitudeHeld = std::abs(t.tooHigh) < checks::kGameAltitudeRange;
    if (t.headingHeld && t.airspeedHeld && t.altitudeHeld)
      t.secondsLeft = (checks::kGameCount - (st_.now - st_.started)) >> 16;
    progress_.targets = t;
    if (!t.headingHeld) hint(t.turnRight, "turn right", "turn left");
    if (!t.airspeedHeld) hint(t.tooFast, "slow down", "speed up");
    if (!t.altitudeHeld) hint(t.tooHigh, "go lower", "go higher");
  } else if (type != 5) {
    // As the game turns its arrow: the panel's errors as they are, doubled
    // by the level test or not (0x2DBF0). The level game shows none (0x553C4).
    progress_.guidance = {st_.slots[2], st_.slots[1], st_.slots[3]};
    // The level test doubles these two.
    const int scale = type == 7 || type == 8 || type == 32 ? 2 : 1;
    hint(st_.slots[2], "push forward", "pull back");
    hint(st_.slots[3], "left rudder", "right rudder");
    for (auto &h : hints) h.error /= float(scale);
    // In a roll slot 1 is the rate against the one it started with, once it
    // is 65 degrees round.
    const bool rate = type == 13 || type == 26 || type == 38;
    if (rate && st_.referenceRate < 0)
      hint(st_.slots[1], "roll faster", "roll slower");
    else if (rate)
      hint(st_.slots[1], "roll slower", "roll faster");
    else
      hint(st_.slots[1], "roll left", "roll right");
    if (type == 8 && st_.items[kAirspeed] >= 0)
      hints.push_back({script_[step].param > 0 ? "speed up" : "slow down",
                       float(std::abs((st_.airspeed >> 16) -
                                      std::abs(script_[step].param)))});
  }
  std::stable_sort(
      hints.begin(), hints.end(),
      [](const auto &a, const auto &b) { return a.error > b.error; });
}

void Fu1995Analyzer::emitStep(int step, double t) {
  progress_.step = step;
  LessonEvent e;
  e.kind = LessonEvent::Kind::Step;
  e.time = t;
  e.step = step;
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
  events_.push_back(e);
}

void Fu1995Analyzer::update(const fuengine::AircraftState &state,
                            const fuengine::Controls & /*controls*/) {
  events_.clear();
  const double t = state.time;
  if (progress_.status == Status::Waiting) {
    progress_.status = Status::Running;
    st_.now = st_.started = raw(t); // the lesson's start (0x543F4)
    // The game's clock then. A host's may start at 0, the game's has run for
    // 15 to 25 s in the dumps; only the start of a spin depends on it
    // (fu1995::spinStart).
    st_.waitUntil = raw(20);
    emitStep(0, t);
  }
  if (progress_.status != Status::Running) return;
  progress_.hints.clear();
  progress_.guidance.reset();
  progress_.targets.reset();
  progress_.worstError = 0;

  // The manager's frame: the clock and what the lesson reads of the flight
  // model, the interpreter, the penalties.
  checks::Sample sample = sampleOf(state);
  sample.time = raw(t) - st_.now;
  history_.add(sample);
  st_.now = raw(t);
  st_.turnRate = history_.turnRate();
  st_.rollRate = raw(state.angularVelocity.y);
  st_.airspeed = checks::airspeedMph(raw(state.airspeed));
  st_.elevator = raw(state.elevator);
  // The instructor speaking, or the recorder playing.
  st_.voiceBusy = voiceBusy_ || ctx_.demo;
  st_.remark = 0;
  const int from = st_.step;
  const checks::Frame frame =
      checks::interpretFrame(ctx_, st_, pen_, sample, script_,
                             [this](checks::CheckState &st, int step) {
                               // The end of a demonstration (53) is the manager's.
                               if (script_[step].type != 53) return false;
                               ++st.step;
                               return true;
                             });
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
    // is the steps before it (fu::gradeLesson). The manager's extra
    // penalty (+0xC1F) has no writer found: 0.
    if (steps[debrief].type == kLevelGameOver) {
      if (!ctx_.demo) { // whatever it took (0x60180)
        grade_.emplace();
        grade_->score = 100;
        grade_->maneuver = grade_->exit = 100;
      }
    } else if (setup_.flyer == LessonSetup::Flyer::Student) {
      std::vector<double> penalties(steps.size());
      for (int s = 0; s < int(steps.size()); ++s) penalties[s] = penalty(s);
      const auto known = [](int v) {
        return v == checks::CheckState::kUnset ? 0 : v;
      };
      grade_ = fu::gradeLesson(*setup_.script, penalties, 0,
                               known(st_.exitAltitude), known(st_.exitHeading));
    }
    finish(Status::Ended, t);
    return;
  }
  switch (frame.end) {
  case checks::Frame::End::Running:
    updateHints();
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
