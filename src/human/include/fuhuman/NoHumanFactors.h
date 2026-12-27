#pragma once
// "none": a pilot nothing gets to. The sight is always clear.

#include "fuhuman/HumanFactors.h"

namespace fuhuman {

class NoHumanFactors : public HumanFactors {
public:
  static constexpr const char *kId = "none";

  const HumanFactorsInfo &info() const override;
  void reset() override {}
  void feel(float, float) override {}
  void see(const SunSight &, float) override {}
  const Vision &vision() const override { return vision_; }

private:
  Vision vision_;
};

} // namespace fuhuman
