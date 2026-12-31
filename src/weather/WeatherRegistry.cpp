#include "fuweather/WeatherRegistry.h"

#include <stdexcept>

#include "fuweather/CustomWeather.h"
#include "fuweather/Fu1995Weather.h"
#include "fuweather/Weather.h"

namespace fuweather {

void WeatherRegistry::add(WeatherFactory factory) {
  if (!factory) throw std::invalid_argument("WeatherRegistry: empty factory");
  const std::unique_ptr<Weather> probe = factory();
  if (!probe)
    throw std::invalid_argument("WeatherRegistry: factory made nothing");
  const WeatherInfo info = probe->info();
  if (info.id.empty())
    throw std::invalid_argument("WeatherRegistry: a weather without an id");
  for (size_t i = 0; i < infos_.size(); ++i) {
    if (infos_[i].id != info.id) continue;
    infos_[i] = info;
    factories_[i] = std::move(factory);
    return;
  }
  infos_.push_back(info);
  factories_.push_back(std::move(factory));
}

bool WeatherRegistry::contains(const std::string &id) const {
  for (const auto &info : infos_)
    if (info.id == id) return true;
  return false;
}

std::unique_ptr<Weather> WeatherRegistry::create(const std::string &id) const {
  for (size_t i = 0; i < infos_.size(); ++i)
    if (infos_[i].id == id) return factories_[i]();
  std::string known;
  for (const auto &info : infos_)
    known += (known.empty() ? "" : ", ") + info.id;
  throw std::out_of_range("no weather \"" + id + "\" (there are: " +
                          (known.empty() ? "none" : known) + ")");
}

void registerBuiltinWeather(WeatherRegistry &registry) {
  registry.add([] { return std::make_unique<NoWeather>(); });
  registry.add([] { return std::make_unique<Fu1995Weather>(); });
  registry.add([] { return std::make_unique<CustomWeather>(); });
}

} // namespace fuweather
