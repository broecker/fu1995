#include "fuengine/AircraftState.h"

#include <algorithm>
#include <cmath>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

namespace fuengine {

const ControlScaling &controlScaling(Aircraft /*aircraft*/) {
  // One set for all five until the game's own mapping is decoded.
  static const ControlScaling scaling;
  return scaling;
}

void applyControlSurfaces(const Controls &controls, Aircraft aircraft,
                          AircraftState &state) {
  const ControlScaling &s = controlScaling(aircraft);
  const Controls c = clamped(controls);
  state.elevator = elevatorInput(c) * s.elevator;
  state.aileron = -c.roll * s.aileron;
  state.rudder = -c.rudder * s.rudder;
}

Controls controlsFromSample(const fuview::RecordingSample &sample,
                            Aircraft aircraft) {
  const ControlScaling &s = controlScaling(aircraft);
  Controls c;
  c.pitch = sample.controls[0] / s.elevator;
  c.roll = -sample.controls[1] / s.aileron;
  c.rudder = -sample.controls[2] / s.rudder;
  c.throttle = isGlider(aircraft)
                   ? sample.rpm / ControlScaling::kLeverMax
                   : (sample.rpm - s.idleRpm) / (s.fullRpm - s.idleRpm);
  return clamped(c);
}

AircraftState stateFromSample(const fuview::RecordingSample &sample) {
  AircraftState s;
  s.time = sample.time;
  s.position = glm::dvec3(sample.position);
  s.axes = orthonormalized(sample.axes);
  s.velocity = sample.velocity;
  s.elevator = sample.controls[0];
  s.aileron = sample.controls[1];
  s.rudder = sample.controls[2];
  s.rpm = sample.rpm;
  s.load = sample.load;
  s.airspeed = glm::dot(s.velocity, s.axes[1]);
  return s;
}

fuview::RecordingSample sampleFromState(const AircraftState &state) {
  fuview::RecordingSample s;
  s.time = static_cast<float>(state.time);
  s.position = glm::vec3(state.position);
  s.axes = state.axes;
  s.velocity = state.velocity;
  s.controls = {state.elevator, state.aileron, state.rudder};
  s.rpm = state.rpm;
  s.load = state.load;
  return s;
}

glm::mat3 orthonormalized(const glm::mat3 &axes) {
  glm::vec3 forward = axes[1], up = axes[2];
  const float fl = glm::length(forward);
  if (!(fl > 1e-6f)) return glm::mat3(1.f);
  forward /= fl;
  up -= glm::dot(up, forward) * forward;
  const float ul = glm::length(up);
  if (!(ul > 1e-6f)) return glm::mat3(1.f);
  up /= ul;
  return glm::mat3(glm::cross(forward, up), forward, up);
}

glm::vec3 angularVelocityBetween(const glm::mat3 &from, const glm::mat3 &to,
                                 float seconds) {
  if (!(seconds > 0)) return glm::vec3(0.f);
  // to = from * R, with R the turn in the aircraft's own axes.
  glm::quat q = glm::normalize(glm::quat_cast(glm::transpose(from) * to));
  if (q.w < 0) q = -q; // the shorter way round
  const glm::vec3 v(q.x, q.y, q.z);
  const float s = glm::length(v);
  if (s < 1e-7f) return glm::vec3(0.f);
  const float angle = 2.f * std::atan2(s, q.w);
  return v * (angle / (s * seconds));
}

std::shared_ptr<World>
worldFromArea(std::shared_ptr<const fuview::TerrainArea> area) {
  auto world = std::make_shared<World>();
  if (!area) return world;
  // The mesh may be scaled; game metres per mesh unit of height.
  const float up = area->gameHeightScale();
  world->groundHeight = [area, up](double x, double y) {
    const glm::vec3 p = fuview::gameToArea(
        *area, glm::vec3(static_cast<float>(x), static_cast<float>(y), 0.f));
    return area->heightAtMirrored(p.x, p.z).value_or(0.f) * up;
  };
  return world;
}

} // namespace fuengine
