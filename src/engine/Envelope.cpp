#include "fuengine/Envelope.h"

#include <array>

namespace fuengine {

const Envelope &envelope(fu::Aircraft aircraft) {
  constexpr float kKnot = 1852.f / 3600.f; // m/s
  constexpr float kGauge = 1.f / 2.2306f;  // the limits' unit in m/s
  static constexpr std::array<Envelope, fu::kAircraftCount> kEnvelopes{{
      {61 * kKnot, 230 * kGauge, 10, -10},     // Extra
      {52 * kKnot, 180 * kGauge, 6, -5},       // Decathlon
      {56 * kKnot, 210 * kGauge, 6, -4},       // Pitts
      {61 * kKnot, 237.84f * kGauge, 12, -12}, // Sukhoi
      {37 * kKnot, 135 * kGauge, 6.5f, -5.3f}, // Grob
  }};
  return kEnvelopes[static_cast<size_t>(fu::aircraftIndex(aircraft))];
}

} // namespace fuengine
