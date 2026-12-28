#pragma once
// The textbook flight model: a rigid body with six degrees of freedom whose
// air loads are summed over a handful of flat surfaces.
//
// - The wing is cut into strips, and the tailplane and the fin are surfaces
//   of their own. Each one meets the air at its own speed and angle (the
//   aircraft's motion plus its rotation at that spot, plus the propeller's
//   slipstream where it reaches) and has a lift curve with a stall and a
//   flat-plate range beyond it, valid all the way round. Damping, adverse
//   yaw, the dihedral effect, a wing that drops at the stall and the
//   autorotation of a spin come out of that sum; none is put in by hand.
// - The propeller: thrust from the engine's power, a slipstream over the
//   tail (which is what gives the rudder its bite at the top of a
//   hammerhead), and the four effects of a turning propeller: torque
//   reaction, gyroscopic precession, P-factor and the spiralling slipstream
//   on the fin. All four follow the propeller's sense of rotation: the
//   Extra, Decathlon and Pitts turn clockwise seen from the cockpit, the
//   Sukhoi's M-14P counter-clockwise, so it pulls the other way.
// - The ground: three sprung wheels, and hard points on the nose, the wing
//   tips, the canopy and the tail. A hard point that hits the ground at
//   speed, or a wheel that comes down too fast, wrecks the aircraft
//   (AircraftState::crashed).
// - The pilot's head (AircraftState::head) sways with what the pilot feels,
//   on the springs of fuengine::Head.
//
// THIS IS NOT FLIGHT UNLIMITED'S FLIGHT MODEL. Its numbers are rough
// published figures for the five aircraft and textbook estimates; nothing
// was taken from the game. It is something to fly, and the baseline the
// game's model will be measured against, until that model is decoded.
//
// An engine keeps everything in itself: any number of them fly side by side.

#include <vector>

#include <glm/vec3.hpp>

#include "fuengine/FlightEngine.h"
#include "fuengine/Head.h"

namespace fuengine {

// One aircraft. SI units; angles in radians. Positions are relative to the
// centre of gravity: x right, y forward, z up.
struct SimpleAircraft {
  const char *name;
  float mass;        // kg
  glm::vec3 inertia; // kg m² about the right (pitch), forward (roll) and up
                     // (yaw) axes

  // The wing.
  float wingArea;     // m²
  float span;         // m
  float wingAhead;    // m: its centre of lift ahead of the centre of gravity
  float wingHeight;   // m above the centre of gravity
  float dihedral;     // upward tilt of each half
  float liftSlope;    // per radian of angle of attack
  float liftZero;     // lift coefficient at zero angle of attack
  float stallAngle;   // where the flow starts to let go
  float dragInduced;  // k in CD = CD0 + k CL²
  float aileronPower; // angle of attack the ailerons are worth, full stick

  // The tail.
  float tailArm;       // m behind the centre of gravity
  float tailArea;      // m², tailplane and elevator
  float finArea;       // m², fin and rudder
  float finHeight;     // m: the fin's centre above the centre of gravity
  float elevatorPower; // angle of attack the elevator is worth, full stick
  float rudderPower;   // the same for the rudder

  // The fuselage and the rest.
  float bodyDrag;     // m² of drag area, nose on
  float sideArea;     // m² seen from the side
  float airbrakeDrag; // m² of drag area with the airbrakes fully out

  // The engine and propeller. power 0: none (the glider).
  float power;        // W at full throttle
  float staticThrust; // N at a standstill
  float propRadius;   // m
  float propInertia;  // kg m²
  int propDirection;  // +1 clockwise seen from the cockpit, -1 counter-

  // The undercarriage: two main wheels, and a tail wheel under the tail.
  float gearHeight; // m down to the main wheels
  float gearTrack;  // m between them
  float mainsAhead; // m they are ahead of the centre of gravity
  float tailHeight; // m down to the tail wheel
};
const SimpleAircraft &simpleAircraft(Aircraft aircraft);
// Standing on its wheels on level ground, tail down, the engine idling. `at` is
// the point of the ground under it, `along` where it faces: level, length 1.
AircraftState standing(Aircraft aircraft, const glm::dvec3 &at,
                       const glm::vec3 &along);

// One flat surface of the model: a strip of the wing, half the tailplane or
// the fin.
struct SimpleSurface {
  enum Control { None, Elevator, Aileron, Rudder };

  glm::vec3 at{0.f};               // its centre
  glm::vec3 normal{0.f, 0.f, 1.f}; // the way its lift points; its chord
                                   // lies along the aircraft's forward axis
  float area = 0;                  // m²
  float liftSlope = 0, liftZero = 0, stallAngle = 0;
  float dragZero = 0, dragInduced = 0;
  Control control = None;
  // Angle of attack a full deflection is worth; its sign makes a positive
  // input (stick back, stick right, right pedal) turn the aircraft that way.
  float controlGain = 0;
  float slipstream = 0; // share of the propeller's wake it sits in
  float swirl = 0;      // share of the wake's rotation it feels
  float downwash = 0;   // share of the wing's angle of attack taken off its
  float shielding = 0;  // lift lost in the fuselage's lee, flow fully across
};
// The surfaces an aircraft is made of.
std::vector<SimpleSurface> simpleSurfaces(const SimpleAircraft &aircraft);

class SimpleEngine : public FlightEngine {
public:
  static constexpr const char *kId = "simple";
  static constexpr float kStep = 1.f / 120.f;
  // A hard point touching the ground faster than this, or a wheel coming
  // down faster than kHardLanding, wrecks the aircraft (m/s).
  static constexpr float kScrapeSpeed = 5.f;
  static constexpr float kHardLanding = 7.f;

  const EngineInfo &info() const override;
  void reset(const AircraftSetup &setup, const AircraftState &start) override;
  void step(const Controls &controls, float dt) override;
  const AircraftState &state() const override { return state_; }
  void setBreakups(const Breakups &b) override { breakups_ = b; }

  // The control offsets, in units of full travel (elevator, aileron,
  // rudder), that hold the aircraft straight and level, hands off, at its
  // cruising speed and power: how it is rigged. Away from that speed and
  // power the propeller's effects show.
  glm::vec3 trim() const { return trim_; }
  // The airflow at the last step: angle of attack and sideslip (positive:
  // the air comes from below, from the right), in radians.
  float angleOfAttack() const { return alpha_; }
  float sideslip() const { return beta_; }

private:
  struct Propeller {
    float thrust = 0; // N
    float spin = 0;   // rad/s
    float torque = 0; // N m
    float wake = 0;   // m/s the slipstream is faster than the air around it
    float swirl = 0;  // m/s it turns with, signed by the sense of rotation
  };
  struct Loads {
    glm::vec3 force{0.f}, moment{0.f}; // N, N m; aircraft axes
  };
  Propeller propeller(const glm::vec3 &air) const;
  Loads airLoads(const glm::vec3 &air, const glm::vec3 &omega,
                 const glm::vec3 &deflection, float airbrake,
                 const Propeller &prop) const;
  void findTrim();

  AircraftSetup setup_;
  Breakups breakups_; // only the ground's
  std::shared_ptr<const World> world_;
  const SimpleAircraft *aircraft_ = nullptr;
  std::vector<SimpleSurface> surfaces_;
  AircraftState state_;
  float engineSpeed_ = 0; // 0 idle ... 1 full, lagging the throttle
  glm::vec3 trim_{0.f};
  float alpha_ = 0, beta_ = 0;
  Head head_; // the pilot's head, for AircraftState::head
};

} // namespace fuengine
