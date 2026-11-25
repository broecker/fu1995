// Unit tests for the flight engines (src/engine). Everything here runs on
// made-up data: no game files are needed (or used).

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include "fuengine/BallisticEngine.h"
#include "fuengine/EngineRegistry.h"
#include "fuengine/Fixed.h"
#include "fuengine/Fu1995Engine.h"
#include "fuengine/Head.h"
#include "fuengine/Input.h"
#include "fuengine/ReplayEngine.h"
#include "fuengine/SimpleEngine.h"
#include "fuengine/Simulation.h"
#include "fuengine/SimulationThread.h"
#include "fuengine/Validation.h"

namespace fuengine {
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
#define CHECK_NEAR(a, b, eps)                                                  \
  do {                                                                         \
    const double a_ = (a), b_ = (b);                                           \
    if (!(std::abs(a_ - b_) <= (eps))) {                                       \
      std::fprintf(stderr, "%s:%d: CHECK_NEAR failed: %s = %g, %s = %g\n",     \
                   __FILE__, __LINE__, #a, a_, #b, b_);                        \
      ++failures;                                                              \
    }                                                                          \
  } while (0)
#define CHECK_THROWS(expr, type)                                               \
  do {                                                                         \
    bool threw_ = false;                                                       \
    try {                                                                      \
      expr;                                                                    \
    } catch (const type &) {                                                   \
      threw_ = true;                                                           \
    }                                                                          \
    if (!threw_) {                                                             \
      std::fprintf(stderr, "%s:%d: expected %s from %s\n", __FILE__, __LINE__, \
                   #type, #expr);                                              \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

// Level at 1000 m, heading north at `speed`.
AircraftState levelFlight(float speed = 70.f) {
  AircraftState s;
  s.position = {0.0, 0.0, 1000.0};
  s.velocity = {0.f, speed, 0.f};
  s.rpm = 2000.f;
  return s;
}

float bankRight(const AircraftState &s) { // degrees
  return glm::degrees(std::atan2(-s.axes[0].z, s.axes[2].z));
}
float noseUp(const AircraftState &s) { // degrees
  return glm::degrees(std::asin(std::clamp(s.axes[1].z, -1.f, 1.f)));
}
bool sound(const AircraftState &s) { // finite, and the axes a rotation
  const glm::mat3 &a = s.axes;
  return std::isfinite(s.position.x + s.position.y + s.position.z) &&
         std::isfinite(glm::dot(s.velocity, s.velocity)) &&
         std::isfinite(glm::dot(s.angularVelocity, s.angularVelocity)) &&
         std::abs(glm::length(a[0]) - 1) < 1e-3f &&
         std::abs(glm::length(a[1]) - 1) < 1e-3f &&
         std::abs(glm::dot(a[0], a[1])) < 1e-3f &&
         glm::length(glm::cross(a[0], a[1]) - a[2]) < 1e-3f;
}

void testControls() {
  Controls c;
  c.roll = 3;
  c.pitch = -3;
  c.throttle = -1;
  c.viewYaw = std::nanf("");
  c = clamped(c);
  CHECK(c.roll == 1 && c.pitch == -1 && c.throttle == 0 && c.viewYaw == 0);
  c.axis(ControlAxis::Rudder) = 0.5f;
  CHECK(c.rudder == 0.5f);
  const Controls &k = c;
  CHECK(k.axis(ControlAxis::Rudder) == 0.5f);
  CHECK(std::string(controlAxisName(ControlAxis::ViewPitch)) == "view pitch");
  CHECK(std::string(controlAxisName(ControlAxis::Trim)) == "trim");
  CHECK(controlAxisIsLever(ControlAxis::Trim) &&
        controlAxisIsLever(ControlAxis::Throttle) &&
        !controlAxisIsLever(ControlAxis::Pitch));
}

void testKeyboard() {
  ControlMapper m = ControlMapper::defaultKeyboard();
  CHECK(m.update(0.1f).roll == 0);

  // A held key travels at feel.deflect and stops at full deflection.
  m.setKey(keys::kRight, true);
  CHECK_NEAR(m.update(0.1f).roll, 0.3, 1e-5);
  m.setKey(keys::kRight, true); // auto-repeat changes nothing
  CHECK_NEAR(m.update(0.1f).roll, 0.6, 1e-5);
  CHECK(m.update(1.f).roll == 1);
  // Let go: it springs back, faster.
  m.setKey(keys::kRight, false);
  CHECK_NEAR(m.update(0.1f).roll, 0.5, 1e-5);
  CHECK(m.update(0.2f).roll == 0);

  // Opposite keys cancel; up pushes the stick forward.
  m.setKey(keys::kLeft, true);
  m.update(1.f);
  CHECK(m.controls().roll == -1);
  m.setKey(keys::kRight, true);
  CHECK(m.update(1.f).roll == 0);
  m.setKey(keys::kUp, true);
  CHECK(m.update(1.f).pitch == -1);
  m.setKey(keys::kX, true);
  CHECK(m.update(1.f).rudder == 1);

  // Focus lost: everything springs back.
  m.releaseAll();
  const Controls &c = m.update(1.f);
  CHECK(c.roll == 0 && c.pitch == 0 && c.rudder == 0);

  // The throttle stays where the keys leave it, and stops at its ends.
  m.setKey(keys::kEquals, true);
  CHECK_NEAR(m.update(1.f).throttle, 0.5, 1e-5);
  m.setKey(keys::kEquals, false);
  CHECK_NEAR(m.update(5.f).throttle, 0.5, 1e-5);
  m.setKey(keys::kEquals, true);
  CHECK(m.update(5.f).throttle == 1);
  m.setKey(keys::kEquals, false);
  m.setKey(keys::kMinus, true);
  CHECK(m.update(5.f).throttle == 0);
  m.setKey(keys::kMinus, false);
  // Digits jump: 3 is 30 %, 0 is 100 %.
  m.setKey(keys::k1 + 2, true);
  CHECK_NEAR(m.update(0.f).throttle, 0.3, 1e-5);
  m.setKey(keys::k0, true);
  CHECK(m.update(0.f).throttle == 1);
  m.set(ControlAxis::Throttle, 0.25f);
  CHECK(m.update(0.f).throttle == 0.25f);

  // The trim is a lever too, on PageUp / PageDown: it moves while held,
  // stays when let go, stops at its ends, and leaves the stick alone.
  // PageUp trims nose down, as pushing the stick forward does.
  m.setKey(keys::kPageUp, true);
  CHECK_NEAR(m.update(1.f).trim, -m.feel.trim, 1e-5);
  m.setKey(keys::kPageUp, false);
  CHECK_NEAR(m.update(5.f).trim, -m.feel.trim, 1e-5);
  CHECK(m.controls().pitch == 0 && m.controls().throttle == 0.25f);
  m.setKey(keys::kPageDown, true);
  CHECK(m.update(20.f).trim == 1);
  m.setKey(keys::kPageDown, false);
  m.set(ControlAxis::Trim, 0.f);
  CHECK(m.update(0.f).trim == 0);

  // The view springs like the stick.
  m.setKey(keys::kJ, true);
  CHECK(m.update(1.f).viewYaw == -1);
  m.setKey(keys::kI, true);
  CHECK(m.update(1.f).viewPitch == 1);

  // Bad frame times are harmless.
  m.update(-1.f);
  m.update(std::nanf(""));
  CHECK(m.controls().viewYaw == -1);
}

void testAnalog() {
  using enum ControlAxis;
  ControlMapper m = ControlMapper::defaultKeyboard();
  m.bind(
      AxisBinding{.device = 0, .axis = 0, .control = Roll, .deadzone = 0.1f});
  m.bind(AxisBinding{.device = 0, .axis = 1, .control = Pitch, .scale = -1.f});
  m.bind(AxisBinding{.device = 0, .axis = 2, .control = Rudder, .expo = 1.f});
  // A slider that reads -1 pushed forward.
  m.bind(AxisBinding{.device = 0,
                     .axis = 3,
                     .control = Throttle,
                     .scale = -0.5f,
                     .offset = 0.5f});
  CHECK(m.axisBindings().size() == 4);

  // Dead zone: nothing inside it, and the full travel outside it.
  m.setAxis(0, 0, 0.05f);
  CHECK(m.update(0.f).roll == 0);
  m.setAxis(0, 0, 0.55f);
  CHECK_NEAR(m.update(0.f).roll, 0.5, 1e-5);
  m.setAxis(0, 0, -5.f); // clamped
  CHECK(m.update(0.f).roll == -1);
  // Inverted; cubic.
  m.setAxis(0, 1, 0.4f);
  CHECK_NEAR(m.update(0.f).pitch, -0.4, 1e-5);
  m.setAxis(0, 2, 0.5f);
  CHECK_NEAR(m.update(0.f).rudder, 0.125, 1e-5);
  // Another device's axis 0 is not bound.
  m.setAxis(1, 0, 1.f);
  CHECK(m.update(0.f).roll == -1);

  // Keys and stick add up, within the range.
  m.setAxis(0, 0, 0.55f);
  m.setKey(keys::kRight, true);
  CHECK(m.update(1.f).roll == 1);
  m.setKey(keys::kRight, false);
  m.setKey(keys::kLeft, true);
  CHECK_NEAR(m.update(1.f).roll, -0.5, 1e-5);
  m.setKey(keys::kLeft, false);

  // The lever sets the throttle; keys adjust from there until it moves.
  CHECK(m.update(0.f).throttle == 0);
  m.setAxis(0, 3, -1.f);
  CHECK(m.update(0.f).throttle == 1);
  m.setAxis(0, 3, 0.f);
  CHECK_NEAR(m.update(0.f).throttle, 0.5, 1e-5);
  m.setKey(keys::kMinus, true);
  CHECK_NEAR(m.update(0.5f).throttle, 0.25, 1e-5);
  m.setKey(keys::kMinus, false);
  m.setAxis(0, 3, 1.f);
  CHECK(m.update(0.f).throttle == 0);

  // A gamepad button through setKey().
  const int button = keys::buttonCode(1, 3);
  CHECK(button != keys::buttonCode(0, 3) && button > keys::kUp);
  m.bind(KeyBinding{button, ViewPitch, KeyAction::Deflect, -1.f});
  m.setKey(button, true);
  CHECK(m.update(1.f).viewPitch == -1);

  m.clearBindings();
  CHECK(m.keyBindings().empty() && m.axisBindings().empty());
}

void testState() {
  // The game counts rolling and yawing left as positive.
  Controls c;
  c.pitch = 1;
  c.roll = 1;
  c.rudder = 1;
  AircraftState s;
  applyControlSurfaces(c, 0, s);
  CHECK(s.elevator > 0 && s.aileron < 0 && s.rudder < 0);
  CHECK_NEAR(s.elevator, controlScaling(0).elevator, 1e-6);

  // And back, for a powered aircraft and for the glider's lever.
  fuview::RecordingSample sample = sampleFromState(s);
  sample.rpm = 1650.f; // half way between idle and full
  Controls back = controlsFromSample(sample, 0);
  CHECK_NEAR(back.pitch, 1, 1e-5);
  CHECK_NEAR(back.roll, 1, 1e-5);
  CHECK_NEAR(back.rudder, 1, 1e-5);
  CHECK_NEAR(back.throttle, 0.5, 1e-5);
  sample.rpm = 127.f; // airbrakes closed
  CHECK(controlsFromSample(sample, kGlider).throttle == 1);

  // A recording's rows are a little short of unit length; the state's are
  // not.
  sample.axes = glm::mat3(0.984f);
  sample.velocity = {0.f, 50.f, 0.f};
  sample.position = {10.f, -20.f, 300.f};
  sample.time = 12.5f;
  const AircraftState st = stateFromSample(sample);
  CHECK(sound(st));
  CHECK_NEAR(st.airspeed, 50, 1e-4);
  CHECK(st.time == 12.5 && st.position.z == 300.0);
  const fuview::RecordingSample round = sampleFromState(st);
  CHECK(round.position == sample.position && round.velocity == sample.velocity);

  CHECK(orthonormalized(glm::mat3(0.f)) == glm::mat3(1.f));

  // A turn of 0.1 rad to the left about the up axis, in half a second.
  const glm::mat3 from(1.f);
  const glm::mat3 to = glm::mat3_cast(glm::angleAxis(0.1f, glm::vec3(0, 0, 1)));
  const glm::vec3 w = angularVelocityBetween(from, to, 0.5f);
  CHECK_NEAR(w.z, 0.2, 1e-4);
  CHECK_NEAR(w.x, 0, 1e-5);
  CHECK(angularVelocityBetween(from, to, 0.f) == glm::vec3(0.f));
  // The nose (forward) swung towards -right: to the left.
  CHECK(to[1].x < 0);

  // Worlds: flat by default; a height function when given.
  World flat;
  CHECK(flat.ground(123, -456) == 0);
  CHECK(worldFromArea(nullptr)->ground(1, 2) == 0);
  flat.groundHeight = [](double x, double) { return static_cast<float>(x); };
  CHECK(flat.ground(7, 0) == 7);
}

void testRegistry() {
  EngineRegistry engines;
  CHECK(engines.engines().empty());
  CHECK_THROWS(engines.create("simple"), std::out_of_range);
  registerBuiltinEngines(engines);
  CHECK(engines.engines().size() == 3);
  CHECK(engines.contains("simple") && engines.contains("ballistic") &&
        engines.contains("fu1995"));
  CHECK(!engines.contains("replay"));
  CHECK(engines.create("simple")->info().id == SimpleEngine::kId);
  CHECK(engines.engines()[0].step == SimpleEngine::kStep);

  // The message names what there is.
  try {
    engines.create("warp");
    CHECK(false);
  } catch (const std::out_of_range &ex) {
    const std::string what = ex.what();
    CHECK(what.find("warp") != std::string::npos);
    CHECK(what.find("simple, ballistic, fu1995") != std::string::npos);
  }

  // The same id again replaces the engine and keeps its place.
  engines.add([] { return std::make_unique<SimpleEngine>(); });
  CHECK(engines.engines().size() == 3 && engines.engines()[0].id == "simple");
  CHECK_THROWS(engines.add(nullptr), std::invalid_argument);
  CHECK_THROWS(engines.add([] { return std::unique_ptr<FlightEngine>(); }),
               std::invalid_argument);
  CHECK_THROWS(registerReplayEngine(engines, nullptr), std::invalid_argument);
}

void testSimulation() {
  EngineRegistry engines;
  registerBuiltinEngines(engines);
  Simulation sim(engines, {});
  CHECK(!sim.running());
  CHECK_THROWS(sim.state(), std::logic_error);
  CHECK_THROWS(sim.engine(), std::logic_error);
  CHECK_THROWS(sim.advance({}, 0.1), std::logic_error);
  CHECK_THROWS(sim.switchEngine("simple"), std::logic_error);
  CHECK_THROWS(sim.start("warp", levelFlight()), std::out_of_range);
  CHECK(!sim.running());

  // Ballistic: z = z0 - g t² / 2, the rest straight on.
  sim.start("ballistic", levelFlight(50.f));
  for (int i = 0; i < 120; ++i) CHECK(sim.advance({}, 1.0 / 60.0) == 1);
  CHECK_NEAR(sim.state().time, 2.0, 1e-4);
  CHECK_NEAR(sim.state().position.y, 100.0, 1e-2);
  CHECK_NEAR(sim.state().position.z, 1000.0 - 0.5 * 9.8 * 4.0, 0.2);
  CHECK(sim.state().load == 0 && !sim.state().onGround);
  // A long frame is cut into pieces; nothing is carried over.
  CHECK(sim.advance({}, 0.1) == 6);
  CHECK_NEAR(sim.state().time, 2.1, 1e-4);
  // It stops at the ground.
  for (int i = 0; i < 200; ++i) sim.advance({}, 0.1);
  CHECK(sim.state().onGround && sim.state().position.z == 0);

  // A fixed-step engine gets exactly its step, at any frame rate.
  sim.start("simple", levelFlight());
  CHECK(sim.engine().step == SimpleEngine::kStep);
  CHECK(sim.advance({}, 1.0 / 60.0) == 2);
  CHECK(sim.advance({}, 0.004) == 0); // less than a step: carried over
  CHECK(sim.advance({}, 0.005) == 1);
  double asked = 1.0 / 60.0 + 0.009;
  for (int i = 0; i < 100; ++i, asked += 0.0137) sim.advance({}, 0.0137);
  CHECK(std::abs(sim.state().time - asked) < SimpleEngine::kStep);
  // A stalled frame is not made up for.
  const double before = sim.state().time;
  CHECK(sim.advance({}, 10.0) <= 31);
  CHECK(sim.state().time - before <= Simulation::kMaxAdvance + 0.01);
  CHECK(sim.advance({}, -1.0) == 0);
  CHECK(sim.advance({}, std::nan("")) == 0);

  // Switching in flight: the next engine carries on from the same state.
  Controls c;
  c.roll = 0.5f;
  c.throttle = 0.8f;
  for (int i = 0; i < 60; ++i) sim.advance(c, 1.0 / 60.0);
  const AircraftState at = sim.state();
  CHECK(bankRight(at) > 5);
  sim.switchEngine("ballistic");
  CHECK(sim.engine().id == "ballistic");
  CHECK(sim.state().time == at.time && sim.state().position == at.position);
  CHECK(sim.state().velocity == at.velocity && sim.state().axes == at.axes);
  sim.advance(c, 0.5);
  CHECK(sim.state().time > at.time);
  // And back; an unknown engine leaves the flight as it is.
  sim.switchEngine("simple");
  const AircraftState kept = sim.state();
  CHECK_THROWS(sim.switchEngine("warp"), std::out_of_range);
  CHECK(sim.engine().id == "simple" && sim.state().time == kept.time);
  CHECK(sim.state().position == kept.position);

  // Another aircraft, same place.
  sim.setSetup({kGlider, nullptr});
  CHECK(sim.setup().aircraft == kGlider);
  CHECK(sim.state().position == kept.position);
  sim.advance(c, 0.1);
  CHECK(sim.state().rpm <= ControlScaling::kLeverMax); // the lever, not RPM
}

// The speeds the simple engine's aircraft are rigged for (m/s).
constexpr float kCruise[kAircraftCount] = {75, 55, 70, 80, 28};

float deg(float radians) { return glm::degrees(radians); }
float heading(const AircraftState &s) { // degrees east of north
  return deg(std::atan2(s.axes[1].x, s.axes[1].y));
}

// Runs the simple engine for `seconds` under fixed controls.
void run(SimpleEngine &e, const Controls &c, float seconds) {
  const int n = static_cast<int>(std::lround(seconds / SimpleEngine::kStep));
  for (int i = 0; i < n; ++i) e.step(c, SimpleEngine::kStep);
}
AircraftState fly(int aircraft, const Controls &c, float seconds,
                  AircraftState start = levelFlight(),
                  std::shared_ptr<const World> world = nullptr) {
  SimpleEngine e;
  e.reset({aircraft, std::move(world)}, start);
  run(e, c, seconds);
  return e.state();
}
// Parked on its wheels at the origin, engine idling.
AircraftState parked(int aircraft) {
  AircraftState s;
  s.position.z = simpleAircraft(aircraft).gearHeight;
  s.rpm = 600;
  return s;
}

void testSimpleEngine() {
  Controls cruise;
  cruise.throttle = 0.6f;

  // What it is made of: eight wing strips, the tailplane's halves, the fin.
  const SimpleAircraft &extra = simpleAircraft(0);
  const std::vector<SimpleSurface> surfaces = simpleSurfaces(extra);
  CHECK(surfaces.size() == 11);
  float wing = 0;
  for (size_t i = 0; i < 8; ++i) wing += surfaces[i].area;
  CHECK_NEAR(wing, extra.wingArea, 1e-4);
  CHECK(surfaces.back().control == SimpleSurface::Rudder);
  CHECK(&simpleAircraft(99) == &simpleAircraft(kAircraftCount - 1));

  // Hands off at the speed and power it is rigged for, it keeps flying:
  // the right way up, near its height, speed and heading.
  for (int a = 0; a < kAircraftCount; ++a) {
    Controls c = cruise;
    if (a == kGlider) c.throttle = 1; // airbrakes closed
    AircraftState start = levelFlight(kCruise[a]);
    start.rpm = 600 + 0.6f * 2100;
    const AircraftState s = fly(a, c, 60.f, start);
    CHECK(sound(s) && !s.crashed);
    CHECK(std::abs(s.position.z - 1000.0) < 250);
    CHECK_NEAR(glm::length(s.velocity), kCruise[a], 0.1 * kCruise[a]);
    CHECK(std::abs(bankRight(s)) < 10 && std::abs(noseUp(s)) < 15);
    CHECK(std::abs(heading(s)) < 30);
    CHECK_NEAR(s.time, 60.0, 1e-3);
  }

  // Each control turns the aircraft the way Controls.h says, and moves the
  // surfaces the way the game counts them.
  Controls c = cruise;
  c.roll = 1;
  AircraftState s = fly(0, c, 0.3f);
  CHECK(bankRight(s) > 10 && s.angularVelocity.y > 0 && s.aileron < 0);
  c.roll = -1;
  CHECK(bankRight(fly(0, c, 0.3f)) < -10);
  c = cruise;
  c.pitch = 1;
  s = fly(0, c, 0.5f);
  CHECK(noseUp(s) > 10 && s.load > 2 * 9.8f && s.elevator > 0);
  c.pitch = -1;
  s = fly(0, c, 0.5f);
  CHECK(noseUp(s) < -10 && s.load < 0);
  c = cruise;
  c.rudder = 1;
  s = fly(0, c, 1.f);
  CHECK(heading(s) > 2 && s.rudder < 0); // the nose swings east: right
  c.rudder = -1;
  CHECK(heading(fly(0, c, 1.f)) < -2);

  // Roll rates: the Extra several times the Decathlon's.
  c = cruise;
  c.roll = 1;
  const float extraRoll =
      deg(fly(0, c, 1.f, levelFlight(80)).angularVelocity.y);
  const float decRoll = deg(fly(1, c, 1.f, levelFlight(55)).angularVelocity.y);
  CHECK(extraRoll > 300 && extraRoll < 480);
  CHECK(decRoll > 60 && decRoll < 130);

  // More throttle, more energy; and the engine's speed follows.
  Controls idle, full;
  full.throttle = 1;
  const AircraftState slow = fly(1, idle, 20.f), fast = fly(1, full, 20.f);
  const auto energy = [](const AircraftState &st) {
    return 9.8 * st.position.z + 0.5 * glm::dot(st.velocity, st.velocity);
  };
  CHECK(energy(fast) > energy(slow) + 500);
  CHECK(fast.rpm > 2600 && slow.rpm < 700);

  // The glider: about 35:1 clean, much steeper with the airbrakes out.
  Controls closed, open;
  closed.throttle = 1;
  const AircraftState clean = fly(kGlider, closed, 60.f, levelFlight(28.f));
  const AircraftState braked = fly(kGlider, open, 60.f, levelFlight(28.f));
  const double sunk = 1000.0 - clean.position.z;
  CHECK(sunk > 30 && sunk < 75); // 0.5 to 1.25 m/s
  CHECK(1000.0 - braked.position.z > 2 * sunk);
  CHECK(clean.rpm == 127 && braked.rpm == 0);

  // Wind: the air's speed, not the ground's, is what the wing feels.
  auto windy = std::make_shared<World>();
  windy->wind = {0.f, -20.f, 0.f}; // a headwind for a northbound aircraft
  SimpleEngine inWind;
  inWind.reset({0, windy}, levelFlight(50.f));
  inWind.step(cruise, SimpleEngine::kStep);
  CHECK_NEAR(inWind.state().airspeed, 70, 0.5);

  // Out-of-range input is clamped, not obeyed.
  Controls huge;
  huge.roll = 100;
  huge.throttle = 0.6f;
  c = cruise;
  c.roll = 1;
  CHECK(fly(0, huge, 0.3f).axes == fly(0, c, 0.3f).axes);

  // Wild inputs give a sound flight, whatever the aircraft; and engines
  // share nothing: two different aircraft in different worlds, stepped in
  // turn, fly exactly as each does alone.
  const auto wild = [](float t) {
    Controls w;
    w.roll = std::sin(3.1f * t);
    w.pitch = std::sin(1.7f * t + 1);
    w.rudder = std::sin(2.3f * t + 2);
    w.throttle = 0.5f + 0.5f * std::sin(0.4f * t);
    return w;
  };
  auto hilly = std::make_shared<World>();
  hilly->groundHeight = [](double x, double) {
    return 200.f + 0.05f * static_cast<float>(x);
  };
  hilly->wind = {3.f, 0.f, 0.f};
  for (int a = 0; a < kAircraftCount; ++a) {
    const int other = (a + 3) % kAircraftCount;
    SimpleEngine alone, together, companion;
    alone.reset({a, nullptr}, levelFlight());
    together.reset({a, nullptr}, levelFlight());
    companion.reset({other, hilly}, levelFlight(40.f));
    for (int i = 0; i < 120 * 30; ++i) {
      const float t = i * SimpleEngine::kStep;
      alone.step(wild(t), SimpleEngine::kStep);
      together.step(wild(t), SimpleEngine::kStep);
      companion.step(wild(t + 5), SimpleEngine::kStep);
    }
    CHECK(sound(alone.state()) && sound(companion.state()));
    CHECK(alone.state().position == together.state().position);
    CHECK(alone.state().axes == together.state().axes);
    CHECK(companion.state().position != together.state().position);
  }
}

// How far the heading turned between two readings, in degrees, the short
// way round; positive to the right.
float turned(float from, float to) {
  float d = to - from;
  while (d > 180) d -= 360;
  while (d < -180) d += 360;
  return d;
}

// Rolling and yawing together, in degrees a second.
float spinRate(const AircraftState &s) {
  return deg(std::hypot(s.angularVelocity.y, s.angularVelocity.z));
}

void testSpin() {
  // Slow down with the engine idle, then stick fully back and full rudder:
  // the wing on the rudder's side stalls deeper and the aircraft goes round
  // it. The rudder picks the direction.
  for (int a : {0, 1, 2, 3}) {
    for (float side : {1.f, -1.f}) {
      SimpleEngine e;
      e.reset({a, nullptr}, [] {
        AircraftState s = levelFlight(40.f);
        s.position.z = 1500;
        s.rpm = 600;
        return s;
      }());
      Controls c;
      c.pitch = 0.3f;
      run(e, c, 4.f);
      c.pitch = 1;
      c.rudder = side;
      run(e, c, 8.f); // let it develop

      // Four seconds of developed spin: stalled, going round fast towards
      // the rudder, coming down steeply and not speeding up.
      float total = 0, last = heading(e.state());
      float minAlpha = 9, maxSpeed = 0;
      const double top = e.state().position.z;
      for (int i = 0; i < 120 * 4; ++i) {
        e.step(c, SimpleEngine::kStep);
        const float h = heading(e.state());
        total += turned(last, h);
        last = h;
        minAlpha = std::min(minAlpha, e.angleOfAttack());
        maxSpeed = std::max(maxSpeed, glm::length(e.state().velocity));
      }
      CHECK(side * total > 270); // more than 3/4 of a turn
      CHECK(deg(minAlpha) > 18);
      CHECK(maxSpeed < 60);
      CHECK(top - e.state().position.z > 80);
      CHECK(side * e.state().angularVelocity.z < 0); // yawing that way
      CHECK(spinRate(e.state()) > 50);
      CHECK(sound(e.state()) && !e.state().crashed);

      // Recovery: opposite rudder and the stick just forward of neutral
      // until the rotation stops, then centre the controls. The wing flies
      // again; ease out of the dive.
      c.rudder = -side;
      c.pitch = -0.1f;
      int held = 0;
      for (; held < 120 * 3 && spinRate(e.state()) > 15; ++held)
        e.step(c, SimpleEngine::kStep);
      CHECK(held < 120 * 3); // within three seconds
      // The nose fishtails back out of the sideslip, then it is over.
      c.rudder = 0;
      c.pitch = 0;
      run(e, c, 3.f);
      CHECK(spinRate(e.state()) < 30);
      CHECK(std::abs(deg(e.angleOfAttack())) < 14);
      c.pitch = 0.3f;
      for (int i = 0; i < 120 * 12 && noseUp(e.state()) < 0; ++i)
        e.step(c, SimpleEngine::kStep);
      CHECK(noseUp(e.state()) >= 0 && e.state().position.z > 500);
      CHECK(sound(e.state()));
    }
  }
}

// Flies a hammerhead: pull to the vertical, hold the line until the speed
// has gone, full rudder, and wait for the nose to come down the other side.
// Returns the seconds from the rudder going in to the nose pointing 65
// degrees down, and the height at the top and after the pivot.
struct Hammerhead {
  float pivot = 0;
  double entry = 0, top = 0, after = 0;
  bool reachedVertical = false;
  AircraftState end;
};
Hammerhead hammerhead(int aircraft, float rudder) {
  Hammerhead h;
  SimpleEngine e;
  AircraftState start = levelFlight(90.f);
  start.position.z = 1500;
  start.rpm = 2700;
  e.reset({aircraft, nullptr}, start);
  h.entry = start.position.z;
  Controls c;
  c.throttle = 1;
  c.pitch = 0.25f;
  for (int i = 0; i < 120 * 10 && e.state().axes[1].z < 0.995f; ++i)
    e.step(c, SimpleEngine::kStep);
  h.reachedVertical = e.state().axes[1].z >= 0.995f;
  // Hold the vertical, as a pilot does, until 15 m/s is left.
  for (int i = 0; i < 120 * 40 && e.state().velocity.z > 15; ++i) {
    const AircraftState &s = e.state();
    const glm::vec3 up = glm::transpose(s.axes) * glm::vec3(0, 0, 1);
    c.pitch = std::clamp(3 * up.z - 0.5f * s.angularVelocity.x, -1.f, 1.f);
    c.rudder = std::clamp(3 * up.x + 0.5f * s.angularVelocity.z, -1.f, 1.f);
    c.roll = std::clamp(-0.3f * s.angularVelocity.y, -1.f, 1.f);
    e.step(c, SimpleEngine::kStep);
  }
  c.pitch = 0;
  c.rudder = rudder;
  h.top = e.state().position.z;
  int k = 0;
  for (; k < 120 * 10 && e.state().axes[1].z > -0.9f; ++k) {
    c.roll = std::clamp(-0.3f * e.state().angularVelocity.y, -1.f, 1.f);
    e.step(c, SimpleEngine::kStep);
    h.top = std::max(h.top, e.state().position.z);
  }
  h.pivot = k * SimpleEngine::kStep;
  h.after = e.state().position.z;
  // Down the line, then out.
  c = Controls();
  c.throttle = 0.2f;
  run(e, c, 2.f);
  c.pitch = 0.3f;
  for (int i = 0; i < 120 * 12 && noseUp(e.state()) < 0; ++i)
    e.step(c, SimpleEngine::kStep);
  h.end = e.state();
  return h;
}

void testHammerhead() {
  // The Extra, to the left: with next to no airspeed it is the propeller's
  // wake over the rudder that turns it, at the top, in a couple of seconds.
  const Hammerhead left = hammerhead(0, -1.f);
  CHECK(left.reachedVertical);
  CHECK(left.top - left.entry > 350);
  CHECK(left.pivot < 3.f);
  CHECK(left.top - left.after < 25); // it pivots; it doesn't fall out
  CHECK(sound(left.end) && !left.end.crashed && noseUp(left.end) >= 0);
  CHECK(left.end.position.z > left.entry - 200);

  // The Sukhoi's propeller turns the other way, and so does its hammerhead:
  // to the right it pivots, to the left it flops over much later.
  const Hammerhead right = hammerhead(3, 1.f);
  const Hammerhead wrong = hammerhead(3, -1.f);
  CHECK(right.reachedVertical && right.pivot < 3.f);
  CHECK(right.top - right.after < 25);
  CHECK(wrong.pivot > 1.5f * right.pivot);
  // And the Extra is no slower to its own side than to the other.
  CHECK(left.pivot <= hammerhead(0, 1.f).pivot);
}

void testPropeller() {
  Controls full;
  full.throttle = 1;

  // Rigged for cruise: the offsets that hold it straight there are small,
  // and the Sukhoi's are the other way round. The glider needs none.
  const auto trimOf = [](int a) {
    SimpleEngine e;
    e.reset({a, nullptr}, levelFlight());
    return e.trim();
  };
  for (int a : {0, 1, 2}) {
    CHECK(trimOf(a).y > 0.002f && trimOf(a).z > 0.002f);
    CHECK(trimOf(a).y < 0.1f && trimOf(a).z < 0.1f);
  }
  CHECK(trimOf(3).y < -0.002f && trimOf(3).z < -0.002f);
  CHECK(std::abs(trimOf(kGlider).y) < 1e-4f);
  CHECK(std::abs(trimOf(kGlider).z) < 1e-4f);

  // Full power from a standstill, feet off the pedals: the swirling wake
  // on the fin swings the Extra, Decathlon and Pitts left, the Sukhoi right.
  for (int a : {0, 1, 2, 3}) {
    const AircraftState s = fly(a, full, 6.f, parked(a));
    const float way = a == 3 ? 1.f : -1.f;
    CHECK(way * heading(s) > 1 && way * heading(s) < 60);
    CHECK(s.onGround && !s.crashed);
  }

  // Torque: hanging on the propeller with no airspeed, the aircraft rolls
  // against it.
  AircraftState hover;
  hover.position.z = 1000;
  hover.axes = glm::mat3(glm::vec3(1, 0, 0), glm::vec3(0, 0, 1),
                         glm::vec3(0, -1, 0)); // nose straight up
  hover.rpm = 2700;
  CHECK(fly(0, full, 1.f, hover).angularVelocity.y < -0.05f); // left
  CHECK(fly(3, full, 1.f, hover).angularVelocity.y > 0.05f);  // right

  // Gyroscopic precession, with the air taken away so nothing else acts:
  // pitching up, a propeller turning clockwise swings the nose right, the
  // Sukhoi's left, and the glider's nowhere.
  auto vacuum = std::make_shared<World>();
  vacuum->airDensity = 0;
  AircraftState pitching = levelFlight(0.f);
  pitching.angularVelocity = {1.f, 0.f, 0.f};
  pitching.rpm = 2700;
  CHECK(fly(0, full, 0.2f, pitching, vacuum).angularVelocity.z < -0.01f);
  CHECK(fly(3, full, 0.2f, pitching, vacuum).angularVelocity.z > 0.01f);
  CHECK(fly(kGlider, full, 0.2f, pitching, vacuum).angularVelocity.z == 0);
  CHECK(sound(fly(0, full, 5.f, pitching, vacuum)));

  // Nose high and slow under full power, against the same with the engine
  // idling: P-factor (the thrust moves to the down-going blade's side) and
  // the swirl turn the Extra left and the Sukhoi right.
  AircraftState powered = levelFlight(32.f);
  powered.axes =
      glm::mat3_cast(glm::angleAxis(glm::radians(12.f), glm::vec3(1, 0, 0)));
  powered.rpm = 2700;
  AircraftState idling = powered;
  idling.rpm = 600;
  Controls idle;
  const float extraYaw = fly(0, full, 0.5f, powered).angularVelocity.z -
                         fly(0, idle, 0.5f, idling).angularVelocity.z;
  const float sukhoiYaw = fly(3, full, 0.5f, powered).angularVelocity.z -
                          fly(3, idle, 0.5f, idling).angularVelocity.z;
  CHECK(extraYaw > 0.03f);   // left
  CHECK(sukhoiYaw < -0.03f); // right
}

void testGround() {
  Controls idle, full;
  full.throttle = 1;

  // Parked on its wheels, it stays where it is, tail down.
  AircraftState s = fly(0, idle, 10.f, parked(0));
  CHECK(s.onGround && !s.crashed && sound(s));
  CHECK(glm::length(s.velocity) < 0.5f);
  CHECK(std::abs(s.position.z - simpleAircraft(0).gearHeight) < 0.3);
  CHECK(noseUp(s) > 3 && noseUp(s) < 15 && std::abs(bankRight(s)) < 0.5f);
  CHECK_NEAR(s.load, 9.8 * std::cos(glm::radians(noseUp(s))), 0.3);

  // A take-off, the pilot keeping it straight with the rudder: tail up,
  // then ease it off.
  for (int a : {0, 1, 2, 3}) {
    SimpleEngine e;
    e.reset({a, nullptr}, parked(a));
    Controls c = full;
    bool airborne = false;
    for (int i = 0; i < 120 * 40; ++i) {
      const AircraftState &st = e.state();
      c.rudder = std::clamp(-0.1f * heading(st) + 1.5f * st.angularVelocity.z,
                            -1.f, 1.f);
      c.roll = std::clamp(-0.05f * bankRight(st), -1.f, 1.f);
      const float speed = glm::length(st.velocity);
      c.pitch = speed < 15 ? 0.f : st.position.z < 20 ? 0.12f : 0.05f;
      e.step(c, SimpleEngine::kStep);
      airborne = airborne || !e.state().onGround;
    }
    CHECK(airborne && !e.state().onGround && !e.state().crashed);
    CHECK(e.state().position.z > 50 && e.state().position.y > 500);
    CHECK(std::abs(e.state().position.x) < 0.3 * e.state().position.y);
    CHECK(sound(e.state()));
  }

  // On sloping ground the legs still find it.
  auto slope = std::make_shared<World>();
  slope->groundHeight = [](double, double y) {
    return 100.f + 0.02f * static_cast<float>(y);
  };
  AircraftState onSlope = parked(0);
  onSlope.position.z += 100;
  s = fly(0, idle, 5.f, onSlope, slope);
  CHECK(s.onGround && !s.crashed);
  CHECK(std::abs(s.position.z - onSlope.position.z) < 0.5);

  // A landing: a gentle touchdown rolls out, a hard one wrecks it.
  AircraftState touchdown = parked(0);
  touchdown.position.z += 0.3;
  touchdown.axes =
      glm::mat3_cast(glm::angleAxis(glm::radians(8.f), glm::vec3(1, 0, 0)));
  touchdown.velocity = {0.f, 30.f, -1.f};
  s = fly(0, idle, 4.f, touchdown);
  CHECK(s.onGround && !s.crashed && sound(s));
  CHECK(glm::length(s.velocity) < 30 && s.position.y > 50);
  touchdown.velocity.z = -10.f;
  s = fly(0, idle, 4.f, touchdown);
  CHECK(s.crashed);

  // Flying into the ground: wrecked, the engine stopped, and the wreck
  // stays on top of the ground and comes to rest.
  AircraftState dive = levelFlight(70.f);
  dive.position.z = 150;
  dive.axes =
      glm::mat3_cast(glm::angleAxis(glm::radians(-40.f), glm::vec3(1, 0, 0)));
  dive.velocity = dive.axes[1] * 70.f;
  SimpleEngine e;
  e.reset({0, nullptr}, dive);
  run(e, full, 30.f);
  CHECK(e.state().crashed && e.state().onGround && sound(e.state()));
  CHECK(e.state().rpm == 0);
  CHECK(e.state().position.z > -0.5 && e.state().position.z < 3);
  CHECK(glm::length(e.state().velocity) < 1.f);
  // It stays wrecked, also for the engine that takes it over; a fresh
  // state flies again.
  run(e, full, 5.f);
  CHECK(e.state().crashed && e.state().rpm == 0);
  SimpleEngine next;
  next.reset({0, nullptr}, e.state());
  run(next, full, 1.f);
  CHECK(next.state().crashed && next.state().rpm == 0);
  next.reset({0, nullptr}, levelFlight());
  run(next, full, 1.f);
  CHECK(!next.state().crashed && next.state().rpm > 2000);

  // A wing tip on the runway at speed is a crash ...
  AircraftState banked = parked(0);
  banked.axes =
      glm::mat3_cast(glm::angleAxis(glm::radians(40.f), glm::vec3(0, 1, 0)));
  banked.position.z = 2.0;
  banked.velocity = {0.f, 40.f, 0.f};
  CHECK(fly(0, idle, 2.f, banked).crashed);
  // ... but the glider coming to rest on one is not.
  s = fly(kGlider, Controls(), 20.f, parked(kGlider));
  CHECK(s.onGround && !s.crashed && sound(s));
  CHECK(glm::length(s.velocity) < 0.5f);

  // The ballistic engine marks a crash too.
  BallisticEngine ballistic;
  AircraftState low = levelFlight(50.f);
  low.position.z = 20;
  ballistic.reset({}, low);
  for (int i = 0; i < 300; ++i) ballistic.step({}, 0.02f);
  CHECK(ballistic.state().onGround && ballistic.state().crashed);
}

// A flight of the simple engine, sampled four times a second as the game's
// recorder does: steep turns, climbs and dives, throttle changes.
std::shared_ptr<fuview::Recording> recordSimpleFlight(float seconds) {
  auto rec = std::make_shared<fuview::Recording>();
  rec->name = "SYNTH.00";
  rec->aircraft = 0;
  SimpleEngine e;
  e.reset({0, nullptr}, levelFlight());
  const int perSample = 30; // 120 Hz / 4 Hz
  const int n = static_cast<int>(seconds * 4);
  for (int i = 0; i <= n; ++i) {
    rec->samples.push_back(sampleFromState(e.state()));
    for (int k = 0; k < perSample; ++k) {
      const float t = static_cast<float>(e.state().time);
      Controls c;
      // Banks either way (a one-sided roll input would wind it into a
      // spiral dive and the ground).
      c.roll = 0.04f * std::cos(0.5f * t);
      c.pitch = 0.05f * std::sin(0.35f * t);
      c.rudder = 0.1f * std::sin(0.2f * t);
      c.throttle = 0.6f + 0.2f * std::sin(0.1f * t);
      e.step(c, SimpleEngine::kStep);
    }
  }
  return rec;
}

void testReplay() {
  const auto rec = recordSimpleFlight(30.f);
  CHECK_THROWS(ReplayEngine(nullptr), std::invalid_argument);
  CHECK_THROWS(ReplayEngine(std::make_shared<fuview::Recording>()),
               std::invalid_argument);

  ReplayEngine e(rec);
  CHECK(!e.info().usesControls && e.info().step == 0);
  CHECK(e.state().time == rec->startTime() && !e.finished());
  // It flies the recording whatever the controls say.
  Controls c;
  c.roll = 1;
  for (int i = 0; i < 100; ++i) e.step(c, 0.1f);
  CHECK_NEAR(e.state().time, 10.0, 1e-3);
  const fuview::RecordingSample want = rec->at(10.f);
  CHECK(glm::length(glm::vec3(e.state().position) - want.position) < 0.05f);
  CHECK(glm::length(e.state().velocity - want.velocity) < 0.05f);
  CHECK_NEAR(e.state().elevator, want.controls[0], 1e-4);
  CHECK_NEAR(e.state().rpm, want.rpm, 0.1);
  CHECK(sound(e.state()));
  // It was turning; the estimate says so.
  CHECK(glm::length(e.state().angularVelocity) > 0.01f);

  // reset() takes the time, nothing else.
  AircraftState far = levelFlight();
  far.time = 20.0;
  far.position = {9e3, 9e3, 9e3};
  e.reset({}, far);
  CHECK(glm::length(glm::vec3(e.state().position) - rec->at(20.f).position) <
        0.05f);
  // The end is the end.
  for (int i = 0; i < 50; ++i) e.step(c, 1.f);
  CHECK(e.finished() && e.state().time == rec->endTime());

  // Through the registry and a switch: a live flight hands over to the
  // playback at the flight's own time.
  EngineRegistry engines;
  registerBuiltinEngines(engines);
  registerReplayEngine(engines, rec);
  CHECK(engines.contains("replay") && engines.engines().size() == 4);
  Simulation sim(engines, {});
  sim.start("simple", levelFlight());
  for (int i = 0; i < 300; ++i) sim.advance({}, 1.0 / 60.0);
  sim.switchEngine("replay");
  CHECK_NEAR(sim.state().time, 5.0, 0.01);
  CHECK(glm::length(glm::vec3(sim.state().position) -
                    rec->at(static_cast<float>(sim.state().time)).position) <
        0.05f);
  // And back to a model from where the playback is.
  sim.advance({}, 0.2);
  sim.switchEngine("simple");
  CHECK(glm::length(glm::vec3(sim.state().position) -
                    rec->at(static_cast<float>(sim.state().time)).position) <
        0.05f);
}

void testValidation() {
  const auto rec = recordSimpleFlight(60.f);
  // The flight stays in the air and the right way up.
  for (const auto &s : rec->samples)
    CHECK(s.position.z > 500 && s.position.z < 1500 && s.axes[2].z > 0);

  // The engine that made the recording follows it closely; what is left is
  // what a recording does not hold (turn rates, the throttle) and the
  // interpolation between samples.
  SimpleEngine simple;
  const ValidationResult own = validate(simple, *rec);
  CHECK(own.engine == "simple");
  CHECK(own.runs.size() >= 55 && own.runs.size() <= 60);
  CHECK_NEAR(own.horizon, 1.0, 1e-4);
  CHECK(own.position < 0.1f && own.velocity < 0.1f && own.attitude < 0.5f);
  CHECK(own.worstPosition >= own.position && own.worstPosition < 0.5f);

  // The null model does not: it falls 4.9 m in a second.
  BallisticEngine ballistic;
  const ValidationResult null = validate(ballistic, *rec);
  CHECK(null.runs.size() == own.runs.size());
  CHECK(null.position > 4.f && null.position > 50 * own.position);

  // The playback is the recording.
  ReplayEngine replay(rec);
  const ValidationResult exact = validate(replay, *rec);
  CHECK(exact.position < 0.01f && exact.attitude < 0.1f);

  // Errors grow with the horizon; the options are honoured.
  ValidationOptions longer;
  longer.horizon = 3.f;
  longer.stride = 8;
  const ValidationResult three = validate(ballistic, *rec, nullptr, longer);
  CHECK(three.position > 5 * null.position);
  CHECK(three.runs.size() < null.runs.size() / 2 + 2);
  CHECK(three.runs[1].start - three.runs[0].start > 1.9f);

  // Too short to fly a horizon: no runs, no numbers.
  const auto brief = recordSimpleFlight(0.5f);
  const ValidationResult none = validate(simple, *brief);
  CHECK(none.runs.empty() && none.position == 0);
  fuview::Recording empty;
  CHECK(validate(simple, empty).runs.empty());
}

// Waits (up to five seconds) for something the simulation thread does.
template <class F> bool eventually(F &&condition) {
  for (int i = 0; i < 5000; ++i) {
    if (condition()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return false;
}

void testThread() {
  EngineRegistry engines;
  registerBuiltinEngines(engines);
  const auto rec = recordSimpleFlight(30.f);
  registerReplayEngine(engines, rec);

  SimulationThread sim(engines, {});
  CHECK(!sim.running());
  CHECK_THROWS(sim.state(), std::logic_error);
  CHECK_THROWS(sim.start("warp", levelFlight()), std::out_of_range);

  // It flies by itself, at about the clock's pace.
  sim.start("simple", levelFlight());
  CHECK(sim.running() && sim.engine().id == "simple");
  CHECK(eventually([&] { return sim.state().time > 0.1; }));
  const auto wall0 = std::chrono::steady_clock::now();
  const double t0 = sim.state().time;
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  const double flown = sim.state().time - t0;
  const double wall =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - wall0)
          .count();
  CHECK(flown > 0.5 * wall && flown < 1.2 * wall + 0.05);
  // In whole steps of the engine's.
  const double steps = sim.state().time / SimpleEngine::kStep;
  CHECK_NEAR(steps, std::round(steps), 1e-3);

  // The controls reach it.
  Controls c;
  c.roll = 1;
  c.throttle = 0.6f;
  sim.setControls(c);
  CHECK(eventually([&] { return bankRight(sim.state()) > 20; }));
  sim.setControls(Controls());

  // Switching while it runs: the flight carries on in the other engine,
  // and an unknown engine changes nothing.
  const double before = sim.state().time;
  sim.switchEngine("ballistic");
  CHECK(sim.engine().id == "ballistic");
  CHECK(eventually([&] { return sim.state().time > before + 0.05; }));
  CHECK_THROWS(sim.switchEngine("warp"), std::out_of_range);
  CHECK(sim.engine().id == "ballistic" && sim.running());
  sim.switchEngine("replay");
  CHECK(eventually([&] {
    const AircraftState s = sim.state();
    return glm::length(glm::vec3(s.position) -
                       rec->at(static_cast<float>(s.time)).position) < 0.05f;
  }));
  sim.switchEngine("simple");

  // Paused, time stands still; and runs again after.
  sim.setPaused(true);
  CHECK(sim.paused());
  const double held = sim.state().time;
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK(sim.state().time == held);
  sim.setPaused(false);
  CHECK(eventually([&] { return sim.state().time > held + 0.05; }));
  // Twice as fast.
  sim.setTimeScale(2.0);
  const double fast0 = sim.state().time;
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  CHECK(sim.state().time - fast0 > 0.25);
  sim.setTimeScale(1.0);

  // Two aircraft, two threads, one registry: each flies its own flight.
  SimulationThread other(engines, {kGlider, nullptr});
  other.start("simple", levelFlight(28.f));
  sim.start("simple", levelFlight());
  CHECK(eventually(
      [&] { return other.state().time > 0.2 && sim.state().time > 0.2; }));
  CHECK(other.state().rpm <= ControlScaling::kLeverMax); // the glider's
  CHECK(sim.state().rpm > 1000);
  CHECK(sound(other.state()) && sound(sim.state()));
} // both threads stop here

// One formula for any number type, as the port will be written.
template <Scalar S> S fallen(S gravity, S seconds) {
  return scalar<S>(0.5) * gravity * seconds * seconds;
}
template <Scalar S> S hypotenuse(S a, S b) { return scalarSqrt(a * a + b * b); }

void testFixed() {
  using F = Fixed16;
  // Bits and values.
  CHECK(F::fromRaw(0x9CCCC).value() > 9.7999 &&
        F::fromRaw(0x9CCCC).value() < 9.8);
  CHECK(F::from(1.0).raw() == 0x10000 && F::from(-0.5).raw() == -0x8000);
  CHECK(F::from(9.8).raw() == 0x9CCCD); // nearest; the game's is one less
  CHECK(F::from(1e9).raw() == INT32_MAX && F::from(-1e9).raw() == INT32_MIN);
  CHECK(F::from(std::nan("")).raw() == INT32_MIN);
  CHECK(F().raw() == 0);

  // Multiply as imul / shrd 16: the product shifted down, so towards minus
  // infinity. 3.28 (0x347AE) times 100 m is the game's 328 ft.
  CHECK((F::fromRaw(0x347AE) * F::from(100)).raw() == 0x347AE * 100);
  CHECK((F::fromRaw(1) * F::fromRaw(1)).raw() == 0);
  CHECK((F::fromRaw(-1) * F::fromRaw(1)).raw() == -1); // not 0
  CHECK((F::from(-1.5) * F::from(2)).raw() == F::from(-3).raw());
  CHECK((F::from(181) * F::from(181)).raw() == F::from(32761).raw());
  // Divide as idiv: towards zero.
  CHECK((F::from(1) / F::from(3)).raw() == 0x5555);
  CHECK((F::from(-1) / F::from(3)).raw() == -0x5555);
  CHECK((F::from(7) / F::from(2)).raw() == F::from(3.5).raw());
  // Where the CPU would fault: saturated.
  CHECK((F::from(1) / F()).raw() == INT32_MAX);
  CHECK((F::from(-1) / F()).raw() == INT32_MIN);
  CHECK((F::from(30000) / F::fromRaw(1)).raw() == INT32_MAX);
  // Add and subtract wrap, as 32-bit registers do.
  CHECK((F::fromRaw(INT32_MAX) + F::fromRaw(1)).raw() == INT32_MIN);
  CHECK((F::fromRaw(INT32_MIN) - F::fromRaw(1)).raw() == INT32_MAX);
  CHECK((-F::from(2.5)).raw() == F::from(-2.5).raw());
  F acc = F::from(1);
  acc += F::from(2);
  acc *= F::from(3);
  acc -= F::from(1);
  acc /= F::from(4);
  CHECK(acc == F::from(2) && acc < F::from(2.5) && acc >= F::from(2));
  // Square root, rounded down.
  CHECK(fixedSqrt(F::from(4)).raw() == F::from(2).raw());
  CHECK(fixedSqrt(F::from(2)).raw() == 92681); // 1.41421 * 65536
  CHECK(fixedSqrt(F::fromRaw(INT32_MAX)).raw() == 11863283);
  CHECK(fixedSqrt(F::from(-1)).raw() == 0 && fixedSqrt(F()).raw() == 0);

  // The same template in the game's arithmetic and in floats: close, and
  // different in the last bits, which is the point of having both.
  const F g = scalarFromRaw<F>(0x9CCCC);
  const float gf = scalarFromRaw<float>(0x9CCCC);
  CHECK_NEAR(gf, 9.8, 1e-4);
  const double fixed = scalarValue(fallen(g, scalar<F>(2.5)));
  const double floating = scalarValue(fallen(gf, scalar<float>(2.5)));
  CHECK_NEAR(fixed, 30.625, 1e-3);
  CHECK_NEAR(floating, 30.625, 1e-3);
  CHECK(fixed != floating);
  CHECK_NEAR(scalarValue(hypotenuse(scalar<F>(3), scalar<F>(4))), 5.0, 1e-4);
  CHECK(hypotenuse(3.f, 4.f) == 5.f);
  CHECK(hypotenuse(3.0, 4.0) == 5.0); // doubles too
  static_assert(Scalar<Fixed16> && Scalar<float> && Scalar<double>);
  static_assert(Fixed16::fromRaw(0x18000) * Fixed16::fromRaw(0x20000) ==
                Fixed16::fromRaw(0x30000));
}

// The trim holds the elevator off centre: it adds to the stick within the
// stick's travel, the surfaces show it, and each engine flies it.
void testTrim() {
  Controls c;
  c.pitch = 0.5f;
  c.trim = 0.8f;
  CHECK(elevatorInput(c) == 1.f);
  c.trim = -0.25f;
  CHECK_NEAR(elevatorInput(c), 0.25, 1e-6);
  c.trim = 7.f;
  CHECK(clamped(c).trim == 1.f);
  c = Controls{};
  c.trim = 0.5f;
  AircraftState s;
  applyControlSurfaces(c, 0, s);
  CHECK_NEAR(s.elevator, 0.5f * controlScaling(0).elevator, 1e-6);

  // Hands off, nose-up trim climbs where the untrimmed aircraft holds its
  // height, and nose-down trim dives.
  Controls cruise;
  cruise.throttle = 0.6f;
  AircraftState start = levelFlight(kCruise[0]);
  start.rpm = 600 + 0.6f * 2100;
  const double level = fly(0, cruise, 10.f, start).position.z;
  cruise.trim = 0.15f;
  const double up = fly(0, cruise, 10.f, start).position.z;
  cruise.trim = -0.15f;
  const double down = fly(0, cruise, 10.f, start).position.z;
  CHECK(up > level + 20 && down < level - 20);
}

// The pilot's head: it rests where the load holds it, follows a change
// without overshooting, stays stable at long steps, and the textbook
// engine moves it with the g.
void testHead() {
  Head head;
  const float g = 9.8f;
  head.settle(glm::vec3(0.f, 0.f, g));
  CHECK_NEAR(head.offset().z, -head.up.travel * g, 1e-6);
  float lowest = 0;
  for (int i = 0; i < 240; ++i) {
    const glm::vec3 h = head.update(glm::vec3(0.5f * g, 0.f, 4 * g), 1 / 120.f);
    lowest = std::min(lowest, h.z);
  }
  CHECK_NEAR(head.offset().z, -head.up.travel * 4 * g, 1e-4);
  CHECK_NEAR(head.offset().x, -head.across.travel * 0.5f * g, 1e-4);
  CHECK(lowest >= head.offset().z - 1e-4); // no overshoot
  for (int i = 0; i < 10; ++i) head.update(glm::vec3(0.f, 0.f, g), 0.5f);
  CHECK_NEAR(head.offset().z, -head.up.travel * g, 1e-4);

  // Hands off in level flight the head rests at 1 g's sag; pulling sinks
  // it further.
  Controls c;
  c.throttle = 0.6f;
  AircraftState start = levelFlight(kCruise[0]);
  start.rpm = 600 + 0.6f * 2100;
  const AircraftState level = fly(0, c, 5.f, start);
  CHECK_NEAR(level.head.z, -head.up.travel * level.load, 0.002);
  CHECK(std::abs(level.head.x) < 0.002f);
  c.pitch = 1;
  const AircraftState pull = fly(0, c, 1.f, level);
  CHECK(pull.load > 2 * g && pull.head.z < -0.02f);
}

// The port of the game's flight model, without the game's parameters: its
// fix maths, and the integrator on a body with no air (a fall under g).
void testFu1995() {
  namespace lg = fuengine::fu1995::lg;
  using fuengine::Fixed16;
  // Square root: Newton's method rounded up, 8 fractional bits.
  CHECK(lg::isqrt(0) == 0 && lg::isqrt(1) == 1 && lg::isqrt(4) == 2);
  // As the game: 65537 gives 256, 0x3FFFF gives 0x200 (checked against it).
  CHECK(lg::isqrt(65536) == 256 && lg::isqrt(65537) == 256);
  CHECK(lg::isqrt(0x3FFFF) == 0x200);
  CHECK(lg::isqrt(0x80000000u) == 0);
  CHECK(lg::sqrtRaw(0x40000) == 0x20000); // sqrt(4) = 2
  // Sine and cosine of a quarter turn; arcsine and atan2 as angles.
  int32_t s = 0, c = 0;
  lg::sinCosRaw(0x4000, s, c);
  CHECK(s == 0x10000 && c == 0);
  CHECK(lg::asinAngle(0x10000) == 0x4000 && lg::asinAngle(0) == 0);
  CHECK(lg::atan2Angle(0x10000, 0) == 0x4000);
  CHECK(lg::atan2Angle(0, -0x10000) == 0x8000);
  CHECK(std::abs(lg::atan2Angle(0x10000, 0x10000) - 0x2000) <= 2);

  // A body with no air falls with g, keeps its attitude and its speed in
  // x, and its quaternion stays unit length.
  using M = fuengine::fu1995::Model<Fixed16>;
  auto m = std::make_unique<M>();
  m->params.gravity = Fixed16::from(10.0);
  m->params.engineInverseInertia = Fixed16::from(1.0);
  m->aeroHook = [](M &m) {
    for (int i = 0; i < 3; ++i) m.force[i] = m.omegaDot[i] = Fixed16();
  };
  m->body.s[0].v = Fixed16::from(50.0);
  m->body.s[2].x = Fixed16::from(1000.0);
  m->body.q(0).x = Fixed16::from(1.0);
  const Fixed16 dt = Fixed16::fromRaw(fuengine::Fu1995Engine::kStepRaw);
  for (int i = 0; i < 100; ++i) m->step(dt);
  const double t = 100 * dt.value();
  CHECK_NEAR(m->body.s[2].v.value(), -10.0 * t, 0.01);
  CHECK_NEAR(m->body.s[2].x.value(), 1000.0 - 5.0 * t * t, 0.5);
  CHECK_NEAR(m->body.s[0].x.value(), 50.0 * t, 0.01);
  CHECK(m->body.q(0).x.raw() == 0x10000 && !m->crashed);

  // Without a parameters file the engine says so and does not fly.
  fuengine::Fu1995Engine::setParametersFile("/nonexistent/fu1995.params");
  fuengine::Fu1995Engine engine;
  engine.reset({}, levelFlight());
  CHECK(engine.state().crashed && !engine.parametersError().empty());
  fuengine::Fu1995Engine::setParametersFile("");
}

} // namespace
} // namespace fuengine

int main() {
  using namespace fuengine;
  testControls();
  testKeyboard();
  testAnalog();
  testState();
  testRegistry();
  testSimulation();
  testSimpleEngine();
  testSpin();
  testHammerhead();
  testPropeller();
  testGround();
  testReplay();
  testValidation();
  testThread();
  testFixed();
  testFu1995();
  testHead();
  testTrim();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("fuview_engine: all checks passed\n");
  return 0;
}
