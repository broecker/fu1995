#include "fuweather/Weather.h"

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

} // namespace fuweather
