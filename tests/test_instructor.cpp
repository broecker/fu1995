// Unit tests for the lesson analyzers (fuinstructor). Everything here runs on
// made-up lessons and flights: no game files are needed (or used). The game's
// demos, followed against its own step times, are in test_formats.cpp.

#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <vector>

#include <glm/trigonometric.hpp>

#include "fuinstructor/AnalyzerRegistry.h"
#include "fuinstructor/Fu1995Analyzer.h"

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

} // namespace
} // namespace fuinstructor

int main() {
  using namespace fuinstructor;
  testRegistry();
  testDemo();
  testProgress();
  testStudent();
  testUnsupported();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all instructor tests passed\n");
  return 0;
}
