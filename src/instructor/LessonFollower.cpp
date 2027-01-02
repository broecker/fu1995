#include "fuinstructor/LessonFollower.h"

#include <algorithm>
#include <stdexcept>

#include <glm/common.hpp>

namespace fuinstructor {

fuengine::AircraftState between(const fuengine::AircraftState &a,
                                const fuengine::AircraftState &b, double u) {
  const auto f = static_cast<float>(u);
  fuengine::AircraftState s = u < 0.5 ? a : b; // what doesn't blend
  s.time = glm::mix(a.time, b.time, u);
  s.position = glm::mix(a.position, b.position, u);
  s.axes = fuengine::orthonormalized(a.axes * (1.f - f) + b.axes * f);
  s.velocity = glm::mix(a.velocity, b.velocity, f);
  s.acceleration = glm::mix(a.acceleration, b.acceleration, f);
  s.angularVelocity = glm::mix(a.angularVelocity, b.angularVelocity, f);
  s.elevator = glm::mix(a.elevator, b.elevator, f);
  s.aileron = glm::mix(a.aileron, b.aileron, f);
  s.rudder = glm::mix(a.rudder, b.rudder, f);
  s.rpm = glm::mix(a.rpm, b.rpm, f);
  s.load = glm::mix(a.load, b.load, f);
  s.airspeed = glm::mix(a.airspeed, b.airspeed, f);
  s.head = glm::mix(a.head, b.head, f);
  return s;
}

void LessonFollower::start(std::unique_ptr<LessonAnalyzer> analyzer,
                           const LessonSetup &setup) {
  if (!analyzer) throw std::invalid_argument("LessonFollower: no analyzer");
  analyzer->reset(setup);
  analyzer_ = std::move(analyzer);
  setup_ = setup;
  events_.clear();
  last_.reset();
  updates_ = 0;
}

void LessonFollower::restart(float highestGround) {
  if (!analyzer_) return;
  setup_.highestGround = highestGround;
  analyzer_->reset(setup_);
  events_.clear();
  last_.reset();
  updates_ = 0;
}

void LessonFollower::stop() {
  analyzer_.reset();
  events_.clear();
  last_.reset();
}

bool LessonFollower::following() const {
  if (!analyzer_) return false;
  const auto status = analyzer_->progress().status;
  return status == LessonProgress::Status::Waiting ||
         status == LessonProgress::Status::Running;
}

void LessonFollower::update(const fuengine::AircraftState &state,
                            const fuengine::Controls &controls) {
  analyzer_->update(state, controls);
  ++updates_;
  for (const LessonEvent &e : analyzer_->events())
    if (e.kind != LessonEvent::Kind::Panel) events_.push_back(e);
}

void LessonFollower::add(const fuengine::AircraftState &state,
                         const fuengine::Controls &controls) {
  if (!following()) return;
  if (last_ && state.time <= last_->time) return;
  const double step = analyzer_->info().step;
  if (!last_) {
    first_ = state.time;
    update(state, controls);
  } else if (step <= 0) {
    update(state, controls);
  } else {
    // Counted from the first, so that no error adds up; a hair early will
    // do, for steps whose sum falls just short of it.
    while (following()) {
      const double due = first_ + static_cast<double>(updates_) * step;
      if (due > state.time + 1e-6) break;
      const double u = (due - last_->time) / (state.time - last_->time);
      update(between(*last_, state, std::clamp(u, 0.0, 1.0)), controls);
    }
  }
  last_ = state;
}

} // namespace fuinstructor
