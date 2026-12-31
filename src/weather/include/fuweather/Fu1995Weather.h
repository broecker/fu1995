#pragma once
// Flight Unlimited's own thermals and wind (FLIGHT.EXE), ported in the game's
// 16.16 arithmetic; docs/WEATHER.md describes them.
//
// Each area lists ten places for a thermal. At the start of a flight the game
// takes the first two and one of the others by chance (0x7F558). In a thermal
// the air rises fastest in the middle and not at all at its edge, from 50 m
// above the ground up, and more slowly in thinner air (0x171A4). A glider has
// them whatever is set (0x60FDD).
//
// The wind (0x17038) is the same everywhere from 500 m above the ground.
// Below that it bends more and more to follow the slope of the ground.

#include <array>
#include <functional>
#include <vector>

#include "fufixed/Fixed16.h"
#include "fuweather/Weather.h"

namespace fuweather {

class Fu1995Weather : public Weather {
public:
  static constexpr const char *kId = "fu1995";
  // How many of an area's thermals stand at a time.
  static constexpr size_t kStanding = 3;
  // The lift begins this far above the ground under a thermal, in metres.
  static constexpr float kLiftFrom = 50.f;

  const WeatherInfo &info() const override;
  void reset(const Place &place, const Conditions &conditions) override;
  glm::vec3 air(const glm::dvec3 &position) const override;
  std::vector<Thermal> thermals(const glm::dvec2 &from) const override;
  std::vector<Thermal> reflections(const glm::dvec2 &from) const override;
  float liftFrom() const override { return liftFrom_; }

protected:
  // reset(), with a thermal on every one of `sites`, which is asked only if
  // there are to be any.
  void stand(const Place &place, const Conditions &conditions,
             const std::function<std::vector<ThermalSite>()> &sites);

private:
  using S = fufixed::Fixed16;
  using Vec = std::array<S, 3>;
  struct Column { // 0x1AFA00, 20 bytes each
    glm::dvec2 position;
    S base, core, strength;
  };
  // Where a point lies in the area and its reflections, which repeat.
  glm::dvec2 wrapped(double x, double y) const;
  S lift(const glm::dvec2 &at, S z) const;    // 0x171A4
  Vec windAt(double x, double y, S z) const;  // 0x17038
  Vec groundNormal(double x, double y) const; // 0x2E76C, 0x9EDDC

  Place place_;
  std::vector<Column> columns_;
  float liftFrom_ = std::numeric_limits<float>::infinity();
  S windX_{}, windY_{}; // 0x156A88, 0x156A8C: m/s
};

} // namespace fuweather
