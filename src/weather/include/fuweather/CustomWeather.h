#pragma once
// Our own weather: what the game doesn't have goes in here, so that
// Fu1995Weather can stay as close to the game as possible.
//
// Its thermals stand anywhere, whether or not the area lists places for them:
// one in every square of 5 x 5 tiles, on a spot chosen by chance that favours
// slopes facing the sun and keeps off water. The lift in a thermal and the wind
// are the game's.

#include <vector>

#include "fuweather/Fu1995Weather.h"

namespace fuweather {

class CustomWeather : public Fu1995Weather {
public:
  static constexpr const char *kId = "custom";
  const WeatherInfo &info() const override;
  void reset(const Place &place, const Conditions &conditions) override;
  bool showsWind() const override { return showsWind_; }

private:
  bool showsWind_ = false;
};

// How much of the sun's light the ground takes up at a point, 0 (it faces away)
// to 1 (it faces the sun), over a slope of some 100 m.
double sunOn(const Place &place, const glm::dvec2 &at);

// The places for the thermals of a day (place.seed). Where only a part of a
// square is left at the east or south edge there is one by that chance; a square
// where no spot turns up that isn't in water stays without. Core and strength
// are random, within what the game's areas have.
inline constexpr int kScatterTiles = 5;
std::vector<ThermalSite> scatterSites(const Place &place);

} // namespace fuweather
