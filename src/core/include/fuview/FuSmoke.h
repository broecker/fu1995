#pragma once

#include <memory>
#include <random>
#include <span>
#include <vector>

#include <glm/glm.hpp>

#include "fuview/Aircraft.h"
#include "fuview/Mesh.h"

namespace fuview {

// How hard an aircraft's engine works for its smoke, from the recorded RPM:
// 0 at idle ... 1 at full power. The glider, whose "RPM" is the
// airbrake lever, has no engine: always 0.
float exhaustPower(Aircraft aircraft, float rpm);

// The smoke puffs' texture: a 2 x 2 atlas of different fluffy, cloud-like
// puffs, white to light grey with alpha, to be tinted by the particles'
// vertex colours. Made procedurally once; every call returns the same image.
std::shared_ptr<Image> smokeTexture();

// Smoke trails: camera-facing, semi-transparent particles that start at the
// aircraft's smoke points (ModelRig::specials), grow, lighten and fade away.
class SmokeSystem {
public:
  // Ages the particles by dt seconds and, while emitting, adds new ones near
  // each emitter (world space): evenly spaced along the path the emitters
  // moved since the last update, however long the frame. power (0 ... 1, see exhaustPower) darkens the
  // fresh smoke: a powered engine runs rich and sooty at full throttle; the
  // soot thins out as the trail mixes with the air.
  void update(float dt, std::span<const glm::vec3> emitters, bool emitting,
              float power = 0.f);

  // The particles as quads facing the eye, sorted back to front for alpha
  // blending, each turned by its own angle. Vertex colours carry the tint
  // and transparency. With puffs, each quad shows one of smokeTexture()'s
  // puffs (the renderer multiplies it with the vertex colour); without, the
  // quads are plain, smaller and fainter: cheaper to draw.
  Mesh getParticles(const glm::vec3 &eyePosition,
                    const glm::vec3 &eyeUp = glm::vec3(0, 1, 0),
                    bool puffs = true) const;

  bool hasActiveParticles() const { return !smokeParticles_.empty(); }
  void clear() {
    smokeParticles_.clear();
    lastEmitters_.clear();
  }

private:
  // The emitters at the last update, how far they still have to go until the
  // next particle, and the seconds since the last one.
  std::vector<glm::vec3> lastEmitters_;
  float toNext_ = 0.f, sinceEmission_ = 0.f;

  struct Particle {
    glm::vec3 worldPosition;
    float size;
    float age;   // seconds since it was emitted
    float soot;  // 0 (clean, white) ... 1 (dark exhaust), when emitted
    float angle; // radians: the puff's turn about the view direction
    int puff;    // which of the atlas' puffs, 0..3
  };

  std::vector<Particle> smokeParticles_;
  // Fixed seed: the same flight leaves the same trail.
  std::minstd_rand rng_{1995};
};

} // namespace fuview
