#include "fuview/FuSmoke.h"

#include <algorithm>

namespace fuview {

namespace {

  // Every nth second we will spawn a new particle.
  constexpr float emissionRate = 0.01f;

  // How long smoke particles should live.
  constexpr float particleTtl = 8.f;

  constexpr float particleSize = 1.2f;

  constexpr Rgba smokeColorStart{100, 100, 100, 155};
  constexpr Rgba smokeColorEnd{200, 200, 200, 155};

} // namespace

void SmokeSystem::update(float dt,
                         const glm::vec3& emitterPosition,
                         bool emitting) {
  if (dt <= 0) {
    printf("[Smoke] Invalid dt: %f", dt);
    return;
  }

  // Update all particles.
  for (auto& p : smokeParticles_) {
    p.ttl -= dt;

    // Slowly grow.
    p.size *= pow(1.1, dt);
  }

  // TODO: Smoke should drift down and/or with the wind?

  // Remove all dead particles.
  std::remove_if(smokeParticles_.begin(), smokeParticles_.end(),
      [](const auto& p) { return p.ttl < 0.f; });

  // Add new ones.
  if (emitting) {
    nextEmission_ -= dt;
    if (nextEmission_ <= 0) {
      nextEmission_ = emissionRate;

      // Emit particle.
      Particle p{.worldPosition=emitterPosition, .size=particleSize, .ttl=particleTtl};
      smokeParticles_.push_back(p);
    }
  }
}

Mesh SmokeSystem::getParticles(const glm::vec3& eyePosition,
                               const glm::vec3& eyeUp) const {
  Mesh mesh;

  for (const auto& p : smokeParticles_) {
    const glm::vec3 z = glm::normalize(p.worldPosition - eyePosition);
    const glm::vec3 x = glm::cross(eyeUp, z);
    const glm::vec3 y = glm::cross(z, x);

    const float w = p.size / 2;
    const float h = p.size / 2;

    // now build the quad.
    // a +---+ d
    //   | \ |
    // b +---+ c
    mesh.addVertex(p.worldPosition -x * w + y * h + z);
    mesh.addVertex(p.worldPosition -x * w - y * h + z);
    mesh.addVertex(p.worldPosition +x * w - y * h + z);
    mesh.addVertex(p.worldPosition +x * w + y * h + z);

    // Last vertex added.
    const int idx = mesh.positions.size() - 1;
    Rgba smokeColor = smokeColorStart.lerp(smokeColorEnd, p.ttl / particleTtl);
    mesh.addQuad(idx - 3, idx - 2, idx - 1, idx, smokeColor);
  }

  return mesh;
}


} // namespace fuview