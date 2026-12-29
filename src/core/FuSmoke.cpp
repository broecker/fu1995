#include "fu/FuSmoke.h"

#include <algorithm>
#include <cmath>

namespace fu {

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
// How fast the smoke takes on the air's speed: this share of the difference a
// second, the game's (0x60BDF).
constexpr float drag = 0xE3D7 / 65536.f;

ParticleLook smokeLook(const Particle &p, bool puffs) {
  // Soot thins out quickly; the whole trail then greys and fades.
  const float life = p.age / p.life;
  const float soot = p.soot * std::exp(-p.age / sootLife);
  return {
      .half = p.size * std::pow(growth, p.age) / 2 * (puffs ? 1.f : plainScale),
      .color =
          glm::mix(glm::mix(cleanColor, sootyColor, soot), agedColor, life),
      .alpha = (startAlpha + sootAlpha * soot) * (puffs ? 1.f : plainAlpha) *
               std::min(1.f, p.age / fadeIn) * (1.f - life) * (1.f - life)};
}

} // namespace

const ParticleKind SmokeTrail::kKind{.look = smokeLook};

float exhaustPower(Aircraft aircraft, float rpm) {
  if (isGlider(aircraft)) return 0.f;
  return std::clamp((rpm - idleRpm) / (fullRpm - idleRpm), 0.f, 1.f);
}

void SmokeTrail::update(ParticleSystem &system, float dt,
                        std::span<const glm::vec3> emitters, bool emitting,
                        float power, const glm::vec3 &air) {
  // Paused (or time running backwards): the trail stays as it is.
  if (!(dt > 0.f)) return;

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
      Particle p{.kind = &kKind,
                 .position = glm::mix(from[e], emitters[e], f) +
                             offset * spawnJitter * size,
                 .air = air,
                 .drag = drag,
                 .life = particleTtl};
      p.size = size;
      p.soot = soot;
      p.angle = maxTurn * unit(rng_);
      p.puff = static_cast<int>(rng_() % 4);
      p.spin = p.puff & 1 ? spin : -spin; // half one way, half the other
      p.advance((1.f - f) * dt);
      system.add(p);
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

} // namespace fu
