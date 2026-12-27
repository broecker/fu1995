#pragma once
// The pilot's inputs: what every flight engine takes, whatever device they
// come from. A plain value, filled each frame by a ControlMapper (Input.h), a
// script, a recording or a test.
//
// Signs are the pilot's, not the game's: positive roll is stick right and
// positive rudder is right pedal. Flight Unlimited's own control values
// (elevator, aileron, rudder as its flight model and its recordings hold
// them) count rolling and yawing LEFT as positive; AircraftState.h converts.

#include <algorithm>

namespace fuengine {

enum class ControlAxis {
  Roll,
  Pitch,
  Rudder,
  Throttle,
  ViewYaw,
  ViewPitch,
  Trim,
  BrakeLeft,
  BrakeRight,
};
inline constexpr int kControlAxisCount = 9;

struct Controls {
  float roll = 0;   // -1 stick left ... +1 stick right (rolls right)
  float pitch = 0;  // -1 stick forward (nose down) ... +1 stick back
  float rudder = 0; // -1 left pedal ... +1 right pedal (yaws right)
  // 0 idle ... 1 full. The glider has no engine: as in the game, its
  // throttle lever works the airbrakes (1 closed, 0 fully out).
  float throttle = 0;
  // Where the pilot looks, for the camera; flight engines ignore these.
  float viewYaw = 0;   // -1 left ... +1 right
  float viewPitch = 0; // -1 down ... +1 up
  // Elevator trim: -1 nose down ... +1 nose up, in stick travel. It holds
  // the elevator off centre with the stick let go (elevatorInput()).
  float trim = 0;
  // The brakes of the two main wheels: 0 off ... 1 on.
  float brakeLeft = 0, brakeRight = 0;

  float &axis(ControlAxis a);
  float axis(ControlAxis a) const;
};

// "roll", "pitch", "rudder", "throttle", "view yaw", "view pitch", "trim",
// "left brake", "right brake".
const char *controlAxisName(ControlAxis a);
// The lowest value an axis takes: 0 for the throttle and the brakes, -1 for
// the others.
inline float controlAxisMin(ControlAxis a) {
  return a == ControlAxis::Throttle || a == ControlAxis::BrakeLeft ||
                 a == ControlAxis::BrakeRight
             ? 0.f
             : -1.f;
}
// A lever stays where it is put: the throttle and the trim. The others
// spring back to the middle when let go.
inline bool controlAxisIsLever(ControlAxis a) {
  return a == ControlAxis::Throttle || a == ControlAxis::Trim;
}
// What the elevator follows: the stick's pitch plus the trim, within the
// stick's travel.
inline float elevatorInput(const Controls &c) {
  return std::clamp(c.pitch + c.trim, -1.f, 1.f);
}
// Every axis brought into its range; NaN becomes the axis's rest value (0).
Controls clamped(const Controls &c);

} // namespace fuengine
