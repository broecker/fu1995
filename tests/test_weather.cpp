// Tests for the weather (src/weather). research/oracle/weathertest compares it
// with the game's own code.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <set>
#include <stdexcept>

#include <glm/geometric.hpp>

#include "fuweather/Fu1995Weather.h"
#include "fuweather/WeatherRegistry.h"

namespace fuweather {
namespace {

int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,    \
                   #cond);                                                     \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

bool near(double a, double b, double by) { return std::abs(a - b) <= by; }

// 3 x 2 tiles, 100 m high, with five places 40 m in the core (200 m in all).
Place place() {
  Place p;
  p.groundHeight = [](double, double) { return 100.0; };
  p.size = {3 * 768.0, 2 * 768.0};
  for (int i = 0; i < 5; ++i)
    p.sites.push_back({{300.0 + 400 * i, -600.0}, 40.f, float(4 + i)});
  return p;
}
const Conditions kThermals{true, WindDirection::North, WindStrength::Calm};

void testRegistry() {
  WeatherRegistry r;
  registerBuiltinWeather(r);
  CHECK(r.weathers().size() == 2);
  CHECK(r.contains("none") && r.contains("fu1995"));
  CHECK(r.create("fu1995")->info().id == "fu1995");
  bool threw = false;
  try {
    r.create("hail");
  } catch (const std::out_of_range &) {
    threw = true;
  }
  CHECK(threw);
}

void testNames() {
  for (int i = 0; i < kWindDirections; ++i)
    CHECK(parseWindDirection(windName(WindDirection(i))) == WindDirection(i));
  for (int i = 0; i < kWindStrengths; ++i)
    CHECK(parseWindStrength(windName(WindStrength(i))) == WindStrength(i));
  bool threw = false;
  try {
    parseWindStrength("hurricane");
  } catch (const std::invalid_argument &) {
    threw = true;
  }
  CHECK(threw);
}

void testNone() {
  NoWeather w;
  w.reset(place(), {true, WindDirection::East, WindStrength::Full});
  CHECK(w.air({300, -600, 300}) == glm::vec3(0.f));
  CHECK(w.thermals({0, 0}).empty());
}

void testScatter() {
  // 12 x 7 tiles: 2 x 1 whole squares, and parts by chance.
  const glm::dvec2 size(12 * 768.0, 7 * 768.0);
  size_t least = 99, most = 0, sum = 0;
  for (uint32_t seed = 1; seed <= 200; ++seed) {
    const auto sites = scatterSites(size, seed);
    least = std::min(least, sites.size());
    most = std::max(most, sites.size());
    sum += sites.size();
    for (const ThermalSite &s : sites) {
      CHECK(s.position.x >= 0 && s.position.x <= size.x);
      CHECK(s.position.y <= 0 && s.position.y >= -size.y);
      CHECK(s.core >= 30 && s.core <= 90 && s.strength >= 3 && s.strength <= 9);
    }
    // One in each whole square.
    for (int i = 0; i < 2; ++i)
      CHECK(std::ranges::count_if(sites, [&](const ThermalSite &s) {
              return s.position.y > -3840 && s.position.x >= 3840 * i &&
                     s.position.x < 3840 * (i + 1);
            }) == 1);
  }
  CHECK(least >= 2 && most <= 6);
  CHECK(near(sum / 200.0, 12 * 7 / 25.0, 0.3));
  // Another day, other places; the same seed, the same ones.
  CHECK(scatterSites(size, 1)[0].position == scatterSites(size, 1)[0].position);
  CHECK(scatterSites(size, 1)[0].position != scatterSites(size, 2)[0].position);
  // Only where they can stand.
  for (const ThermalSite &s :
       scatterSites(size, 3, [](const glm::dvec2 &p) { return p.x > 5000; }))
    CHECK(s.position.x > 5000);
  CHECK(
      scatterSites(size, 3, [](const glm::dvec2 &) { return false; }).empty());

  // All of them stand.
  Place p = place();
  p.allSites = true;
  Fu1995Weather w;
  w.reset(p, kThermals);
  CHECK(w.thermals({0, 0}).size() == 5 && w.reflections({0, 0}).size() == 20);
}

void testReflections() {
  Fu1995Weather w;
  w.reset(place(), kThermals);
  // Four of each, in the same order from anywhere, a whole period apart.
  const auto here = w.reflections({0, 0}), there = w.reflections({9000, 5000});
  CHECK(here.size() == 12 && there.size() == 12);
  for (size_t i = 0; i < here.size(); ++i) {
    const glm::dvec2 periods = (there[i].position - here[i].position) /
                               glm::dvec2(2 * 3 * 768.0, 2 * 2 * 768.0);
    CHECK(near(periods.x, std::round(periods.x), 1e-9) &&
          near(periods.y, std::round(periods.y), 1e-9));
  }
  // thermals() has the nearest of the four.
  const auto nearest = w.thermals({0, 0});
  for (size_t i = 0; i < here.size(); ++i)
    CHECK(glm::length(nearest[i / 4].position) <=
          glm::length(here[i].position));
  CHECK(NoWeather().reflections({0, 0}).empty());
}

void testThermals() {
  Fu1995Weather w;
  w.reset(place(), kThermals);
  // The first two always stand, and one of the others, not always the same.
  CHECK(w.thermals({0, 0}).size() == 3);
  std::set<float> thirds;
  for (uint32_t seed = 1; seed < 40; ++seed) {
    Place p = place();
    p.seed = seed;
    Fu1995Weather other;
    other.reset(p, kThermals);
    const auto t = other.thermals({0, 0});
    CHECK(t[0].strength == 4 && t[1].strength == 5 && t[2].strength > 5);
    thirds.insert(t[2].strength);
  }
  CHECK(thirds.size() == 3);

  // The lift: from 50 m up, most in the middle, less in thinner air, none at
  // the edge.
  const auto up = [&](double x, double y, double z) {
    return w.air({x, y, z}).z;
  };
  CHECK(up(300, -600, 149) == 0 && up(300, -600, 151) > 3.9);
  CHECK(near(up(300, -600, 1100), 4 * std::pow(1 - 0.0065 * 1100 / 288.15, 5),
             0.02));
  CHECK(near(up(400, -600, 300) / up(300, -600, 300), 0.5, 0.01));
  CHECK(up(300, -795, 300) > 0 && up(300, -801, 300) == 0);
  // Around the area, reflected.
  const double width = 2 * 3 * 768, height = 2 * 2 * 768;
  CHECK(up(width - 300, -600, 300) == up(300, -600, 300));
  CHECK(up(300 - width, -height + 600, 300) == up(300, -600, 300));
  CHECK(up(300 + 3 * width, -600 + 2 * height, 300) == up(300, -600, 300));
  const Thermal far = w.thermals({3 * width, 0})[0];
  CHECK(far.position == glm::dvec2(3 * width - 300, 600) ||
        far.position == glm::dvec2(3 * width + 300, 600) ||
        near(std::abs(far.position.x - 3 * width), 300, 1e-6));
  CHECK(far.radius == 200 && far.base == 100);

  // Off, but not for a glider.
  Place p = place();
  w.reset(p, {});
  CHECK(w.thermals({0, 0}).empty() && up(300, -600, 300) == 0);
  p.glider = true;
  w.reset(p, {});
  CHECK(w.thermals({0, 0}).size() == 3 && up(300, -600, 300) > 3.5);

  // Without places, or without an area that repeats.
  p.sites.resize(1);
  p.size = {0, 0};
  w.reset(p, {});
  CHECK(w.thermals({5000, 0}).size() == 1 && up(300, -600, 300) > 3.5);
  p.sites.clear();
  w.reset(p, kThermals);
  CHECK(w.thermals({0, 0}).empty());
}

void testWind() {
  Fu1995Weather w;
  const double mph = 0.447;
  w.reset(place(), {false, WindDirection::East, WindStrength::Full});
  glm::vec3 v = w.air({500, -500, 2000});
  CHECK(near(v.x, 20 * mph, 0.02) && v.y == 0 && v.z == 0);
  w.reset(place(), {false, WindDirection::SouthWest, WindStrength::Breeze});
  v = w.air({500, -500, 2000});
  CHECK(near(v.x, -5 * mph * std::sqrt(0.5), 0.02) && near(v.x, v.y, 1e-3));

  // Up a slope of one in four towards the east, close to the ground; along
  // it to the north; and level from 500 m above it.
  Place p = place();
  p.groundHeight = [](double x, double) { return x / 4; };
  w.reset(p, {false, WindDirection::East, WindStrength::Full});
  v = w.air({1000, -500, 251});
  CHECK(v.z > 1.5 && near(v.z / v.x, 0.25, 0.01));
  CHECK(near(w.air({1000, -500, 500}).z, v.z / 2, 0.05));
  CHECK(near(w.air({1000, -500, 751}).z, 0, 0.01));
  w.reset(p, {false, WindDirection::North, WindStrength::Full});
  CHECK(near(w.air({1000, -500, 251}).z, 0, 0.001));
  // The slope falls to the south: a north wind climbs it.
  p.groundHeight = [](double, double y) { return 500 + y / 4; };
  w.reset(p, {false, WindDirection::North, WindStrength::Full});
  CHECK(w.air({1000, -500, 376}).z > 1.5);
}

} // namespace
} // namespace fuweather

int main() {
  using namespace fuweather;
  testRegistry();
  testNames();
  testNone();
  testThermals();
  testReflections();
  testScatter();
  testWind();
  if (failures) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("fuview_weather: all checks passed\n");
  return 0;
}
