#include "fuinstructor/LessonAnalyzer.h"

#include <algorithm>

namespace fuinstructor {

std::vector<LessonEvent>
analyzeRecording(LessonAnalyzer &analyzer, const LessonSetup &setup,
                 std::span<const fuview::RecordingSample> samples) {
  std::vector<LessonEvent> out;
  analyzer.reset(setup);
  if (samples.empty()) return out;
  const float step = analyzer.info().step > 0 ? analyzer.info().step : 0.05f;
  size_t i = 0;
  // Between the samples: the attitude and velocity interpolated, as the
  // game's playback does every frame.
  for (float t = samples.front().time; t <= samples.back().time; t += step) {
    while (i + 1 < samples.size() && samples[i + 1].time < t) ++i;
    const fuview::RecordingSample &a = samples[i];
    const fuview::RecordingSample &b =
        samples[std::min(i + 1, samples.size() - 1)];
    const float u = b.time > a.time
                        ? std::clamp((t - a.time) / (b.time - a.time), 0.f, 1.f)
                        : 0.f;
    fuengine::AircraftState s;
    s.time = t;
    for (int c = 0; c < 3; ++c)
      s.axes[c] = glm::normalize(glm::mix(a.axes[c], b.axes[c], u));
    s.velocity = glm::mix(a.velocity, b.velocity, u);
    // The turn between the samples, as the game's playback works out a
    // rate from its samples (the roll checks read it).
    s.angularVelocity =
        fuengine::angularVelocityBetween(a.axes, b.axes, b.time - a.time);
    s.position = glm::dvec3(glm::mix(a.position, b.position, u));
    s.elevator = a.controls[0];
    s.aileron = a.controls[1];
    s.rudder = a.controls[2];
    s.rpm = glm::mix(a.rpm, b.rpm, u);
    s.load = glm::mix(a.load, b.load, u);
    s.airspeed = glm::dot(s.velocity, s.axes[1]);
    analyzer.update(s, fuengine::controlsFromSample(a, setup.aircraft));
    const auto &events = analyzer.events();
    out.insert(out.end(), events.begin(), events.end());
    if (analyzer.progress().status != LessonProgress::Status::Running) break;
  }
  return out;
}

} // namespace fuinstructor
