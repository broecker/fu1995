#pragma once
// The engines a program can choose from, by id. A registry holds factories,
// so engines are made when they are switched to and several simulations can
// each have their own.
//
//   EngineRegistry engines;
//   registerBuiltinEngines(engines);            // "simple", "ballistic"
//   registerReplayEngine(engines, recording);   // "replay"
//   engines.add("mine", [] { return std::make_unique<MyEngine>(); });

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "fuengine/FlightEngine.h"

namespace fuview {
class Recording;
}

namespace fuengine {

using EngineFactory = std::function<std::unique_ptr<FlightEngine>()>;

class EngineRegistry {
public:
  // Adds an engine, or replaces the one with this id. The info is taken from
  // an engine the factory makes, so its id is the key.
  void add(EngineFactory factory);

  bool contains(const std::string &id) const;
  // In the order they were added.
  const std::vector<EngineInfo> &engines() const { return infos_; }
  // Throws std::out_of_range naming the id and the ones there are.
  std::unique_ptr<FlightEngine> create(const std::string &id) const;

private:
  std::vector<EngineInfo> infos_;
  std::vector<EngineFactory> factories_;
};

// SimpleEngine ("simple") and BallisticEngine ("ballistic").
void registerBuiltinEngines(EngineRegistry &registry);
// ReplayEngine ("replay") for this recording.
void registerReplayEngine(EngineRegistry &registry,
                          std::shared_ptr<const fuview::Recording> recording);

} // namespace fuengine
