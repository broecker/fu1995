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
#include <utility>

#include "fu/FuRecording.h"
#include "fuengine/AircraftState.h"
#include "fuengine/Breakups.h"
#include "fuengine/Controls.h"
#include "fuweather/Weather.h"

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
  // Empty: a flat world at height 0 with no wind of its own.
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

  // The weather from now on, resets included; null for still air. It must not
  // be reset while an engine has it.
  void setWeather(std::shared_ptr<const fuweather::Weather> weather) {
    weather_ = std::move(weather);
  }

  // The tow plane, flying as it was recorded: its time is the flight's. What
  // hangs on its rope is towed until the rope breaks or the recording ends.
  // Null: none, and a rope there was is let go. An engine without a rope heeds
  // neither.
  void setTow(std::shared_ptr<const fu::Recording> plane) {
    tow_ = std::move(plane);
  }

  // The state after the last reset() or step().
  virtual const AircraftState &state() const = 0;

protected:
  // The air's velocity over the ground at a place: the world's even wind and
  // the weather.
  glm::vec3 airAt(const World &world, const glm::dvec3 &position) const {
    return weather_ ? world.wind + weather_->air(position) : world.wind;
  }
  const fuweather::Weather *weather() const { return weather_.get(); }
  // Null, too, once its recording is over.
  const fu::Recording *tow(double time) const {
    return tow_ && !tow_->samples.empty() && time < tow_->endTime() ? tow_.get()
                                                                    : nullptr;
  }

private:
  std::shared_ptr<const fuweather::Weather> weather_;
  std::shared_ptr<const fu::Recording> tow_;
};

// The world of a setup, never null.
std::shared_ptr<const World> worldOf(const AircraftSetup &setup);

} // namespace fuengine
