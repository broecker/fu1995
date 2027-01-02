// Unit tests for the flight engines (src/engine). Everything here runs on
// made-up data: no game files are needed (or used).

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include "fu/GameData.h"
#include "fuengine/BallisticEngine.h"
#include "fuengine/EngineRegistry.h"
#include "fuengine/Envelope.h"
#include "fuengine/FlightRecorder.h"
#include "fuengine/Fu1995Engine.h"
#include "fuengine/Fu1995Model.h"
#include "fuengine/Fu1995SetUp.h"
#include "fuengine/Head.h"
#include "fuengine/Input.h"
#include "fuengine/ReplayEngine.h"
#include "fuengine/SimpleEngine.h"
#include "fuengine/Simulation.h"
#include "fuengine/SimulationThread.h"
#include "fuengine/StickSetup.h"
#include "fuengine/Validation.h"
#include "fuengine/Wreckage.h"
#include "fufixed/Fixed16.h"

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

bool about(float a, float b, float tolerance) {
  return std::abs(a - b) < tolerance;
}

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
  CHECK(std::string(controlAxisName(ControlAxis::BrakeLeft)) == "left brake");
  CHECK(controlAxisMin(ControlAxis::BrakeRight) == 0.f);
  CHECK(controlAxisIsLever(ControlAxis::Trim) &&
        controlAxisIsLever(ControlAxis::Throttle) &&
        !controlAxisIsLever(ControlAxis::Pitch));
}

