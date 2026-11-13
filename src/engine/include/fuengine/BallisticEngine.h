#pragma once
// The null model: a point mass under gravity that keeps its attitude and
// stops at the ground. No air, no controls' effect on the path. It exists as
// the bar every real engine has to clear in the validation (an engine that
// predicts a recording no better than this has learnt nothing about flying),
// and as the simplest example of the interface.

#include "fuengine/FlightEngine.h"

namespace fuengine {

class BallisticEngine : public FlightEngine {
public:
  static constexpr const char *kId = "ballistic";

  const EngineInfo &info() const override;
  void reset(const AircraftSetup &setup, const AircraftState &start) override;
  void step(const Controls &controls, float dt) override;
  const AircraftState &state() const override { return state_; }

private:
  AircraftSetup setup_;
  std::shared_ptr<const World> world_;
  AircraftState state_;
};

} // namespace fuengine
