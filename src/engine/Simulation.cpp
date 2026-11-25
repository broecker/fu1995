#include "fuengine/Simulation.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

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
  next->reset(setup_, state);
  engine_ = std::move(next);
  pending_ = 0;
}

void Simulation::switchEngine(const std::string &engineId) {
  require();
  const double pending = pending_;
  start(engineId, engine_->state());
  // Time owed to the old engine is owed to the new one, unless that would
  // be a step and a half of a coarser engine.
  pending_ = std::min(pending, static_cast<double>(engine_->info().step));
}

void Simulation::setSetup(AircraftSetup setup) {
  setup_ = std::move(setup);
  if (engine_) engine_->reset(setup_, AircraftState(engine_->state()));
}

const EngineInfo &Simulation::engine() const {
  require();
  return engine_->info();
}

const AircraftState &Simulation::state() const {
  require();
  return engine_->state();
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
    for (; pending_ >= due; pending_ -= fixed, ++steps) engine_->step(c, fixed);
    pending_ = std::max(pending_, 0.0);
  } else {
    // Any step will do: the whole frame, in pieces of at most kDefaultStep.
    while (pending_ > 1e-9) {
      const double dt = std::min(pending_, static_cast<double>(kDefaultStep));
      engine_->step(c, static_cast<float>(dt));
      pending_ -= dt;
      ++steps;
    }
    pending_ = 0;
  }
  return steps;
}

} // namespace fuengine
