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
#include <vector>

#include "fuengine/EngineRegistry.h"
#include "fuengine/FlightEngine.h"

namespace fuengine {

// The state after one of an engine's steps, and the controls it was flown
// with.
struct FlownStep {
  AircraftState state;
  Controls controls;
};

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

  // What may wreck the aircraft, whichever engine flies it; also in flight.
  void setBreakups(const Breakups &breakups);
  const Breakups &breakups() const { return breakups_; }

  // The weather, whichever engine flies in it; also in flight. Null: still air.
  void setWeather(std::shared_ptr<const fuweather::Weather> weather);
  const std::shared_ptr<const fuweather::Weather> &weather() const {
    return weather_;
  }

  // The tow plane, whichever engine is towed (FlightEngine::setTow()); null
  // lets go of the rope.
  void setTow(std::shared_ptr<const fu::Recording> plane);
  const std::shared_ptr<const fu::Recording> &tow() const { return tow_; }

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

  // Keeps every step from now on for takeSteps(), for whoever needs the
  // whole flight rather than the state once a frame (a lesson analyzer).
  // Holds the newest kMaxKept if nobody takes them. Off by default.
  void keepSteps(bool on);
  bool keepsSteps() const { return keep_; }
  static constexpr size_t kMaxKept = 4096;
  // The steps kept since the last call, oldest first; start() drops those of
  // the flight before.
  std::vector<FlownStep> takeSteps();

private:
  void require() const;
  void step(const Controls &controls, float dt);

  const EngineRegistry &registry_;
  AircraftSetup setup_;
  Breakups breakups_;
  std::shared_ptr<const fuweather::Weather> weather_;
  std::shared_ptr<const fu::Recording> tow_;
  std::unique_ptr<FlightEngine> engine_;
  double pending_ = 0; // seconds asked for and not yet simulated
  bool keep_ = false;
  std::vector<FlownStep> kept_;
};

} // namespace fuengine
