#pragma once
// A Simulation that runs on a thread of its own, so the physics keeps its
// fixed step whatever the renderer is doing.
//
//   SimulationThread sim(engines, {aircraft, world});
//   sim.start("simple", startState);
//   // every frame, on the main thread:
//   sim.setControls(input.update(frameSeconds));
//   draw(sampleFromState(sim.state()));
//   // any time, from any thread:
//   sim.switchEngine("replay");
//
// The thread wakes every couple of milliseconds, advances the flight by the
// time that has passed (Simulation::advance cuts it into the engine's steps)
// and publishes the state. Every call here is safe from any thread. Engines
// are made on the thread that asks for them, so a failure (an unknown id)
// is thrown there and the flight goes on undisturbed.
//
// What this needs from the rest: an engine must not share anything with
// another engine or with the program (the engines here don't; nor should the
// port of the game's model), and World::groundHeight is called on the
// simulation's thread, so it must be safe to call while the program draws.
// worldFromArea()'s is, as long as the area isn't changed under it.

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "fuengine/Simulation.h"

namespace fuengine {

class SimulationThread {
public:
  // The registry must outlive this and must not be changed while it runs.
  SimulationThread(const EngineRegistry &registry, AircraftSetup setup);
  ~SimulationThread(); // stops the thread
  SimulationThread(const SimulationThread &) = delete;
  SimulationThread &operator=(const SimulationThread &) = delete;

  // As Simulation's.
  void start(const std::string &engineId, const AircraftState &state);
  void switchEngine(const std::string &engineId);
  void setSetup(AircraftSetup setup);
  void setBreakups(const Breakups &breakups);
  void setWeather(std::shared_ptr<const fuweather::Weather> weather);
  void setTow(std::shared_ptr<const fu::Recording> plane);
  bool running() const;
  EngineInfo engine() const; // throws std::logic_error if no flight
  // The state after the newest step; throws std::logic_error if no flight.
  AircraftState state() const;

  // As Simulation's: every step the thread takes, however slow the program's
  // frames.
  void keepSteps(bool on);
  std::vector<FlownStep> takeSteps();

  // The controls the flight is flown with from now on.
  void setControls(const Controls &controls);
  // Paused, time stands still. Time scale: 1 is real time (0 ... 8).
  void setPaused(bool paused);
  bool paused() const;
  void setTimeScale(double scale);

private:
  void loop();

  mutable std::mutex mutex_;
  std::condition_variable wake_;
  Simulation sim_;
  Controls controls_;
  bool paused_ = false;
  bool quit_ = false;
  double timeScale_ = 1.0;
  std::chrono::steady_clock::time_point last_;
  std::thread thread_;
};

} // namespace fuengine
