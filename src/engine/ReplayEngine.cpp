#include "fuengine/ReplayEngine.h"

#include <algorithm>
#include <stdexcept>

namespace fuengine {

ReplayEngine::ReplayEngine(std::shared_ptr<const fuview::Recording> recording)
    : recording_(std::move(recording)) {
  if (!recording_ || recording_->samples.empty())
    throw std::invalid_argument("ReplayEngine: no recording to play");
  sample(recording_->startTime());
}

const EngineInfo &ReplayEngine::info() const {
  static const EngineInfo info{
      kId, "Recording playback",
      "Flies one of the game's flight recordings exactly as recorded; the "
      "controls are ignored.",
      0.f, false};
  return info;
}

bool ReplayEngine::finished() const {
  return state_.time >= recording_->endTime();
}

void ReplayEngine::sample(double time) {
  const fuview::Recording &r = *recording_;
  const float t =
      static_cast<float>(std::clamp(time, static_cast<double>(r.startTime()),
                                    static_cast<double>(r.endTime())));
  state_ = stateFromSample(r.at(t));
  state_.time = t;
  // Not recorded: the turn rate over a tenth of a second around t.
  const float h = 0.05f;
  const float t0 = std::max(t - h, r.startTime());
  const float t1 = std::min(t + h, r.endTime());
  state_.angularVelocity = angularVelocityBetween(
      orthonormalized(r.at(t0).axes), orthonormalized(r.at(t1).axes), t1 - t0);
}

void ReplayEngine::reset(const AircraftSetup &, const AircraftState &start) {
  sample(start.time);
}

void ReplayEngine::step(const Controls &, float dt) {
  if (dt > 0) sample(state_.time + dt);
}

} // namespace fuengine
