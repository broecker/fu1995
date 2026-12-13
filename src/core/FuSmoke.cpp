#include "fuview/FuSmoke.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace fuview {

namespace {

// A new particle every so far along the emitter's path, in particle sizes
// (the fluffy puffs overlap enough at this spacing to read as one trail) ...
constexpr float spacing = 0.6f;
// ... and at least this often, in seconds, when (nearly) standing still.
constexpr float minInterval = 0.1f;
// A longer step than this in one update is a jump (a replay looping or
// scrubbed, an aircraft reset), not flight: no trail is laid across it.
constexpr float maxStep = 100.f;
// Most particles per emitter and update.
constexpr int maxPerStep = 256;

// How long smoke particles should live, in seconds.
constexpr float particleTtl = 8.f;

// Larger than a plain square needs: the puffs don't fill their quads.
constexpr float particleSize = 1.8f;
// Plain quads (no puff texture) fill all of their area: smaller and fainter,
// to cover about what a puff does.
constexpr float plainScale = 2.f / 3, plainAlpha = 0.6f;
// Fresh particles are this much larger or smaller at random.
constexpr float sizeJitter = 0.2f;
// How far from the emitter, at most, a particle starts (in particle sizes).
constexpr float spawnJitter = 0.3f;
// Growth per second, as the smoke spreads.
constexpr float growth = 1.12f;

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
constexpr float startAlpha = 0.9f, sootAlpha = 0.1f;
// Puffs start turned by up to this much (radians) and turn slowly as they
// drift (per second, either way); not further, as the texture's light comes
// from the top left.
constexpr float maxTurn = 0.5f, spin = 0.1f;
// Fresh particles fade in over this many seconds (no hard pop at the nozzle).
constexpr float fadeIn = 0.1f;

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

std::shared_ptr<Image> smokeTexture() {
  static const std::shared_ptr<Image> texture = [] {
    auto img = std::make_shared<Image>(2 * kPuffSize, 2 * kPuffSize);
    for (int k = 0; k < 4; ++k) paintPuff(*img, k % 2, k / 2, 1995 + 31 * k);
    return img;
  }();
  return texture;
}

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

  // Where the emitters were at the last update; a new set of emitters (or
  // a jump) starts from where they are now.
  const bool fresh = lastEmitters_.size() != emitters.size();
  const float moved = fresh || emitters.empty()
                          ? 0.f
                          : glm::distance(emitters[0], lastEmitters_[0]);
  const bool jump = moved > maxStep;
  const std::vector<glm::vec3> from =
      fresh || jump ? std::vector<glm::vec3>(emitters.begin(), emitters.end())
                    : lastEmitters_;
  lastEmitters_.assign(emitters.begin(), emitters.end());
  if (fresh || jump) toNext_ = 0.f; // a particle right where it starts
  sinceEmission_ += dt;
  if (!emitting || emitters.empty()) {
    toNext_ = 0.f; // starts with a particle at once
    return;
  }

  // A bit more soot the harder the engine works, mostly near full power.
  const float load = std::clamp(power, 0.f, 1.f);
  const float soot = maxSoot * load * load;
  std::uniform_real_distribution<float> unit(-1.f, 1.f);
  // A particle at fraction f of this step along every emitter's path, as old
  // as the time since the emitter passed there.
  auto emit = [&](float f) {
    for (size_t e = 0; e < emitters.size(); ++e) {
      // A random point in a small sphere around the emitter.
      glm::vec3 offset;
      do {
        offset = glm::vec3(unit(rng_), unit(rng_), unit(rng_));
      } while (glm::dot(offset, offset) > 1.f);
      const float size = particleSize * (1.f + sizeJitter * unit(rng_));
      smokeParticles_.push_back(
          {.worldPosition =
               glm::mix(from[e], emitters[e], f) + offset * spawnJitter * size,
           .size = size,
           .age = (1.f - f) * dt,
           .soot = soot,
           .angle = maxTurn * unit(rng_),
           .puff = static_cast<int>(rng_() % 4)});
    }
    sinceEmission_ = (1.f - f) * dt;
  };

  const float step = jump ? 0.f : moved;
  float at = toNext_; // along this step, to the next particle
  for (int n = 0; at <= step && n < maxPerStep; ++n) {
    emit(step > 0.f ? at / step : 1.f);
    at += spacing * particleSize;
  }
  toNext_ = std::max(0.f, at - step);
  if (sinceEmission_ >= minInterval) {
    emit(1.f);
    toNext_ = spacing * particleSize;
  }
}

Mesh SmokeSystem::getParticles(const glm::vec3 &eyePosition,
                               const glm::vec3 &eyeUp, bool puffs) const {
  Mesh mesh;
  if (smokeParticles_.empty()) return mesh;
  if (puffs)
    mesh.materials.push_back({.name = "smoke", .texture = smokeTexture()});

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
    glm::vec3 right = glm::cross(eyeUp, z);
    if (glm::dot(right, right) < 1e-6f)
      right = glm::cross(glm::vec3(1, 0, 0), z);
    right = glm::normalize(right);
    const glm::vec3 up = glm::cross(z, right);
    // Turned by the puff's angle, slowly spinning (half one way, half the
    // other).
    const float angle = p.angle + (p.puff & 1 ? spin : -spin) * p.age;
    const float c = std::cos(angle), s = std::sin(angle);
    const float half =
        p.size * std::pow(growth, p.age) / 2 * (puffs ? 1.f : plainScale);
    const glm::vec3 x = (c * right + s * up) * half;
    const glm::vec3 y = (c * up - s * right) * half;

    // now build the quad.
    // a +---+ d
    //   | \ |
    // b +---+ c
    const uint32_t a = mesh.addVertex(p.worldPosition - x + y + z);
    mesh.addVertex(p.worldPosition - x - y + z);
    mesh.addVertex(p.worldPosition + x - y + z);
    mesh.addVertex(p.worldPosition + x + y + z);

    // Soot thins out quickly; the whole trail then greys and fades.
    const float life = p.age / particleTtl;
    const float soot = p.soot * std::exp(-p.age / sootLife);
    const glm::vec3 color =
        glm::mix(glm::mix(cleanColor, sootyColor, soot), agedColor, life);
    const float alpha =
        (startAlpha + sootAlpha * soot) * (puffs ? 1.f : plainAlpha) *
        std::min(1.f, p.age / fadeIn) * (1.f - life) * (1.f - life);
    mesh.addQuad(
        a, a + 1, a + 2, a + 3,
        Rgba{toByte(color.r), toByte(color.g), toByte(color.b), toByte(alpha)});

    if (!puffs) continue;
    // The puff's cell of the atlas: a, b, c, d = its top left, bottom left,
    // bottom right and top right. addQuad made (a, b, c) and (a, c, d).
    const Uv o(0.5f * (p.puff % 2), 0.5f * (p.puff / 2));
    const Uv ua = o, ub = o + Uv(0, 0.5f), uc = o + Uv(0.5f, 0.5f),
             ud = o + Uv(0.5f, 0);
    Triangle &t0 = mesh.triangles[mesh.triangles.size() - 2];
    Triangle &t1 = mesh.triangles.back();
    t0.material = t1.material = 0;
    t0.uv = {ua, ub, uc};
    t1.uv = {ua, uc, ud};
  }

  return mesh;
}

} // namespace fuview
