#pragma once

#include <vector>
#include <glm/glm.hpp>

#include "fuview/Mesh.h"

namespace fuview {


class SmokeSystem {
public:
  void update(float dt, const glm::vec3& emitterPosition, bool emitting);

  Mesh getParticles(const glm::vec3& eyePosition,
                    const glm::vec3& eyeUp = glm::vec3(0,1,0)) const;

  bool hasActiveParticles() const { return !smokeParticles_.empty(); }

private:
  // Time in seconds until the next particle is emitted.
  float nextEmission_ = 0.f;

  struct Particle {
    glm::vec3   worldPosition;
    float       size;
    float       ttl;
  };

  std::vector<Particle> smokeParticles_;
};



}