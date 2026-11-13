#include "fuengine/Validation.h"

#include <algorithm>
#include <cmath>

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>

namespace fuengine {

ValidationResult validate(FlightEngine &engine,
                          const fuview::Recording &recording,
                          std::shared_ptr<const World> world,
                          const ValidationOptions &options) {
  ValidationResult result;
  result.engine = engine.info().id;

  fuview::Recording rec = recording;
  rec.unwrap();
  const auto &samples = rec.samples;
  const AircraftSetup setup{rec.aircraft, std::move(world)};

  const float fixed = engine.info().step;
  const float step = fixed > 0 ? fixed : std::max(options.step, 1e-3f);
  const int steps =
      std::max(1, static_cast<int>(std::lround(options.horizon / step)));
  result.horizon = steps * step;
  const size_t stride = static_cast<size_t>(std::max(options.stride, 1));

  double sumP = 0, sumV = 0, sumA = 0;
  for (size_t i = 1; i + 1 < samples.size(); i += stride) {
    const float t0 = samples[i].time;
    if (t0 + result.horizon > rec.endTime()) break;

    AircraftState start = stateFromSample(samples[i]);
    // Not recorded: the turn rate across the neighbouring samples.
    start.angularVelocity =
        angularVelocityBetween(orthonormalized(samples[i - 1].axes),
                               orthonormalized(samples[i + 1].axes),
                               samples[i + 1].time - samples[i - 1].time);
    engine.reset(setup, start);
    for (int k = 0; k < steps; ++k)
      engine.step(controlsFromSample(rec.at(t0 + k * step), rec.aircraft),
                  step);

    const AircraftState &got = engine.state();
    const AircraftState want = stateFromSample(rec.at(t0 + result.horizon));
    ValidationRun run;
    run.start = t0;
    run.position =
        static_cast<float>(glm::length(got.position - want.position));
    run.velocity = glm::length(got.velocity - want.velocity);
    run.attitude = glm::degrees(
        glm::length(angularVelocityBetween(want.axes, got.axes, 1.f)));
    result.runs.push_back(run);
    sumP += run.position * run.position;
    sumV += run.velocity * run.velocity;
    sumA += run.attitude * run.attitude;
    result.worstPosition = std::max(result.worstPosition, run.position);
  }
  if (const size_t n = result.runs.size()) {
    result.position = static_cast<float>(std::sqrt(sumP / n));
    result.velocity = static_cast<float>(std::sqrt(sumV / n));
    result.attitude = static_cast<float>(std::sqrt(sumA / n));
  }
  return result;
}

} // namespace fuengine
