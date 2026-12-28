#pragma once
// The weathers a program can choose from, by id, as
// fuengine::EngineRegistry holds the flight engines.
//
//   WeatherRegistry weathers;
//   registerBuiltinWeather(weathers); // "none", "fu1995"
//   weathers.add([] { return std::make_unique<MyClimate>(); });

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "fuweather/Weather.h"

namespace fuweather {

using WeatherFactory = std::function<std::unique_ptr<Weather>()>;

class WeatherRegistry {
public:
  // Adds a weather, or replaces the one with this id. The info is taken from
  // one the factory makes, so its id is the key.
  void add(WeatherFactory factory);

  bool contains(const std::string &id) const;
  // In the order they were added.
  const std::vector<WeatherInfo> &weathers() const { return infos_; }
  // Throws std::out_of_range naming the id and the ones there are.
  std::unique_ptr<Weather> create(const std::string &id) const;

private:
  std::vector<WeatherInfo> infos_;
  std::vector<WeatherFactory> factories_;
};

// NoWeather ("none") and Fu1995Weather ("fu1995").
void registerBuiltinWeather(WeatherRegistry &registry);

} // namespace fuweather
