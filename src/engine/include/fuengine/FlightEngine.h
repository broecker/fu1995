#pragma once
// The interface every flight engine implements. An engine is a black box:
// Controls go in, an AircraftState comes out.
//
//   engine.reset(setup, start);            // an aircraft, a world, a state
//   for (;;) {
//     engine.step(controls, dt);
//     draw(engine.state());
//   }
//
// Nothing else is assumed about what happens inside, so an engine can be a
// textbook model, a playback of a recording, or the game's own flight model
// carried over from FLIGHT.EXE. reset() takes a complete state, which is what
// lets one engine take over from another in mid-air (Simulation.h) and lets
// the validation restart an engine anywhere along a recording
// (Validation.h).

#include <memory>
#include <string>

#include "fuengine/AircraftState.h"
#include "fuengine/Breakups.h"
#include "fuengine/Controls.h"

namespace fuengine {

struct EngineInfo {
  std::string id;          // "simple": the registry's key
  std::string name;        // for a menu
  std::string description; // one or two sentences
  // The step the engine wants, in seconds; the host then calls step() with
  // exactly this. 0: any step will do.
  float step = 0;
  // False for engines that fly by themselves (a playback).
  bool usesControls = true;
};

struct AircraftSetup {
  Aircraft aircraft = Aircraft::Extra;
  // Empty: a flat world at height 0 with no wind.
  std::shared_ptr<const World> world;
};

class FlightEngine {
public:
  virtual ~FlightEngine() = default;

  virtual const EngineInfo &info() const = 0;

  // Starts a flight from `start`. An engine takes what it models from the
  // state (at least time, position, axes and velocity) and brings its own
  // hidden state (engine speed, gear, ...) to match as well as it can.
  virtual void reset(const AircraftSetup &setup,
                     const AircraftState &start) = 0;

  // Advances the flight by dt seconds (> 0) under these controls.
  virtual void step(const Controls &controls, float dt) = 0;

  // What may wreck the aircraft from now on, resets included. An engine
  // without limits in the air heeds what it can.
  virtual void setBreakups(const Breakups &) {}

  // The state after the last reset() or step().
  virtual const AircraftState &state() const = 0;
};

// The world of a setup, never null.
std::shared_ptr<const World> worldOf(const AircraftSetup &setup);

} // namespace fuengine
