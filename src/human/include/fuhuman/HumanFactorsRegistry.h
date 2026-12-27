#pragma once
// The human factors a program can choose from, by id, as
// fuengine::EngineRegistry holds the flight engines.
//
//   HumanFactorsRegistry factors;
//   registerBuiltinHumanFactors(factors); // "none", "fu1995"
//   factors.add([] { return std::make_unique<MyPilot>(); });

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "fuhuman/HumanFactors.h"

namespace fuhuman {

using HumanFactorsFactory = std::function<std::unique_ptr<HumanFactors>()>;

class HumanFactorsRegistry {
public:
  // Adds a model, or replaces the one with this id. The info is taken from
  // one the factory makes, so its id is the key.
  void add(HumanFactorsFactory factory);

  bool contains(const std::string &id) const;
  // In the order they were added.
  const std::vector<HumanFactorsInfo> &models() const { return infos_; }
  // Throws std::out_of_range naming the id and the ones there are.
  std::unique_ptr<HumanFactors> create(const std::string &id) const;

private:
  std::vector<HumanFactorsInfo> infos_;
  std::vector<HumanFactorsFactory> factories_;
};

// NoHumanFactors ("none") and Fu1995HumanFactors ("fu1995").
void registerBuiltinHumanFactors(HumanFactorsRegistry &registry);

} // namespace fuhuman
