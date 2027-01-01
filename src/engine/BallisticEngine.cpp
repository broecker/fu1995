#include "fuengine/BallisticEngine.h"

#include <glm/geometric.hpp>

namespace fuengine {

const EngineInfo &BallisticEngine::info() const {
  static const EngineInfo info{
      kId, "Ballistic",
      "A point mass under gravity that keeps its attitude: no air and no "
      "effect of the controls. The null model for the validation.",
      0.f, false};
  return info;
}

void BallisticEngine::reset(const AircraftSetup &setup,
                            const AircraftState &start) {
  setup_ = setup;
  world_ = worldOf(setup);
  state_ = start;
  state_.axes = orthonormalized(start.axes);
  state_.angularVelocity = glm::vec3(0.f);
  state_.towed = false;
}

void BallisticEngine::step(const Controls &controls, float dt) {
  if (!(dt > 0)) return;
  AircraftState &s = state_;
  applyControlSurfaces(controls, setup_.aircraft, s); // they still move
  s.velocity.z -= world_->gravity * dt;
  s.position += glm::dvec3(s.velocity) * static_cast<double>(dt);
  const float ground = world_->ground(s.position.x, s.position.y);
  s.onGround = s.position.z <= ground;
  if (s.onGround) {
    if (glm::length(s.velocity) > 5.f) s.crashed = true;
    s.position.z = ground;
    s.velocity = glm::vec3(0.f);
  }
  s.load = s.onGround ? world_->gravity * s.axes[2].z : 0.f;
  s.acceleration =
      s.onGround ? glm::vec3(0.f) : glm::vec3(0, 0, -world_->gravity);
  s.airspeed = glm::dot(s.velocity - airAt(*world_, s.position), s.axes[1]);
  s.time += dt;
}

} // namespace fuengine
