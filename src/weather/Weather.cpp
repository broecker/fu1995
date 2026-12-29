#include "fuweather/Weather.h"

#include <algorithm>
#include <random>

#include <array>
#include <stdexcept>

namespace fuweather {
namespace {

constexpr std::array<const char *, kWindDirections> kDirections = {
    "north", "northeast", "east", "southeast",
    "south", "southwest", "west", "northwest"};
constexpr std::array<const char *, kWindStrengths> kStrengths = {
    "full", "strong", "moderate", "breeze", "calm"};

template <class E, size_t N>
E parse(const std::array<const char *, N> &names, const std::string &what,
        const std::string &name) {
  std::string known;
  for (size_t i = 0; i < N; ++i) {
    if (name == names[i]) return static_cast<E>(i);
    known += (i ? ", " : "") + std::string(names[i]);
  }
  throw std::invalid_argument("no " + what + " \"" + name +
                              "\" (there are: " + known + ")");
}

} // namespace

const char *windName(WindDirection d) {
  return kDirections.at(static_cast<size_t>(d));
}
const char *windName(WindStrength s) {
  return kStrengths.at(static_cast<size_t>(s));
}
WindDirection parseWindDirection(const std::string &name) {
  return parse<WindDirection>(kDirections, "wind direction", name);
}
WindStrength parseWindStrength(const std::string &name) {
  return parse<WindStrength>(kStrengths, "wind strength", name);
}

const WeatherInfo &NoWeather::info() const {
  static const WeatherInfo info{kId, "none",
                                "Still air: no wind and no thermals."};
  return info;
}

std::vector<ThermalSite>
scatterSites(const glm::dvec2 &size, uint32_t seed,
             const std::function<bool(const glm::dvec2 &)> &suits) {
  constexpr double kSide = kScatterTiles * 768.0; // a tile in metres
  // Most of the game's sixty places are within these.
  constexpr double kCore[] = {30, 90}, kStrength[] = {3, 9};
  constexpr int kTries = 30;
  std::mt19937 random(seed);
  const auto between = [&](double from, double to) {
    return from + (to - from) * (random() / 4294967296.0);
  };
  std::vector<ThermalSite> out;
  for (double south = 0; south < size.y; south += kSide)
    for (double east = 0; east < size.x; east += kSide) {
      const glm::dvec2 part(std::min(kSide, size.x - east),
                            std::min(kSide, size.y - south));
      if (between(0, 1) >= part.x * part.y / (kSide * kSide)) continue;
      ThermalSite site;
      site.core = static_cast<float>(between(kCore[0], kCore[1]));
      site.strength = static_cast<float>(between(kStrength[0], kStrength[1]));
      for (int i = 0; i < kTries; ++i) {
        site.position = {between(east, east + part.x),
                         -between(south, south + part.y)};
        if (suits && !suits(site.position)) continue;
        out.push_back(site);
        break;
      }
    }
  return out;
}

} // namespace fuweather
