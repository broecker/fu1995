#include "fu/FuParticles.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace fu {

namespace {

uint8_t toByte(float v) {
  return static_cast<uint8_t>(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f);
}

// Puff texture: kPuffSize texels square, 2 x 2 of them.
constexpr int kPuffSize = 64;

// Smooth value noise in [0, 1] on a lattice that repeats every `period`.
float valueNoise(float x, float y, int period, uint32_t seed) {
  auto hash = [&](int i, int j) {
    uint32_t h =
        static_cast<uint32_t>((i % period + period) % period) * 0x8da6b343u ^
        static_cast<uint32_t>((j % period + period) % period) * 0xd8163841u ^
        seed * 0xcb1ab31fu;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xffffu) / 65535.f;
  };
  const int i = static_cast<int>(std::floor(x)),
            j = static_cast<int>(std::floor(y));
  const float u = x - i, v = y - j;
  const float su = u * u * (3 - 2 * u), sv = v * v * (3 - 2 * v);
  return glm::mix(glm::mix(hash(i, j), hash(i + 1, j), su),
                  glm::mix(hash(i, j + 1), hash(i + 1, j + 1), su), sv);
}

// Four octaves of value noise, in [0, 1].
float fbm(float x, float y, uint32_t seed) {
  float sum = 0, amplitude = 0.5f, total = 0;
  int period = 4;
  for (int octave = 0; octave < 4; ++octave) {
    sum +=
        amplitude * valueNoise(x * period, y * period, period, seed + octave);
    total += amplitude;
    amplitude *= 0.5f;
    period *= 2;
  }
  return sum / total;
}

// One puff into its cell of the atlas: a cluster of soft round lumps (a
// cauliflower outline) eaten into by noise, each lump shaded as a sphere lit
// from the top left, so the puff looks billowy rather than flat.
void paintPuff(Image &img, int cellX, int cellY, uint32_t seed) {
  std::minstd_rand rng(seed);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  struct Lump {
    glm::vec2 center;
    float radius;
  };
  // A big middle lump and a ring of smaller ones around it.
  std::vector<Lump> lumps{{{0.f, 0.f}, 0.5f}};
  const int ring = 6 + static_cast<int>(unit(rng) * 3);
  for (int k = 0; k < ring; ++k) {
    const float a = (k + 0.6f * unit(rng)) * 6.2831853f / ring;
    const float d = 0.3f + 0.15f * unit(rng);
    lumps.push_back(
        {d * glm::vec2(std::cos(a), std::sin(a)), 0.24f + 0.12f * unit(rng)});
  }
  const glm::vec3 light = glm::normalize(glm::vec3(-0.5f, -0.7f, 0.6f));
  for (int y = 0; y < kPuffSize; ++y) {
    for (int x = 0; x < kPuffSize; ++x) {
      // p: -1 .. 1 across the cell; q: 0 .. 1 for the noise.
      const glm::vec2 q = (glm::vec2(x, y) + 0.5f) / float(kPuffSize);
      const glm::vec2 p = 2.f * q - 1.f;
      const float n = fbm(q.x, q.y, seed);
      // Noise wobbles the outline.
      const glm::vec2 w =
          p + 0.22f * (glm::vec2(n, fbm(q.y, q.x, seed + 7)) - 0.5f);
      // The lumps here, blended without seams: density is a soft maximum,
      // the normal the lumps' sphere normals weighted towards the densest.
      float density = 0, weights = 0;
      glm::vec3 normal(0.f);
      for (const Lump &l : lumps) {
        const glm::vec2 r = (w - l.center) / l.radius;
        const float d = 1.f - glm::dot(r, r);
        if (d <= 0.f) continue;
        const float weight = d * d * d * d;
        density += weight * d;
        weights += weight;
        normal += weight * glm::vec3(r, std::sqrt(d));
      }
      if (weights > 0.f) {
        density /= weights;
        normal = glm::normalize(normal);
      } else {
        normal = glm::vec3(0, 0, 1);
      }
      float alpha = glm::smoothstep(0.f, 0.6f, density) * (0.6f + 0.4f * n);
      // Fade out before the cell's edge, so no puff is cut off.
      alpha *= glm::smoothstep(1.f, 0.88f, glm::length(p));
      const float lit = std::max(0.f, glm::dot(normal, light));
      const float shade =
          std::clamp(0.68f + 0.32f * lit + 0.12f * (n - 0.5f), 0.f, 1.f);
      uint8_t *px = img.pixel(cellX * kPuffSize + x, cellY * kPuffSize + y);
      px[0] = px[1] = px[2] = toByte(shade);
      px[3] = toByte(alpha);
    }
  }
}

} // namespace

std::shared_ptr<Image> puffTexture() {
  static const std::shared_ptr<Image> texture = [] {
    auto img = std::make_shared<Image>(2 * kPuffSize, 2 * kPuffSize);
    for (int k = 0; k < 4; ++k) paintPuff(*img, k % 2, k / 2, 1995 + 31 * k);
    return img;
  }();
  return texture;
}

