#include "fuengine/FlightRecorder.h"

#include <utility>

namespace fuengine {

void FlightRecorder::start(fu::Recording about) {
  flown_ = std::move(about);
  flown_.samples.clear();
  flown_.status.clear();
  any_ = false;
  on_ = true;
}

void FlightRecorder::keep(const AircraftState &state) {
  fu::RecordingSample s = sampleFromState(state);
  s.time = static_cast<float>(state.time - from_);
  flown_.samples.push_back(s);
}

void FlightRecorder::add(const AircraftState &state) {
  if (!on_ || (any_ && state.time <= last_.time)) return;
  if (!any_) from_ = state.time;
  any_ = true;
  last_ = state;
  // Half a millisecond early will do: the engines' steps don't add up exactly.
  if (flown_.samples.empty() ||
      state.time - from_ >= flown_.samples.back().time + kInterval - 0.0005)
    keep(state);
}

double FlightRecorder::seconds() const { return any_ ? last_.time - from_ : 0; }

fu::Recording FlightRecorder::stop() {
  if (any_ && seconds() > flown_.samples.back().time + 0.001) keep(last_);
  on_ = any_ = false;
  flown_.computeLoads();
  return std::exchange(flown_, {});
}

} // namespace fuengine
