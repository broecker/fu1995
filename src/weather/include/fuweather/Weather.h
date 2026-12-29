#pragma once
// The interface every weather implements: how the air moves where the aircraft
// is. A weather is a black box, as a flight engine is (fuengine/FlightEngine.h),
// which asks it for the air at every step.
//
//   weather.reset(place, conditions);          // a day over an area
//   engine.setWeather(weather);                // from now on, also in flight
//   weather.air(position);                     // m/s, over the ground
//
// Once reset, a weather doesn't change: the physics may ask it on a thread of
// its own while the program draws. For other conditions make another.

#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace fuweather {

struct WeatherInfo {
  std::string id;          // "fu1995": the registry's key
  std::string name;        // for a menu
  std::string description; // one or two sentences
};

// The game's choices, in its order ("Wind Direction", "Wind Strength").
// Where the wind blows to.
enum class WindDirection {
  North,
  NorthEast,
  East,
  SouthEast,
  South,
  SouthWest,
  West,
  NorthWest
};
enum class WindStrength { Full, Strong, Moderate, Breeze, Calm };
inline constexpr int kWindDirections = 8, kWindStrengths = 5;
const char *windName(WindDirection d); // "northeast"
const char *windName(WindStrength s);  // "breeze"
// The other way; throw std::invalid_argument, naming those there are.
WindDirection parseWindDirection(const std::string &name);
WindStrength parseWindStrength(const std::string &name);

// What the player sets.
struct Conditions {
  bool thermals = false;
  WindDirection windTo = WindDirection::North;
  WindStrength wind = WindStrength::Calm;
  bool operator==(const Conditions &) const = default;
};

// Where a thermal can stand, as an area's file lists them.
struct ThermalSite {
  glm::dvec2 position{0.0}; // game metres: x east, y north
  float core = 0;           // m; the game's thermals reach five times as far
  float strength = 0; // m/s, how fast the air rises in the middle at sea level
};

// Sites for an area that lists none, spread over all of it: one at a random
// spot in every square of kScatterTiles x kScatterTiles tiles. Where only a
// part of a square is left at the east or south edge there is one by that
// chance. Core and strength are random, within what the game's areas have.
// `suits` says whether a thermal can stand with its middle at a point (not on
// a lake, say); a square where no such spot turns up stays without.
inline constexpr int kScatterTiles = 5;
std::vector<ThermalSite>
scatterSites(const glm::dvec2 &size, uint32_t seed,
             const std::function<bool(const glm::dvec2 &)> &suits = {});

// Where the weather is.
struct Place {
  // Ground height in metres at (x east, y north). Empty: flat, at 0.
  std::function<double(double x, double y)> groundHeight;
  // The area's size in game metres, from (0, 0) east and south. Beyond it the
  // area goes on mirrored, and so do its thermals. 0: it doesn't repeat.
  glm::dvec2 size{0.0};
  std::vector<ThermalSite> sites;
  // A thermal stands on every site, instead of the few the weather picks.
  bool allSites = false;
  bool glider = false; // it is a glider that flies
  uint32_t seed = 1;   // for what the weather leaves to chance

  double ground(double x, double y) const {
    return groundHeight ? groundHeight(x, y) : 0.0;
  }
};

// A thermal that stands, for showing it.
struct Thermal {
  glm::dvec2 position{0.0}; // game metres
  float base = 0;           // the ground under it
  float radius = 0;         // m, where the lift ends
  float strength = 0;       // as ThermalSite's
};

class Weather {
public:
  virtual ~Weather() = default;

  virtual const WeatherInfo &info() const = 0;

  virtual void reset(const Place &place, const Conditions &conditions) = 0;

  // The air's velocity over the ground in m/s (x east, y north, z up).
  virtual glm::vec3 air(const glm::dvec3 &position) const = 0;
  // Those there are, the nearest copy of each to `from` if the area repeats.
  virtual std::vector<Thermal> thermals(const glm::dvec2 &from) const = 0;
  // The same with the reflections in the area's mirrored surroundings, each
  // where it is nearest to `from`: as many, in the same order, at every call.
  virtual std::vector<Thermal> reflections(const glm::dvec2 &from) const {
    return thermals(from);
  }
  // The height over which there may be lift; infinite without thermals.
  virtual float liftFrom() const {
    return std::numeric_limits<float>::infinity();
  }
};

// Still air.
class NoWeather : public Weather {
public:
  static constexpr const char *kId = "none";
  const WeatherInfo &info() const override;
  void reset(const Place &, const Conditions &) override {}
  glm::vec3 air(const glm::dvec3 &) const override { return glm::vec3(0.f); }
  std::vector<Thermal> thermals(const glm::dvec2 &) const override {
    return {};
  }
};

} // namespace fuweather