std::shared_ptr<Image> discTexture() {
  static const std::shared_ptr<Image> texture = [] {
    auto img = std::make_shared<Image>(kPuffSize, kPuffSize);
    const float radius = kPuffSize / 2.f - 1;
    for (int y = 0; y < kPuffSize; ++y)
      for (int x = 0; x < kPuffSize; ++x) {
        const float d =
            glm::length(glm::vec2(x, y) + 0.5f - glm::vec2(kPuffSize / 2.f));
        uint8_t *px = img->pixel(x, y);
        px[0] = px[1] = px[2] = 255;
        px[3] = toByte(radius + 0.5f - d);
      }
    return img;
  }();
  return texture;
}

void Particle::advance(float dt) {
  velocity += (air - velocity) * std::min(1.f, drag * dt);
  position += velocity * dt;
  age += dt;
}

void ParticleSystem::update(float dt) {
  if (!(dt > 0.f)) return;
  for (Particle &p : particles_) p.advance(dt);
  std::erase_if(particles_, [](const Particle &p) { return p.age >= p.life; });
}

void ParticleSystem::clear(const ParticleKind &kind) {
  std::erase_if(particles_, [&](const Particle &p) { return p.kind == &kind; });
}

void ParticleSystem::shift(const ParticleKind &kind, int source,
                           const glm::vec3 &by) {
  for (Particle &p : particles_)
    if (p.kind == &kind && p.source == source) p.position += by;
}

size_t ParticleSystem::count(const ParticleKind &kind, int source) const {
  return static_cast<size_t>(
      std::count_if(particles_.begin(), particles_.end(), [&](const auto &p) {
        return p.kind == &kind && p.source == source;
      }));
}

Mesh ParticleSystem::mesh(const glm::vec3 &eyePosition, const glm::vec3 &eyeUp,
                          bool puffs) const {
  Mesh mesh;
  if (particles_.empty()) return mesh;
  const auto any = [&](bool disc) {
    return std::any_of(particles_.begin(), particles_.end(),
                       [&](const auto &p) { return p.kind->disc == disc; });
  };
  int discs = -1, clouds = -1; // their materials
  if (any(true)) {
    discs = static_cast<int>(mesh.materials.size());
    mesh.materials.push_back({.name = "disc", .texture = discTexture()});
  }
  if (puffs && any(false)) {
    clouds = static_cast<int>(mesh.materials.size());
    mesh.materials.push_back({.name = "puffs", .texture = puffTexture()});
  }

  // Back to front: blending needs the far particles drawn first.
  std::vector<float> distance(particles_.size());
  std::vector<size_t> order(particles_.size());
  for (size_t i = 0; i < particles_.size(); ++i) {
    const glm::vec3 d = particles_[i].position - eyePosition;
    distance[i] = glm::dot(d, d);
  }
  std::iota(order.begin(), order.end(), size_t{0});
  std::sort(order.begin(), order.end(),
            [&](size_t a, size_t b) { return distance[a] > distance[b]; });

  for (size_t i : order) {
    const Particle &p = particles_[i];
    if (distance[i] < 1e-6f) continue; // at the eye: no direction to face
    const float away = std::sqrt(distance[i]);
    const float seen = std::min(1.f, 5.f * (1.f - away / p.kind->farthest));
    if (seen <= 0.f) continue;
    const glm::vec3 z = glm::normalize(p.position - eyePosition);
    glm::vec3 right = glm::cross(eyeUp, z);
    if (glm::dot(right, right) < 1e-6f)
      right = glm::cross(glm::vec3(1, 0, 0), z);
    right = glm::normalize(right);
    const glm::vec3 up = glm::cross(z, right);
    const ParticleLook look = p.kind->look(p, puffs);
    const float angle = p.angle + p.spin * p.age;
    const float c = std::cos(angle), s = std::sin(angle);
    const float half = std::min(look.half, p.kind->widest * away);
    const glm::vec3 x = (c * right + s * up) * half;
    const glm::vec3 y = (c * up - s * right) * half;

    // now build the quad.
    // a +---+ d
    //   | \ |
    // b +---+ c
    const uint32_t a = mesh.addVertex(p.position - x + y + z);
    mesh.addVertex(p.position - x - y + z);
    mesh.addVertex(p.position + x - y + z);
    mesh.addVertex(p.position + x + y + z);
    mesh.addQuad(a, a + 1, a + 2, a + 3,
                 Rgba{toByte(look.color.r), toByte(look.color.g),
                      toByte(look.color.b), toByte(look.alpha * seen)});

    const bool disc = p.kind->disc;
    if (!puffs && !disc) continue;
    // The whole disc, or the puff's cell of the atlas: a, b, c, d = the top
    // left, bottom left, bottom right and top right. addQuad made (a, b, c)
    // and (a, c, d).
    const float size = disc ? 1.f : 0.5f;
    const Uv o = disc ? Uv(0.f) : Uv(0.5f * (p.puff % 2), 0.5f * (p.puff / 2));
    const Uv ua = o, ub = o + Uv(0, size), uc = o + Uv(size, size),
             ud = o + Uv(size, 0);
    Triangle &t0 = mesh.triangles[mesh.triangles.size() - 2];
    Triangle &t1 = mesh.triangles.back();
    t0.material = t1.material = disc ? discs : clouds;
    t0.uv = {ua, ub, uc};
    t1.uv = {ua, uc, ud};
  }

  return mesh;
}

} // namespace fu
