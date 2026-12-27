#include "fuhuman/HumanFactorsRegistry.h"

#include <stdexcept>

#include "fuhuman/Fu1995HumanFactors.h"
#include "fuhuman/NoHumanFactors.h"

namespace fuhuman {

void HumanFactorsRegistry::add(HumanFactorsFactory factory) {
  if (!factory)
    throw std::invalid_argument("HumanFactorsRegistry: empty factory");
  const std::unique_ptr<HumanFactors> probe = factory();
  if (!probe)
    throw std::invalid_argument("HumanFactorsRegistry: factory made nothing");
  const HumanFactorsInfo info = probe->info();
  if (info.id.empty())
    throw std::invalid_argument("HumanFactorsRegistry: a model without an id");
  for (size_t i = 0; i < infos_.size(); ++i) {
    if (infos_[i].id != info.id) continue;
    infos_[i] = info;
    factories_[i] = std::move(factory);
    return;
  }
  infos_.push_back(info);
  factories_.push_back(std::move(factory));
}

bool HumanFactorsRegistry::contains(const std::string &id) const {
  for (const auto &info : infos_)
    if (info.id == id) return true;
  return false;
}

std::unique_ptr<HumanFactors>
HumanFactorsRegistry::create(const std::string &id) const {
  for (size_t i = 0; i < infos_.size(); ++i)
    if (infos_[i].id == id) return factories_[i]();
  std::string known;
  for (const auto &info : infos_)
    known += (known.empty() ? "" : ", ") + info.id;
  throw std::out_of_range("no human factors \"" + id + "\" (there are: " +
                          (known.empty() ? "none" : known) + ")");
}

void registerBuiltinHumanFactors(HumanFactorsRegistry &registry) {
  registry.add([] { return std::make_unique<NoHumanFactors>(); });
  registry.add([] { return std::make_unique<Fu1995HumanFactors>(); });
}

} // namespace fuhuman
