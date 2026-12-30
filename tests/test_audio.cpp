// Tests for the audio mixer (fuview_audio) on synthetic sounds.

#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "fu/FuAudio.h"

namespace fu {
namespace {

int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,    \
                   #cond);                                                     \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

bool near(float a, float b, float tolerance = 1e-3f) {
  return std::abs(a - b) <= tolerance;
}

// A mono ramp: frame i holds i * 100.
std::shared_ptr<Sound> ramp(int frames, int rate) {
  auto s = std::make_shared<Sound>();
  s->rate = rate;
  for (int i = 0; i < frames; ++i)
    s->samples.push_back(static_cast<int16_t>(i * 100));
  return s;
}

// A mono square wave with the given period in frames, at full scale / 2.
std::shared_ptr<Sound> square(int frames, int period, int rate) {
  auto s = std::make_shared<Sound>();
  s->rate = rate;
  for (int i = 0; i < frames; ++i)
    s->samples.push_back(i % period < period / 2 ? 16384 : -16384);
  return s;
}

// Frames from the first rising sign change to the next.
int risingPeriod(const std::vector<float> &stereo) {
  int first = -1;
  for (size_t i = 1; 2 * i < stereo.size(); ++i)
    if (stereo[2 * (i - 1)] < 0 && stereo[2 * i] >= 0) {
      if (first < 0)
        first = static_cast<int>(i);
      else
        return static_cast<int>(i) - first;
    }
  return -1;
}

void testPlayback() {
  Mixer m(1000);
  std::vector<float> out(2 * 8, 9.f);
  m.mix(out.data(), 8); // silence, and the buffer is overwritten
  for (float v : out) CHECK(v == 0.f);

  const auto r = ramp(4, 1000);
  const Mixer::VoiceId id = m.play(r);
  CHECK(id != Mixer::kNoVoice && m.playing(id) && m.voiceCount() == 1);
  m.mix(out.data(), 8);
  // Same rate: the samples as they are, on both sides, then silence.
  for (int i = 0; i < 4; ++i) {
    CHECK(near(out[2 * i], i * 100 / 32768.f));
    CHECK(near(out[2 * i + 1], out[2 * i]));
  }
  for (int i = 4; i < 8; ++i) CHECK(out[2 * i] == 0.f);
  CHECK(!m.playing(id) && m.voiceCount() == 0); // one-shot: gone
  CHECK(m.play(std::make_shared<Sound>()) == Mixer::kNoVoice);
  CHECK(m.play(nullptr) == Mixer::kNoVoice);
}

void testRate() {
  // Output at twice the sound's rate: every other frame interpolated.
  Mixer m(2000);
  m.play(ramp(4, 1000));
  std::vector<float> out(2 * 6);
  m.mix(out.data(), 6);
  for (int i = 0; i < 6; ++i) CHECK(near(out[2 * i], i * 50 / 32768.f));

  // Pitch: rate 2 halves the period, 0.5 doubles it.
  for (float rate : {1.f, 2.f, 0.5f}) {
    Mixer p(8000);
    p.play(square(4000, 40, 8000), {rate, 1.f, 0.f, true});
    std::vector<float> buf(2 * 1000);
    p.mix(buf.data(), 1000);
    CHECK(std::abs(risingPeriod(buf) - 40 / rate) <= 1);
  }
}

void testLoop() {
  Mixer m(1000);
  const auto id = m.play(ramp(4, 1000), {1.f, 1.f, 0.f, true});
  std::vector<float> out(2 * 10);
  m.mix(out.data(), 10);
  for (int i = 0; i < 10; ++i) CHECK(near(out[2 * i], (i % 4) * 100 / 32768.f));
  CHECK(m.playing(id) && near(*m.position(id), 10 % 4 / 1000.f));
  // Half speed: the last frame blends into the first.
  m.stop(id);
  m.play(ramp(4, 1000), {0.5f, 1.f, 0.f, true});
  m.mix(out.data(), 10);
  CHECK(near(out[2 * 7], 150 / 32768.f)); // between frames 3 and 0
  CHECK(near(out[2 * 8], 0.f));
  m.stopAll();
  CHECK(m.voiceCount() == 0);
}

void testGainPan() {
  auto loud = square(1000, 1000, 1000); // +0.5 for 500 frames
  Mixer m(1000);
  const auto id = m.play(loud, {1.f, 0.5f, 0.f, true});
  std::vector<float> out(2 * 4);
  m.mix(out.data(), 4); // starts at its gain
  CHECK(near(out[0], 0.25f) && near(out[7], 0.25f));
  // A new gain ramps over the next call.
  CHECK(m.set(id, {1.f, 1.f, 0.f, true}));
  m.mix(out.data(), 4);
  CHECK(near(out[0], 0.5f * (0.5f + 0.5f / 4)) && near(out[6], 0.5f));
  // Pan: balance.
  m.set(id, {1.f, 1.f, -1.f, true});
  m.mix(out.data(), 4);
  CHECK(near(out[6], 0.5f) && out[7] == 0.f);
  m.set(id, {1.f, 1.f, 0.5f, true});
  m.mix(out.data(), 4);
  CHECK(near(out[6], 0.25f) && near(out[7], 0.5f));
  // Master gain, and clamping of the sum.
  m.setMasterGain(0.5f);
  m.set(id, {1.f, 1.f, 0.f, true});
  m.mix(out.data(), 4);
  CHECK(near(out[6], 0.25f));
  m.setMasterGain(10.f);
  m.mix(out.data(), 4);
  CHECK(out[6] == 1.f);
  CHECK(!m.set(Mixer::kNoVoice, {}));
}

void testGroups() {
  auto loud = square(1000, 1000, 1000); // +0.5 for 500 frames
  Mixer m(1000);
  const VoiceSettings effect{.pan = -1.f, .loop = true},
      speech{.pan = 1.f, .loop = true, .group = SoundGroup::Speech};
  m.play(loud, effect); // on the left
  m.play(loud, speech); // on the right
  std::vector<float> out(2 * 4);
  const auto plays = [&](float left, float right) {
    m.mix(out.data(), 4);
    return near(out[6], left) && near(out[7], right);
  };
  CHECK(plays(0.5f, 0.5f)); // both in full unless something is set
  m.setGroupGain(SoundGroup::Effects, 0.5f);
  CHECK(plays(0.25f, 0.5f));
  m.setGroupGain(SoundGroup::Speech, 0.f);
  CHECK(plays(0.25f, 0.f));
  m.setGroupGain(SoundGroup::Speech, 0.8f);
  m.setMasterGain(0.5f); // of both
  CHECK(plays(0.125f, 0.2f));
  CHECK(m.groupGain(SoundGroup::Effects) == 0.5f &&
        m.groupGain(SoundGroup::Speech) == 0.8f);
  m.setGroupGain(SoundGroup::Effects, -1.f);
  CHECK(m.groupGain(SoundGroup::Effects) == 0.f);
}

void testVario() {
  // `seconds` of flight at 60 pictures a second; how much of it is heard, and
  // the beeps that start.
  struct Heard {
    float share = 0, rate = 0;
    int starts = 0;
  };
  double time = 0;
  const auto fly = [&time](VarioMix &v, double &height, float &speed,
                           float climb, float faster, int seconds) {
    Heard h;
    for (int i = 0; i < 60 * seconds; ++i) {
      const float before = v.gain;
      height += climb / 60;
      speed += faster / 60;
      v.update(time += 1 / 60., height, speed, 1 / 60.f);
      if (v.gain > 0) {
        h.share += 1.f / float(60 * seconds);
        h.rate = v.rate;
        h.starts += before == 0;
      }
    }
    return h;
  };
  VarioMix v;
  double height = 1000;
  float speed = 25;
  // A glider's own sink: nothing.
  CHECK(fly(v, height, speed, -0.8f, 0, 10).share == 0);
  // Beeps, half of the time; higher and more of them in stronger lift.
  fly(v, height, speed, 1, 0, 5);
  const Heard weak = fly(v, height, speed, 1, 0, 10);
  CHECK(near(v.climb, 1) && std::abs(weak.share - 0.5f) < 0.05f);
  CHECK(std::abs(weak.starts - 24) <= 1);
  fly(v, height, speed, 4, 0, 5);
  const Heard strong = fly(v, height, speed, 4, 0, 10);
  CHECK(strong.starts > 2 * weak.starts - 1 && strong.rate > weak.rate);
  // One low tone all the time.
  fly(v, height, speed, -3, 0, 5);
  const Heard sink = fly(v, height, speed, -3, 0, 5);
  CHECK(sink.share > 0.99f && sink.starts == 0 && sink.rate < 0.7f);
  // Pulling up: the height is the speed's, so no beeps.
  v = {};
  speed = 50;
  for (int i = 0; i < 180; ++i) {
    speed -= 5 / 60.f;
    height = 1000 + (50 * 50 - speed * speed) / (2 * 9.81f);
    v.update(time += 1 / 60., height, speed, 1 / 60.f);
    CHECK(v.gain == 0);
  }
  // Nor when the flight starts again elsewhere, or stands still.
  v.update(time += 1 / 60., 3000, speed, 1 / 60.f);
  CHECK(v.climb == 0 && v.gain == 0);
  v.update(time, 3000, speed, 1 / 60.f);
  v.update(0, 3001, speed, 1 / 60.f);
  CHECK(v.climb == 0 && v.gain == 0);
  // The tone loops without a click.
  const auto tone = varioTone();
  CHECK(std::abs(tone->samples.front() - tone->samples.back()) < 4000);
}

void testStereo() {
  auto s = std::make_shared<Sound>();
  s->rate = 1000;
  s->channels = 2;
  s->samples = {8192, -8192, 16384, -16384};
  Mixer m(1000);
  m.play(s);
  std::vector<float> out(2 * 2);
  m.mix(out.data(), 2);
  CHECK(near(out[0], 0.25f) && near(out[1], -0.25f));
  CHECK(near(out[2], 0.5f) && near(out[3], -0.5f));
}

void testMixing() {
  Mixer m(1000);
  m.play(square(100, 100, 1000), {1.f, 1.f, 0.f, false});
  m.play(square(100, 100, 1000), {1.f, 0.5f, 0.f, false});
  std::vector<float> out(2 * 2);
  m.mix(out.data(), 2);
  CHECK(near(out[0], 0.75f));
}

} // namespace
} // namespace fu

int main() {
  using namespace fu;
  testPlayback();
  testRate();
  testLoop();
  testGainPan();
  testGroups();
  testVario();
  testStereo();
  testMixing();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all audio tests passed\n");
  return 0;
}
