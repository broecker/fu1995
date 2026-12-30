#pragma once

#include <random>
#include <span>
#include <vector>

#include <glm/glm.hpp>

#include "fu/Aircraft.h"
#include "fu/FuParticles.h"

namespace fu {

// How hard an aircraft's engine works for its smoke, from the recorded RPM:
// 0 at idle ... 1 at full power. The glider, whose "RPM" is the
// airbrake lever, has no engine: always 0.
float exhaustPower(Aircraft aircraft, float rpm);

// Smoke trails: particles that start at the aircraft's smoke points
// (ModelRig::specials), drift with the air, grow, lighten and fade away.
class SmokeTrail {
public:
  static const ParticleKind kKind;

  // While emitting, adds new particles near each emitter (world space):
  // evenly spaced along the path the emitters moved since the last update, dt
  // seconds ago, however long the frame. Call it after the system's own
  // update(). power (0 ... 1, see exhaustPower) darkens the fresh smoke: a
  // powered engine runs rich and sooty at full throttle; the soot thins out as
  // the trail mixes with the air. air is the air's velocity at the aircraft,
  // which the smoke soon takes on, as in the game (0x62ADF).
  void update(ParticleSystem &system, float dt,
              std::span<const glm::vec3> emitters, bool emitting,
              float power = 0.f, const glm::vec3 &air = glm::vec3(0.f));

  // The next update() starts a new trail. What is in the system stays.
  void restart() { lastEmitters_.clear(); }

private:
  // The emitters at the last update, how far they still have to go until the
  // next particle, and the seconds since the last one.
  std::vector<glm::vec3> lastEmitters_;
  float toNext_ = 0.f, sinceEmission_ = 0.f;
  // Fixed seed: the same flight leaves the same trail.
  std::minstd_rand rng_{1995};
};

} // namespace fu
