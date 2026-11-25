#pragma once
// Runs one aircraft with whichever engine is selected, and switches engines
// while it flies.
//
//   Simulation sim(engines, {aircraft, world});
//   sim.start("simple", startState);
//   ...
//   sim.advance(controls, frameSeconds);   // every frame
//   sim.switchEngine("fu1995");            // any time: same aircraft, same
//                                          // place, another engine
//
// advance() feeds an engine steps of the size it asks for (EngineInfo::step)
// and carries the remainder of the frame over, so an engine behaves the same
// at any frame rate.

#include <memory>
#include <string>

#include "fuengine/EngineRegistry.h"
#include "fuengine/FlightEngine.h"

namespace fuengine {

class Simulation {
public:
  // The registry must outlive the simulation.
  Simulation(const EngineRegistry &registry, AircraftSetup setup);

  const AircraftSetup &setup() const { return setup_; }

  // Starts a flight with this engine from this state. Throws
  // std::out_of_range for an unknown engine; the flight in progress, if any,
  // is then left as it was.
  void start(const std::string &engineId, const AircraftState &state);
  // Hands the flight in progress to another engine, which continues from the
  // current state. Throws std::out_of_range for an unknown engine and
  // std::logic_error if no flight was started.
  void switchEngine(const std::string &engineId);
  // Another aircraft or world: the current engine restarts from the current
  // state with it.
  void setSetup(AircraftSetup setup);

  bool running() const { return engine_ != nullptr; }
  // The current engine's info; throws std::logic_error if none.
  const EngineInfo &engine() const;

  // Advances by `seconds` of flight; returns the number of steps taken. At
  // most kMaxAdvance seconds are simulated per call (a stalled frame doesn't
  // turn into a burst of steps); the rest is dropped.
  int advance(const Controls &controls, double seconds);
  static constexpr double kMaxAdvance = 0.25;
  // The step used for engines that take any: frames are cut into pieces no
  // longer than this.
  static constexpr float kDefaultStep = 1.f / 60.f;

  // The state after the last step. Throws std::logic_error if no flight was
  // started.
  const AircraftState &state() const;

private:
  void require() const;

  const EngineRegistry &registry_;
  AircraftSetup setup_;
  std::unique_ptr<FlightEngine> engine_;
  double pending_ = 0; // seconds asked for and not yet simulated
};

} // namespace fuengine
