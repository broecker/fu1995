#pragma once
// What an aircraft is made for, for instruments that mark it. Nothing flies by
// these numbers.

#include "fu/Aircraft.h"

namespace fuengine {

struct Envelope {
  // m/s along the nose, as the airspeed indicator has it. Under the first the
  // wing no longer carries the aircraft at 1 g.
  float stallSpeed, maxSpeed;
  float maxLoad, minLoad; // g: pulling, and pushing (negative)
  // RPM: what the real Lycoming engines are rated for, and about what the game's reach in
  // level flight at full throttle. Over that the air drives the propeller.
  float ratedRpm = 2700, fullRpm = 3150;
};

// The load and the speed limits are the game's own (docs/FLIGHT_MODEL.md, "What
// breaks the aircraft"), without the margin by which they must be exceeded. The
// stall speeds were measured on the fu1995 engine, pulling up at idle: where
// the nose is 22 degrees off the flight path, which is when the game's lessons
// take the wing for stalled.
const Envelope &envelope(fu::Aircraft aircraft);

} // namespace fuengine
