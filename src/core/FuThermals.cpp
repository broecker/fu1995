#include "fu/FuThermals.h"

#include <algorithm>

namespace fu {

namespace {

// The game draws a disc of 40 x (0.8 + 200 x age / life) / distance pixels'
// radius, at most 52, in a picture 320 across (0x6C11C). At a field of view
// of 90 degrees that is a quarter of the size in metres.
constexpr float kPerSize = 40 / 160.f, kWidest = 52 / 160.f;
constexpr float kFresh = 0.8f, kGrowth = 200.f;

// The disc turns what is behind it a little towards (128, 80, 80), through a
// table of colours (0x7F5BD, 0xC3088): of a channel b with the tint's c it
// leaves b x (1 - o) x (1 - o + o x c) + o x c, with o = 1/16. Blending with
// one alpha for all three channels comes within half a percent of that.
constexpr float kAlpha = 0.099f;
constexpr glm::vec3 kColor{0.317f, 0.198f, 0.198f};
// The game's areas are small enough that none of theirs is further away; in a
// large custom one those beyond would be drawn over the haze.
constexpr float kFarthest = 10000.f;

ParticleLook thermalLook(const Particle &p, bool) {
  return {.half = kPerSize * (kFresh + kGrowth * p.age / p.life),
          .color = kColor,
          .alpha = kAlpha};
}

// A longer pause than this isn't made up for.
constexpr float kLongest = 60.f;

} // namespace

const ParticleKind ThermalPlumes::kKind{.look = thermalLook,
                                        .disc = true,
                                        .widest = kWidest,
                                        .farthest = kFarthest};

void ThermalPlumes::update(ParticleSystem &system, float dt,
                           std::span<const Source> sources) {
  if (sources.size() != last_.size()) {
    system.clear(kKind);
    last_.clear();
    for (const Source &s : sources) last_.push_back(s.position);
  }
  for (size_t i = 0; i < sources.size(); ++i) {
    if (sources[i].position == last_[i]) continue;
    system.shift(kKind, static_cast<int>(i), sources[i].position - last_[i]);
    last_[i] = sources[i].position;
  }
  if (!(dt > 0.f) || sources.empty()) return;

  std::uniform_real_distribution<float> unit(0.f, 1.f);
  for (time_ = std::min(time_ + dt, kLongest); time_ >= kStep;) {
    time_ -= kStep;
    for (size_t i = 0; i < sources.size(); ++i) {
      if (unit(rng_) >= kRate * kStep) continue;
      const int source = static_cast<int>(i);
      if (system.count(kKind, source) >= kMost) continue;
      Particle p{.kind = &kKind,
                 .position = sources[i].position,
                 .velocity = {0.f, kRise, 0.f},
                 .air = sources[i].air,
                 .drag = kDrag,
                 .life = kLife + kLifeMore * unit(rng_)};
      p.source = source;
      p.advance(time_); // it came that long ago
      system.add(p);
    }
  }
}

} // namespace fu
