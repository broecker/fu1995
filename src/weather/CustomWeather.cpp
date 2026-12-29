#include "fuweather/CustomWeather.h"

#include <algorithm>
#include <cmath>
#include <random>

#include <glm/geometric.hpp>

namespace fuweather {
namespace {

constexpr double kSide = kScatterTiles * 768.0; // of a square, in metres
// Most of the game's sixty places are within these.
constexpr double kCore[] = {30, 90}, kStrength[] = {3, 9};
constexpr double kShore = 60;  // m to keep from water
constexpr double kSlope = 100; // m over which a slope is measured
// Among so many spots one is drawn, each with a chance of its sun to this
// power: a slope of 30 degrees that faces a sun 45 degrees up has 3.5 times
// the chance of level ground, one that faces away a fiftieth of it.
constexpr int kSpots = 30;
constexpr double kFavour = 4;

bool dry(const Place &place, const glm::dvec2 &p) {
  if (!place.water) return true;
  for (const glm::dvec2 &by :
       {glm::dvec2(0, 0), glm::dvec2(kShore, 0), glm::dvec2(-kShore, 0),
        glm::dvec2(0, kShore), glm::dvec2(0, -kShore)})
    if (place.water(p.x + by.x, p.y + by.y)) return false;
  return true;
}

} // namespace

double sunOn(const Place &place, const glm::dvec2 &p) {
  constexpr double h = kSlope / 2;
  const glm::dvec3 normal = glm::normalize(glm::dvec3(
      place.ground(p.x - h, p.y) - place.ground(p.x + h, p.y),
      place.ground(p.x, p.y - h) - place.ground(p.x, p.y + h), 2 * h));
  return std::max(0.0, glm::dot(normal, place.sun));
}

std::vector<ThermalSite> scatterSites(const Place &place) {
  std::mt19937 random(place.seed);
  const auto between = [&](double from, double to) {
    return from + (to - from) * (random() / 4294967296.0);
  };
  std::vector<ThermalSite> out;
  for (double south = 0; south < place.size.y; south += kSide)
    for (double east = 0; east < place.size.x; east += kSide) {
      const glm::dvec2 part(std::min(kSide, place.size.x - east),
                            std::min(kSide, place.size.y - south));
      if (between(0, 1) >= part.x * part.y / (kSide * kSide)) continue;
      ThermalSite site;
      site.core = static_cast<float>(between(kCore[0], kCore[1]));
      site.strength = static_cast<float>(between(kStrength[0], kStrength[1]));
      double sum = 0;
      for (int i = 0; i < kSpots; ++i) {
        const double x = between(east, east + part.x);
        const double y = -between(south, south + part.y);
        if (!dry(place, {x, y})) continue;
        // Never quite none, for a square that is all in the shade.
        const double chance = std::pow(sunOn(place, {x, y}), kFavour) + 1e-6;
        sum += chance;
        if (between(0, sum) < chance) site.position = {x, y};
      }
      if (sum > 0) out.push_back(site);
    }
  return out;
}

const WeatherInfo &CustomWeather::info() const {
  static const WeatherInfo info{
      kId, "Custom",
      "Our own: thermals all over the area, more often on slopes that face the "
      "sun\nand never on a lake it knows of. New ones for every flight. The "
      "wind is the game's."};
  return info;
}

void CustomWeather::reset(const Place &place, const Conditions &conditions) {
  showsWind_ = conditions.showWind;
  stand(place, conditions, [&] { return scatterSites(place); });
}

} // namespace fuweather
