#include "fuinstructor/LessonAnalyzer.h"

#include <algorithm>
#include <cstdint>

#include "fuview/FuStrings.h"

namespace fuinstructor {

std::optional<fuview::TextLine> panelLine(int slot, int item) {
  struct Entry {
    int8_t slot, item;
    uint8_t line;
  };
  static constexpr Entry kItems[] = {
      {0, 2, 0x03},  {0, 3, 0x04},  {0, 4, 0x05},  {0, 5, 0x06},  {0, 6, 0x07},
      {0, 7, 0x08},  {0, 8, 0x0a},  {0, 9, 0x0b},  {0, 10, 0x0c}, {0, 11, 0x0d},
      {0, 12, 0x0e}, {0, 13, 0x0f}, {0, 14, 0x10}, {0, 15, 0x09}, {0, 16, 0x11},
      {0, 17, 0x12}, {0, 18, 0x14}, {0, 19, 0x15}, {0, 21, 0x17}, {0, 22, 0x18},
      {0, 23, 0x19}, {0, 24, 0x1a}, {0, 25, 0x1b}, {0, 26, 0x1d}, {0, 28, 0x1e},
      {0, 29, 0x20}, {0, 30, 0x21}, {0, 31, 0x1c}, {0, 32, 0x23}, {0, 33, 0x22},
      {0, 34, 0x24}, {0, 35, 0x25}, {0, 36, 0x31}, {0, 37, 0x2e}, {2, 8, 0x35},
      {2, 9, 0x36},  {3, 19, 0x62}, {3, 20, 0x58}, {3, 21, 0x59}, {3, 22, 0x5a},
      {3, 23, 0x5b}, {3, 40, 0x75}, {4, 1, 0x26},  {4, 2, 0x27},  {4, 3, 0x28},
      {4, 4, 0x29},  {4, 5, 0x2a},  {4, 6, 0x2b},  {4, 7, 0x2c},  {4, 8, 0x2d},
      {5, 4, 0x6c},  {5, 5, 0x6d},  {5, 8, 0x71},  {5, 9, 0x72},  {5, 10, 0x73},
      {5, 11, 0x74}, {5, 13, 0x76}, {5, 20, 0x58}, {5, 21, 0x59}, {5, 22, 0x5a},
      {5, 23, 0x5b}};
  for (const Entry &e : kItems)
    if (e.slot == slot && e.item == item)
      return fuview::TextLine{fuview::kInstructorCalls, e.line};
  return std::nullopt;
}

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
