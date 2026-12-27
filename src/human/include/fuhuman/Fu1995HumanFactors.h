#pragma once
// "fu1995": Flight Unlimited's own effects, from FLIGHT.EXE
// (docs/HUMAN_FACTORS.md).
//
// A strain builds up while the load is over 50 m/s² (5.1 g) and goes down
// under it, faster the further away. As it grows the colours go, then the
// picture fades to a dark gray. The game has no red-out: negative g does
// nothing but rest the pilot. Looking towards the sun whitens the picture.

#include "fuhuman/HumanFactors.h"

namespace fuhuman {

class Fu1995HumanFactors : public HumanFactors {
public:
  static constexpr const char *kId = "fu1995";

  const HumanFactorsInfo &info() const override;
  void reset() override;
  void feel(float load, float dt) override;
  void see(const SunSight &sun, float dt) override;
  const Vision &vision() const override { return vision_; }

  float strain() const { return strain_; } // -1 ... 50; 10: gray, 20: out

private:
  float strain_ = 0.f;
  Vision vision_;
};

} // namespace fuhuman
