// Unit tests for the lesson analyzers (fuinstructor). Everything here runs on
// made-up lessons and flights: no game files are needed (or used). The game's
// demos, followed against its own step times, are in test_formats.cpp.

#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <vector>

#include <glm/trigonometric.hpp>

#include "fufixed/Fixed16.h"
#include "fuinstructor/AnalyzerRegistry.h"
#include "fuinstructor/Fu1995Analyzer.h"
#include "fuinstructor/Fu1995Checks.h"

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

using fuview::LessonScript;
using fuview::LessonSegment;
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
// checkpoints, the debrief.
std::shared_ptr<LessonScript> loopLesson() {
  auto ls = std::make_shared<LessonScript>();
  ls->minAltitude = 500;
  ls->segments = {segment(4), segment(47, 1 | 0x10000), segment(47, 2),
                  segment(2), segment(7, 0, 1.0),       segment(41, 100),
                  segment(9)};
  for (int k = 0; k < 8; ++k) ls->segments.push_back(segment(10, k));
  ls->segments.push_back(segment(42));
  return ls;
}

// Level at 60 m/s and 1000 m for 3 s, then an inside loop at 60 degrees a
// second (no speed change), then level again; sampled 4 times a second, as
// the game records.
std::vector<fuview::RecordingSample> loopFlight(float startZ = 1000) {
  std::vector<fuview::RecordingSample> out;
  const float rate = glm::radians(60.f), speed = 60;
  glm::vec3 pos(0, 0, startZ);
  for (float t = 0; t <= 12.f; t += 0.25f) {
    const float a = t < 3 ? 0.f : std::min((t - 3) * rate, 6.2831853f);
    glm::vec3 fwd(0, std::cos(a), std::sin(a)),
        up(0, -std::sin(a), std::cos(a));
    pos += fwd * speed * 0.25f;
    fuview::RecordingSample s;
    s.time = t;
    s.position = pos;
    s.axes = glm::mat3(glm::vec3(1, 0, 0), fwd, up);
    s.velocity = fwd * speed;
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
  CHECK(a && a->info().step == Fu1995Analyzer::kStep && !a->info().grades);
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
  // loop starts at 3 s, and checkpoint k comes at 45 k + 29 degrees round.
  CHECK(std::abs(stepTime(events, 5) - 1.05) < 0.06);
  CHECK(stepTime(events, 6) == stepTime(events, 5));
  CHECK(std::abs(stepTime(events, 7) - (3 + 16 / 60.0)) < 0.06);
  for (int k = 0; k < 8; ++k) {
    const double want = 3 + (45 * k + 29) / 60.0;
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
  a.update(s, {});
  CHECK(a.progress().status == Status::Running);
  // At the level step: 1 of the 12 from begin (3) to the debrief (15).
  CHECK(a.progress().step == 4 && a.progress().maneuver == 1.f / 12);
  s.time = 1.1;
  a.update(s, {});
  // The level hold is done; waiting for the speed.
  CHECK(a.progress().step == 5);
  CHECK(a.progress().maneuver == 2.f / 12);
  CHECK(a.events().size() == 1 && a.events()[0].step == 5);
  s.time = 1.15;
  s.velocity = {0, 60, 0};
  a.update(s, {});
  CHECK(a.progress().step == 6);
}

void testStudent() {
  Fu1995Analyzer a;
  LessonSetup setup;
  setup.script = loopLesson();
  setup.flyer = LessonSetup::Flyer::Student;
  setup.run = 1;
  setup.highestGround = 200;
  // Too low, even at the loop's top (115 m up): 200 + 500 + 100 m is the
  // lesson's altitude (guessed).
  auto events = analyzeRecording(a, setup, loopFlight(600));
  CHECK(a.progress().status == Status::Running && a.progress().step == 0);
  CHECK(a.progress().maneuver == -1.f);
  // High enough: the climb is done (by a guessed rule), the demo's line is
  // not said, the other is, in the student's run.
  events = analyzeRecording(a, setup, loopFlight(900));
  CHECK(a.progress().status == Status::Ended);
  CHECK(!a.grade()); // its penalties aren't decoded yet
  std::vector<int> lines;
  for (const auto &e : events) {
    if (e.kind == Kind::Say) {
      CHECK(e.run == 1);
      lines.push_back(e.line);
    }
    if (e.kind == Kind::Step && e.step == 1) CHECK(e.guessed);
  }
  CHECK((lines == std::vector<int>{2}));
}

void testUnsupported() {
  // A snap's checks aren't followed yet: it stops there, and says so.
  auto ls = std::make_shared<LessonScript>();
  ls->segments = {segment(2), segment(30), segment(42)};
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
}

} // namespace
} // namespace fuinstructor

int main() {
  using namespace fuinstructor;
  testRegistry();
  testDemo();
  testProgress();
  testStudent();
  testUnsupported();
  testChecks();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all instructor tests passed\n");
  return 0;
}
