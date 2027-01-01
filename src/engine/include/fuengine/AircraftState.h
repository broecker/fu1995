#pragma once
// What a flight engine returns, and the world it flies in.
//
// Everything is in the game's own frame and units, as its recordings store
// them (fu/FuRecording.h, docs/FORMATS.md): metres, seconds, x east,
// y north, z up; an orientation whose columns are the aircraft's right,
// forward and up axes. So an engine's state converts to a
// fu::RecordingSample without loss, and whatever draws a recording draws
// a live flight.

#include <functional>
#include <memory>

#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>

#include "fu/Aircraft.h"
#include "fu/FuRecording.h"
#include "fu/FuTerrain.h"
#include "fuengine/Controls.h"
#include "fuengine/CrashCause.h"

namespace fuengine {

using fu::Aircraft;

struct AircraftState {
  double time = 0;          // seconds since the flight started
  glm::dvec3 position{0.0}; // m: x east, y north, z up
  glm::mat3 axes{1.f};      // columns: right, forward, up; orthonormal
  glm::vec3 velocity{0.f};  // m/s, world axes
  // m/s², world axes: the change in velocity, gravity in it (0 in steady
  // flight). Zero from an engine that doesn't give it, and from a
  // recording, which doesn't hold it (its load is worked out from the
  // change in velocity instead).
  glm::vec3 acceleration{0.f};
  // rad/s about the aircraft's own right, forward and up axes: pitching up,
  // rolling right and yawing left are positive (right-handed).
  glm::vec3 angularVelocity{0.f};

  // The control values as the game's flight model and recordings hold them:
  // > 0 pitches up, rolls LEFT, yaws LEFT. They drive the control surfaces.
  float elevator = 0, aileron = 0, rudder = 0;
  // Engine RPM; for the glider the airbrake lever (127 closed, 0 fully out),
  // as in a recording.
  float rpm = 0;

  float load = 9.8f;  // m/s² along the up axis (9.8 = 1 g): the g-meter
  float airspeed = 0; // m/s along the nose, relative to the air
  // The pilot's head, from where it rests: m along the right, forward and up
  // axes. The game's model swings it with the side and vertical
  // accelerations (springs in slots 7 and 8, seen by the eye at 0x38144),
  // the textbook model with fuengine::Head; engines that do not model it
  // leave it at zero.
  glm::vec3 head{0.f};
  bool onGround = false; // something of it touches the ground
  // The wheels on the ground, a bit each: 1 the tail wheel (the glider's rear
  // one), 2 the right main wheel, 4 the left; and those of them that move over
  // it at more than 1 m/s. 0 from a recording, which doesn't hold them.
  unsigned wheelsDown = 0, wheelsMoving = 0;
  // On the tow plane's rope (FlightEngine::setTow()). A start with it set hangs
  // on the rope, if the engine has a tow plane.
  bool towed = false;
  // It is wrecked, and `cause` says by what (None from an engine that doesn't
  // know). An engine may keep simulating the wreck or stop it where it is;
  // what happens next is the program's call (a reset() with a fresh state
  // flies again, fuengine::Wreckage lets the pieces fall).
  bool crashed = false;
  CrashCause cause = CrashCause::None;
  // The load and the airspeed as shares of those that break the aircraft:
  // over 1 it does. 0 from an engine without such limits.
  float loadShare = 0, speedShare = 0;
};

// The game's control values for a pilot's input and back, per aircraft.
//
// PROVISIONAL: the game's own mapping from stick to these values is part of
// the flight model that has not been decoded. Until it is, full deflection
// is taken to be the largest value the shipped recordings hold, and the
// throttle is taken to be linear in RPM.
struct ControlScaling {
  float elevator = 0.7f; // at pitch = 1
  float aileron = 0.26f; // at roll = -1 (the game counts left as positive)
  float rudder = 0.9f;   // at rudder = -1
  float idleRpm = 600.f, fullRpm = 2700.f;
  static constexpr float kLeverMax = 127.f; // the glider's airbrake lever
};
const ControlScaling &controlScaling(Aircraft aircraft);

// Sets state.elevator, .aileron and .rudder from the pilot's input.
void applyControlSurfaces(const Controls &controls, Aircraft aircraft,
                          AircraftState &state);
// The pilot's input that gives a sample's control values and RPM. The view
// axes are 0.
Controls controlsFromSample(const fu::RecordingSample &sample,
                            Aircraft aircraft);

// A recording's sample as a state. The angular velocity is not recorded: it
// is 0 here (Validation.h estimates it from neighbouring samples).
AircraftState stateFromSample(const fu::RecordingSample &sample);
fu::RecordingSample sampleFromState(const AircraftState &state);

// Makes the axes orthonormal again after integration: forward is kept, up is
// made perpendicular to it, right completes the frame.
glm::mat3 orthonormalized(const glm::mat3 &axes);
// The angular velocity (body axes, rad/s) that turns `from` into `to` in
// `seconds`.
glm::vec3 angularVelocityBetween(const glm::mat3 &from, const glm::mat3 &to,
                                 float seconds);

// What the aircraft flies in. Shared by the engines; treat it as immutable
// while a flight runs.
struct World {
  // Ground height in metres at (x east, y north). Empty: flat, at 0.
  std::function<float(double x, double y)> groundHeight;
  glm::vec3 wind{0.f};       // m/s, the air's velocity over the ground
  float gravity = 9.8f;      // m/s²; the game's value (0x9CCCC in 16.16)
  float airDensity = 1.225f; // kg/m³, sea level

  // Runways may run in any direction. The game's all run east-west, and its
  // wheels swerve on others; the fu1995 engine changes them if this is set.
  bool anyRunwayDirection = false;

  float ground(double x, double y) const {
    return groundHeight ? groundHeight(x, y) : 0.f;
  }
};

// The world over one of the game's areas: the ground of the area and of its
// mirrored copies, as the game continues it, in game metres whatever scale
// the area's mesh was built at.
std::shared_ptr<World>
worldFromArea(std::shared_ptr<const fu::TerrainArea> area);

} // namespace fuengine
