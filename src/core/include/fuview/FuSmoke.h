#pragma once

#include <random>
#include <span>
#include <vector>

#include <glm/glm.hpp>

#include "fuview/Mesh.h"

namespace fuview {

// How hard an aircraft's engine works for its smoke, from the recorded RPM:
// 0 at idle ... 1 at full power. The glider (aircraft 4), whose "RPM" is the
// airbrake lever, has no engine: always 0.
float exhaustPower(int aircraft, float rpm);

// Smoke trails: camera-facing, semi-transparent particles that start at the
// aircraft's smoke points (ModelRig::specials), grow, lighten and fade away.
class SmokeSystem {
public:
  // Ages the particles by dt seconds and, while emitting, adds new ones near
  // each emitter (world space). power (0 ... 1, see exhaustPower) darkens the
  // fresh smoke: a powered engine runs rich and sooty at full throttle; the
  // soot thins out as the trail mixes with the air.
  void update(float dt, std::span<const glm::vec3> emitters, bool emitting,
              float power = 0.f);

  // The particles as quads facing the eye, sorted back to front for alpha
  // blending. Vertex colours carry the transparency.
  Mesh getParticles(const glm::vec3 &eyePosition,
                    const glm::vec3 &eyeUp = glm::vec3(0, 1, 0)) const;

  bool hasActiveParticles() const { return !smokeParticles_.empty(); }
  void clear() { smokeParticles_.clear(); }

private:
  // Time in seconds until the next particle is emitted.
  float nextEmission_ = 0.f;

  struct Particle {
    glm::vec3 worldPosition;
    float size;
    float age;  // seconds since it was emitted
    float soot; // 0 (clean, white) ... 1 (dark exhaust), when emitted
  };

  std::vector<Particle> smokeParticles_;
  // Fixed seed: the same flight leaves the same trail.
  std::minstd_rand rng_{1995};
};

} // namespace fuview
