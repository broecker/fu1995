#include "fuengine/Simulation.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace fuengine {

Simulation::Simulation(const EngineRegistry &registry, AircraftSetup setup)
    : registry_(registry), setup_(std::move(setup)) {}

void Simulation::require() const {
  if (!engine_) throw std::logic_error("Simulation: no flight was started");
}

void Simulation::start(const std::string &engineId,
                       const AircraftState &state) {
  // Made and reset before the old engine goes, so a failure changes nothing.
  std::unique_ptr<FlightEngine> next = registry_.create(engineId);
  next->setBreakups(breakups_);
  next->setWeather(weather_);
  next->setTow(tow_);
  next->reset(setup_, state);
  engine_ = std::move(next);
  pending_ = 0;
  kept_.clear();
}

void Simulation::switchEngine(const std::string &engineId) {
  require();
  const double pending = pending_;
  std::vector<FlownStep> kept = kept_; // the flight goes on
  start(engineId, AircraftState(engine_->state()));
  kept_ = std::move(kept);
  // Time owed to the old engine is owed to the new one, unless that would
  // be a step and a half of a coarser engine.
  pending_ = std::min(pending, static_cast<double>(engine_->info().step));
}

void Simulation::setSetup(AircraftSetup setup) {
  setup_ = std::move(setup);
  if (engine_) engine_->reset(setup_, AircraftState(engine_->state()));
}

void Simulation::setBreakups(const Breakups &breakups) {
  breakups_ = breakups;
  if (engine_) engine_->setBreakups(breakups);
}

void Simulation::setWeather(std::shared_ptr<const fuweather::Weather> weather) {
  weather_ = std::move(weather);
  if (engine_) engine_->setWeather(weather_);
}

void Simulation::setTow(std::shared_ptr<const fu::Recording> plane) {
  tow_ = std::move(plane);
  if (engine_) engine_->setTow(tow_);
}

const EngineInfo &Simulation::engine() const {
  require();
  return engine_->info();
}

const AircraftState &Simulation::state() const {
  require();
  return engine_->state();
}

void Simulation::keepSteps(bool on) {
  keep_ = on;
  if (!on) kept_.clear();
}

std::vector<FlownStep> Simulation::takeSteps() {
  return std::exchange(kept_, {});
}

void Simulation::step(const Controls &controls, float dt) {
  engine_->step(controls, dt);
  if (!keep_) return;
  if (kept_.size() >= kMaxKept) // drop the older half, not one every step
    kept_.erase(kept_.begin(), kept_.begin() + kMaxKept / 2);
  kept_.push_back({engine_->state(), controls});
}

int Simulation::advance(const Controls &controls, double seconds) {
  require();
  if (!(seconds > 0) || !std::isfinite(seconds)) return 0;
  const Controls c = clamped(controls);
  pending_ = std::min(pending_ + seconds, kMaxAdvance);
  int steps = 0;
  const float fixed = engine_->info().step;
  if (fixed > 0) {
    // A frame of 1/60 s is two steps of 1/120 s, though the float 1/120
    // doubled is a hair more: allow for that.
    const double due = fixed * (1.0 - 1e-6);
    for (; pending_ >= due; pending_ -= fixed, ++steps) step(c, fixed);
    pending_ = std::max(pending_, 0.0);
  } else {
    // Any step will do: the whole frame, in pieces of at most kDefaultStep.
    while (pending_ > 1e-9) {
      const double dt = std::min(pending_, static_cast<double>(kDefaultStep));
      step(c, static_cast<float>(dt));
      pending_ -= dt;
      ++steps;
    }
    pending_ = 0;
  }
  return steps;
}

} // namespace fuengine
