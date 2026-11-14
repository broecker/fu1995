#include "fuengine/EngineRegistry.h"

#include <stdexcept>

#include "fuengine/BallisticEngine.h"
#include "fuengine/Fu1995Engine.h"
#include "fuengine/ReplayEngine.h"
#include "fuengine/SimpleEngine.h"

namespace fuengine {

std::shared_ptr<const World> worldOf(const AircraftSetup &setup) {
  static const auto flat = std::make_shared<const World>();
  return setup.world ? setup.world : flat;
}

void EngineRegistry::add(EngineFactory factory) {
  if (!factory) throw std::invalid_argument("EngineRegistry: empty factory");
  const std::unique_ptr<FlightEngine> probe = factory();
  if (!probe)
    throw std::invalid_argument("EngineRegistry: factory made no engine");
  const EngineInfo info = probe->info();
  if (info.id.empty())
    throw std::invalid_argument("EngineRegistry: engine without an id");
  for (size_t i = 0; i < infos_.size(); ++i) {
    if (infos_[i].id != info.id) continue;
    infos_[i] = info;
    factories_[i] = std::move(factory);
    return;
  }
  infos_.push_back(info);
  factories_.push_back(std::move(factory));
}

bool EngineRegistry::contains(const std::string &id) const {
  for (const auto &info : infos_)
    if (info.id == id) return true;
  return false;
}

std::unique_ptr<FlightEngine>
EngineRegistry::create(const std::string &id) const {
  for (size_t i = 0; i < infos_.size(); ++i)
    if (infos_[i].id == id) return factories_[i]();
  std::string known;
  for (const auto &info : infos_)
    known += (known.empty() ? "" : ", ") + info.id;
  throw std::out_of_range("no flight engine \"" + id + "\" (there are: " +
                          (known.empty() ? "none" : known) + ")");
}

void registerBuiltinEngines(EngineRegistry &registry) {
  registry.add([] { return std::make_unique<SimpleEngine>(); });
  registry.add([] { return std::make_unique<BallisticEngine>(); });
  registry.add([] { return std::make_unique<Fu1995Engine>(); });
}

void registerReplayEngine(EngineRegistry &registry,
                          std::shared_ptr<const fuview::Recording> recording) {
  registry.add([recording = std::move(recording)] {
    return std::make_unique<ReplayEngine>(recording);
  });
}

} // namespace fuengine
