#pragma once

#include <limits>
#include <memory>
#include <vector>

#include <glm/glm.hpp>

#include "fu/Mesh.h"

namespace fu {

// Particles of any kind in one system, so they can be drawn together, sorted
// by distance. What sends them out is separate: SmokeTrail (FuSmoke.h) and
// ThermalPlumes (FuThermals.h) add theirs to a system they are given.

struct Particle;

// How a particle looks at its age.
struct ParticleLook {
  float half = 1;       // half its width, in metres
  glm::vec3 color{1.f}; // 0 .. 1
  float alpha = 1;      // 0 .. 1
};

// What all the particles of a kind share; static, as particles point to it.
struct ParticleKind {
  // puffs: whether it is drawn as a cloud puff; discs never are.
  ParticleLook (*look)(const Particle &p, bool puffs);
  // A plain disc always, instead of a puff or a plain square.
  bool disc = false;
  // At most this wide on the screen: half its width over its distance.
  float widest = std::numeric_limits<float>::infinity();
  // Not drawn from here on, in metres, and fainter from 4/5 of that.
  float farthest = std::numeric_limits<float>::infinity();
};

struct Particle {
  const ParticleKind *kind = nullptr;
  glm::vec3 position{0.f}; // world space
  glm::vec3 velocity{0.f}; // m/s
  glm::vec3 air{0.f};      // the air's, which the particle's turns into ...
  float drag = 0;          // ... by this share of the difference a second
  float age = 0, life = 1; // seconds
  float angle = 0;         // radians, about the view direction, at age 0 ...
  float spin = 0;          // ... and how far it turns a second
  int puff = 0;            // which of puffTexture()'s puffs, 0..3
  float size = 1;          // metres, when emitted
  float soot = 0;          // smoke: 0 (clean) ... 1 (dark), when emitted
  int source = 0;          // which of an emitter's sources it came from

  void advance(float dt);
};

// The puffs' texture: a 2 x 2 atlas of different fluffy, cloud-like puffs,
// white to light grey with alpha, to be tinted by the particles' vertex
// colours. Made procedurally once; every call returns the same image.
std::shared_ptr<Image> puffTexture();
// A white disc, as puffTexture().
std::shared_ptr<Image> discTexture();

class ParticleSystem {
public:
  // Ages and moves the particles by dt seconds, and drops those whose life is
  // over. Nothing for dt <= 0: they stand still while paused.
  void update(float dt);

  void add(const Particle &p) { particles_.push_back(p); }
  void clear() { particles_.clear(); }
  void clear(const ParticleKind &kind);
  // Moves those of one source, as a reflection of the area changes places.
  void shift(const ParticleKind &kind, int source, const glm::vec3 &by);
  size_t count(const ParticleKind &kind, int source) const;

  bool empty() const { return particles_.empty(); }
  const std::vector<Particle> &particles() const { return particles_; }

  // The particles as quads facing the eye, sorted back to front for alpha
  // blending, each turned by its own angle. Vertex colours carry the tint and
  // transparency; the renderer multiplies the texture with them. It draws the
  // materials one after the other: first plain squares, then discs, then
  // puffs. With puffs, what isn't a disc shows one of puffTexture()'s puffs,
  // else it is a plain square: cheaper to draw.
  Mesh mesh(const glm::vec3 &eyePosition,
            const glm::vec3 &eyeUp = glm::vec3(0, 1, 0),
            bool puffs = true) const;

private:
  std::vector<Particle> particles_;
};

} // namespace fu
