#include "fuview/FuSmoke.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace fuview {

namespace {

// Every nth second we will spawn a new particle.
constexpr float emissionRate = 0.01f;

// How long smoke particles should live, in seconds.
constexpr float particleTtl = 8.f;

constexpr float particleSize = 1.2f;
// Fresh particles are this much larger or smaller at random.
constexpr float sizeJitter = 0.2f;
// How far from the emitter, at most, a particle starts (in particle sizes).
constexpr float spawnJitter = 0.3f;
// Growth per second, as the smoke spreads.
constexpr float growth = 1.1f;

// The idle and full RPM of the powered aircraft. These are fuengine's
// provisional ControlScaling values (one set for all four).
constexpr float idleRpm = 600.f, fullRpm = 2700.f;
constexpr int glider = 4;

// Colours: white smoke oil, dark exhaust at full power, and the grey the
// trail turns as it ages.
constexpr glm::vec3 cleanColor{0.92f, 0.92f, 0.92f};
constexpr glm::vec3 sootyColor{0.22f, 0.20f, 0.19f};
constexpr glm::vec3 agedColor{0.80f, 0.80f, 0.82f};
// Most soot (at full power): never quite black.
constexpr float maxSoot = 0.85f;
// The soot thins out over about this many seconds (about 70 m at 100 mph).
constexpr float sootLife = 1.5f;
// Opacity of a fresh particle; sooty ones are denser.
constexpr float startAlpha = 0.55f, sootAlpha = 0.25f;
// Fresh particles fade in over this many seconds (no hard pop at the nozzle).
constexpr float fadeIn = 0.1f;

uint8_t toByte(float v) {
  return static_cast<uint8_t>(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f);
}

} // namespace

float exhaustPower(int aircraft, float rpm) {
  if (aircraft == glider) return 0.f;
  return std::clamp((rpm - idleRpm) / (fullRpm - idleRpm), 0.f, 1.f);
}

void SmokeSystem::update(float dt, std::span<const glm::vec3> emitters,
                         bool emitting, float power) {
  // Paused (or time running backwards): the trail stays as it is.
  if (!(dt > 0.f)) return;

  for (auto &p : smokeParticles_) p.age += dt;

  // TODO: Smoke should drift down and/or with the wind?

  std::erase_if(smokeParticles_,
                [](const Particle &p) { return p.age >= particleTtl; });

  if (!emitting) return;
  nextEmission_ -= dt;
  if (nextEmission_ > 0.f) return;
  nextEmission_ = emissionRate;

  // A bit more soot the harder the engine works, mostly near full power.
  const float load = std::clamp(power, 0.f, 1.f);
  const float soot = maxSoot * load * load;
  std::uniform_real_distribution<float> unit(-1.f, 1.f);
  for (const glm::vec3 &emitter : emitters) {
    // A random point in a small sphere around the emitter.
    glm::vec3 offset;
    do {
      offset = glm::vec3(unit(rng_), unit(rng_), unit(rng_));
    } while (glm::dot(offset, offset) > 1.f);
    const float size = particleSize * (1.f + sizeJitter * unit(rng_));
    smokeParticles_.push_back(
        {.worldPosition = emitter + offset * spawnJitter * size,
         .size = size,
         .age = 0.f,
         .soot = soot});
  }
}

Mesh SmokeSystem::getParticles(const glm::vec3 &eyePosition,
                               const glm::vec3 &eyeUp) const {
  Mesh mesh;

  // Back to front: blending needs the far particles drawn first.
  std::vector<float> distance(smokeParticles_.size());
  std::vector<size_t> order(smokeParticles_.size());
  for (size_t i = 0; i < smokeParticles_.size(); ++i) {
    const glm::vec3 d = smokeParticles_[i].worldPosition - eyePosition;
    distance[i] = glm::dot(d, d);
  }
  std::iota(order.begin(), order.end(), size_t{0});
  std::sort(order.begin(), order.end(),
            [&](size_t a, size_t b) { return distance[a] > distance[b]; });

  for (size_t i : order) {
    const Particle &p = smokeParticles_[i];
    if (distance[i] < 1e-6f) continue; // at the eye: no direction to face
    const glm::vec3 z = glm::normalize(p.worldPosition - eyePosition);
    glm::vec3 x = glm::cross(eyeUp, z);
    if (glm::dot(x, x) < 1e-6f) x = glm::cross(glm::vec3(1, 0, 0), z);
    x = glm::normalize(x);
    const glm::vec3 y = glm::cross(z, x);

    const float half = p.size * std::pow(growth, p.age) / 2;

    // now build the quad.
    // a +---+ d
    //   | \ |
    // b +---+ c
    const uint32_t a =
        mesh.addVertex(p.worldPosition - x * half + y * half + z);
    mesh.addVertex(p.worldPosition - x * half - y * half + z);
    mesh.addVertex(p.worldPosition + x * half - y * half + z);
    mesh.addVertex(p.worldPosition + x * half + y * half + z);

    // Soot thins out quickly; the whole trail then greys and fades.
    const float life = p.age / particleTtl;
    const float soot = p.soot * std::exp(-p.age / sootLife);
    const glm::vec3 color =
        glm::mix(glm::mix(cleanColor, sootyColor, soot), agedColor, life);
    const float alpha = (startAlpha + sootAlpha * soot) *
                        std::min(1.f, p.age / fadeIn) * (1.f - life) *
                        (1.f - life);
    mesh.addQuad(
        a, a + 1, a + 2, a + 3,
        Rgba{toByte(color.r), toByte(color.g), toByte(color.b), toByte(alpha)});
  }

  return mesh;
}

} // namespace fuview