void testKeyboard() {
  ControlMapper m = ControlMapper::defaultKeyboard();
  CHECK(m.update(0.1f).roll == 0);

  // A held key travels at feel.deflect and stops at full deflection.
  m.setKey(keys::kB, true); // both brakes, let go again
  CHECK(m.update(1.f).brakeLeft == 1.f && m.controls().brakeRight == 1.f);
  m.setKey(keys::kB, false);
  m.setKey(keys::kPeriod, true);
  CHECK(m.update(1.f).brakeLeft == 0.f && m.controls().brakeRight == 1.f);
  m.setKey(keys::kPeriod, false);
  m.update(1.f);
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

// Joysticks that aren't gamepads: what they do by default, as text and bound.
void testSticks() {
  using enum ControlAxis;
  CHECK(stickKind("Logitech Extreme 3D", 4, 12) == StickKind::Stick);
  CHECK(stickKind("CH PRODUCTS CH PRO PEDALS USB", 3, 0) == StickKind::Pedals);
  CHECK(stickKind("Thrustmaster TWCS Throttle", 8, 14) == StickKind::Throttle);
  CHECK(stickKind("Saitek Throttle Quadrant", 3, 9) == StickKind::Throttle);
  // Not everything with axes flies.
  CHECK(stickKind("Racing Wheel", 4, 10) == StickKind::None);
  CHECK(stickKind("Some Keyboard", 1, 3) == StickKind::None);
  CHECK(stickKind("Some Keyboard", 6, 0) == StickKind::None);
  CHECK(stickKind("Rudder Pedals", 0, 0) == StickKind::None);

  const auto text = [](StickKind kind, const char *name, int axes) {
    const std::string all = stickText(stickDefaults(kind, name, axes, 0, 0));
    return all.substr(0, all.find(';'));
  };
  CHECK(text(StickKind::Stick, "Logitech Extreme 3D", 4) ==
        "roll, pitch, rudder, throttle");
  CHECK(text(StickKind::Stick, "Thrustmaster T.Flight Hotas X", 5) ==
        "roll, pitch, throttle, rudder, none");
  CHECK(text(StickKind::Stick, "Old Stick", 3) == "roll, pitch, throttle");
  CHECK(text(StickKind::Stick, "Old Stick", 2) == "roll, pitch");
  CHECK(text(StickKind::Pedals, "", 3) == "left brake, right brake, rudder");
  CHECK(text(StickKind::Pedals, "", 1) == "rudder");
  CHECK(text(StickKind::Throttle, "", 1) == "throttle");
  CHECK(text(StickKind::Throttle, "", 5) == "none, none, throttle, none, none");
  CHECK(text(StickKind::None, "", 2) == "none, none");

  // As text and back.
  StickSetup setup = stickDefaults(StickKind::Stick, "", 5, 4, 1);
  CHECK(stickText(setup) ==
        "roll, pitch, rudder, throttle, none; brakes, none, none, none; "
        "look up, look right, look down, look left");
  const StickSetup defaults = setup;
  setup.axes = {{Roll}, {Pitch, true}, {}, {Throttle}, {ViewYaw, true}};
  const char *const axesOnly = "roll,-pitch , none,throttle,-view yaw";
  CHECK(parseStickSetup(axesOnly, defaults) == setup);
  setup.buttons[1] = ButtonAction::TrimUp;
  setup.buttons[2] = ButtonAction::Pause;
  setup.hats[keys::kHatDown] = ButtonAction::View;
  CHECK(parseStickSetup(stickText(setup), defaults) == setup);
  // As many as the device has, whatever the text says.
  CHECK(parseStickSetup("roll", defaults) == defaults);
  CHECK(parseStickSetup(stickText(setup), {}) == StickSetup{});
  for (const char *bad :
       {"throttle 5..10", "roll 20..100", "roll -80", "roll ..", "none -80..80",
        "throttle -120..100", "roll,", "stick", "roll pitch", "-none", "- roll",
        "roll; fire", "; brakes,", ";; look", ";;;"})
    CHECK(!parseStickSetup(bad, defaults));
  for (int i = 0; i < kButtonActionCount; ++i) { // each has a name of its own
    StickSetup one{{}, {ButtonAction(i)}, {}};
    CHECK(parseStickSetup(stickText(one), {{}, {ButtonAction::None}, {}}) ==
          one);
  }

  ControlMapper m = ControlMapper::defaultKeyboard();
  m.bind(stickBindings(7, setup));
  m.setAxis(7, 0, 1.f);
  m.setAxis(7, 1, 1.f);
  m.setAxis(7, 2, 1.f);  // does nothing
  m.setAxis(7, 3, -1.f); // pushed forward
  m.setAxis(7, 4, 1.f);
  Controls c = m.update(0.f);
  CHECK(c.roll == 1 && c.pitch == -1 && c.rudder == 0 && c.throttle == 1);
  CHECK(c.viewYaw == -1);
  m.setAxis(7, 0, 0.04f); // let go, and a little off the middle
  m.setAxis(7, 3, 1.f);
  m.setAxis(7, 4, 0.f);
  c = m.update(0.f);
  CHECK(c.roll == 0 && c.throttle == 0 && c.viewYaw == 0);
  // The hat and the trigger.
  m.setKey(keys::hatCode(7, 0, keys::kHatUp), true);
  m.setKey(keys::hatCode(7, 0, keys::kHatLeft), true);
  m.setKey(keys::buttonCode(7, 0), true);
  c = m.update(1.f);
  CHECK(c.viewPitch == 1 && c.viewYaw == -1);
  CHECK(c.brakeLeft == 1 && c.brakeRight == 1 && c.trim == 0);
  // What was picked: the trim, which stays. The program's moves no control.
  m.releaseAll();
  m.setKey(keys::buttonCode(7, 1), true);
  m.setKey(keys::buttonCode(7, 2), true);
  m.setKey(keys::hatCode(7, 0, keys::kHatDown), true);
  const float trim = m.update(0.2f).trim;
  CHECK(trim > 0);
  m.releaseAll();
  c = m.update(1.f);
  CHECK(c.trim == trim && c.viewPitch == 0 && c.brakeLeft == 0);

  // A throttle with a detent at either end: pushed forward reads -1.
  StickAxis lever{Throttle};
  CHECK(!setAxisEnd(lever, true, 0.95f) && !lever.limited()); // too short
  CHECK(setAxisEnd(lever, true, -0.795f) && lever.low == -78);
  CHECK(setAxisEnd(lever, false, 0.6f) && lever.high == 59);
  CHECK(stickText({{lever}, {}, {}}) == "throttle -78..59; ; ");
  CHECK(parseStickSetup("throttle -78..59", {{{}}, {}, {}})->axes[0] == lever);
  ControlMapper quadrant;
  quadrant.bind(stickBindings(4, {{lever}, {}, {}}));
  const auto throttle = [&quadrant](float reads) {
    quadrant.setAxis(4, 0, reads);
    return quadrant.update(0.f).throttle;
  };
  CHECK(throttle(-0.795f) == 1 && throttle(-1.f) == 1);
  CHECK(throttle(0.6f) == 0 && throttle(1.f) == 0);
  CHECK(std::abs(throttle(-0.095f) - 0.5f) < 1e-3f);
  lever.reversed = true; // then the other end is the maximum
  CHECK(setAxisEnd(lever, true, 1.f) && lever.high == 100);
  // A stick keeps its middle, however far it goes to each side.
  StickAxis side{Roll};
  CHECK(!setAxisEnd(side, true, -0.5f));
  CHECK(setAxisEnd(side, true, 0.505f) && side.high == 49);
  ControlMapper hand;
  hand.bind(stickBindings(5, {{side}, {}, {}}));
  const auto roll = [&hand](float reads) {
    hand.setAxis(5, 0, reads);
    return hand.update(0.f).roll;
  };
  CHECK(roll(0.f) == 0 && roll(0.5f) == 1 && roll(-1.f) == -1);
  CHECK(roll(-0.5f) > -0.5f && roll(0.25f) > 0.45f);

  // Pedals brake only when pressed, and have no trigger.
  const DeviceBindings pedals =
      stickBindings(3, stickDefaults(StickKind::Pedals, "", 3, 4, 1));
  CHECK(pedals.axes.size() == 3 && pedals.keys.empty());
  ControlMapper feet;
  feet.bind(pedals);
  CHECK(feet.update(0.f).brakeLeft == 0); // before it has said anything
  feet.setAxis(3, 0, -1.f);
  feet.setAxis(3, 1, 1.f);
  feet.setAxis(3, 2, -1.f);
  c = feet.update(0.f);
  CHECK(c.brakeLeft == 0 && c.brakeRight == 1 && c.rudder == -1);
}

void testState() {
  // The game counts rolling and yawing left as positive.
  Controls c;
  c.pitch = 1;
  c.roll = 1;
  c.rudder = 1;
  AircraftState s;
  applyControlSurfaces(c, Aircraft::Extra, s);
  CHECK(s.elevator > 0 && s.aileron < 0 && s.rudder < 0);
  CHECK_NEAR(s.elevator, controlScaling(Aircraft::Extra).elevator, 1e-6);

  // And back, for a powered aircraft and for the glider's lever.
  fu::RecordingSample sample = sampleFromState(s);
  sample.rpm = 1650.f; // half way between idle and full
  Controls back = controlsFromSample(sample, Aircraft::Extra);
  CHECK_NEAR(back.pitch, 1, 1e-5);
  CHECK_NEAR(back.roll, 1, 1e-5);
  CHECK_NEAR(back.rudder, 1, 1e-5);
  CHECK_NEAR(back.throttle, 0.5, 1e-5);
  sample.rpm = 127.f; // airbrakes closed
  CHECK(controlsFromSample(sample, Aircraft::Grob).throttle == 1);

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
  const fu::RecordingSample round = sampleFromState(st);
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

  // The steps it takes, kept when asked, for whoever needs all of them.
  sim.start("simple", levelFlight());
  sim.advance({}, 0.1);
  CHECK(sim.takeSteps().empty());
  sim.keepSteps(true);
  Controls pulled;
  pulled.pitch = 0.5f;
  const int taken = sim.advance(pulled, 0.1);
  sim.switchEngine("ballistic"); // the flight goes on
  auto flown = sim.takeSteps();
  CHECK(taken > 0 && int(flown.size()) == taken && sim.takeSteps().empty());
  CHECK(flown.back().state.time == sim.state().time);
  CHECK(flown.back().controls.pitch == 0.5f);
  for (size_t i = 1; i < flown.size(); ++i)
    CHECK(flown[i].state.time > flown[i - 1].state.time);
  sim.advance({}, 0.1);
  sim.start("simple", levelFlight()); // another flight
  CHECK(sim.takeSteps().empty());
  for (int i = 0; i < 400; ++i) sim.advance({}, 0.25); // nobody takes them
  flown = sim.takeSteps();
  CHECK(flown.size() <= Simulation::kMaxKept &&
        flown.back().state.time == sim.state().time);
  sim.keepSteps(false);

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
  CHECK(sim.state().velocity == at.velocity);
  // The engine squares the axes up again, which may round the last digit.
  for (int i = 0; i < 3; ++i)
    CHECK(glm::distance(sim.state().axes[i], at.axes[i]) < 1e-6f);
  sim.advance(c, 0.5);
  CHECK(sim.state().time > at.time);
  // And back; an unknown engine leaves the flight as it is.
  sim.switchEngine("simple");
  const AircraftState kept = sim.state();
  CHECK_THROWS(sim.switchEngine("warp"), std::out_of_range);
  CHECK(sim.engine().id == "simple" && sim.state().time == kept.time);
  CHECK(sim.state().position == kept.position);

  // Another aircraft, same place.
  sim.setSetup({Aircraft::Grob, nullptr});
  CHECK(sim.setup().aircraft == Aircraft::Grob);
  CHECK(sim.state().position == kept.position);
  sim.advance(c, 0.1);
  CHECK(sim.state().rpm <= ControlScaling::kLeverMax); // the lever, not RPM
}

constexpr Aircraft kPowered[] = {Aircraft::Extra, Aircraft::Decathlon,
                                 Aircraft::Pitts, Aircraft::Sukhoi};

// The speeds the simple engine's aircraft are rigged for (m/s).
constexpr float kCruise[fu::kAircraftCount] = {75, 55, 70, 80, 28};

float deg(float radians) { return glm::degrees(radians); }
float heading(const AircraftState &s) { // degrees east of north
  return deg(std::atan2(s.axes[1].x, s.axes[1].y));
}

// Runs the simple engine for `seconds` under fixed controls.
void run(SimpleEngine &e, const Controls &c, float seconds) {
  const int n = static_cast<int>(std::lround(seconds / SimpleEngine::kStep));
  for (int i = 0; i < n; ++i) e.step(c, SimpleEngine::kStep);
}
AircraftState fly(Aircraft aircraft, const Controls &c, float seconds,
                  AircraftState start = levelFlight(),
                  std::shared_ptr<const World> world = nullptr) {
  SimpleEngine e;
  e.reset({aircraft, std::move(world)}, start);
  run(e, c, seconds);
  return e.state();
}
// Parked on its wheels at the origin, engine idling.
AircraftState parked(Aircraft aircraft) {
  AircraftState s;
  s.position.z = simpleAircraft(aircraft).gearHeight;
  s.rpm = 600;
  return s;
}

void testSimpleEngine() {
  Controls cruise;
  cruise.throttle = 0.6f;

  // What it is made of: eight wing strips, the tailplane's halves, the fin.
  const SimpleAircraft &extra = simpleAircraft(Aircraft::Extra);
  const std::vector<SimpleSurface> surfaces = simpleSurfaces(extra);
  CHECK(surfaces.size() == 11);
  float wing = 0;
  for (size_t i = 0; i < 8; ++i) wing += surfaces[i].area;
  CHECK_NEAR(wing, extra.wingArea, 1e-4);
  CHECK(surfaces.back().control == SimpleSurface::Rudder);

  // Hands off at the speed and power it is rigged for, it keeps flying:
  // the right way up, near its height, speed and heading.
  for (Aircraft a : fu::kAllAircraft) {
    Controls c = cruise;
    if (isGlider(a)) c.throttle = 1; // airbrakes closed
    AircraftState start = levelFlight(kCruise[aircraftIndex(a)]);
    start.rpm = 600 + 0.6f * 2100;
    const AircraftState s = fly(a, c, 60.f, start);
    CHECK(sound(s) && !s.crashed);
    CHECK(std::abs(s.position.z - 1000.0) < 250);
    CHECK_NEAR(glm::length(s.velocity), kCruise[aircraftIndex(a)],
               0.1 * kCruise[aircraftIndex(a)]);
    CHECK(std::abs(bankRight(s)) < 10 && std::abs(noseUp(s)) < 15);
    CHECK(std::abs(heading(s)) < 30);
    CHECK_NEAR(s.time, 60.0, 1e-3);
  }

  // Each control turns the aircraft the way Controls.h says, and moves the
  // surfaces the way the game counts them.
  Controls c = cruise;
  c.roll = 1;
  AircraftState s = fly(Aircraft::Extra, c, 0.3f);
  CHECK(bankRight(s) > 10 && s.angularVelocity.y > 0 && s.aileron < 0);
  c.roll = -1;
  CHECK(bankRight(fly(Aircraft::Extra, c, 0.3f)) < -10);
  c = cruise;
  c.pitch = 1;
  s = fly(Aircraft::Extra, c, 0.5f);
  CHECK(noseUp(s) > 10 && s.load > 2 * 9.8f && s.elevator > 0);
  c.pitch = -1;
  s = fly(Aircraft::Extra, c, 0.5f);
  CHECK(noseUp(s) < -10 && s.load < 0);
  c = cruise;
  c.rudder = 1;
  s = fly(Aircraft::Extra, c, 1.f);
  CHECK(heading(s) > 2 && s.rudder < 0); // the nose swings east: right
  c.rudder = -1;
  CHECK(heading(fly(Aircraft::Extra, c, 1.f)) < -2);

  // Roll rates: the Extra several times the Decathlon's.
  c = cruise;
  c.roll = 1;
  const float extraRoll =
      deg(fly(Aircraft::Extra, c, 1.f, levelFlight(80)).angularVelocity.y);
  const float decRoll =
      deg(fly(Aircraft::Decathlon, c, 1.f, levelFlight(55)).angularVelocity.y);
  CHECK(extraRoll > 300 && extraRoll < 480);
  CHECK(decRoll > 60 && decRoll < 130);

  // More throttle, more energy; and the engine's speed follows.
  Controls idle, full;
  full.throttle = 1;
  const AircraftState slow = fly(Aircraft::Decathlon, idle, 20.f),
                      fast = fly(Aircraft::Decathlon, full, 20.f);
  const auto energy = [](const AircraftState &st) {
    return 9.8 * st.position.z + 0.5 * glm::dot(st.velocity, st.velocity);
  };
  CHECK(energy(fast) > energy(slow) + 500);
  CHECK(fast.rpm > 2600 && slow.rpm < 700);

  // The glider: about 35:1 clean, much steeper with the airbrakes out.
  Controls closed, open;
  closed.throttle = 1;
  const AircraftState clean =
      fly(Aircraft::Grob, closed, 60.f, levelFlight(28.f));
  const AircraftState braked =
      fly(Aircraft::Grob, open, 60.f, levelFlight(28.f));
  const double sunk = 1000.0 - clean.position.z;
  CHECK(sunk > 30 && sunk < 75); // 0.5 to 1.25 m/s
  CHECK(1000.0 - braked.position.z > 2 * sunk);
  CHECK(clean.rpm == 127 && braked.rpm == 0);

  // Wind: the air's speed, not the ground's, is what the wing feels.
  auto windy = std::make_shared<World>();
  windy->wind = {0.f, -20.f, 0.f}; // a headwind for a northbound aircraft
  SimpleEngine inWind;
  inWind.reset({Aircraft::Extra, windy}, levelFlight(50.f));
  inWind.step(cruise, SimpleEngine::kStep);
  CHECK_NEAR(inWind.state().airspeed, 70, 0.5);

  // Out-of-range input is clamped, not obeyed.
  Controls huge;
  huge.roll = 100;
  huge.throttle = 0.6f;
  c = cruise;
  c.roll = 1;
  CHECK(fly(Aircraft::Extra, huge, 0.3f).axes ==
        fly(Aircraft::Extra, c, 0.3f).axes);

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
  for (Aircraft a : fu::kAllAircraft) {
    const Aircraft other = *fu::aircraftFromIndex((aircraftIndex(a) + 3) %
                                                  int(fu::kAircraftCount));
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

// The stall speeds are the game's model's; the textbook one stalls a little
// slower, so there it still carries 1 g, and not at two thirds of them.
void testEnvelope() {
  for (const Aircraft a : fu::kAllAircraft) {
    const Envelope &e = envelope(a);
    CHECK(e.stallSpeed * 2.5f < e.maxSpeed);
    CHECK(e.minLoad < 0 && e.maxLoad >= -e.minLoad);
    const auto most = [&](float speed) { // g, pulling up at idle
      SimpleEngine engine;
      AircraftSetup setup;
      setup.aircraft = a;
      engine.reset(setup, levelFlight(speed));
      float load = 0;
      Controls c;
      c.throttle = fu::isGlider(a) ? 1.f : 0.f; // the airbrakes closed
      c.pitch = 1;
      for (int i = 0; i < 120; ++i) {
        engine.step(c, SimpleEngine::kStep);
        load = std::max(load, engine.state().load / 9.8f);
      }
      return load;
    };
    CHECK(most(e.stallSpeed) > 1.f);
    CHECK(most(e.stallSpeed * 0.66f) < 1.f);
  }
}

void testSpin() {
  // Slow down with the engine idle, then stick fully back and full rudder:
  // the wing on the rudder's side stalls deeper and the aircraft goes round
  // it. The rudder picks the direction.
  for (Aircraft a : kPowered) {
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
Hammerhead hammerhead(Aircraft aircraft, float rudder) {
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
  const Hammerhead left = hammerhead(Aircraft::Extra, -1.f);
  CHECK(left.reachedVertical);
  CHECK(left.top - left.entry > 350);
  CHECK(left.pivot < 3.f);
  CHECK(left.top - left.after < 25); // it pivots; it doesn't fall out
  CHECK(sound(left.end) && !left.end.crashed && noseUp(left.end) >= 0);
  CHECK(left.end.position.z > left.entry - 200);

  // The Sukhoi's propeller turns the other way, and so does its hammerhead:
  // to the right it pivots, to the left it flops over much later.
  const Hammerhead right = hammerhead(Aircraft::Sukhoi, 1.f);
  const Hammerhead wrong = hammerhead(Aircraft::Sukhoi, -1.f);
  CHECK(right.reachedVertical && right.pivot < 3.f);
  CHECK(right.top - right.after < 25);
  CHECK(wrong.pivot > 1.5f * right.pivot);
  // And the Extra is no slower to its own side than to the other.
  CHECK(left.pivot <= hammerhead(Aircraft::Extra, 1.f).pivot);
}

void testPropeller() {
  Controls full;
  full.throttle = 1;

  // Rigged for cruise: the offsets that hold it straight there are small,
  // and the Sukhoi's are the other way round. The glider needs none.
  const auto trimOf = [](Aircraft a) {
    SimpleEngine e;
    e.reset({a, nullptr}, levelFlight());
    return e.trim();
  };
  for (Aircraft a : {Aircraft::Extra, Aircraft::Decathlon, Aircraft::Pitts}) {
    CHECK(trimOf(a).y > 0.002f && trimOf(a).z > 0.002f);
    CHECK(trimOf(a).y < 0.1f && trimOf(a).z < 0.1f);
  }
  CHECK(trimOf(Aircraft::Sukhoi).y < -0.002f &&
        trimOf(Aircraft::Sukhoi).z < -0.002f);
  CHECK(std::abs(trimOf(Aircraft::Grob).y) < 1e-4f);
  CHECK(std::abs(trimOf(Aircraft::Grob).z) < 1e-4f);

  // Full power from a standstill, feet off the pedals: the swirling wake
  // on the fin swings the Extra, Decathlon and Pitts left, the Sukhoi right.
  for (Aircraft a : kPowered) {
    const AircraftState s = fly(a, full, 6.f, parked(a));
    const float way = a == Aircraft::Sukhoi ? 1.f : -1.f;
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
  CHECK(fly(Aircraft::Extra, full, 1.f, hover).angularVelocity.y <
        -0.05f); // left
  CHECK(fly(Aircraft::Sukhoi, full, 1.f, hover).angularVelocity.y >
        0.05f); // right

  // Gyroscopic precession, with the air taken away so nothing else acts:
  // pitching up, a propeller turning clockwise swings the nose right, the
  // Sukhoi's left, and the glider's nowhere.
  auto vacuum = std::make_shared<World>();
  vacuum->airDensity = 0;
  AircraftState pitching = levelFlight(0.f);
  pitching.angularVelocity = {1.f, 0.f, 0.f};
  pitching.rpm = 2700;
  CHECK(fly(Aircraft::Extra, full, 0.2f, pitching, vacuum).angularVelocity.z <
        -0.01f);
  CHECK(fly(Aircraft::Sukhoi, full, 0.2f, pitching, vacuum).angularVelocity.z >
        0.01f);
  CHECK(fly(Aircraft::Grob, full, 0.2f, pitching, vacuum).angularVelocity.z ==
        0);
  CHECK(sound(fly(Aircraft::Extra, full, 5.f, pitching, vacuum)));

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
  const float extraYaw =
      fly(Aircraft::Extra, full, 0.5f, powered).angularVelocity.z -
      fly(Aircraft::Extra, idle, 0.5f, idling).angularVelocity.z;
  const float sukhoiYaw =
      fly(Aircraft::Sukhoi, full, 0.5f, powered).angularVelocity.z -
      fly(Aircraft::Sukhoi, idle, 0.5f, idling).angularVelocity.z;
  CHECK(extraYaw > 0.03f);   // left
  CHECK(sukhoiYaw < -0.03f); // right
}

void testGround() {
  Controls idle, full;
  full.throttle = 1;

  // Parked on its wheels, it stays where it is, tail down.
  AircraftState s = fly(Aircraft::Extra, idle, 10.f, parked(Aircraft::Extra));
  CHECK(s.onGround && !s.crashed && sound(s));
  CHECK(glm::length(s.velocity) < 0.5f);
  CHECK(std::abs(s.position.z - simpleAircraft(Aircraft::Extra).gearHeight) <
        0.3);
  CHECK(noseUp(s) > 3 && noseUp(s) < 15 && std::abs(bankRight(s)) < 0.5f);
  CHECK_NEAR(s.load, 9.8 * std::cos(glm::radians(noseUp(s))), 0.3);

  // So does one put there standing, whichever way it faces.
  for (Aircraft a : kPowered) {
    const glm::vec3 along(0.6f, -0.8f, 0.f);
    const AircraftState from = standing(a, {10, 20, 0}, along);
    CHECK(std::abs(bankRight(from)) < 0.1f && noseUp(from) > 3);
    s = fly(a, idle, 10.f, from);
    CHECK(s.onGround && !s.crashed && sound(s));
    CHECK(glm::length(s.velocity) < 0.5f); // idling, it creeps
    CHECK(glm::length(s.position - from.position) < 6);
    CHECK(glm::dot(s.axes[1], along) > 0.95f);
  }

  // A take-off, the pilot keeping it straight with the rudder: tail up,
  // then ease it off.
  for (Aircraft a : kPowered) {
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

  // The brakes stop it sooner, straight ahead; one alone turns it that way.
  AircraftState rolling = parked(Aircraft::Extra);
  rolling.velocity = {0.f, 10.f, 0.f};
  Controls both = idle, left = idle;
  both.brakeLeft = both.brakeRight = left.brakeLeft = 1;
  const AircraftState freely = fly(Aircraft::Extra, idle, 3.f, rolling),
                      braked = fly(Aircraft::Extra, both, 3.f, rolling),
                      turned = fly(Aircraft::Extra, left, 1.f, rolling);
  CHECK(!braked.crashed && noseUp(braked) > 0);
  CHECK(glm::length(braked.velocity) < 0.6f * glm::length(freely.velocity));
  CHECK(std::abs(heading(braked)) < 2 && turned.angularVelocity.z > 0.02f);

  // On sloping ground the legs still find it.
  auto slope = std::make_shared<World>();
  slope->groundHeight = [](double, double y) {
    return 100.f + 0.02f * static_cast<float>(y);
  };
  AircraftState onSlope = parked(Aircraft::Extra);
  onSlope.position.z += 100;
  s = fly(Aircraft::Extra, idle, 5.f, onSlope, slope);
  CHECK(s.onGround && !s.crashed);
  CHECK(std::abs(s.position.z - onSlope.position.z) < 0.5);

  // A landing: a gentle touchdown rolls out, a hard one wrecks it.
  AircraftState touchdown = parked(Aircraft::Extra);
  touchdown.position.z += 0.3;
  touchdown.axes =
      glm::mat3_cast(glm::angleAxis(glm::radians(8.f), glm::vec3(1, 0, 0)));
  touchdown.velocity = {0.f, 30.f, -1.f};
  s = fly(Aircraft::Extra, idle, 4.f, touchdown);
  CHECK(s.onGround && !s.crashed && sound(s));
  CHECK(glm::length(s.velocity) < 30 && s.position.y > 50);
  CHECK((s.wheelsDown & 6) == 6 && (s.wheelsMoving & 6) == 6);
  touchdown.velocity.z = -10.f;
  s = fly(Aircraft::Extra, idle, 4.f, touchdown);
  CHECK(s.crashed);

  // Flying into the ground: wrecked, the engine stopped, and the wreck
  // stays on top of the ground and comes to rest.
  AircraftState dive = levelFlight(70.f);
  dive.position.z = 150;
  dive.axes =
      glm::mat3_cast(glm::angleAxis(glm::radians(-40.f), glm::vec3(1, 0, 0)));
  dive.velocity = dive.axes[1] * 70.f;
  SimpleEngine e;
  e.reset({Aircraft::Extra, nullptr}, dive);
  run(e, full, 30.f);
  CHECK(e.state().crashed && e.state().onGround && sound(e.state()));
  CHECK(e.state().rpm == 0);
  CHECK(e.state().position.z > -0.5 && e.state().position.z < 3);
  CHECK(glm::length(e.state().velocity) < 1.f);
  // Unless that is turned off, through the simulation and in flight too.
  EngineRegistry engines;
  registerBuiltinEngines(engines);
  Simulation sim(engines, {Aircraft::Extra, nullptr});
  sim.setBreakups({Breakups::Air::Never, false});
  sim.start(SimpleEngine::kId, dive);
  for (int i = 0; i < 30 * 60; ++i) sim.advance(full, 1 / 60.0);
  CHECK(!sim.state().crashed && sound(sim.state()));
  sim.setBreakups({});
  sim.start(SimpleEngine::kId, dive);
  for (int i = 0; i < 30 * 60; ++i) sim.advance(full, 1 / 60.0);
  CHECK(sim.state().crashed);
  // It stays wrecked, also for the engine that takes it over; a fresh
  // state flies again.
  run(e, full, 5.f);
  CHECK(e.state().crashed && e.state().rpm == 0);
  SimpleEngine next;
  next.reset({Aircraft::Extra, nullptr}, e.state());
  run(next, full, 1.f);
  CHECK(next.state().crashed && next.state().rpm == 0);
  next.reset({Aircraft::Extra, nullptr}, levelFlight());
  run(next, full, 1.f);
  CHECK(!next.state().crashed && next.state().rpm > 2000);

  // A wing tip on the runway at speed is a crash ...
  AircraftState banked = parked(Aircraft::Extra);
  banked.axes =
      glm::mat3_cast(glm::angleAxis(glm::radians(40.f), glm::vec3(0, 1, 0)));
  banked.position.z = 2.0;
  banked.velocity = {0.f, 40.f, 0.f};
  CHECK(fly(Aircraft::Extra, idle, 2.f, banked).crashed);
  // ... but the glider coming to rest on one is not.
  s = fly(Aircraft::Grob, Controls(), 20.f, parked(Aircraft::Grob));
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
std::shared_ptr<fu::Recording> recordSimpleFlight(float seconds) {
  auto rec = std::make_shared<fu::Recording>();
  rec->name = "SYNTH.00";
  rec->aircraft = Aircraft::Extra;
  SimpleEngine e;
  e.reset({Aircraft::Extra, nullptr}, levelFlight());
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
  CHECK_THROWS(ReplayEngine(std::make_shared<fu::Recording>()),
               std::invalid_argument);

  ReplayEngine e(rec);
  CHECK(!e.info().usesControls && e.info().step == 0);
  CHECK(e.state().time == rec->startTime() && !e.finished());
  // It flies the recording whatever the controls say.
  Controls c;
  c.roll = 1;
  for (int i = 0; i < 100; ++i) e.step(c, 0.1f);
  CHECK_NEAR(e.state().time, 10.0, 1e-3);
  const fu::RecordingSample want = rec->at(10.f);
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

// A lively flight is recorded, written to a file's bytes, read and replayed:
// it is where it was flown, also between the samples.
void testRecorder() {
  FlightRecorder recorder;
  recorder.add(levelFlight()); // nothing yet
  CHECK(!recorder.recording() && recorder.seconds() == 0);
  fu::Recording about;
  about.aircraft = Aircraft::Pitts;
  about.area = fu::Recording::kOtherArea;
  about.width = 234;
  about.depth = 108;
  recorder.start(about);
  SimpleEngine e;
  AircraftState from = levelFlight();
  from.time = 12.0; // recorded from the middle of a flight
  e.reset({Aircraft::Pitts, nullptr}, from);
  std::vector<AircraftState> flown;
  for (int i = 0; i < 60 * 120; ++i) {
    recorder.add(e.state());
    flown.push_back(e.state());
    const float t = static_cast<float>(e.state().time);
    Controls c;
    c.roll = 0.35f * std::cos(1.3f * t);
    c.pitch = 0.25f * std::sin(0.8f * t);
    c.rudder = 0.2f * std::sin(0.5f * t);
    c.throttle = 0.8f;
    e.step(c, SimpleEngine::kStep);
  }
  CHECK_NEAR(recorder.seconds(), 60.0, 0.02);
  const fu::Recording made = recorder.stop();
  CHECK(!recorder.recording());
  const auto read = std::make_shared<fu::Recording>(
      fu::Recording::parse(made.write(), "field-1.rec"));
  CHECK(read->area == fu::Recording::kOtherArea && read->width == 234 &&
        read->depth == 108 && read->aircraft == Aircraft::Pitts);
  CHECK(read->startTime() == 0 && read->samples.size() >= 1200 &&
        read->samples.size() <= 1202);
  CHECK_NEAR(read->endTime(), flown.back().time - 12.0, 1e-3);
  ReplayEngine replay(read);
  double off = 0, turned = 0, rolled = 0;
  for (const AircraftState &s : flown) {
    AircraftState at;
    at.time = s.time - 12.0;
    replay.reset({}, at);
    off = std::max(off, glm::length(replay.state().position - s.position));
    for (int k = 0; k < 3; ++k)
      turned = std::max(
          turned, double(glm::length(replay.state().axes[k] - s.axes[k])));
    rolled = std::max(rolled, double(std::abs(s.angularVelocity.y)));
  }
  std::printf("a recorded flight, replayed: at most %.3f m and %.2f degrees "
              "off (it rolls at up to %.0f degrees/s)\n",
              off, turned * 57.3, rolled * 57.3);
  CHECK(off < 0.1 && turned < 0.1 && rolled > 0.5);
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
  fu::Recording empty;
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

  // Every step it takes can be had.
  sim.keepSteps(true);
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  const auto kept = sim.takeSteps();
  CHECK(kept.size() > 2);
  for (size_t i = 1; i < kept.size(); ++i)
    CHECK_NEAR(kept[i].state.time - kept[i - 1].state.time, SimpleEngine::kStep,
               1e-6);
  sim.keepSteps(false);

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
  SimulationThread other(engines, {Aircraft::Grob, nullptr});
  other.start("simple", levelFlight(28.f));
  sim.start("simple", levelFlight());
  CHECK(eventually(
      [&] { return other.state().time > 0.2 && sim.state().time > 0.2; }));
  CHECK(other.state().rpm <= ControlScaling::kLeverMax); // the glider's
  CHECK(sim.state().rpm > 1000);
  CHECK(sound(other.state()) && sound(sim.state()));
} // both threads stop here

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
  applyControlSurfaces(c, Aircraft::Extra, s);
  CHECK_NEAR(s.elevator, 0.5f * controlScaling(Aircraft::Extra).elevator, 1e-6);

  // Hands off, nose-up trim climbs where the untrimmed aircraft holds its
  // height, and nose-down trim dives.
  Controls cruise;
  cruise.throttle = 0.6f;
  AircraftState start = levelFlight(kCruise[aircraftIndex(Aircraft::Extra)]);
  start.rpm = 600 + 0.6f * 2100;
  const double level = fly(Aircraft::Extra, cruise, 10.f, start).position.z;
  cruise.trim = 0.15f;
  const double up = fly(Aircraft::Extra, cruise, 10.f, start).position.z;
  cruise.trim = -0.15f;
  const double down = fly(Aircraft::Extra, cruise, 10.f, start).position.z;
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
  AircraftState start = levelFlight(kCruise[aircraftIndex(Aircraft::Extra)]);
  start.rpm = 600 + 0.6f * 2100;
  const AircraftState level = fly(Aircraft::Extra, c, 5.f, start);
  CHECK_NEAR(level.head.z, -head.up.travel * level.load, 0.002);
  CHECK(std::abs(level.head.x) < 0.002f);
  c.pitch = 1;
  const AircraftState pull = fly(Aircraft::Extra, c, 1.f, level);
  CHECK(pull.load > 2 * g && pull.head.z < -0.02f);
}

// The port of the game's flight model, without the game's parameters: the
// integrator on a body with no air (a fall under g).
void testFu1995() {
  using fufixed::Fixed16;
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

  // On the ground: a made-up aircraft of 100 kg on three wheels, with no air.
  const auto standing = [&](double height, double falling) {
    auto g = std::make_unique<M>();
    auto &p = g->params;
    p.gravity = Fixed16::from(10.0);
    p.inverseMass = Fixed16::from(0.01);
    p.engineInverseInertia = Fixed16::from(1.0);
    p.contactHeight = Fixed16::from(0.2);
    p.contactReach = Fixed16::from(4.0);
    const double points[8][4] = {
        {4, 0, -0.5, 2}, {-0.5, 1, -1, 1}, {-0.5, -1, -1, 1}, {-2, 0, 0, 0},
        {4, 0, 1, 0},    {0, 0, 1, 0},     {0, 4, 0, 0},      {0, -4, 0, 0}};
    for (int k = 0; k < 8; ++k)
      for (int i = 0; i < 4; ++i)
        p.contacts[4 * k + i] = Fixed16::from(points[k][i]);
    g->ground = [](Fixed16, Fixed16) { return Fixed16::from(100.0); };
    g->aeroHook = [](M &a) {
      Fixed16 f[3]{}, t[3]{};
      for (int i = 0; i < 4; ++i) a.aero.q[i] = a.eval.x[3 + i];
      a.undercarriage(f, t);
      a.aero.load = a.params.inverseMass * f[2];
      a.toWorld(f);
      const Fixed16 inverse = Fixed16::from(0.01);
      for (int i = 0; i < 3; ++i) a.force[i] = f[i];
      a.omegaDot[0] = inverse * t[1];
      a.omegaDot[1] = inverse * t[0];
      a.omegaDot[2] = inverse * t[2];
    };
    g->body.s[2].x = Fixed16::from(100.0 + height);
    g->body.s[2].v = Fixed16::from(-falling);
    g->body.q(0).x = Fixed16::from(1.0);
    return g;
  };
  auto still = standing(1.2, 0);
  for (int i = 0; i < 400; ++i) still->step(dt);
  CHECK(still->touching == 7 && !still->sliding &&
        still->failure() == CrashCause::None);
  CHECK(std::abs(still->body.s[2].v.value()) < 0.01);
  CHECK(still->body.s[2].x.value() > 100.3 && still->body.s[2].x.value() < 101);
  // Upright: the wheels are all as far down under its middle.
  CHECK(std::abs(still->body.q(1).x.value()) < 0.01 &&
        std::abs(still->body.q(2).x.value()) < 0.03);
  // The brakes stop it; one alone turns it.
  const auto roll = [&](bool left, bool right) {
    auto g = standing(1.1, 0);
    g->body.s[0].v = Fixed16::from(-5.0); // nose first
    g->brakeLeft = left, g->brakeRight = right;
    for (int i = 0; i < 60; ++i) g->step(dt);
    return g;
  };
  CHECK(roll(true, true)->body.s[0].v.value() >
        roll(false, false)->body.s[0].v.value() + 1);
  CHECK(roll(true, false)->omega[2].value() > 0.01 &&
        roll(false, true)->omega[2].value() < -0.01);
  // The game limits a wheel's speed east-west and north-south apart, so at
  // 30 m/s a wheel's drag pulls it aside on a runway that runs otherwise;
  // limited along the nose instead, it rolls as it does east-west.
  const auto rolled = [&](double degrees, bool alongNose) {
    const double angle = glm::radians(degrees), c = std::cos(angle),
                 s = std::sin(angle);
    auto g = standing(1.1, 0);
    g->limitAlongNose = alongNose;
    g->body.q(0).x = Fixed16::from(std::cos(angle / 2));
    g->body.q(3).x = Fixed16::from(std::sin(angle / 2));
    g->body.s[0].v = Fixed16::from(-30.0 * c);
    g->body.s[1].v = Fixed16::from(-30.0 * s);
    for (int i = 0; i < 30; ++i) g->step(dt);
    const double x = g->body.s[0].x.value(), y = g->body.s[1].x.value();
    return glm::dvec2(-x * c - y * s, x * s - y * c); // ahead, to the side
  };
  const glm::dvec2 east = rolled(0, false);
  CHECK(std::abs(east.y) < 0.05);
  CHECK(std::abs(rolled(29, false).y) > 0.2);
  for (const double degrees : {0., 29., 61., 118., 205., 330.})
    CHECK(glm::length(rolled(degrees, true) - east) < 0.05);

  // Coming down on its nose at 50 m/s wrecks it and stops the engine; out of
  // reach of the ground nothing touches.
  auto dive = standing(3, 50);
  dive->body.q(0).x = dive->body.q(2).x = Fixed16::from(std::sqrt(0.5));
  bool wrecked = false;
  for (int i = 0; i < 10 && !wrecked; ++i) {
    dive->step(dt);
    wrecked = dive->failure() == CrashCause::Ground;
  }
  CHECK(wrecked);
  auto high = standing(9, 0);
  high->step(dt);
  CHECK(!high->touching && high->failure() == CrashCause::None);

  // In the air the load and the airspeed break it, past the margin the game
  // gives its limits: 1.8 times 10 g or -5 g, and 0.86 x 1.8 x 200 mph.
  high->params.limits[0] = Fixed16::from(10.0);
  high->params.limits[1] = Fixed16::from(-5.0);
  high->params.limits[2] = Fixed16::from(200.0);
  const auto broken = [&](double load, double speed) {
    high->aero.load = Fixed16::from(load * 9.8);
    high->aero.air[0] = Fixed16::from(speed);
    return high->failure();
  };
  CHECK(broken(17.8, 138) == CrashCause::None);
  CHECK(about(float(high->loadShare().value()), 17.8f / 18, 0.01f));
  CHECK(
      about(float(high->speedShare().value()), 138 * 2.2306f / 309.6f, 0.01f));
  CHECK(broken(18.2, 60) == CrashCause::Load);
  CHECK(broken(-8.8, 60) == CrashCause::None);
  CHECK(broken(-9.2, 60) == CrashCause::Load);
  CHECK(broken(1, 140) == CrashCause::Airspeed);
  high->strict = true; // 1.5 times
  CHECK(broken(14.8, 60) == CrashCause::None);
  CHECK(broken(15.2, 60) == CrashCause::Load);
  CHECK(broken(1, 117) == CrashCause::Airspeed);
  high->aircraft = Aircraft::Sukhoi; // 1.3 times
  CHECK(broken(12.8, 60) == CrashCause::None);
  CHECK(broken(13.2, 60) == CrashCause::Load);
  high->aircraft = Aircraft::Extra;
  high->strict = false;
  // It then turns at least a little, and keeps turning as it did.
  high->setBodyRates({Fixed16::from(1.0), Fixed16::from(-0.1), Fixed16{}});
  high->tumble();
  const auto turning = high->bodyRates();
  CHECK(about(float(turning[0].value()), 1.f, 0.01f) &&
        about(float(turning[1].value()), -0.5f, 0.01f) &&
        about(float(turning[2].value()), 0.1f, 0.01f));

  // Without a parameters file the engine says so and does not fly.
  fuengine::Fu1995Engine::setParametersFile("/nonexistent/fu1995.params");
  fuengine::Fu1995Engine engine;
  engine.reset({}, levelFlight());
  CHECK(engine.state().crashed && !engine.parametersError().empty());
  fuengine::Fu1995Engine::setParametersFile("");
}

// Following set-up code, on a made-up piece of it. With the player's own
// FLIGHT.EXE ($FU_DATA) and a file made from a memory dump ($FU1995_PARAMS),
// also that both give the same parameters.
void testFu1995Ground() {
  if (!std::getenv("FU_DATA") && !std::getenv("FU1995_PARAMS")) return;
  if (const char *data = std::getenv("FU_DATA"))
    Fu1995Engine::setGame(fu::GameFiles(data));
  constexpr float kStep = Fu1995Engine::kStepRaw / 65536.f;
  const glm::vec3 north(0.f, 1.f, 0.f);

  // Over 32,768 m from the corner, where the model's numbers end, it flies
  // to the bit as it does near it: over the same hills, 32,768 m further on.
  for (const double side : {1., -1.}) {
    const auto flight = [&](double from) {
      const auto world = std::make_shared<World>();
      world->groundHeight = [from](double x, double y) {
        return float(100 + 20 * std::sin((std::abs(x) - from) / 64) +
                     10 * std::sin((std::abs(y) - from) / 128));
      };
      AircraftState s = levelFlight(60.f);
      s.position = {side * (from + 0.25), -side * (from + 0.5), 400};
      s.velocity = glm::vec3(side, -side, 0) * 42.f;
      s.axes[1] = glm::normalize(glm::vec3(side, -side, 0));
      s.axes[2] = {0, 0, 1};
      s.axes[0] = glm::cross(s.axes[1], s.axes[2]);
      auto e = std::make_unique<Fu1995Engine>();
      e->reset({Aircraft::Extra, world}, s);
      return e;
    };
    const auto near = flight(100), far = flight(32668);
    const glm::dvec3 apart(side * 32568, -side * 32568, 0);
    Controls c;
    c.throttle = 0.8f;
    bool same = true;
    for (int i = 0; i < int(14 / kStep); ++i) {
      c.pitch = 0.02f, c.roll = i % 200 < 20 ? 0.1f : 0.f;
      near->step(c, kStep), far->step(c, kStep);
      const AircraftState &a = near->state(), &b = far->state();
      same = same && b.position - a.position == apart && a.axes == b.axes &&
             a.velocity == b.velocity && a.load == b.load;
    }
    CHECK(same && !far->state().crashed);
    CHECK(std::abs(far->state().position.x) > 33000);
    CHECK(far->origin() != near->origin());
  }

  for (const Aircraft a : kPowered) {
    Fu1995Engine e;
    e.reset({a, nullptr}, standing(a, {10, 20, 0}, north));
    const AircraftState from = e.state();
    CHECK(from.onGround && !from.crashed && from.time == 0);
    CHECK(noseUp(from) > 3 && noseUp(from) < 15 &&
          std::abs(bankRight(from)) < 1);
    CHECK(glm::length(from.position - glm::dvec3(10, 20, 0)) < 5);
    // Parked, it stays, but for the creep it has in the game: the drag of the
    // braked wheels goes with their speed, and the propeller idles.
    for (int i = 0; i < 300; ++i) e.step({}, kStep);
    CHECK(e.state().onGround && !e.state().crashed);
    CHECK(glm::length(e.state().velocity) < 0.3f);

    // Off it goes, kept straight, and pulled up at speed.
    Controls c;
    c.throttle = 1;
    double left = -1;
    float trim = 0.1f;
    for (int i = 0; i < int(30 / kStep); ++i) {
      const AircraftState &s = e.state();
      c.rudder = std::clamp(-0.05f * heading(s) + 1.f * s.angularVelocity.z,
                            -1.f, 1.f);
      c.roll = std::clamp(-0.03f * bankRight(s), -1.f, 1.f);
      const bool climb = glm::length(s.velocity) > 38;
      const float error = (climb ? 12.f : 2.f) - noseUp(s);
      if (climb) trim += 0.01f * error * kStep;
      c.pitch = std::clamp(trim + 0.03f * error - 0.3f * s.angularVelocity.x,
                           -0.6f, 0.6f);
      e.step(c, kStep);
      if (left < 0 && e.state().position.z > 5) left = e.state().position.y;
    }
    const AircraftState &up = e.state();
    std::printf("%s: takes off in %.0f m, after 30 s %.0f m high%s\n",
                fu::aircraftName(a), left - 20, up.position.z,
                up.crashed ? ", crashed" : "");
    CHECK(left > 0 && !up.crashed && !up.onGround && up.position.z > 30);
    CHECK(up.wheelsDown == 0 && up.wheelsMoving == 0);
  }

  // A gentle touchdown rolls out, sooner with the brakes; a hard one, or one
  // on its back, wrecks it.
  const auto land = [&](float down, bool brakes, bool inverted = false) {
    AircraftState s = standing(Aircraft::Decathlon, {0, 0, 0}, north);
    s.position.z += 0.3;
    s.velocity = {0.f, 25.f, -down};
    if (inverted) s.axes = glm::mat3(-s.axes[0], s.axes[1], -s.axes[2]);
    Fu1995Engine e;
    e.reset({Aircraft::Decathlon, nullptr}, s);
    Controls c;
    for (int i = 0; i < 300 && !e.state().crashed; ++i) {
      const AircraftState &now = e.state();
      c.pitch = 0.3f;
      c.rudder =
          std::clamp(-0.05f * heading(now) + now.angularVelocity.z, -1.f, 1.f);
      c.brakeLeft = c.brakeRight = brakes && i > 60;
      e.step(c, kStep);
    }
    std::printf("down at %.1f m/s%s%s: %s, %.1f m/s, %.0f m\n", down,
                brakes ? ", brakes" : "", inverted ? ", inverted" : "",
                e.state().crashed ? "wrecked" : "rolls out",
                glm::length(e.state().velocity), e.state().position.y);
    return e.state();
  };
  // In the air too much g or speed breaks it, in the game's order: the Grob
  // takes least of both. Below that it only complains.
  using Air = Breakups::Air;
  const auto dash = [&](Aircraft a, float speed, float pitch,
                        Air air = Air::Normal) {
    AircraftState s = levelFlight(speed);
    s.position.z = 1500;
    Fu1995Engine e;
    e.setBreakups({air, true});
    e.reset({a, nullptr}, s);
    Controls c;
    c.throttle = 1;
    c.pitch = pitch;
    float load = 0, fast = 0;
    for (int i = 0; i < 60 && !e.state().crashed; ++i) {
      e.step(c, kStep);
      load = std::max(load, e.state().loadShare);
      fast = std::max(fast, e.state().speedShare);
    }
    std::printf("%s at %.0f m/s, stick %.1f: %s; load %.2f, speed %.2f\n",
                fu::aircraftName(a), speed, pitch,
                e.state().crashed ? fuengine::crashText(e.state().cause)
                                  : "whole",
                load, fast);
    return e.state();
  };
  CHECK(!dash(Aircraft::Grob, 45, 0).crashed);
  CHECK(dash(Aircraft::Grob, 100, 0).cause == CrashCause::Airspeed);
  CHECK(!dash(Aircraft::Extra, 100, 0).crashed);
  CHECK(dash(Aircraft::Extra, 170, 0).cause == CrashCause::Airspeed);
  const AircraftState torn = dash(Aircraft::Decathlon, 115, 1);
  CHECK(torn.cause == CrashCause::Load && torn.position.z > 1000);
  CHECK(dash(Aircraft::Extra, 145, 0, Air::Strict).cause ==
        CrashCause::Airspeed);
  CHECK(!dash(Aircraft::Extra, 145, 0).crashed);
  CHECK(!dash(Aircraft::Extra, 170, 0, Air::Never).crashed);
  CHECK(!dash(Aircraft::Decathlon, 115, 1, Air::Never).crashed);
  CHECK(torn.rpm == 0 && torn.airspeed == 0 && torn.loadShare == 0);

  // With break-ups turned off nothing wrecks it, however it hits the ground,
  // and it stays there in one piece. In the air it still breaks.
  for (const Aircraft a : fu::kAllAircraft)
    for (const float down : {10.f, 45.f, 90.f}) {
      AircraftState s = levelFlight(70.f);
      s.position.z = 60;
      s.axes = glm::mat3_cast(
          glm::angleAxis(glm::radians(-down), glm::vec3(1, 0, 0)) *
          glm::angleAxis(glm::radians(down), glm::vec3(0, 1, 0)));
      s.velocity = s.axes[1] * 70.f;
      Fu1995Engine e;
      e.setBreakups({Air::Never, false});
      e.reset({a, nullptr}, s);
      bool sound = true;
      double lowest = 1e9, fastest = 0, farthest = 0;
      for (int i = 0; i < int(40 / kStep); ++i) {
        e.step({}, kStep);
        const AircraftState &now = e.state();
        sound = sound && !now.crashed &&
                std::abs(glm::determinant(now.axes) - 1) < 0.01f;
        lowest = std::min(lowest, now.position.z);
        fastest = std::max(fastest, double(glm::length(now.velocity)));
        farthest = std::max(farthest, glm::length(now.position));
      }
      std::printf("%s into the ground at %.0f deg: down to %.1f m, up to "
                  "%.0f m/s, %.0f m away, then %.1f m/s at %.1f m\n",
                  fu::aircraftName(a), down, lowest, fastest, farthest,
                  glm::length(e.state().velocity), e.state().position.z);
      CHECK(sound && lowest > -3 && fastest < 200 && farthest < 3000);
    }

  const AircraftState freely = land(0.5f, false), braked = land(0.5f, true);
  CHECK(!freely.crashed && !braked.crashed);
  CHECK(freely.wheelsDown == 7 && freely.wheelsMoving == 7);
  CHECK(braked.position.y < freely.position.y);
  CHECK(land(20.f, false).crashed);
}

void testFu1995SetUp() {
  namespace fu1995 = fuengine::fu1995;
  const auto run = [](const fu::Bytes &code, uint32_t shift = 0) {
    fu1995::Globals g{{0x150000, 0x28000}};
    fu1995::follow({[&](uint32_t address, size_t size) {
                      return fu::subspan(code, address - 0x10000, size);
                    },
                    shift},
                   0x10000, 0, g);
    return g;
  };
  const auto g = run(
      {
          0x53,                               // push ebx
          0xBB, 0x00, 0x00, 0x03, 0x00,       // mov ebx, 3.0
          0xA1, 0x00, 0x10, 0x15, 0x00,       // mov eax, [0x150000]
          0x89, 0xC2,                         // mov edx, eax
          0xC1, 0xFA, 0x10,                   // sar edx, 16
          0xC1, 0xE0, 0x10,                   // shl eax, 16
          0xF7, 0xFB,                         // idiv ebx
          0xA3, 0x04, 0x10, 0x15, 0x00,       // mov [0x150004], eax
          0xBA, 0x00, 0x80, 0xFF, 0xFF,       // mov edx, -0.5
          0xF7, 0xEA,                         // imul edx
          0x0F, 0xAC, 0xD0, 0x10,             // shrd eax, edx, 16
          0x89, 0x05, 0x08, 0x10, 0x15, 0x00, // mov [0x150008], eax
          0x31, 0xDB,                         // xor ebx, ebx
          0x29, 0xC3,                         // sub ebx, eax
          0x89, 0x1D, 0x0C, 0x10, 0x15, 0x00, // mov [0x15000C], ebx
          0x5B,                               // pop ebx
          0xC3,                               // ret
      },
      0x1000);
  CHECK(g.at(0x150004) == 0xD555); // 2.5 / 3
  CHECK(g.at(0x150008) == -0x6AAB && g.at(0x15000C) == 0x6AAB);
  using fu::FormatError;
  CHECK_THROWS(run({0xCC}), FormatError);                // unknown
  CHECK_THROWS(run({0xA1, 4, 0, 0x15, 0}), FormatError); // not set yet
  CHECK_THROWS(run({0x53}), FormatError);                // runs off the end
  CHECK_THROWS(run({0xE8, 0, 0, 0, 0}), FormatError);    // an unknown call
  CHECK_THROWS(fu1995::parametersFile(fu::Bytes(100)), FormatError);

  // The Windows edition's way: by the stack, dividing with a check for what
  // doesn't fit, and at its own addresses, which become the DOS edition's.
  const auto runWindows = [](const fu::Bytes &code) {
    fu1995::Globals w;
    fu1995::follow({[&](uint32_t address, size_t size) {
                      return fu::subspan(code, address - 0x10000, size);
                    },
                    0, fu1995::Edition::Windows},
                   0x10000, 0, w);
    return w;
  };
  const auto divide = [&](uint8_t by) {
    return runWindows({
        0x83, 0xEC, 0x08,                               // sub esp, 8
        0xC7, 0x44, 0x24, 0x04, 0x00, 0x80, 0x02, 0x00, // mov [esp + 4], 2.5
        0x8D, 0x44, 0x24, 0x04,                         // lea eax, [esp + 4]
        0x89, 0x04, 0x24,                               // mov [esp], eax
        0x8B, 0x04, 0x24,                               // mov eax, [esp]
        0x8B, 0x00,                                     // mov eax, [eax]
        0xBB, by,   0x00, by,   0x00,                   // mov ebx, by
        0x53,                                           // push ebx
        0x89, 0xC2,                                     // mov edx, eax
        0xC1, 0xFA, 0x0F,                               // sar edx, 15
        0xC1, 0xE0, 0x10,                               // shl eax, 16
        0x85, 0xDB,                                     // test ebx, ebx
        0x52,                                           // push edx
        0x79, 0x02,                                     // jns
        0xF7, 0xDB,                                     // neg ebx
        0x85, 0xD2,                                     // test edx, edx
        0x79, 0x02,                                     // jns
        0xF7, 0xDA,                                     // neg edx
        0x39, 0xD3,                                     // cmp ebx, edx
        0x5A,                                           // pop edx
        0x5B,                                           // pop ebx
        0x77, 0x07,                                     // ja
        0xB8, 0xFF, 0xFF, 0xFF, 0x7F,                   // mov eax, 0x7fffffff
        0xEB, 0x04,                                     // jmp
        0xD1, 0xFA,                                     // sar edx, 1
        0xF7, 0xFB,                                     // idiv ebx
        0xA3, 0x84, 0x21, 0x5D, 0x00,                   // mov [0x5D2184], eax
        0xA3, 0x00, 0x00, 0x50, 0x00,                   // mov [0x500000], eax
        0x83, 0xC4, 0x08,                               // add esp, 8
        0xC3,                                           // ret
    });
  };
  const auto w = divide(2); // by 2.00003
  CHECK(w.size() == 2 && w.at(0x19D63C) == 0x13FFE &&
        w.at(0x500000) == 0x13FFE);
  CHECK(divide(0).at(0x19D63C) == 0x7FFFFFFF);
  CHECK_THROWS(runWindows({0x8B, 0x04, 0x24}), FormatError); // never put there
  CHECK_THROWS(runWindows({0x77, 0x00}), FormatError);       // nothing compared

  // The DOS edition of 1996 has its own addresses too.
  const fu::Bytes store{0xB8, 0x01, 0x00, 0x00, 0x00, // mov eax, 1
                        0xA3, 0x14, 0xF8, 0x19, 0x00, // mov [0x19F814], eax
                        0xC3};                        // ret
  fu1995::Globals later;
  fu1995::follow({[&](uint32_t address, size_t size) {
                    return fu::subspan(store, address - 0x10000, size);
                  },
                  0, fu1995::Edition::Dos1996},
                 0x10000, 0, later);
  CHECK(later.size() == 1 && later.at(0x19D63C) == 1);

  // Damaged files are refused.
  fu::Bytes file{'F', 'U', '1', '9', '9', '5', 'P', '1', 1, 0, 0, 0,
                 0,   0,   0,   0,   2,   0,   0,   0,   9, 9, 9, 9};
  auto p = std::make_unique<fu1995::Parameters<fufixed::Fixed16>>();
  std::string why;
  const auto parse = [&](Aircraft aircraft) {
    return Fu1995Engine::parseParameters(file, "file", aircraft, *p, &why);
  };
  CHECK(!parse(Aircraft::Extra) && why == "file: cut short");
  file[16] = 1;
  CHECK(!parse(Aircraft::Extra) &&
        why == "file: written for another version of the port");
  CHECK(!parse(Aircraft::Pitts) && why.find("has no") != std::string::npos);
  file[0] = 'X';
  CHECK(!parse(Aircraft::Extra) && why == "file: not a parameters file");

  const char *data = std::getenv("FU_DATA");
  if (!data) return;
  const fu::GameFiles files(data);
  const auto exe = files.find("FLIGHT.EXE");
  CHECK(exe.has_value());
  if (!exe) return;
  const fu::Bytes made = fu1995::parametersFile(files.read(*exe));
  if (const char *dumped = std::getenv("FU1995_PARAMS"))
    CHECK(made == fu::readFile(dumped));
  // The engine takes them from memory and flies.
  Fu1995Engine::setGame(files);
  for (const Aircraft aircraft : fu::kAllAircraft) {
    fu1995::Parameters<fufixed::Fixed16> p;
    CHECK(Fu1995Engine::parseParameters(made, "made", aircraft, p));
    CHECK(p.inverseMass.raw() > 0);
  }
  if (std::getenv("FU1995_PARAMS")) return; // it would take that file
  Fu1995Engine engine;
  engine.reset({}, levelFlight());
  for (int i = 0; i < 30; ++i) engine.step({}, 0.03f);
  CHECK(!engine.state().crashed && engine.parametersError().empty());
}

// The pieces of a wrecked aircraft: they start where they were in it, part, and
// come to rest on the ground.
void testWreckage() {
  AircraftState s = levelFlight(40.f); // north
  s.position = {40000.25, -50000.5, 150};
  s.angularVelocity = {0.5f, 0.f, 0.1f};
  s.crashed = true;
  auto world = std::make_shared<World>();
  world->groundHeight = [](double x, double) {
    return x > 39000 ? 100.f : 0.f;
  };
  // Aft, right, up: a wing on each side and the tail.
  const std::vector<Wreckage::Part> parts = {{{0.6f, 2.f, 0.1f}, {0, 2, 0}},
                                             {{0.6f, 2.f, 0.1f}, {0, -2, 0}},
                                             {{1.f, 0.4f, 0.8f}, {4, 0, 0.5f}}};
  Wreckage w;
  CHECK(w.empty() && w.advance(1) == 0);
  w.start(parts, s, world);
  CHECK(w.pieces().size() == 3 && w.time() == 0);
  const auto apart = [&](int i) { return w.pieces()[i].position - s.position; };
  CHECK(glm::length(apart(0) - glm::dvec3(2, 0, 0)) < 0.01);
  CHECK(glm::length(apart(1) - glm::dvec3(-2, 0, 0)) < 0.01);
  CHECK(glm::length(apart(2) - glm::dvec3(0, -4, 0.5)) < 0.01);
  CHECK(glm::length(w.pilots().position - s.position) < 0.01);
  CHECK(glm::length(w.pieces()[0].axes[1] - s.axes[1]) < 0.01f);
  const float together = w.spread();
  w.advance(1);
  CHECK(about(float(w.time()), 1.f, 1e-4f) && w.spread() > together);
  CHECK(w.middle().y > s.position.y + 30 && w.middle().z < 149);
  int knocks = 0;
  for (int i = 0; i < 60 * 40; ++i) knocks += w.advance(1 / 60.0);
  CHECK(knocks > 0);
  const glm::dvec3 rest = w.middle();
  for (const Wreckage::Piece &p : w.pieces())
    CHECK(p.position.z > 99.5 && p.position.z < 104);
  w.advance(5);
  CHECK(glm::length(w.middle() - rest) < 0.5);
  w.clear();
  CHECK(w.empty());
}

// Lift for one kilometre east of the origin.
class Lift : public fuweather::Weather {
public:
  const fuweather::WeatherInfo &info() const override {
    static const fuweather::WeatherInfo info{"lift", "", ""};
    return info;
  }
  void reset(const fuweather::Place &, const fuweather::Conditions &) override {
  }
  glm::vec3 air(const glm::dvec3 &p) const override {
    return {0.f, 0.f, p.x >= 0 && p.x < 1000 ? 5.f : 0.f};
  }
  std::vector<fuweather::Thermal> thermals(const glm::dvec2 &) const override {
    return {};
  }
};

void testWeather() {
  // The glider climbs in the lift and sinks without it, whether the weather
  // comes before the flight or in it, and through a change of engines.
  EngineRegistry engines;
  registerBuiltinEngines(engines);
  Controls closed;
  closed.throttle = 1;
  const auto climbed = [&](Simulation &sim, int seconds) {
    const double before = sim.state().position.z;
    for (int i = 0; i < seconds * 60; ++i) sim.advance(closed, 1 / 60.0);
    return sim.state().position.z - before;
  };
  Simulation sim(engines, {Aircraft::Grob, nullptr});
  AircraftState start = levelFlight(28.f);
  start.position.x = 500;
  sim.start(SimpleEngine::kId, start);
  CHECK(climbed(sim, 30) < -10);
  sim.setWeather(std::make_shared<Lift>());
  CHECK(climbed(sim, 30) > 80);
  sim.switchEngine(SimpleEngine::kId);
  CHECK(climbed(sim, 30) > 80);
  sim.setWeather(nullptr);
  climbed(sim, 10); // it settles
  CHECK(climbed(sim, 30) < -10);
  sim.setWeather(std::make_shared<Lift>());
  sim.start(SimpleEngine::kId, start);
  CHECK(climbed(sim, 30) > 80);
}

// A tow plane that waits 5 s, 35 m north of the glider, and then speeds up to
// `speed` within 20 s; then it climbs at 2 m/s. 90 s in all.
std::shared_ptr<const fu::Recording> madeUpTow(float speed = 30) {
  constexpr float kWait = 5, kRun = 20, kEvery = 0.05f;
  auto r = std::make_shared<fu::Recording>();
  r->aircraft = Aircraft::Decathlon;
  glm::vec3 at(0, 35, 1);
  for (int i = 0; i <= int(90 / kEvery); ++i) {
    const float t = static_cast<float>(i) * kEvery;
    fu::RecordingSample s;
    s.time = t;
    s.velocity = {0, speed * std::clamp((t - kWait) / kRun, 0.f, 1.f),
                  t > kWait + kRun ? 2.f : 0.f};
    s.axes[0] = {1, 0, 0};
    s.axes[1] = {0, 1, 0};
    s.axes[2] = {0, 0, 1};
    s.position = at;
    at += s.velocity * kEvery;
    r->samples.push_back(s);
  }
  return r;
}

// Holds the glider behind the tow plane: wings level, 1 m over it.
Controls behind(const AircraftState &s, const fu::Recording &plane) {
  const fu::RecordingSample p = plane.at(static_cast<float>(s.time));
  const float sink = p.velocity.z - s.velocity.z,
              low = p.position.z + 1 - static_cast<float>(s.position.z);
  Controls c;
  c.pitch = std::clamp(0.03f * low + 0.1f * sink - 0.3f * s.angularVelocity.x,
                       -1.f, 1.f);
  c.roll = std::clamp(-0.05f * bankRight(s), -1.f, 1.f);
  return c;
}

void testTow() {
  // The rope alone (0x11A10), the glider south of the tow plane: nothing at its
  // full length, a pull back to it from nearer, and none from further on.
  using M = fu1995::Model<float>;
  const auto rope = [](float length, float apart) {
    const float way[3] = {0, -length, 0}, speed[3] = {0, -apart, 0};
    return M::ropeForce(way, speed);
  };
  CHECK_NEAR(rope(50, 0), 0, 1e-5);
  CHECK_NEAR(rope(40, 0), -0.5, 1e-5);
  CHECK(rope(60, 0) == 0);
  CHECK_NEAR(rope(50, 1), -std::sqrt(160.), 1e-4); // moving apart: 632 in all
  CHECK(rope(50, -1) == 0);

  const auto world = std::make_shared<World>();
  const auto plane = madeUpTow();
  EngineRegistry engines;
  registerBuiltinEngines(engines);
  const auto start = [&](Simulation &sim) {
    AircraftState s =
        standing(Aircraft::Grob, {0, 0, 0}, glm::vec3(0.f, 1.f, 0.f));
    s.towed = true;
    sim.start(SimpleEngine::kId, s);
  };
  const auto fly = [&](Simulation &sim, double until) {
    while (sim.state().time < until && !sim.state().crashed)
      sim.advance(behind(sim.state(), *plane), 1 / 60.0);
  };

  // Towed off the ground, until the recording ends.
  Simulation sim(engines, {Aircraft::Grob, world});
  sim.setTow(plane);
  start(sim);
  fly(sim, 4);
  CHECK(sim.state().towed && std::abs(sim.state().position.y) < 3);
  fly(sim, 80);
  CHECK(sim.state().towed && !sim.state().onGround && !sim.state().crashed);
  CHECK(sim.state().position.z > 60);
  CHECK_NEAR(sim.state().velocity.y, 30, 2);
  fly(sim, 91);
  CHECK(!sim.state().towed && !sim.state().crashed);
  // From the start again, it is on the rope again.
  start(sim);
  CHECK(sim.state().towed);
  // Let go, it stays free, and slows down.
  fly(sim, 40);
  CHECK(sim.state().towed);
  sim.setTow(nullptr);
  fly(sim, 60);
  CHECK(!sim.state().towed && sim.state().velocity.y < 28);

  // Without a tow plane there is nothing to hang on.
  start(sim);
  fly(sim, 10);
  CHECK(!sim.state().towed && glm::length(sim.state().velocity) < 0.5f);

  // A glider that drifts away sideways at 30 m/s breaks it.
  sim.setTow(plane);
  AircraftState across = levelFlight(30.f);
  across.position = {-60, 35, 1};
  across.velocity = {-30, 5, 0};
  across.time = 0;
  across.towed = true;
  sim.start(SimpleEngine::kId, across);
  fly(sim, 0.1);
  CHECK(!sim.state().towed && !sim.state().crashed);
}

// The same behind the game's own glider.
void testFu1995Tow() {
  if (!std::getenv("FU_DATA") && !std::getenv("FU1995_PARAMS")) return;
  if (const char *data = std::getenv("FU_DATA"))
    Fu1995Engine::setGame(fu::GameFiles(data));
  const auto plane = madeUpTow();
  Fu1995Engine e;
  e.setTow(plane);
  AircraftState s =
      standing(Aircraft::Grob, {0, 0, 0}, glm::vec3(0.f, 1.f, 0.f));
  s.towed = true;
  e.reset({Aircraft::Grob, std::make_shared<World>()}, s);
  CHECK(e.state().towed);
  constexpr float kStep = Fu1995Engine::kStepRaw / 65536.f;
  while (e.state().time < 60 && !e.state().crashed)
    e.step(behind(e.state(), *plane), kStep);
  CHECK(e.state().towed && !e.state().onGround && !e.state().crashed);
  CHECK(e.state().position.z > 40);
  e.setTow(nullptr);
  e.step({}, kStep);
  CHECK(!e.state().towed);
}

} // namespace
} // namespace fuengine

int main() {
  using namespace fuengine;
  testEnvelope();
  testControls();
  testKeyboard();
  testAnalog();
  testSticks();
  testState();
  testRegistry();
  testSimulation();
  testSimpleEngine();
  testSpin();
  testHammerhead();
  testPropeller();
  testGround();
  testReplay();
  testRecorder();
  testValidation();
  testThread();
  testFu1995();
  testFu1995SetUp();
  testFu1995Ground();
  testWreckage();
  testHead();
  testTrim();
  testWeather();
  testTow();
  testFu1995Tow();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("fuview_engine: all checks passed\n");
  return 0;
}
