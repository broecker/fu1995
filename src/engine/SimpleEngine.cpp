#include "fuengine/SimpleEngine.h"

#include <algorithm>
#include <cmath>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include "fuengine/Fu1995Model.h"

namespace fuengine {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kDeg = kPi / 180.f;

// Rough published figures (weights, wing areas, spans, engine power) and
// textbook estimates for the rest. Tuned only as far as flying plausibly.
const SimpleAircraft kAircraft[fu::kAircraftCount] = {
    {
        .name = "Extra 300S",
        .mass = 820,
        .inertia = {1200, 660, 1700},
        .wingArea = 10.4f,
        .span = 7.5f,
        .wingAhead = 0.10f,
        .wingHeight = 0.f,
        .dihedral = 0.5f * kDeg,
        .liftSlope = 4.6f,
        .liftZero = 0.f,
        .stallAngle = 16 * kDeg,
        .dragInduced = 0.074f,
        .aileronPower = 0.28f, // about 400 degrees a second
        .tailArm = 4.0f,
        .tailArea = 2.6f,
        .finArea = 1.5f,
        .finHeight = 0.6f,
        .elevatorPower = 0.40f,
        .rudderPower = 0.45f,
        .bodyDrag = 0.21f,
        .sideArea = 5.f,
        .airbrakeDrag = 0.f,
        .power = 224e3f, // 300 hp
        .staticThrust = 4000,
        .propRadius = 1.0f,
        .propInertia = 1.2f,
        .propDirection = 1,
        .gearHeight = 1.2f,
        .gearTrack = 1.8f,
        .mainsAhead = 0.5f,
        .tailHeight = 0.45f,
    },
    {
        .name = "Decathlon",
        .mass = 816,
        .inertia = {1500, 1400, 2700},
        .wingArea = 15.7f,
        .span = 9.75f,
        .wingAhead = 0.12f,
        .wingHeight = 0.7f, // a high wing
        .dihedral = 1 * kDeg,
        .liftSlope = 4.7f,
        .liftZero = 0.2f,
        .stallAngle = 15 * kDeg,
        .dragInduced = 0.066f,
        .aileronPower = 0.12f, // about 90 degrees a second
        .tailArm = 4.4f,
        .tailArea = 2.9f,
        .finArea = 1.5f,
        .finHeight = 0.6f,
        .elevatorPower = 0.35f,
        .rudderPower = 0.35f,
        .bodyDrag = 0.41f,
        .sideArea = 6.f,
        .airbrakeDrag = 0.f,
        .power = 134e3f, // 180 hp
        .staticThrust = 2400,
        .propRadius = 0.94f,
        .propInertia = 0.9f,
        .propDirection = 1,
        .gearHeight = 1.3f,
        .gearTrack = 1.9f,
        .mainsAhead = 0.5f,
        .tailHeight = 0.5f,
    },
    {
        .name = "Pitts S-2B", // both wings as one
        .mass = 737,
        .inertia = {900, 500, 1300},
        .wingArea = 11.6f,
        .span = 6.1f,
        .wingAhead = 0.10f,
        .wingHeight = 0.2f,
        .dihedral = 1.5f * kDeg,
        .liftSlope = 4.3f,
        .liftZero = 0.f,
        .stallAngle = 16 * kDeg,
        .dragInduced = 0.09f,
        .aileronPower = 0.16f, // about 240 degrees a second
        .tailArm = 3.6f,
        .tailArea = 2.2f,
        .finArea = 1.2f,
        .finHeight = 0.5f,
        .elevatorPower = 0.40f,
        .rudderPower = 0.45f,
        .bodyDrag = 0.40f,
        .sideArea = 4.5f,
        .airbrakeDrag = 0.f,
        .power = 194e3f, // 260 hp
        .staticThrust = 3500,
        .propRadius = 0.98f,
        .propInertia = 1.6f,
        .propDirection = 1,
        .gearHeight = 1.15f,
        .gearTrack = 1.6f,
        .mainsAhead = 0.45f,
        .tailHeight = 0.4f,
    },
    {
        .name = "Sukhoi Su-31",
        .mass = 1000,
        .inertia = {1500, 800, 2100},
        .wingArea = 11.8f,
        .span = 7.8f,
        .wingAhead = 0.10f,
        .wingHeight = 0.f,
        .dihedral = 0.5f * kDeg,
        .liftSlope = 4.5f,
        .liftZero = 0.f,
        .stallAngle = 16 * kDeg,
        .dragInduced = 0.077f,
        .aileronPower = 0.28f, // about 400 degrees a second
        .tailArm = 3.9f,
        .tailArea = 2.6f,
        .finArea = 1.6f,
        .finHeight = 0.6f,
        .elevatorPower = 0.42f,
        .rudderPower = 0.45f,
        .bodyDrag = 0.23f,
        .sideArea = 5.f,
        .airbrakeDrag = 0.f,
        .power = 294e3f, // 400 hp
        .staticThrust = 6000,
        .propRadius = 1.25f,
        .propInertia = 2.8f,
        .propDirection = -1, // the M-14P turns the other way
        .gearHeight = 1.25f,
        .gearTrack = 2.2f,
        .mainsAhead = 0.5f,
        .tailHeight = 0.45f,
    },
    {
        // The Grob sits on one main wheel: a narrow track, and the wing
        // tips do the rest. Best glide about 35:1.
        .name = "Grob G103 Twin II",
        .mass = 580,
        .inertia = {1900, 4500, 6200},
        .wingArea = 17.8f,
        .span = 17.5f,
        .wingAhead = 0.10f,
        .wingHeight = 0.3f,
        .dihedral = 3 * kDeg,
        .liftSlope = 5.6f,
        .liftZero = 0.35f,
        .stallAngle = 14 * kDeg,
        .dragInduced = 0.020f,
        .aileronPower = 0.10f, // about 20 degrees a second
        .tailArm = 4.9f,
        .tailArea = 2.3f,
        .finArea = 1.6f,
        .finHeight = 0.8f,
        .elevatorPower = 0.30f,
        .rudderPower = 0.35f,
        .bodyDrag = 0.05f,
        .sideArea = 5.f,
        .airbrakeDrag = 1.1f,
        .power = 0.f,
        .staticThrust = 0.f,
        .propRadius = 0.f,
        .propInertia = 0.f,
        .propDirection = 1,
        .gearHeight = 0.7f,
        .gearTrack = 0.3f,
        .mainsAhead = 0.2f,
        .tailHeight = 0.35f,
    },
};
// Speeds at which the aircraft are rigged to fly level, hands off (m/s),
// and the throttle they are rigged at.
const float kCruiseSpeed[fu::kAircraftCount] = {75, 55, 70, 80, 28};
constexpr float kCruiseThrottle = 0.6f;

constexpr int kWingStrips = 4;           // on each side
constexpr float kWingDragZero = 0.007f;  // profile drag of the wing
constexpr float kStallBlend = 14 * kDeg; // from attached to separated flow
constexpr float kShielding = 0.8f; // lift lost at the root, flow fully across
constexpr float kBraking = 0.2f;   // a wheel's friction with its brake on
constexpr float kPropEfficiency = 0.8f;
constexpr float kEngineLag = 0.7f; // seconds to follow the throttle
// Where the rope is hooked to the glider: right, forward, up (m).
constexpr glm::vec3 kHook{0.f, 3.1f, -0.2f};
constexpr float kIdleThrust = 0.03f; // of what is available

float smoothstep(float e0, float e1, float x) {
  const float t = std::clamp((x - e0) / (e1 - e0), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
}

// A point of the aircraft that can touch the ground.
struct Contact {
  glm::vec3 at;
  bool wheel;
  float share;   // of the weight it carries at rest, for its spring
  float sag;     // m the spring gives under that share
  float rolling; // friction along the aircraft
  float sliding; // and across it
};

} // namespace

const SimpleAircraft &simpleAircraft(Aircraft aircraft) {
  return kAircraft[aircraftIndex(aircraft)];
}

AircraftState standing(Aircraft aircraft, const glm::dvec3 &at,
                       const glm::vec3 &along) {
  const SimpleAircraft &a = simpleAircraft(aircraft);
  const glm::vec3 up(0, 0, 1), right = glm::cross(along, up);
  // The line from the mains to the tail wheel is on the ground.
  const float pitch =
      std::atan2(a.gearHeight - a.tailHeight, a.mainsAhead + a.tailArm);
  const glm::vec3 nose = along * std::cos(pitch) + up * std::sin(pitch);
  AircraftState s;
  s.axes = glm::mat3(right, nose, glm::cross(right, nose));
  s.position = at;
  s.position.z +=
      a.gearHeight * std::cos(pitch) - a.mainsAhead * std::sin(pitch);
  s.rpm = controlScaling(aircraft).idleRpm;
  s.onGround = true;
  return s;
}

std::vector<SimpleSurface> simpleSurfaces(const SimpleAircraft &a) {
  std::vector<SimpleSurface> out;
  const bool powered = a.power > 0;
  const float sinD = std::sin(a.dihedral), cosD = std::cos(a.dihedral);
  // The wing in strips, so that each sees its own airflow when the aircraft
  // rolls and yaws. The outer half carries the ailerons; the innermost strip
  // sits in the propeller's wake.
  for (int side = -1; side <= 1; side += 2) {
    for (int i = 0; i < kWingStrips; ++i) {
      const float x = side * (i + 0.5f) / kWingStrips * a.span / 2;
      SimpleSurface s;
      s.at = {x, a.wingAhead, a.wingHeight + std::abs(x) * sinD};
      s.normal = {-side * sinD, 0.f, cosD};
      s.area = a.wingArea / (2 * kWingStrips);
      s.liftSlope = a.liftSlope;
      s.liftZero = a.liftZero;
      s.stallAngle = a.stallAngle;
      s.dragZero = kWingDragZero;
      s.dragInduced = a.dragInduced;
      if (i >= kWingStrips / 2) {
        s.control = SimpleSurface::Aileron;
        s.controlGain = -side * a.aileronPower; // stick right: right wing down
      }
      if (i == 0 && powered) s.slipstream = 0.5f;
      s.shielding = kShielding * (1.f - 0.2f * i);
      out.push_back(s);
    }
  }
  // The tailplane, in the wing's downwash and half in the propeller's wake.
  const float tailSpan = std::sqrt(a.tailArea * 3.5f);
  for (int side = -1; side <= 1; side += 2) {
    SimpleSurface s;
    s.at = {side * tailSpan / 4, -a.tailArm, 0.f};
    s.normal = {0.f, 0.f, 1.f};
    s.area = a.tailArea / 2;
    s.liftSlope = 3.5f;
    s.liftZero = 0.f;
    s.stallAngle = 17 * kDeg;
    s.dragZero = 0.01f;
    s.dragInduced = 0.1f;
    s.control = SimpleSurface::Elevator;
    s.controlGain = -a.elevatorPower; // stick back: tail down
    s.slipstream = powered ? 0.5f : 0.f;
    s.downwash = 0.35f;
    out.push_back(s);
  }
  // The fin, most of it in the wake and feeling its swirl.
  SimpleSurface fin;
  fin.at = {0.f, -a.tailArm, a.finHeight};
  fin.normal = {1.f, 0.f, 0.f};
  fin.area = a.finArea;
  fin.liftSlope = 3.0f;
  fin.liftZero = 0.f;
  fin.stallAngle = 20 * kDeg;
  fin.dragZero = 0.01f;
  fin.dragInduced = 0.15f;
  fin.control = SimpleSurface::Rudder;
  fin.controlGain = -a.rudderPower; // right pedal: tail left
  fin.slipstream = powered ? 0.7f : 0.f;
  fin.swirl = powered ? 0.15f : 0.f;
  out.push_back(fin);
  return out;
}

const EngineInfo &SimpleEngine::info() const {
  static const EngineInfo info{
      kId, "Textbook",
      "A six-degrees-of-freedom model that sums the air loads over wing "
      "strips, tailplane and fin, with propeller effects, spins and ground "
      "contact. A stand-in and baseline; not Flight Unlimited's flight "
      "model.",
      kStep, true};
  return info;
}

// The propeller at this engine speed in this airflow (aircraft axes).
SimpleEngine::Propeller SimpleEngine::propeller(const glm::vec3 &air) const {
  const SimpleAircraft &a = *aircraft_;
  Propeller p;
  if (a.power <= 0) return p;
  const ControlScaling &scale = controlScaling(setup_.aircraft);
  const float ahead = std::max(air.y, 0.f);
  // Constant power, capped at the static thrust.
  p.thrust = (kIdleThrust + (1.f - kIdleThrust) * engineSpeed_) *
             std::min(a.staticThrust,
                      kPropEfficiency * a.power / std::max(ahead, 1.f));
  p.spin = (scale.idleRpm + (scale.fullRpm - scale.idleRpm) * engineSpeed_) *
           2.f * kPi / 60.f;
  p.torque = engineSpeed_ * a.power / p.spin;
  // Momentum theory: the air is pushed back by w at the disc and by 2 w far
  // behind it; the torque leaves it turning.
  const float rho = world_->airDensity;
  const float disc = kPi * a.propRadius * a.propRadius;
  if (!(rho > 1e-6f)) return p; // no air: nothing to push back
  const float w =
      -ahead / 2 + std::sqrt(ahead * ahead / 4 + p.thrust / (2 * rho * disc));
  p.wake = 2 * w;
  const float flow = rho * disc * (ahead + w); // kg/s
  if (flow > 1.f) {
    const float turn = p.torque / (flow * 0.6f * a.propRadius);
    p.swirl = a.propDirection * std::min(turn, 0.5f * (ahead + p.wake));
  }
  return p;
}

// The air's forces and moments, and the propeller's, on the aircraft moving
// through the air at `air` and turning at `omega` (aircraft axes).
// `deflection` is the elevator, aileron and rudder in units of full travel,
// in the pilot's sense, trim included.
SimpleEngine::Loads SimpleEngine::airLoads(const glm::vec3 &air,
                                           const glm::vec3 &omega,
                                           const glm::vec3 &deflection,
                                           float airbrake,
                                           const Propeller &prop) const {
  const SimpleAircraft &a = *aircraft_;
  const float rho = world_->airDensity;
  Loads loads;

  // The wing's angle of attack, for the downwash at the tail.
  const float wingAlpha =
      air.y > 1.f ? std::clamp(std::atan2(-air.z, air.y), -0.35f, 0.35f) : 0.f;

  for (const SimpleSurface &s : surfaces_) {
    // The surface's own way through the air.
    glm::vec3 v = air + glm::cross(omega, s.at);
    v.y += s.slipstream * prop.wake;
    v.x -= s.swirl * prop.swirl;
    // Along its chord (the aircraft's forward axis) and through its plane.
    const float u = v.y, w = glm::dot(v, s.normal);
    const float speed2 = u * u + w * w;
    if (speed2 < 0.01f) continue;
    const float speed = std::sqrt(speed2);
    const float alpha = std::atan2(-w, u) - s.downwash * wingAlpha;

    // A straight lift curve up to the stall, a flat plate beyond; lift
    // falls between the two, which is what lets a wing autorotate.
    const float stalled =
        smoothstep(s.stallAngle, s.stallAngle + kStallBlend, std::abs(alpha));
    const float sinA = std::sin(alpha);
    float cl = (1.f - stalled) * (s.liftZero + s.liftSlope * alpha) +
               stalled * 0.9f * std::sin(2.f * alpha);
    if (s.control != SimpleSurface::None) {
      const float d = s.control == SimpleSurface::Elevator  ? deflection.x
                      : s.control == SimpleSurface::Aileron ? deflection.y
                                                            : deflection.z;
      // A control loses most of its grip in separated flow and works
      // backwards, weakly, in a tail slide.
      const float along = u / speed;
      cl += s.liftSlope * s.controlGain * d * (1.f - 0.7f * stalled) *
            (along > 0 ? 1.f : along);
    }
    const float cd = s.dragZero + (1.f - stalled) * s.dragInduced * cl * cl +
                     stalled * 1.8f * sinA * sinA;
    // In a sideslip the fuselage shields the wing on the far side from the
    // wind, the more the nearer its root: the aircraft rolls away from the
    // slip. This is what lets the rudder pick the way a stalled wing drops.
    float shield = 1.f;
    if (s.shielding > 0) {
      const float across = v.x / std::sqrt(speed2 + v.x * v.x);
      const float lee = s.at.x > 0 ? -across : across; // > 0: in the lee
      shield -= s.shielding * std::clamp(lee, 0.f, 1.f);
    }

    // Lift is square to the surface's airflow, drag along it.
    const glm::vec3 chord(0.f, 1.f, 0.f);
    const glm::vec3 lift = (u * s.normal - w * chord) / speed;
    const glm::vec3 drag = -(u * chord + w * s.normal) / speed;
    const glm::vec3 f =
        0.5f * rho * speed2 * s.area * (shield * cl * lift + cd * drag);
    loads.force += f;
    loads.moment += glm::cross(s.at, f);
  }

  // The fuselage: drag head-on, and bluff-body drag for flow across it,
  // acting a little behind the centre of gravity.
  const glm::vec3 bodyAt(0.f, -0.2f * a.tailArm, 0.f);
  const glm::vec3 vb = air + glm::cross(omega, bodyAt);
  const float head = a.bodyDrag + a.airbrakeDrag * airbrake;
  const glm::vec3 fb = -0.5f * rho *
                       glm::vec3(a.sideArea * std::abs(vb.x) * vb.x,
                                 head * glm::length(vb) * vb.y,
                                 0.8f * a.sideArea * std::abs(vb.z) * vb.z);
  loads.force += fb;
  loads.moment += glm::cross(bodyAt, fb);

  if (prop.thrust > 0) {
    // P-factor: at an angle to the airflow the blade going into the wind
    // pulls harder, so the thrust moves off the axis, to the side of the
    // down-going blade when the nose is high.
    const float limit = 0.3f * a.propRadius;
    const float k = 2.f * a.propDirection / prop.spin;
    const float right = std::clamp(k * -air.z, -limit, limit);
    const float up = std::clamp(k * air.x, -limit, limit);
    loads.force.y += prop.thrust;
    loads.moment.x -= up * prop.thrust;
    loads.moment.z += right * prop.thrust;
    // The engine turns the propeller one way and itself the other.
    loads.moment.y -= a.propDirection * prop.torque;
  }
  return loads;
}

// How the aircraft is rigged: the control deflections that hold it straight
// and level at its cruise speed and power, by Newton's method on the angle
// of attack and the three controls in turn.
void SimpleEngine::findTrim() {
  const SimpleAircraft &a = *aircraft_;
  const float V = kCruiseSpeed[aircraftIndex(setup_.aircraft)];
  const float weight = a.mass * world_->gravity;
  const float engine = engineSpeed_;
  engineSpeed_ = a.power > 0 ? kCruiseThrottle : 0.f;

  float alpha = 0.03f;
  glm::vec3 trim(0.f);
  const auto at = [&](float al, const glm::vec3 &d) {
    const glm::vec3 air(0.f, V * std::cos(al), -V * std::sin(al));
    return airLoads(air, glm::vec3(0.f), d, 0.f, propeller(air));
  };
  const auto lift = [&](float al) { // across the flight path
    const Loads l = at(al, trim);
    return l.force.z * std::cos(al) + l.force.y * std::sin(al) - weight;
  };
  for (int pass = 0; pass < 10; ++pass) {
    const float h = 0.002f;
    const float slope = (lift(alpha + h) - lift(alpha)) / h;
    if (std::abs(slope) > 1.f)
      alpha = std::clamp(alpha - lift(alpha) / slope, -0.15f, 0.25f);
    for (int axis = 0; axis < 3; ++axis) {
      const float e = 0.01f;
      glm::vec3 nudged = trim;
      nudged[axis] += e;
      const float m0 = at(alpha, trim).moment[axis];
      const float gain = (at(alpha, nudged).moment[axis] - m0) / e;
      if (std::abs(gain) > 1.f)
        trim[axis] = std::clamp(trim[axis] - m0 / gain, -0.5f, 0.5f);
    }
  }
  trim_ = trim;
  engineSpeed_ = engine;
}

void SimpleEngine::reset(const AircraftSetup &setup,
                         const AircraftState &start) {
  setup_ = setup;
  world_ = worldOf(setup);
  aircraft_ = &simpleAircraft(setup_.aircraft);
  surfaces_ = simpleSurfaces(*aircraft_);
  state_ = start;
  state_.axes = orthonormalized(start.axes);
  const ControlScaling &s = controlScaling(setup_.aircraft);
  engineSpeed_ =
      aircraft_->power > 0 && !start.crashed
          ? std::clamp((start.rpm - s.idleRpm) / (s.fullRpm - s.idleRpm), 0.f,
                       1.f)
          : 0.f;
  alpha_ = beta_ = 0;
  // The head starts where the start's load holds it.
  head_ = Head{};
  head_.settle(glm::vec3(0.f, 0.f, start.load));
  state_.head = head_.offset();
  findTrim();
}

void SimpleEngine::step(const Controls &controls, float dt) {
  if (!(dt > 0) || !aircraft_) return;
  const SimpleAircraft &a = *aircraft_;
  const World &w = *world_;
  const Controls c = clamped(controls);
  AircraftState &s = state_;
  const glm::mat3 R = s.axes; // aircraft (right, forward, up) to world
  const glm::vec3 omega = s.angularVelocity;
  const bool glider = a.power <= 0;

  // The engine follows the throttle with a lag; a wreck's has stopped.
  if (!glider) {
    const float want = s.crashed ? 0.f : c.throttle;
    engineSpeed_ += (want - engineSpeed_) * std::min(dt / kEngineLag, 1.f);
  }

  // The air, seen from the aircraft.
  const glm::vec3 air = glm::transpose(R) * (s.velocity - airAt(w, s.position));
  const float airspeed = glm::length(air);
  alpha_ = airspeed > 0.5f ? std::atan2(-air.z, air.y) : 0.f;
  beta_ = airspeed > 0.5f ? std::asin(std::clamp(air.x / airspeed, -1.f, 1.f))
                          : 0.f;
  const Propeller prop = s.crashed ? Propeller{} : propeller(air);
  const glm::vec3 deflection =
      glm::vec3(elevatorInput(c), c.roll, c.rudder) + trim_;
  const Loads loads =
      airLoads(air, omega, deflection, glider ? 1.f - c.throttle : 0.f, prop);
  glm::vec3 worldForce = R * loads.force;
  glm::vec3 moment = loads.moment;

  // The ground. Wheels on sprung legs roll easily and resist sliding
  // sideways; the nose, the canopy, the fin and the wing tips scrape.
  const float tip = a.span / 2;
  const float tipUp = a.wingHeight + tip * std::sin(a.dihedral);
  const float half = a.gearTrack / 2;
  const Contact contacts[] = {
      {{-half, a.mainsAhead, -a.gearHeight}, true, 0.5f, 0.08f, 0.03f, 0.8f},
      {{half, a.mainsAhead, -a.gearHeight}, true, 0.5f, 0.08f, 0.03f, 0.8f},
      // The tail wheel doesn't castor: it grips sideways, less than the
      // mains.
      {{0.f, -a.tailArm, -a.tailHeight}, true, 0.15f, 0.05f, 0.05f, 0.6f},
      {{0.f, a.mainsAhead + 1.f, -0.2f}, false, 0.5f, 0.05f, 0.6f, 0.6f},
      {{0.f, -0.2f, 0.9f}, false, 0.5f, 0.05f, 0.6f, 0.6f},
      {{0.f, -a.tailArm, a.finHeight + 0.6f}, false, 0.5f, 0.05f, 0.6f, 0.6f},
      {{-tip, a.wingAhead, tipUp}, false, 0.5f, 0.05f, 0.6f, 0.6f},
      {{tip, a.wingAhead, tipUp}, false, 0.5f, 0.05f, 0.6f, 0.6f},
  };
  const float weight = a.mass * w.gravity;
  s.onGround = false;
  s.wheelsDown = s.wheelsMoving = 0;
  for (const Contact &contact : contacts) {
    const glm::vec3 arm = R * contact.at;
    const glm::dvec3 p = s.position + glm::dvec3(arm);
    const float depth = w.ground(p.x, p.y) - static_cast<float>(p.z);
    if (depth <= 0) continue;
    s.onGround = true;
    const glm::vec3 vp = s.velocity + R * glm::cross(omega, contact.at);
    if (breakups_.ground &&
        (contact.wheel ? vp.z < -kHardLanding : glm::length(vp) > kScrapeSpeed))
      s.crashed = true;
    if (contact.wheel) {
      const unsigned bit = contact.at.y < 0 ? 1u : contact.at.x > 0 ? 2u : 4u;
      s.wheelsDown |= bit;
      if (std::hypot(vp.x, vp.y) > 1.f) s.wheelsMoving |= bit;
    }
    // A spring that carries its share of the weight at its sag, damped.
    const float k = contact.share * weight / contact.sag;
    const float damping = 1.4f * std::sqrt(k * a.mass * contact.share);
    const float normal =
        std::clamp(k * depth - damping * vp.z, 0.f, 6.f * weight);
    // Along and across the way the aircraft points, on the ground.
    glm::vec3 along(R[1].x, R[1].y, 0.f);
    const float al = glm::length(along);
    along = al > 1e-3f ? along / al : glm::vec3(1, 0, 0);
    const glm::vec3 across(along.y, -along.x, 0.f);
    const float vAlong = glm::dot(vp, along), vAcross = glm::dot(vp, across);
    // A wreck's wheels don't roll any more.
    // Brakes add less than would tip it onto its nose.
    const float brake = contact.wheel && contact.at.y > 0
                            ? (contact.at.x < 0 ? c.brakeLeft : c.brakeRight)
                            : 0.f;
    const float rolling = s.crashed ? 0.6f : contact.rolling + kBraking * brake;
    const glm::vec3 f =
        glm::vec3(0, 0, normal) -
        normal *
            (rolling * vAlong / (std::abs(vAlong) + 0.3f) * along +
             contact.sliding * vAcross / (std::abs(vAcross) + 0.3f) * across);
    worldForce += f;
    moment += glm::cross(contact.at, glm::transpose(R) * f);
  }

  // The rope, as the game has it (fu1995::Model::ropeForce()) for its glider's
  // mass of 80: the same pull for this one's weight. It is hooked to the nose.
  const fu::Recording *plane = tow(s.time);
  s.towed = s.towed && plane && !s.crashed;
  if (s.towed) {
    constexpr float kGameMass = 80, kBreaks = 300;
    const fu::RecordingSample p = plane->at(static_cast<float>(s.time));
    const glm::vec3 way = s.position - glm::dvec3(p.position),
                    speed = s.velocity - p.velocity;
    const glm::vec3 pull =
        way * fu1995::Model<float>::ropeForce(&way.x, &speed.x);
    const glm::vec3 body = glm::transpose(R) * pull;
    if (std::abs(body.x) > kBreaks || std::abs(body.z) > kBreaks)
      s.towed = false;
    worldForce += pull * (a.mass / kGameMass);
    moment += glm::cross(kHook, body * (a.mass / kGameMass));
  }

  // What the pilot feels, then gravity.
  const glm::vec3 felt = worldForce / a.mass;
  s.load = glm::dot(felt, R[2]);
  s.head = head_.update(glm::transpose(R) * felt, dt);
  const glm::vec3 accel = felt - glm::vec3(0, 0, w.gravity);
  s.acceleration = accel;

  // Semi-implicit Euler: rates first, then position and attitude with the
  // new rates. The turning propeller is a gyroscope: turning the aircraft
  // across its axis takes a moment at right angles to the turn.
  s.velocity += accel * dt;
  s.position += glm::dvec3(s.velocity) * static_cast<double>(dt);
  const glm::vec3 I = a.inertia;
  const glm::vec3 propMomentum(0.f, a.propDirection * a.propInertia * prop.spin,
                               0.f);
  const glm::vec3 spin =
      (moment - glm::cross(omega, I * omega + propMomentum)) / I;
  s.angularVelocity = omega + spin * dt;
  const float turn = glm::length(s.angularVelocity) * dt;
  if (turn > 1e-9f)
    s.axes = orthonormalized(R * glm::mat3_cast(glm::angleAxis(
                                     turn, glm::normalize(s.angularVelocity))));

  applyControlSurfaces(c, setup_.aircraft, s);
  const ControlScaling &scale = controlScaling(setup_.aircraft);
  if (glider)
    s.rpm = c.throttle * ControlScaling::kLeverMax;
  else if (s.crashed)
    s.rpm = 0.f;
  else
    s.rpm = scale.idleRpm + (scale.fullRpm - scale.idleRpm) * engineSpeed_;
  s.airspeed = glm::dot(s.velocity - airAt(w, s.position), s.axes[1]);
  s.time += dt;
}

} // namespace fuengine
