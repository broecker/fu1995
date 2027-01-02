// Unit tests for the lesson analyzers (fuinstructor). Everything here runs on
// made-up lessons and flights: no game files are needed (or used). The game's
// demos, followed against its own step times, are in test_formats.cpp.

#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/trigonometric.hpp>

#include "fufixed/Fixed16.h"
#include "fuinstructor/AnalyzerRegistry.h"
#include "fuinstructor/Fu1995Analyzer.h"
#include "fuinstructor/Fu1995Checks.h"
#include "fuinstructor/InstructorVoice.h"
#include "fuinstructor/LessonBreak.h"
#include "fuinstructor/LessonFollower.h"
#include "fuinstructor/eastereggs.h"

namespace fuinstructor {
namespace {

int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,    \
                   #cond);                                                     \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

using fu::LessonScript;
using fu::LessonSegment;
using Kind = LessonEvent::Kind;
using Status = LessonProgress::Status;

LessonSegment segment(int type, int param = 0, double value = 0,
                      int option = 0) {
  LessonSegment g;
  g.type = uint8_t(type);
  g.param = param;
  g.value = int32_t(std::lround(value * 65536));
  g.option = option;
  return g;
}

// A loop lesson as the game's are built: climb, two lines (the first only in
// the demo), begin, fly level, dive for speed, the pull and eight
// checkpoints (judged against the reference track + 180, as lesson 6's),
// the debrief.
std::shared_ptr<LessonScript> loopLesson() {
  auto ls = std::make_shared<LessonScript>();
  ls->minAltitude = 500;
  ls->segments = {segment(4),          segment(47, 1 | 0x10000),
                  segment(47, 2),      segment(2),
                  segment(7, 0, 1.0),  segment(41, 100),
                  segment(9, 160, 180)};
  for (int k = 0; k < 8; ++k) ls->segments.push_back(segment(10, k, 180));
  ls->segments.push_back(segment(42));
  return ls;
}

// Level at 60 m/s and 1000 m for 3 s, then an inside loop at 60 degrees a
// second (no speed change), then level again; sampled 4 times a second, as
// the game records, with the load the game's playback works out (the
// centripetal acceleration and gravity along the up axis).
// With `slowAfter` >= 0 the loop opens out that many seconds in, to 45
// degrees a second.
std::vector<fu::RecordingSample> loopFlight(float startZ = 1000,
                                            float slowAfter = -1) {
  std::vector<fu::RecordingSample> out;
  const float fast = glm::radians(60.f), slow = glm::radians(45.f);
  const float speed = 60;
  glm::vec3 pos(0, 0, startZ);
  for (float t = 0; t <= 12.f; t += 0.25f) {
    const float in = std::max(0.f, t - 3);
    const float a = std::min(slowAfter < 0 || in < slowAfter
                                 ? in * fast
                                 : slowAfter * fast + (in - slowAfter) * slow,
                             6.2831853f);
    const float rate = slowAfter < 0 || in < slowAfter ? fast : slow;
    const bool looping = t > 3 && a < 6.2831853f;
    glm::vec3 fwd(0, std::cos(a), std::sin(a)),
        up(0, -std::sin(a), std::cos(a));
    pos += fwd * speed * 0.25f;
    fu::RecordingSample s;
    s.time = t;
    s.position = pos;
    s.axes = glm::mat3(glm::vec3(1, 0, 0), fwd, up);
    s.velocity = fwd * speed;
    s.load = (looping ? speed * rate : 0.f) + 9.8f * up.z;
    out.push_back(s);
  }
  return out;
}

double stepTime(const std::vector<LessonEvent> &events, int step) {
  for (const auto &e : events)
    if (e.kind == Kind::Step && e.step == step) return e.time;
  return -1;
}

void testRegistry() {
  AnalyzerRegistry r;
  registerBuiltinAnalyzers(r);
  CHECK(r.contains("fu1995") && r.analyzers().size() == 1);
  const auto a = r.create("fu1995");
  CHECK(a && a->info().step == Fu1995Analyzer::kStep && a->info().grades);
  bool threw = false;
  try {
    r.create("nope");
  } catch (const std::out_of_range &) {
    threw = true;
  }
  CHECK(threw);
  // Replacing by id keeps one entry.
  r.add([] { return std::make_unique<Fu1995Analyzer>(); });
  CHECK(r.analyzers().size() == 1);
  // A script is needed.
  threw = false;
  try {
    a->reset({});
  } catch (const std::invalid_argument &) {
    threw = true;
  }
  CHECK(threw);
}

void testDemo() {
  Fu1995Analyzer a;
  LessonSetup setup;
  setup.lesson = 6;
  setup.script = loopLesson();
  setup.flyer = LessonSetup::Flyer::Instructor;
  const auto flight = loopFlight();
  const auto events = analyzeRecording(a, setup, flight);

  CHECK(a.progress().status == Status::Ended);
  CHECK(a.progress().maneuver == 1.f);
  CHECK(!a.grade()); // the game doesn't grade its demos
  CHECK(!events.empty() && events.back().kind == Kind::Debrief);
  // Both lines, in the demonstration's run.
  std::vector<int> lines;
  for (const auto &e : events)
    if (e.kind == Kind::Say) {
      CHECK(e.run == 2);
      lines.push_back(e.line);
    }
  CHECK((lines == std::vector<int>{1, 2}));
  // Level from the start: the level step is held for a second, the dive
  // passes at once (60 m/s is 134 mph), the pull takes 16 degrees after the
  // loop starts at 3 s, and checkpoint k comes at 45 (k + 1) less twice the
  // tolerance round (three times at checkpoint 3: 156 degrees).
  CHECK(std::abs(stepTime(events, 5) - 1.05) < 0.06);
  CHECK(stepTime(events, 6) == stepTime(events, 5));
  CHECK(std::abs(stepTime(events, 7) - (3 + 16 / 60.0)) < 0.06);
  for (int k = 0; k < 8; ++k) {
    const double want = 3 + (k == 3 ? 156 : 45 * k + 29) / 60.0;
    CHECK(std::abs(stepTime(events, 8 + k) - want) < 0.06);
  }
  // Every step in order; none guessed in a demo's climb.
  int last = -1;
  for (const auto &e : events)
    if (e.kind == Kind::Step) {
      CHECK(e.step == last + 1);
      last = e.step;
      CHECK(!e.guessed);
    }
  CHECK(last == 15); // the debrief
}

void testProgress() {
  // Followed by hand, one update at a time: the maneuver's share before
  // "begin" is -1, then the steps from begin to the debrief.
  Fu1995Analyzer a;
  LessonSetup setup;
  setup.script = loopLesson();
  setup.flyer = LessonSetup::Flyer::Instructor;
  a.reset(setup);
  CHECK(a.progress().status == Status::Waiting && a.events().empty());
  fuengine::AircraftState s;
  s.position.z = 1000;
  s.axes = glm::mat3(1.f);
  s.velocity = {0, 30, 0}; // 67 mph: too slow for the dive
  s.airspeed = 30;
  s.load = 9.8f;
  a.update(s, {});
  CHECK(a.progress().status == Status::Running);
  // At the level step: 1 of the 12 from begin (3) to the debrief (15).
  CHECK(a.progress().step == 4 && a.progress().maneuver == 1.f / 12);
  s.time = 1.1;
  a.update(s, {});
  // The level hold is done; waiting for the speed.
  CHECK(a.progress().step == 5);
  CHECK(a.progress().maneuver == 2.f / 12);
  CHECK(a.events()[0].kind == Kind::Step && a.events()[0].step == 5);
  // The panel says what is checked now: the dive (26).
  CHECK(a.progress().panel[kPhase] == 26);
  s.time = 1.15;
  s.velocity = {0, 60, 0};
  s.airspeed = 60;
  a.update(s, {});
  CHECK(a.progress().step == 6);
}

// A lesson's steps weighted and scored as lesson 6's: fly level (item 0),
// the pull (1), the checkpoints in pairs (2..5), the climb and the dive
// with weight 1 and no item.
std::shared_ptr<LessonScript> scoredLoopLesson() {
  auto ls = loopLesson();
  auto &g = ls->segments;
  auto weigh = [&](int step, int item, double weight) {
    g[step].score = item;
    g[step].weight = int32_t(weight * 65536);
  };
  weigh(0, -1, 1), weigh(4, 0, 1), weigh(5, -1, 1), weigh(6, 1, 1);
  for (int k = 0; k < 8; ++k) weigh(7 + k, 2 + k / 2, 2);
  return ls;
}

void testStudent() {
  Fu1995Analyzer a;
  LessonSetup setup;
  setup.lesson = 6;
  setup.script = scoredLoopLesson();
  setup.flyer = LessonSetup::Flyer::Student;
  setup.run = 1;
  setup.highestGround = 200;
  // Too low, even at the loop's top (115 m up): the climb is to the larger
  // of 100 m and the lesson's 500 m above the highest ground, 700 m.
  auto events = analyzeRecording(a, setup, loopFlight(500));
  CHECK(a.progress().status == Status::Running && a.progress().step == 0);
  CHECK(a.progress().maneuver == -1.f);
  CHECK(a.progress().panel[kPhase] == 17); // "climbing"
  CHECK(!a.grade());
  // Climbing for 2 s, the instructor speaks up (the clips from 0x239E).
  bool remark = false;
  for (const auto &e : events)
    if (e.kind == Kind::Remark)
      remark = remark || (e.item == 0x239E && std::abs(e.time - 2.05) < 0.06);
  CHECK(remark);
  // High enough: the climb is done at once; the demo's line is not said,
  // the other is, in the student's run; at the debrief, the grade.
  events = analyzeRecording(a, setup, loopFlight(900));
  CHECK(a.progress().status == Status::Ended);
  std::vector<int> lines;
  for (const auto &e : events) {
    if (e.kind == Kind::Say) {
      CHECK(e.run == 1);
      lines.push_back(e.line);
    }
    CHECK(!e.guessed);
  }
  CHECK((lines == std::vector<int>{2}));
  CHECK(!events.empty() && events.back().kind == Kind::Debrief &&
        events.back().text.empty());
  // A round loop, back at the entry's altitude and heading.
  const auto round = a.grade();
  CHECK(round && round->score >= 95 && round->exit == 100);
  CHECK(a.checks().exitAltitude == 0 && a.checks().exitHeading == 0);

  // A loop that opens out after the reference is taken (a radian in) is off
  // by 3 * (60 * 60 - 60 * 45) degrees/s * pi / 180 = 47 m/s^2 along the
  // up axis: the checkpoints from then on take the most, 45 a frame.
  events = analyzeRecording(a, setup, loopFlight(900, 1.5f));
  const auto wide = a.grade();
  CHECK(a.progress().status == Status::Ended && wide);
  CHECK(wide && round && wide->score < round->score - 20);
  CHECK(std::abs(a.penalty(12) - 45) < 1); // checkpoint 5
  double penalties = 0;
  for (const auto &e : events)
    if (e.kind == Kind::Penalty) penalties += e.value;
  CHECK(penalties > 200);
}

// Level at 60 m/s heading north for 3 s, then rolling right at 90 degrees a
// second, one turn, then level; sampled 4 times a second.
std::vector<fu::RecordingSample> rollFlight() {
  std::vector<fu::RecordingSample> out;
  const float rate = glm::radians(90.f);
  for (float t = 0; t <= 9.f; t += 0.25f) {
    const float b = std::clamp((t - 3) * rate, 0.f, 6.2831853f);
    fu::RecordingSample s;
    s.time = t;
    s.position = {0, 60 * t, 1000};
    s.axes =
        glm::mat3(glm::vec3(std::cos(b), 0, -std::sin(b)), glm::vec3(0, 1, 0),
                  glm::vec3(std::sin(b), 0, std::cos(b)));
    s.velocity = {0, 60, 0};
    s.load = 9.8f * std::cos(b);
    out.push_back(s);
  }
  return out;
}

void testRolls() {
  // A slow roll as the game judges it: the start once 24 degrees round
  // (three tolerances) at over 0.2 rad/s, the rate from the recording's
  // attitudes, counted from the first bank that isn't 0 (0 is "not yet"
  // to the game: 4 degrees, a frame in); checkpoint k at 45 (k + 1) less
  // the tolerance of bank.
  auto ls = std::make_shared<LessonScript>();
  ls->segments = {segment(2), segment(11)};
  for (int k = 0; k < 8; ++k) ls->segments.push_back(segment(13, k));
  ls->segments.push_back(segment(43));
  Fu1995Analyzer a;
  LessonSetup setup;
  setup.script = ls;
  setup.flyer = LessonSetup::Flyer::Instructor;
  const auto events = analyzeRecording(a, setup, rollFlight());
  CHECK(a.progress().status == Status::Ended);
  CHECK(std::abs(stepTime(events, 2) - (3 + 29 / 90.0)) < 0.06);
  for (int k = 0; k < 8; ++k)
    CHECK(std::abs(stepTime(events, 3 + k) - (3 + (45 * (k + 1) - 8) / 90.0)) <
          0.06);
  // Rolling, the panel says so (11); no warning (slot 5).
  for (const auto &e : events)
    if (e.kind == Kind::Panel) CHECK(e.slot != 5);
}

void testUnsupported() {
  // A type the lessons don't use and the port doesn't have: it stops there,
  // and says so.
  auto ls = std::make_shared<LessonScript>();
  ls->segments = {segment(2), segment(18), segment(42)};
  Fu1995Analyzer a;
  LessonSetup setup;
  setup.script = ls;
  const auto events = analyzeRecording(a, setup, loopFlight());
  CHECK(a.progress().status == Status::Unsupported && a.progress().step == 1);
  CHECK(!events.empty() && events.back().kind == Kind::Step);
  // No samples: no events, not started.
  CHECK(analyzeRecording(a, setup, {}).empty());
  CHECK(a.progress().status == Status::Waiting);
}

// The game's lesson checks on made-up samples (Fu1995Checks; research/
// oracle/checktest checks them against the game frame by frame).
void testChecks() {
  namespace c = fu1995;
  auto raw = [](double v) { return fufixed::Fixed16::from(v).raw(); };
  const double d = 3.14159265358979 / 180;
  // Heading east, the nose `pitch` degrees up, wings level, at 50 m/s
  // along the nose, the acceleration `normal` m/s^2 along the up axis.
  auto flying = [&](double pitch, double normal = 0) {
    c::Sample s;
    const double cp = std::cos(pitch * d), sp = std::sin(pitch * d);
    s.velocity = {raw(50 * cp), 0, raw(50 * sp)};
    s.aft = {raw(-cp), 0, raw(-sp)};
    s.right = {0, raw(-1), 0};
    s.up = {raw(-sp), 0, raw(cp)};
    s.acceleration = {raw(-sp * normal), 0, raw(cp * normal)};
    return s;
  };
  c::CheckState st;
  c::track(st, flying(0));
  CHECK(st.pitch == 0 && st.climb == 0 && st.bank == 0);
  c::track(st, flying(30));
  CHECK(std::abs(st.pitch - 30) <= 1 && std::abs(st.climb - 30) <= 1);
  c::track(st, flying(135)); // past vertical: the loop's pitch goes on
  CHECK(std::abs(st.pitch - 135) <= 1);
  // Rolled right 30 degrees: the bank is positive.
  c::Sample banked = flying(0);
  banked.right = {0, raw(-std::cos(30 * d)), raw(-0.5)};
  banked.up = {0, raw(-0.5), raw(std::cos(30 * d))};
  c::track(st, banked);
  CHECK(std::abs(st.bank - 30) <= 1);

  // The level test: the climb angle off level into slot 2 (doubled), the
  // bank into slot 1; level within the tolerance.
  const c::CheckContext ctx{6, 8};
  st = {};
  st.climb = 10;
  CHECK(!c::levelTest(ctx, st) && st.slots[2] == 20 && st.slots[3] == 0 &&
        st.slots[1] == 0);
  st.climb = 5;
  CHECK(c::levelTest(ctx, st));
  st.bank = 20;
  CHECK(!c::levelTest(ctx, st) && st.slots[1] == 20);

  // Staying in the plane: level, the bank is the error; over 90 aborts.
  st = {};
  st.bank = 10;
  c::planeCheck(ctx, st, flying(0), 180);
  CHECK(st.slots[1] == 10 && st.step == 0);
  st.bank = 100;
  c::planeCheck(ctx, st, flying(0), 180);
  CHECK(st.step == 0x40 && st.abortReason == 3);

  // Roundness: 25 m/s^2 at 50 m/s is a 100 m circle. Without a reference
  // yet, the current curvature is the reference: no error.
  st = {};
  c::loopCheckpoint(ctx, st, flying(20, 25), 0, 180);
  CHECK(std::abs(st.slots[2]) <= 1);
  // Against a 100 m reference, pulling 5 m/s^2 harder is 3 * 5 = 15 off,
  // and too hard is 45 at most.
  st = {};
  st.curvature = raw(0.01);
  c::loopCheckpoint(ctx, st, flying(20, 30), 0, 180);
  CHECK(std::abs(st.slots[2] - 15) <= 1);
  c::loopCheckpoint(ctx, st, flying(20, 60), 0, 180);
  CHECK(st.slots[2] == 45);
  // A 500 m loop is wider than this lesson allows (200 m): 5 m/s^2 against
  // the 12.5 a 200 m circle needs.
  st = {};
  c::loopCheckpoint(ctx, st, flying(20, 5), 0, 180);
  CHECK(std::abs(st.slots[2] + 22) <= 1);
  // Checkpoint 0 is passed at 45 degrees less twice the tolerance; jumping
  // past checkpoint 1 as well aborts (reason 7).
  st = {};
  CHECK(c::loopCheckpoint(ctx, st, flying(20, 25), 0, 180) == 0 &&
        st.step == 0);
  CHECK(c::loopCheckpoint(ctx, st, flying(50, 25), 0, 180) == 1 &&
        st.step == 1);
  st = {};
  c::loopCheckpoint(ctx, st, flying(80, 25), 0, 180);
  CHECK(st.step == 0x40 && st.abortReason == 7);
  // The start of the pull: on once the pitch has moved 2 * 8 degrees.
  st = {};
  st.pitch = 10;
  c::loopStart(ctx, st, flying(10), 180);
  CHECK(st.step == 0);
  st.pitch = 17;
  c::loopStart(ctx, st, flying(17), 180);
  CHECK(st.step == 1 && st.curvature == 0);

  // The penalties: each step's mean of |error| a frame, errors up to 3 as
  // 0. Table 0 comes from slot 2, table 1 from slot 1, table 2 from slot 3.
  c::Penalties p;
  c::accumulate(p, 5, {0, -3, 10, -4, 0, 0});
  CHECK(p.count == 1 && p.tables[0][5] == raw(10) && p.tables[1][5] == 0 &&
        p.tables[2][5] == raw(4));
  c::accumulate(p, 5, {0, 0, 0, 0, 0, 0});
  CHECK(p.count == 2 && p.tables[0][5] == raw(5) && p.tables[2][5] == raw(2));

  // What the checks show: slot 0 what is checked, kept in the step's
  // record; the interpreter clears the panel every frame, a step's entry
  // too.
  const c::CheckContext lesson5{5, 8, 600}; // the highest ground at 600 m
  st = {};
  st.step = 3;
  st.climb = 10;
  c::levelTest(lesson5, st);
  CHECK(st.items[0] == 3 && st.reports[0][3] == 3 && st.reports[0][2] == -1);
  st.climb = 0;
  c::levelTest(lesson5, st);
  CHECK(st.items[0] == 4 && st.reports[0][3] == 4);
  c::clearPanel(st);
  CHECK(st.items[0] == -1 && st.reports[0][3] == 4);
  st.lastRemark = raw(3);
  c::enterStep(st, p, flying(0));
  CHECK(st.items[0] == -1 && st.lastRemark == 0 && p.count == 0);

  // Flying level for a second: held that long, the step goes on.
  st = {};
  st.now = st.started = raw(10);
  c::flyLevel(lesson5, st, raw(1));
  CHECK(st.level && st.step == 0);
  st.now = raw(11.5);
  c::flyLevel(lesson5, st, raw(1));
  CHECK(st.step == 1 && st.started == raw(11.5));
  // Off level for over 4 s, the instructor speaks up (at most every 12 s);
  // with under 0.5 s to hold, the step goes on anyway, unless the voice is
  // busy.
  st = {};
  st.climb = 20;
  st.now = raw(4.5);
  st.voiceBusy = true;
  c::flyLevel(lesson5, st, raw(0.1));
  CHECK(st.step == 0 && st.remark == 0);
  st.voiceBusy = false;
  c::flyLevel(lesson5, st, raw(0.1));
  CHECK(st.step == 1 && st.remark == 0x239A && st.lastRemark == raw(4.5));
  st.step = st.remark = 0;
  st.now = raw(10);
  c::flyLevel(lesson5, st, raw(1));
  CHECK(st.step == 0 && st.remark == 0);
  st.now = raw(17);
  c::flyLevel(lesson5, st, raw(1));
  CHECK(st.step == 0 && st.lastRemark == raw(17));

  // The climb to 500 m above the highest ground: at 1,050 m the 20 degree
  // climb is checked, past 1,100 m the step goes on. Below 100 m above it,
  // the climb goes on whatever the lesson's altitude.
  st = {};
  st.climb = 20;
  c::Sample high = flying(20);
  high.position = {0, 0, raw(1050)};
  c::climb(lesson5, st, high, 500);
  CHECK(st.step == 0 && st.slots[2] == 0 && st.items[0] == 17);
  high.position[2] = raw(1101);
  c::climb(lesson5, st, high, 500);
  CHECK(st.step == 1);
  st = {};
  high.position[2] = raw(650);
  st.now = raw(2.5); // 2 s in: the instructor speaks up
  c::climb(lesson5, st, high, 0);
  CHECK(st.step == 0 && st.remark == 0x239E);
  high.position[2] = raw(701);
  c::climb(lesson5, st, high, 0);
  CHECK(st.step == 1);

  // The dive: on past the speed; inverted (option 1), the bank's off 180.
  st = {};
  st.option = 1;
  st.bank = 175;
  st.climb = -30;
  st.airspeed = raw(130);
  c::dive(lesson5, st, 140);
  CHECK(st.step == 0 && st.slots[1] == -5 && st.slots[2] == 0 &&
        st.items[0] == 26);
  st.airspeed = raw(150);
  c::dive(lesson5, st, 140);
  CHECK(st.step == 1);

  // What the lesson code reads of the flight model: the roll rate from the
  // body's quaternion (negated), the airspeed in mph.
  CHECK(c::rollRate({raw(1), 0, 0, 0}, {0, raw(0.5), 0, 0}) == -raw(1));
  CHECK(c::airspeedMph(raw(10)) == 10 * 0x23B64); // 2.232 mph per m/s

  // A roll from the bank it started at (5): on once three tolerances (24
  // degrees) round, at over 0.2 rad/s.
  st = {};
  st.bank = 5;
  st.rollRate = raw(1);
  c::rollStart(lesson5, st);
  CHECK(st.step == 0 && st.rollStartBank == 5 && st.referenceRate == raw(1));
  st.bank = 30;
  c::rollStart(lesson5, st);
  CHECK(st.step == 1 && st.rollSign == 512 && st.rollStartRate == 512 &&
        st.rollCapture == 5 && st.items[0] == 9);
  st.step = 0;
  st.rollRate = raw(0.1);
  c::rollStart(lesson5, st);
  CHECK(st.step == 0);

  // Its checkpoints, every 45 degrees less the tolerance: the first passed
  // at 40. From 65 degrees past the start the rate is held: half of it is
  // 8 off; rolling back shows the warning (slot 5).
  auto rolled = [&](double bank) {
    c::Sample s = flying(0);
    s.right = {0, raw(-std::cos(bank * d)), raw(-std::sin(bank * d))};
    s.up = {0, raw(-std::sin(bank * d)), raw(std::cos(bank * d))};
    return s;
  };
  st = {};
  st.rollCapture = 0;
  st.rollSign = st.rollStartRate = 512;
  st.rollRate = raw(1);
  CHECK(c::rollCheckpoint(lesson5, st, rolled(40), 0) == 1 && st.step == 1);
  CHECK(st.rollCapture == 0 && st.items[0] == 11);
  CHECK(c::rollCheckpoint(lesson5, st, rolled(70), 1) == 1);
  CHECK(st.rollCapture == -1 && st.referenceRate == raw(1));
  st.rollRate = raw(0.5);
  c::rollCheckpoint(lesson5, st, rolled(75), 1);
  CHECK(st.slots[1] == -8 && st.items[5] == -1);
  st.rollRate = raw(-0.1);
  c::rollCheckpoint(lesson5, st, rolled(75), 1);
  CHECK(st.items[5] == 13);

  // The point: rolling back past the tolerance shows the warning, past 90
  // degrees it aborts.
  st = {};
  st.entryBank = 90;
  st.rollStartRate = 512;
  st.rollRate = raw(-0.5);
  st.bank = 85;
  c::rollPoint(lesson5, st);
  CHECK(st.items[5] == -1 && st.items[0] == 9 && st.step == 0);
  st.bank = 70;
  c::rollPoint(lesson5, st);
  CHECK(st.items[5] == 13 && st.step == 0);
  st.bank = -10;
  c::rollPoint(lesson5, st);
  CHECK(st.step == 0x40 && st.abortReason == 7);

  // Inverted for a second: held, the step goes on. 40 degrees off in a
  // short hold (0.4 s): 15 points and on.
  c::Penalties held;
  st = {};
  st.bank = 180;
  st.now = raw(1);
  c::holdInverted(lesson5, st, held, raw(1));
  CHECK(st.level && st.started == raw(1) && st.step == 0 && st.items[0] == 14);
  st.now = raw(2.5);
  c::holdInverted(lesson5, st, held, raw(1));
  CHECK(st.step == 1);
  st = {};
  st.bank = 140;
  c::holdInverted(lesson5, st, held, raw(0.4));
  CHECK(st.step == 1 && held.tables[0][0] == raw(15) &&
        held.tables[2][0] == raw(15) && st.items[0] == 13);

  // On a knife edge for a second, the right one; 81 degrees off the left
  // one is over 9 tolerances: the maneuver aborts.
  st = {};
  st.bank = 85;
  st.now = raw(1);
  c::holdKnifeEdge(lesson5, st, held, raw(1));
  CHECK(st.level && st.items[0] == 5 && st.step == 0);
  st.now = raw(2.5);
  c::holdKnifeEdge(lesson5, st, held, raw(1));
  CHECK(st.step == 1);
  st = {};
  st.bank = -9;
  c::holdKnifeEdge(lesson5, st, held, raw(1));
  CHECK(st.step == 0x40 && st.abortReason == 7 && st.items[0] == 6);
}

// The checks of lines, hammerheads and spins (lessons 14, 16-20, 22, 24-27).
void testLines() {
  namespace c = fu1995;
  auto raw = [](double v) { return fufixed::Fixed16::from(v).raw(); };
  const double d = 3.14159265358979 / 180;
  const c::CheckContext ctx{24, 8};
  // Heading east with the nose `pitch` degrees round a loop (90 straight up,
  // -90 straight down), wings level, at `speed` m/s along the path `path`
  // degrees up. On a vertical line up the top faces west, down it east.
  auto flying = [&](double pitch, double path, double speed) {
    c::Sample s;
    s.velocity = {raw(speed * std::cos(path * d)), 0,
                  raw(speed * std::sin(path * d))};
    s.aft = {raw(-std::cos(pitch * d)), 0, raw(-std::sin(pitch * d))};
    s.right = {0, raw(-1), 0};
    s.up = {raw(-std::sin(pitch * d)), 0, raw(std::cos(pitch * d))};
    return s;
  };
  auto tracked = [&](const c::Sample &s) {
    c::CheckState st;
    st.heading = 90;
    c::track(st, s);
    return st;
  };

  // A 45-degree line: the nose, not the path, within 12 (1.5 tolerances),
  // and the wings; held for a second.
  c::Sample s = flying(45, 38, 60);
  c::CheckState st = tracked(s);
  st.now = raw(1);
  c::line(ctx, st, 45, raw(1));
  CHECK(st.level && std::abs(st.slots[2]) <= 1 && st.items[0] == 30 &&
        st.step == 0 && st.started == raw(1));
  st.now = raw(2.5);
  c::line(ctx, st, 45, raw(1));
  CHECK(st.step == 1);
  s = flying(65, 60, 60);
  st = tracked(s);
  c::line(ctx, st, 45, raw(1));
  CHECK(!st.level && std::abs(st.slots[2] - 20) <= 1 && st.items[0] == 29);
  // Over 60 off it aborts.
  st = tracked(flying(-20, -20, 60));
  c::line(ctx, st, 45, raw(1));
  CHECK(st.step == 0x40 && st.abortReason == 0);
  // Inverted, going up at 45: 135 round the loop.
  st = tracked(flying(135, 135, 60));
  st.option = 1;
  c::line(ctx, st, 45, raw(1));
  CHECK(st.level && std::abs(st.slots[2]) <= 1 && std::abs(st.slots[1]) <= 1);

  // Up a vertical line for a second, judged but not waited for: 20 degrees
  // off it still goes on. Sinking aborts.
  s = flying(90, 90, 40);
  st = tracked(s);
  c::verticalUp(ctx, st, s, 180, raw(1));
  CHECK(st.level && st.step == 0 && st.items[0] == 18 &&
        std::abs(st.slots[1]) <= 1 && std::abs(st.slots[2]) <= 1 &&
        std::abs(st.slots[3]) <= 1);
  s = flying(70, 70, 40);
  st = tracked(s);
  st.now = raw(1.5);
  c::verticalUp(ctx, st, s, 180, raw(1));
  CHECK(!st.level && st.step == 1 && st.items[0] == 28 &&
        std::abs(st.slots[2] + 20) <= 1);
  s = flying(90, -90, 5);
  st = tracked(s);
  c::verticalUp(ctx, st, s, 180, raw(1));
  CHECK(st.step == 0x40 && st.abortReason == 7);

  // The hammerhead: up until the climb is under 20 m/s (the speed is not
  // asked); the pivot past sideways with the bank off a knife edge; done
  // near straight down at over 60 mph; then down to 150 mph.
  s = flying(90, 90, 25);
  st = tracked(s);
  c::hammerheadUp(ctx, st, s, 20, 180);
  CHECK(st.step == 0 && st.items[5] == 4);
  s = flying(90, 90, 19);
  c::hammerheadUp(ctx, st, s, 20, 180);
  CHECK(st.step == 1);
  s = flying(0, 0, 10);
  st = tracked(s);
  st.bank = -80;
  c::hammerheadPivot(ctx, st, s, 60, 180);
  CHECK(st.slots[1] == 10 && st.items[0] == 32 && st.items[3] == 19 &&
        st.step == 0);
  s = flying(-90, -90, 30);
  st = tracked(s);
  st.airspeed = raw(55);
  c::hammerheadPivot(ctx, st, s, 60, 180);
  CHECK(st.step == 0 && st.items[3] == -1 && std::abs(st.slots[2]) <= 1);
  st.airspeed = raw(61);
  c::hammerheadPivot(ctx, st, s, 60, 180);
  CHECK(st.step == 1);
  st = tracked(s);
  st.airspeed = raw(151);
  c::hammerheadDown(ctx, st, s, 150, 180);
  CHECK(st.step == 1 && st.items[0] == 19 && st.items[5] == 5);

  // The spin: the stall is the nose 22 degrees off the path, below 80 mph.
  s = flying(10, -10, 30);
  st = tracked(s);
  st.airspeed = raw(70);
  c::spinStall(ctx, st, s);
  CHECK(st.step == 0 && st.items[0] == 3 && st.items[5] == 4);
  s = flying(10, -20, 30);
  c::spinStall(ctx, st, s);
  CHECK(st.step == 1);
  // Started once it rolls too, unless the step began on a track within 16
  // degrees of east (the game's slip).
  st = tracked(s);
  st.waitUntil = raw(20);
  st.entryTrack = 270;
  st.rollRate = raw(0.1);
  c::spinStart(ctx, st, s, false);
  CHECK(st.step == 0 && st.items[0] == 24);
  st.rollRate = raw(-1);
  c::spinStart(ctx, st, s, false);
  CHECK(st.step == 1 && st.referenceRate == raw(-1));
  st.step = 0;
  st.entryTrack = 80;
  c::spinStart(ctx, st, s, false);
  CHECK(st.step == 0);
  // Its checkpoints, by the turn from the reference track: at 40 the first.
  // Out of the spin for over a second aborts.
  st = tracked(s);
  st.rollRate = st.referenceRate = raw(1);
  CHECK(c::spinCheckpoint(ctx, st, s, 0, false) == 0 && st.step == 0);
  st.heading = 45; // 45 degrees of turn
  CHECK(c::spinCheckpoint(ctx, st, s, 0, false) == 1 && st.step == 1);
  st = tracked(s);
  st.now = raw(1.5);
  c::spinCheckpoint(ctx, st, s, 0, false);
  CHECK(st.step == 0x40 && st.abortReason == 7);
  // Stopped: not turning, the nose within 60 degrees of straight down.
  s = flying(-80, -80, 40);
  st = tracked(s);
  c::spinStop(ctx, st, s, 180);
  CHECK(st.step == 1 && st.items[0] == 25);
  s = flying(-20, -20, 40);
  st = tracked(s);
  c::spinStop(ctx, st, s, 180);
  CHECK(st.step == 0);

  // The turn rate over the history: turning right at 0.5 rad/s, in 0.05 s
  // frames.
  c::SampleHistory h;
  for (int i = 0; i < 20; ++i) {
    c::Sample turning = flying(0, 0, 40);
    turning.time = raw(0.05);
    const double b = 0.025 * i; // the nose's bearing
    turning.aft = {raw(-std::sin(b)), raw(-std::cos(b)), 0};
    h.add(turning);
  }
  CHECK(std::abs(std::abs(h.turnRate()) - raw(0.5)) < raw(0.05));
}

// A lesson with a 45-degree line is graded.
void testGradedLine() {
  auto ls = std::make_shared<LessonScript>();
  ls->segments = {segment(2), segment(24, 0, 1.0), segment(43)};
  ls->segments[1].weight = 65536;
  ls->segments[1].score = 0;
  Fu1995Analyzer a;
  LessonSetup setup;
  setup.script = ls;
  setup.flyer = LessonSetup::Flyer::Student;
  const auto events = analyzeRecording(a, setup, rollFlight());
  CHECK(a.progress().status == Status::Ended);
  CHECK(a.grade() && a.grade()->score == 100);
  for (const auto &e : events) CHECK(!e.guessed);
}

// The snap roll (30, 31) and the turns (27-29).
void testSnapsAndTurns() {
  namespace c = fu1995;
  auto raw = [](double v) { return fufixed::Fixed16::from(v).raw(); };
  const double d = 3.14159265358979 / 180;
  const c::CheckContext ctx{15, 8};
  // Flying level towards the bearing `track` (from east to north), banked
  // `bank` degrees right, the nose `off` degrees above the path.
  auto flying = [&](double track, double bank, double off) {
    const double ct = std::cos(track * d), st = std::sin(track * d);
    const double cb = std::cos(bank * d), sb = std::sin(bank * d);
    const double co = std::cos(off * d), so = std::sin(off * d);
    c::Sample s;
    s.velocity = {raw(60 * ct), raw(60 * st), 0};
    s.aft = {raw(-ct * co), raw(-st * co), raw(-so)};
    // Level: right (st, -ct, 0), up (-ct so, -st so, co).
    const double r[3] = {st, -ct, 0}, u[3] = {-ct * so, -st * so, co};
    for (int i = 0; i < 3; ++i) {
      s.right[i] = raw(cb * r[i] - sb * u[i]);
      s.up[i] = raw(sb * r[i] + cb * u[i]);
    }
    return s;
  };
  const c::Sample east = flying(0, 0, 0);
  auto tracked = [&](const c::Sample &s) {
    c::CheckState st;
    c::begin(st, east);
    c::track(st, s);
    return st;
  };

  // A snap starts three tolerances round at over 0.5 rad/s.
  c::CheckState st = tracked(flying(0, 30, 25));
  st.rollRate = raw(0.4);
  c::snapStart(ctx, st, false);
  CHECK(st.step == 0 && st.items[0] == 22 && st.items[2] == 9);
  st.rollRate = raw(2);
  c::snapStart(ctx, st, false);
  CHECK(st.step == 1 && st.referenceRate == raw(2) &&
        st.rollStartRate == st.bank);

  // Its checkpoints: stalled no error; not stalled one, in slots 2 and 3.
  c::Sample s = flying(0, 30, 25);
  st = tracked(s);
  st.rollRate = st.referenceRate = raw(2);
  CHECK(c::snapCheckpoint(ctx, st, s, 0, 0, false) == 0);
  CHECK(st.slots[2] == 0 && st.slots[3] == 0 && st.items[0] == 21);
  st.elevator = -1; // pushing
  c::snapCheckpoint(ctx, st, s, 0, 0, false);
  CHECK(st.items[2] == 11 && st.slots[2] == 0);
  s = flying(0, 40, 10);
  st = tracked(s);
  st.rollRate = st.referenceRate = raw(2);
  CHECK(c::snapCheckpoint(ctx, st, s, 0, 0, false) == 1 && st.step == 1);
  CHECK(std::abs(st.slots[2] + 64) <= 2 && st.slots[3] == st.slots[2]);
  // One skipped; the other way round; past the last one.
  s = flying(0, 100, 25);
  st = tracked(s);
  st.rollRate = st.referenceRate = raw(2);
  CHECK(c::snapCheckpoint(ctx, st, s, 0, 0, false) == 2 && st.step == 2);
  s = flying(0, -40, 25);
  st = tracked(s);
  st.rollRate = st.referenceRate = raw(-2);
  CHECK(c::snapCheckpoint(ctx, st, s, 0, 0, false) == 1);
  s = flying(0, 5, 25);
  st = tracked(s);
  st.rollRate = st.referenceRate = raw(2);
  CHECK(c::snapCheckpoint(ctx, st, s, 7, 0, false) == 8 && st.step == 1);

  // Rolling into a turn: on once off the bank for two frames, as the game
  // has it.
  st = tracked(flying(0, 60, 0));
  st.rollSign = 1;
  c::turnBank(ctx, st, 60);
  c::turnBank(ctx, st, 60);
  CHECK(st.step == 0 && std::abs(st.slots[1]) <= 1);
  st = tracked(flying(0, 40, 0));
  st.rollSign = 1;
  c::turnBank(ctx, st, 60);
  CHECK(st.step == 0 && std::abs(st.slots[1] + 20) <= 1);
  c::turnBank(ctx, st, 60);
  CHECK(st.step == 1);

  // A turn starts 16 degrees round, still turning that way, and not against
  // the roll before it. (The turn rate and the bearing count opposite ways.)
  s = flying(-20, 60, 0); // to the right
  st = tracked(s);
  const int32_t turned = c::wrap180Fixed(
      c::trackBearing(s) - static_cast<int32_t>(st.heading * 65536));
  const int away = turned > 0 ? -1 : 1;
  st.turnRate = away * raw(0.2);
  c::turnStart(ctx, st, s, 60);
  CHECK(st.step == 1 && st.turnReference == st.turnRate);
  CHECK(std::abs(st.slots[1]) <= 1 && st.items[0] == 7);
  st = tracked(s);
  st.turnRate = away * raw(0.2);
  st.rollSign = away; // the other way
  c::turnStart(ctx, st, s, 60);
  CHECK(st.step == 0 && st.items[3] == 40);
  st = tracked(flying(-10, 60, 0));
  st.turnRate = away * raw(0.2);
  c::turnStart(ctx, st, flying(-10, 60, 0), 60);
  CHECK(st.step == 0);

  // Its checkpoints, every 45 degrees less the tolerance; none skipped.
  auto checkpoint = [&](double track, int k) {
    const c::Sample at = flying(track, 60, 0);
    st = tracked(at);
    st.turnRate = st.turnReference = away * raw(0.2);
    return c::turnCheckpoint(ctx, st, at, k, c::kAnyBank);
  };
  CHECK(checkpoint(-30, 0) == 0);
  CHECK(checkpoint(-40, 0) == 1 && st.step == 1 && st.items[0] == 15);
  CHECK(st.slots[1] == 0);
  CHECK(checkpoint(-100, 0) == 0);
  CHECK(checkpoint(-100, 1) == 2);
}

// The level game (5, 6), type 8, the rolling turn (39, 40), the tail slide
// (20) and the vertical roll (37, 38).
void testLastChecks() {
  namespace c = fu1995;
  auto raw = [](double v) { return fufixed::Fixed16::from(v).raw(); };
  const double d = 3.14159265358979 / 180;
  c::CheckContext ctx{2, 8};
  ctx.highestGround = 100;
  auto level = [&](double z) { // east, wings level
    c::Sample s;
    s.position = {0, 0, raw(z)};
    s.velocity = {raw(60), 0, 0};
    s.aft = {raw(-1), 0, 0};
    s.right = {0, raw(-1), 0};
    s.up = {0, 0, raw(1)};
    return s;
  };

  // The game picks its targets once, and counts 9 s with all three held.
  c::CheckState st;
  c::Sample s = level(500);
  for (int k = 0; k < 50; ++k) c::levelGame(ctx, st, s); // re-picks included
  const int heading = st.gameHeading, speed = st.gameSpeed,
            altitude = st.gameAltitude;
  CHECK(heading >= 1 && heading <= 359 && speed >= 100 && speed < 150);
  CHECK(altitude > 328 + 1000 && altitude <= 328 + 2000);
  c::levelGame(ctx, st, s);
  CHECK(st.gameHeading == heading && st.gameSpeed == speed &&
        st.gameAltitude == altitude && st.items[2] == 38);
  st.offTrack = c::wrap180(heading + 10);
  st.airspeed = raw(speed + 19);
  s = level((altitude + 50) / 3.28);
  st.started = 0;
  st.now = raw(8);
  c::levelGame(ctx, st, s);
  CHECK(st.step == 0 && st.items[0] == 38 && std::abs(st.slots[2] - 50) <= 1);
  st.now = raw(9);
  c::levelGame(ctx, st, s);
  CHECK(st.step == 1);
  st.airspeed = raw(speed + 20); // too fast: the count starts over
  st.now = raw(12);
  c::levelGame(ctx, st, s);
  CHECK(st.step == 1 && st.started == raw(12) && st.items[0] == 3);

  // The analyzer tells the targets, the altitude as the altimeter shows it.
  {
    auto game = std::make_shared<LessonScript>();
    game->segments = {segment(2), segment(5), segment(6)};
    Fu1995Analyzer a;
    LessonSetup setup;
    setup.script = game;
    setup.highestGround = 100;
    setup.altimeterOffset = -653;
    a.reset(setup);
    fuengine::AircraftState state;
    state.axes = glm::mat3(1.f); // north, level
    state.velocity = {0, 60, 0};
    state.position = {0, 0, 500};
    const auto fly = [&](double t) {
      state.time = t;
      a.update(state, {});
      return a.progress().targets;
    };
    fly(0);
    for (int k = 1; k < 50; ++k) fly(k * 0.05); // re-picks included
    auto t = fly(2.5);
    CHECK(t && t->airspeed >= 100 && t->airspeed < 150);
    CHECK(t && t->altitude > 981 + 1000 && t->altitude <= 981 + 2000);
    CHECK(t && std::abs(t->tooHigh - (1640 + 653 - t->altitude)) <= 1);
    CHECK(t && !t->airspeedHeld && !t->secondsLeft);
    CHECK(!a.progress().guidance);
    // Flying north, the heading is what is left to turn.
    CHECK(t && t->heading >= 0 && t->heading < 360);
    CHECK(t && (t->heading - t->turnRight) % 360 == 0);
    if (t) {
      const double turn = t->turnRight * d; // to the right of north
      state.velocity = {float(60 * std::sin(turn)), float(60 * std::cos(turn)),
                        0};
      state.airspeed = float((t->airspeed + 0.5) / 2.232);
      state.position.z = (t->altitude - 653) / 3.28;
    }
    t = fly(2.55);
    CHECK(t && t->headingHeld && t->airspeedHeld && t->altitudeHeld);
    CHECK(t && std::abs(t->turnRight) <= 1 && t->tooFast == 0);
    CHECK(t && t->secondsLeft == 9);
    CHECK(a.progress().hints.empty());
    t = fly(5.6);
    CHECK(t && t->secondsLeft == 6);
    t = fly(11.6); // held long enough
    CHECK(!t && a.progress().status == Status::Ended);
  }

  // It ends with 100, whatever it took.
  auto ls = std::make_shared<LessonScript>();
  ls->segments = {segment(2), segment(6)};
  Fu1995Analyzer a;
  LessonSetup setup;
  setup.script = ls;
  setup.flyer = LessonSetup::Flyer::Student;
  analyzeRecording(a, setup, rollFlight());
  CHECK(a.progress().status == Status::Ended);
  CHECK(a.grade() && a.grade()->score == 100);

  // Level under 130 mph: 12 over is one off, and isn't held.
  auto slow = [&](double mph) {
    st = {};
    c::track(st, s);
    st.airspeed = raw(mph);
    st.wasLevel = true;
    st.now = raw(2);
    c::flyLevelAt(ctx, st, -130, raw(1));
  };
  slow(120);
  CHECK(st.level && st.step == 1 && st.items[4] == -1);
  slow(140);
  CHECK(!st.level && st.step == 0 && st.items[4] == 6);
  slow(180);
  CHECK(st.items[4] == 4);

  // A rolling turn wants four times the turn in bank: 20 round, 80.
  s = level(500);
  s.velocity = {raw(60 * std::cos(20 * d)), raw(60 * std::sin(20 * d)), 0};
  c::begin(st = {}, level(500));
  c::track(st, s);
  const int turned = (c::trackBearing(s) >> 16) - st.heading;
  c::rollingTurnStart(ctx, st, s);
  CHECK(st.slots[1] == c::wrap180(-4 * turned));
  st.turnReference = st.turnRate = turned > 0 ? raw(-0.2) : raw(0.2);
  CHECK(c::rollingTurnCheckpoint(ctx, st, s, 0) == 0);
  CHECK(std::abs(st.slots[1] - c::wrap180(-4 * turned)) <= 4);

  // Straight up or down, the top at the compass angle `top`.
  auto vertical = [&](double top, double vz) {
    c::Sample v;
    const int up = vz > 0 ? 1 : -1;
    v.velocity = {0, 0, raw(vz)};
    v.aft = {0, 0, raw(-up)};
    v.up = {raw(std::cos(top * d)), raw(std::sin(top * d)), 0};
    v.right = {raw(up * -std::sin(top * d)), raw(up * std::cos(top * d)), 0};
    return v;
  };
  // The tail slide goes on when it falls nose down.
  s = vertical(0, -30);
  c::track(st = {}, s);
  c::tailSlide(ctx, st, s, 50, 180);
  CHECK(st.step == 0 && st.items[0] == 35);
  s = vertical(0, -51);
  c::tailSlide(ctx, st, s, 50, 180);
  CHECK(st.step == 1);

  // A roll on the vertical starts 24 degrees round, by the top.
  s = vertical(30, 40);
  c::track(st = {}, s);
  st.rollRate = raw(1);
  c::verticalRollStart(ctx, st, s);
  CHECK(st.step == 0 && st.rollStartBank != 0);
  s = vertical(60, 40);
  c::verticalRollStart(ctx, st, s);
  CHECK(st.step == 1 && st.items[0] == 9);
}

// The follower gives the analyzer states at its own interval, whatever the
// engine's step: the loop comes out as analyzeRecording() has it.
void testFollower() {
  LessonSetup setup;
  setup.lesson = 6;
  setup.script = loopLesson();
  const auto flight = loopFlight();
  for (const double step : {0.03, 1. / 120, 0.05, 0.2}) {
    LessonFollower f;
    CHECK(!f.active() && !f.following());
    f.start(std::make_unique<Fu1995Analyzer>(), setup);
    CHECK(f.active() && f.following() && f.events().empty());
    // States between the recording's samples, `step` apart.
    size_t i = 0;
    for (double t = 0; t <= flight.back().time && f.following(); t += step) {
      while (i + 2 < flight.size() && flight[i + 1].time < t) ++i;
      const auto a = fuengine::stateFromSample(flight[i]),
                 b = fuengine::stateFromSample(flight[i + 1]);
      const auto s = between(a, b, (t - a.time) / (b.time - a.time));
      f.add(s, {});
      f.add(s, {}); // the same time again: ignored
    }
    CHECK(f.progress().status == Status::Ended);
    CHECK(f.grade() && f.grade()->score > 0);
    CHECK(!f.events().empty() && f.events().back().kind == Kind::Debrief);
    for (const auto &e : f.events()) CHECK(e.kind != Kind::Panel);
    f.restart(350);
    CHECK(f.setup().highestGround == 350);
    CHECK(f.following() && f.events().empty() && !f.grade());
    f.stop();
    CHECK(!f.active());
  }
}

// The hints say the right way: from attitudes off what a step wants, a small
// turn of the aircraft as a hint says makes that hint's error smaller.
void testHints() {
  struct Case {
    LessonSegment step;
    float pitch, bank; // what it wants, degrees
  };
  const Case cases[] = {
      {segment(7, 0, 100), 0, 0},     // level
      {segment(41, 500), -30, 0},     // the dive
      {segment(15, 0, 100), 0, 180},  // inverted
      {segment(14, 0, 100), 0, 90},   // knife edges
      {segment(14, 0, 100), 0, -90},  //
      {segment(24, 45, 100), 45, 0},  // a 45 degree line
      {segment(16, 180, 100), 90, 0}, // straight up, the top facing back
      {segment(17, 180, 100), -90, 0},
  };
  const glm::vec3 right(1, 0, 0), forward(0, 1, 0), up(0, 0, 1);
  auto turned = [](const glm::mat3 &axes, float degrees, glm::vec3 about) {
    return axes *
           glm::mat3(glm::rotate(glm::mat4(1.f), glm::radians(degrees), about));
  };
  // The hints of an attitude, flying where the nose points.
  auto hintsAt = [&](const Case &c, const glm::mat3 &axes) {
    auto ls = std::make_shared<LessonScript>();
    ls->segments = {segment(2), segment(46), c.step};
    LessonSetup setup;
    setup.lesson = 6;
    setup.script = ls;
    Fu1995Analyzer a;
    a.reset(setup);
    fuengine::AircraftState s;
    s.position = {0, 0, 1000};
    // Level and north first, for the reference track.
    s.velocity = forward * 60.f;
    a.update(s, {});
    s.time = 0.05;
    s.axes = axes;
    s.velocity = axes[1] * 60.f;
    s.airspeed = 60;
    a.update(s, {});
    // The arrow's errors are the ones behind the words.
    const auto &g = a.progress().guidance;
    CHECK(g.has_value());
    if (g)
      CHECK(a.progress().worstError >=
            std::max({std::abs(g->noseHigh), std::abs(g->rolledRight),
                      std::abs(g->noseRight)}));
    for (const LessonHint &h : a.progress().hints) {
      if (!g) break;
      if (h.text == "push forward") CHECK(g->noseHigh > 3);
      if (h.text == "pull back") CHECK(g->noseHigh < -3);
      if (h.text == "roll left") CHECK(g->rolledRight > 3);
      if (h.text == "roll right") CHECK(g->rolledRight < -3);
      if (h.text == "left rudder") CHECK(g->noseRight > 3);
      if (h.text == "right rudder") CHECK(g->noseRight < -3);
    }
    return a.progress().hints;
  };
  int seen = 0;
  for (const Case &c : cases) {
    glm::mat3 want = turned(glm::mat3(1.f), c.pitch, right);
    want = turned(want, c.bank, forward);
    CHECK(hintsAt(c, want).empty());
    for (const float off : {-14.f, 14.f})
      for (const glm::vec3 &about : {right, forward, up}) {
        const glm::mat3 axes = turned(want, off, about);
        for (const LessonHint &h : hintsAt(c, axes)) {
          glm::vec3 axis;
          float way = 0;
          if (h.text == "push forward") axis = right, way = -1;
          if (h.text == "pull back") axis = right, way = 1;
          if (h.text == "roll right") axis = forward, way = 1;
          if (h.text == "roll left") axis = forward, way = -1;
          if (h.text == "left rudder") axis = up, way = 1;
          if (h.text == "right rudder") axis = up, way = -1;
          CHECK(way != 0);
          float after = 0;
          for (const LessonHint &n : hintsAt(c, turned(axes, 5 * way, axis)))
            if (n.text == h.text) after = n.error;
          CHECK(after < h.error);
          ++seen;
        }
      }
  }
  CHECK(seen > 30);

  // No hints once it is over.
  Fu1995Analyzer a;
  LessonSetup setup;
  setup.lesson = 6;
  setup.script = loopLesson();
  analyzeRecording(a, setup, loopFlight());
  CHECK(a.progress().status == Status::Ended && a.progress().hints.empty());
  CHECK(!a.progress().guidance && a.progress().worstError == 0);
}

void testVoice() {
  fu::Mixer mixer(1000);
  std::vector<uint16_t> played;
  const InstructorVoice::Clips clips = [&](uint16_t id) {
    if (id == 9) throw std::runtime_error("no such clip");
    played.push_back(id);
    auto s = std::make_shared<fu::Sound>();
    s->rate = 1000;
    s->samples.assign(100, 1000);
    return s;
  };
  std::vector<float> out(2 * 60);
  InstructorVoice voice;
  const auto frame = [&](bool paused = false) { // 60 ms
    voice.update(mixer, clips, paused);
    mixer.mix(out.data(), 60);
  };
  using Played = std::vector<uint16_t>;
  CHECK(!voice.busy());
  voice.say(1);
  voice.say(2);
  CHECK(voice.busy());
  frame();
  CHECK(played == Played{1} && mixer.voiceCount() == 1);
  CHECK(voice.clip() == 1);
  // Paused, it stays in mid-word, silent after the ramp.
  for (int i = 0; i < 5; ++i) frame(true);
  CHECK(out.back() == 0 && voice.busy() && played == Played{1});
  for (int i = 0; i < 6; ++i) frame();
  CHECK((played == Played{1, 2}) && !voice.busy());

  // A clip that isn't there is skipped, and too many waiting drop the
  // oldest.
  played.clear();
  voice.say(9);
  voice.say(3);
  frame();
  CHECK(played == Played{3});
  for (uint16_t id : {4, 5, 6}) voice.say(id);
  for (int i = 0; i < 12; ++i) frame();
  CHECK((played == Played{3, 5, 6}) && !voice.busy() && voice.clip() == 0);

  voice.say(7);
  frame();
  voice.say(8);
  voice.clear(mixer);
  frame();
  CHECK(!voice.busy() && mixer.voiceCount() == 0 && played.back() == 7);

  // As loud as speech is set to be, whatever the effects are; also after a
  // pause.
  mixer.setGroupGain(fu::SoundGroup::Effects, 0.f);
  voice.say(1);
  frame();
  CHECK(out[2] > 0);
  mixer.setGroupGain(fu::SoundGroup::Speech, 0.f);
  frame();
  CHECK(out[2] == 0 && voice.busy());
}

// While the instructor speaks there are no remarks.
void testVoiceBusy() {
  for (const bool busy : {false, true}) {
    auto ls = std::make_shared<LessonScript>();
    ls->segments = {segment(4)};
    ls->minAltitude = 500;
    LessonSetup setup;
    setup.script = ls;
    LessonFollower f;
    f.start(std::make_unique<Fu1995Analyzer>(), setup);
    f.setVoiceBusy(busy);
    fuengine::AircraftState s; // level, too low, for 5 s
    s.position.z = 50;
    s.velocity = {0, 60, 0};
    for (; s.time < 5; s.time += 0.05) f.add(s, {});
    int remarks = 0;
    for (const auto &e : f.events()) remarks += e.kind == Kind::Remark;
    CHECK(remarks == (busy ? 0 : 1));
  }
}

void testPanelLines() {
  // As the loop lesson's dump shows them (docs/FORMATS.md).
  CHECK(panelLine(kPhase, 12) == (fu::TextLine{0x226, 0x0e}));
  CHECK(panelLine(kStick, 9) == (fu::TextLine{0x226, 0x36}));
  CHECK(!panelLine(kPhase, 38) && !panelLine(kPhase, -1) && !panelLine(1, 4));
}

// Between two tries: 2 s, a tip, a second of silence, again.
void testBreak() {
  using Next = LessonBreak::Next;
  using Phase = LessonBreak::Phase;
  LessonBreak b;
  CHECK(!b.on() && b.update(0, 900, 300, false) == Next::Wait);
  b.fail(10);
  CHECK(b.phase() == Phase::Failed);
  CHECK(b.update(11.9, 900, 300, false) == Next::Wait);
  CHECK(b.update(12, 900, 300, false) == Next::Tip && b.phase() == Phase::Tip);
  CHECK(b.update(12.1, 900, 300, true) == Next::Wait);
  CHECK(b.update(15, 900, 300, true) == Next::Wait); // as long as it takes
  CHECK(b.update(15.5, 900, 300, false) == Next::Wait);
  CHECK(b.update(16.4, 900, 300, false) == Next::Wait);
  CHECK(b.update(16.5, 900, 300, false) == Next::Again && !b.on());

  // The introduction, 2 s, a tip or the demo's line, 1 s; after the demo only
  // the last.
  b.welcome();
  CHECK(b.phase() == Phase::Welcome);
  CHECK(b.update(17, 900, 300, true) == Next::Wait);
  CHECK(b.update(20, 900, 300, false) == Next::Wait);
  CHECK(b.update(21.9, 900, 300, false) == Next::Wait);
  CHECK(b.update(22, 900, 300, false) == Next::Tip && b.phase() == Phase::Tip);
  CHECK(b.update(22.1, 900, 300, false) == Next::Wait);
  CHECK(b.update(23.2, 900, 300, false) == Next::Again && !b.on());
  b.tell();
  CHECK(b.update(24, 900, 300, true) == Next::Wait);
  CHECK(b.update(25, 900, 300, false) == Next::Wait);
  CHECK(b.update(26, 900, 300, false) == Next::Again && !b.on());

  // Too low: whole metres over the highest ground, 100 and then 110.
  CHECK(LessonBreak::tooLow(399.9, 300.7f));
  CHECK(!LessonBreak::tooLow(400.1, 300.7f));
  b.sink();
  CHECK(b.update(20, 409.9, 300, false) == Next::Wait && b.on());
  CHECK(b.update(21, 410, 300, false) == Next::Again && !b.on());
  CHECK(aboutToCrash(49, -6) && !aboutToCrash(51, -6) && !aboutToCrash(49, -4));
  // Sinking too low after a failed maneuver, too.
  b.fail(30);
  CHECK(b.update(33, 350, 300, false) == Next::Wait);
  CHECK(b.phase() == Phase::Low);
}

void testGreetings() {
  const auto christmas = greeting(12, 25), newYear = greeting(1, 1);
  CHECK(christmas && christmas->spoken.clip == 0x2398);
  CHECK(christmas && christmas->spoken.text == (fu::TextLine{0x25d, 0x14}));
  CHECK(newYear && newYear->spoken.clip == 0x2399);
  CHECK(!greeting(12, 24) && !greeting(25, 12) && !greeting(1, 2));
}

} // namespace
} // namespace fuinstructor

int main() {
  using namespace fuinstructor;
  testRegistry();
  testDemo();
  testProgress();
  testStudent();
  testRolls();
  testUnsupported();
  testChecks();
  testLines();
  testGradedLine();
  testSnapsAndTurns();
  testLastChecks();
  testFollower();
  testHints();
  testPanelLines();
  testVoice();
  testVoiceBusy();
  testBreak();
  testGreetings();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all instructor tests passed\n");
  return 0;
}
