#include "fuhuman/NoHumanFactors.h"

namespace fuhuman {

const HumanFactorsInfo &NoHumanFactors::info() const {
  static const HumanFactorsInfo info{
      kId, "none", "No effects: the sight stays clear whatever you fly."};
  return info;
}

} // namespace fuhuman
