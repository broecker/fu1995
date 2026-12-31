#pragma once

#include <random>
#include <span>
#include <vector>

#include <glm/glm.hpp>

#include "fu/FuParticles.h"

namespace fu {

// What the game shows of a thermal (0x7FAB8, 0x7FB8C): large, faint,
// brownish puffs that shoot up from the ground in its middle, one behind the
// other, and widen as they rise. docs/WEATHER.md has the numbers.
class ThermalPlumes {
public:
  static const ParticleKind kKind;

  // The game's emitter for a thermal (0x6AD5C, 0x6B898).
  static constexpr float kStep = 0.125f;         // s: it goes by steps
  static constexpr float kRate = 0.7f;           // puffs a second, by chance
  static constexpr size_t kMost = 20;            // at a time
  static constexpr float kRise = 105.f;          // m/s, at the ground
  static constexpr float kDrag = 1310 / 65536.f; // a second
  static constexpr float kLife = 0x143333 / 65536.f, kLifeMore = 2.f; // s

  struct Source {
    glm::vec3 position; // world space (y up), on the ground
    glm::vec3 air;      // the air's velocity there
  };

  // dt seconds after the last update, and after the system's own. The plumes
  // keep their order from call to call: one that is elsewhere takes its puffs
  // along. With another number of them, all start anew.
  void update(ParticleSystem &system, float dt,
              std::span<const Source> sources);

private:
  std::vector<glm::vec3> last_;
  float time_ = 0; // since the last step
  std::minstd_rand rng_{1995};
};

} // namespace fu
