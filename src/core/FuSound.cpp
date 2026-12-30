#include "fu/FuSound.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace fu {

namespace {

constexpr char kSignature[] = "Creative Voice File\x1a";
constexpr size_t kSignatureSize = sizeof kSignature - 1;
// One minute of 44.1 kHz stereo: far more than any game sound, and a bound
// on what a hostile file can make us allocate.
constexpr size_t kMaxSamples = 60 * 44100 * 2;

void append8(Sound &s, ByteView pcm) { // unsigned, 128 = silence
  if (s.samples.size() + pcm.size() > kMaxSamples)
    throw FormatError("VOC: too long");
  for (uint8_t v : pcm)
    s.samples.push_back(static_cast<int16_t>((v - 128) * 256));
}

void append16(Sound &s, ByteView pcm) { // signed little-endian
  if (s.samples.size() + pcm.size() / 2 > kMaxSamples)
    throw FormatError("VOC: too long");
  for (size_t i = 0; i + 1 < pcm.size(); i += 2)
    s.samples.push_back(readI16(pcm, i));
}

} // namespace

Sound decodeVoc(ByteView d) {
  if (d.size() < 26 || std::memcmp(d.data(), kSignature, kSignatureSize) != 0)
    throw FormatError("not a Creative Voice file");
  Sound s;
  int pendingRate = 0, pendingChannels = 0; // from block 8, for block 1
  int bits = 8;
  auto setFormat = [&](int rate, int channels) {
    if (rate <= 0 || channels < 1 || channels > 2)
      throw FormatError("VOC: bad sample format");
    if (s.rate == 0) { // the first block decides; later ones must agree
      s.rate = rate;
      s.channels = channels;
    } else if (channels != s.channels) {
      throw FormatError("VOC: channel count changes");
    }
  };
  for (size_t o = readU16(d, 20);;) {
    if (o >= d.size()) break; // no terminator: the data just ends
    const uint8_t type = d[o];
    if (type == 0) break;
    if (o + 4 > d.size()) throw FormatError("VOC: block header past the end");
    const size_t len = d[o + 1] | d[o + 2] << 8 | d[o + 3] << 16;
    const ByteView body = subspan(d, o + 4, len);
    switch (type) {
    case 1: { // sound data: time constant, codec, samples
      if (len < 2) throw FormatError("VOC: short sound block");
      if (body[1] != 0) throw FormatError("VOC: compressed sound data");
      if (pendingRate) {
        setFormat(pendingRate, pendingChannels);
        pendingRate = 0;
      } else {
        setFormat(1000000 / (256 - body[0]), 1);
      }
      bits = 8;
      append8(s, body.subspan(2));
      break;
    }
    case 2: // continuation, in the last block's format
      if (s.rate == 0) throw FormatError("VOC: data before its format");
      if (bits == 8)
        append8(s, body);
      else
        append16(s, body);
      break;
    case 3: { // silence: frames - 1, time constant
      if (len < 3) throw FormatError("VOC: short silence block");
      if (s.rate == 0) setFormat(1000000 / (256 - body[2]), 1);
      const size_t n = (readU16(body, 0) + 1u) * s.channels;
      if (s.samples.size() + n > kMaxSamples)
        throw FormatError("VOC: too long");
      s.samples.insert(s.samples.end(), n, 0);
      break;
    }
    case 8: { // extended: 16-bit time constant, pack, mode (0 mono, 1 stereo)
      if (len < 4) throw FormatError("VOC: short extended block");
      if (body[2] != 0) throw FormatError("VOC: compressed sound data");
      const int channels = body[3] + 1;
      pendingChannels = channels;
      pendingRate = 256000000 / (65536 - readU16(body, 0)) / channels;
      break;
    }
    case 9: { // new format: rate, bits, channels, codec
      if (len < 12) throw FormatError("VOC: short sound block");
      const uint32_t rate = readU32(body, 0);
      const int b = body[4], channels = body[5], codec = readU16(body, 6);
      if (!((b == 8 && codec == 0) || (b == 16 && codec == 4)))
        throw FormatError("VOC: unsupported sample format");
      setFormat(static_cast<int>(std::min<uint32_t>(rate, 192000)), channels);
      bits = b;
      if (bits == 8)
        append8(s, body.subspan(12));
      else
        append16(s, body.subspan(12));
      break;
    }
    default: // 4 marker, 5 text, 6/7 repeat: nothing to play
      break;
    }
    o += 4 + len;
  }
  if (s.rate == 0) throw FormatError("VOC: no sound data");
  return s;
}

namespace {

constexpr size_t kMoviIndex = 0x400; // after the header (and its palette)

bool isMovi(ByteView d) {
  return d.size() >= 4 && std::memcmp(d.data(), "MOVI", 4) == 0;
}

} // namespace

float moviSeconds(ByteView d) {
  if (!isMovi(d) || d.size() < kMoviIndex)
    throw FormatError("not a Looking Glass movie");
  return readI32(d, 0x10) / 65536.f;
}

Sound decodeMovi(ByteView d) {
  if (!isMovi(d) || d.size() < kMoviIndex)
    throw FormatError("not a Looking Glass movie");
  const uint32_t entries = readU32(d, 4);
  const uint32_t rate = readU32(d, 0x24) >> 16;
  const int channels = readU16(d, 0x20);
  if (rate < 1000 || rate > 192000 || channels < 1 || channels > 2)
    throw FormatError("MOVI: bad sound format");
  if (entries > (d.size() - kMoviIndex) / 8)
    throw FormatError("MOVI: index past the end");
  Sound s;
  s.rate = static_cast<int>(rate);
  s.channels = channels;
  for (uint32_t i = 0; i + 1 < entries; ++i) {
    const size_t e = kMoviIndex + 8 * i;
    if ((d[e + 3] & 0x7f) != 2) continue; // not sound
    const uint32_t from = readU32(d, e + 4), to = readU32(d, e + 12);
    if (to < from) throw FormatError("MOVI: chunks out of order");
    append8(s, subspan(d, from, to - from));
  }
  if (s.samples.empty()) throw FormatError("MOVI: no sound");
  s.samples.resize(s.samples.size() / channels * channels);
  return s;
}

SoundLibrary::SoundLibrary(ResFile res) : res_(std::move(res)) {
  for (const ResEntry &e : res_.entries()) ids_.push_back(e.id);
  std::sort(ids_.begin(), ids_.end());
}

std::shared_ptr<const Sound> SoundLibrary::sound(uint16_t id) const {
  if (auto it = cache_.find(id); it != cache_.end()) return it->second;
  const ResEntry *e = res_.find(id);
  if (!e) throw FormatError(res_.name() + ": no sound " + std::to_string(id));
  const Bytes data = res_.load(*e);
  auto s = std::make_shared<const Sound>(isMovi(data) ? decodeMovi(data)
                                                      : decodeVoc(data));
  cache_[id] = s;
  return s;
}

size_t SoundLibrary::memoryBytes() const {
  size_t bytes = res_.memoryBytes();
  for (const auto &[id, sound] : cache_)
    bytes += sound->samples.capacity() * sizeof(int16_t);
  return bytes;
}

float SoundLibrary::seconds(uint16_t id) const {
  if (auto it = seconds_.find(id); it != seconds_.end()) return it->second;
  if (auto it = cache_.find(id); it != cache_.end())
    return seconds_[id] = it->second->seconds();
  const ResEntry *e = res_.find(id);
  if (!e) throw FormatError(res_.name() + ": no sound " + std::to_string(id));
  const Bytes data = res_.load(*e);
  return seconds_[id] = isMovi(data) ? moviSeconds(data) : sound(id)->seconds();
}

EngineMix engineMix(Aircraft aircraft, float rpm, float timeScale) {
  // Per aircraft (Extra, Decathlon, Pitts, Sukhoi). The loops' recording
  // RPMs (0x138cf0) are the same for all; the band is the middle between
  // them +-45% for the Extra, +-25% for the others (set up at 0x1c858); the
  // levels (0x138c90) are out of 127.
  constexpr float kLowRpm = 400, kHighRpm = 2200;
  constexpr float kBand[] = {0.45f, 0.25f, 0.25f, 0.25f};
  constexpr float kLow[] = {50, 100, 110, 65}, kHigh[] = {90, 90, 75, 100};
  const int a = std::min(aircraftIndex(aircraft), 3);
  rpm = std::max(rpm, 100.f);
  timeScale = std::clamp(timeScale, 0.5f, 2.f);
  EngineMix m;
  m.lowRate = rpm / kLowRpm * timeScale;
  // The high loop never plays slower than 0.75 (after the time scale).
  m.highRate = std::max(rpm / kHighRpm * timeScale, 0.75f);
  // Across the band, u from 0 to 1: the low loop fades out as 1 - u^2
  // (0x8696c), the high one in as 1 - (1 - u)^2 (0x86920).
  const float middle = (kLowRpm + kHighRpm) / 2;
  const float from = middle * (1 - kBand[a]), to = middle * (1 + kBand[a]);
  const float u = std::clamp((rpm - from) / (to - from), 0.f, 1.f);
  m.lowGain = kLow[a] * (1 - u * u) / 127;
  m.highGain = kHigh[a] * (1 - (1 - u) * (1 - u)) / 127;
  return m;
}

WindMix windMix(Aircraft aircraft, float speed) {
  // The game passes the airspeed getter's whole mph (0x4fc44: m/s × 2.232).
  const float mph = std::abs(speed) * 2.232f;
  WindMix w;
  w.gain = std::min(mph / 300, 1.f); // × 127 / 300, out of 127
  // A rate of 0 leaves the sample at its own rate (0xa8784).
  if (isGlider(aircraft)) w.rate = 0.8f + mph / 500;
  return w;
}

void VarioMix::update(double time, double height, float airspeed,
                      float realDt) {
  constexpr float kGravity = 9.81f;
  constexpr float kSmooth = 0.8f;              // seconds
  constexpr float kPossible = 60.f;            // m/s; more is another place
  constexpr float kBeep = 0.35f, kLow = 0.22f; // loudness, a guess
  const double energy = height + airspeed * airspeed / (2 * kGravity);
  const double dt = energy_ ? time - time_ : 0;
  if (dt > 0) {
    const auto speed = static_cast<float>((energy - *energy_) / dt);
    if (std::abs(speed) < kPossible)
      climb +=
          (speed - climb) * (1 - std::exp(static_cast<float>(-dt) / kSmooth));
    else
      climb = 0;
  } else if (dt < 0) { // the flight starts again
    climb = 0;
  }
  time_ = time;
  energy_ = energy;
  if (climb >= kClimb) {
    // Up to about 1,400 Hz and 7 beeps a second, at 6 m/s.
    const float strong = std::min(climb, 6.f);
    beep_ += realDt * (1.5f + 0.9f * strong);
    beep_ -= std::floor(beep_);
    rate = (600 + 130 * strong) / 500;
    gain = beep_ < 0.5f ? kBeep : 0.f;
  } else {
    beep_ = 0;
    const float strong = std::min(kSink - climb, 6.f);
    if (strong >= 0) rate = (330 - 20 * strong) / 500;
    gain = strong >= 0 ? kLow : 0.f;
  }
}

std::shared_ptr<const Sound> varioTone() {
  static const auto tone = [] {
    auto s = std::make_shared<Sound>();
    s->rate = 44100;
    constexpr int kFrames = 441, kWaves = 5; // 500 Hz, without a seam
    for (int i = 0; i < kFrames; ++i) {
      const double a = 2 * std::numbers::pi * kWaves * i / kFrames;
      // A little of the third overtone, to be heard over the wind.
      s->samples.push_back(static_cast<int16_t>(
          32767 * (0.8 * std::sin(a) + 0.2 * std::sin(3 * a))));
    }
    return std::shared_ptr<const Sound>(std::move(s));
  }();
  return tone;
}

void StressMix::update(Aircraft aircraft, float loadShare, float speedShare,
                       float dt) {
  const bool glider = isGlider(aircraft);
  const auto fade = [dt](float gain, float perSecond) {
    gain -= gain * std::min(dt * perSecond, 1.f);
    return gain < 0.05f ? 0.f : gain;
  };
  creak = false;
  const bool strained = loadShare > 0.7f;
  if (strained) {
    const float gain = std::clamp(
        ((loadShare - 0.7f) * 2 + 0.6f) * (glider ? 0.9f : 1.13f), 0.f, 1.f);
    creak = !strained_ && gain > load;
    load = gain;
  } else {
    load = fade(load, 0.7f);
  }
  strained_ = strained;
  if (speedShare > 0.85f)
    speed = std::clamp(
        ((speedShare - 0.85f) * 4 + 0.4f) * (glider ? 0.7f : 1.f), 0.f, 1.f);
  else
    speed = fade(speed, 0.95f);
}

void TireMix::update(unsigned down, unsigned moving, float speed, float dt) {
  // Our choices, by ear and with room left for the engine: a main wheel
  // squeals after this long in the air, so not at every bump, and at full
  // volume from this speed.
  constexpr float kAirborne = 0.3f, kFullSqueal = 25.f, kMainSqueal = 0.7f;
  // Rolling is loudest at this speed; it swells and dies away this fast.
  constexpr float kFullRoll = 30.f, kRollGain = 0.5f, kRollFade = 0.1f;

  squeal = {};
  if (moving & ~moved_ & 1u) squeal[0] = 1; // the game's rule and volume
  moved_ = moving;
  for (unsigned wheel = 1; wheel < 3; ++wheel) {
    const unsigned bit = 1u << wheel;
    if (!(down & bit)) {
      offGround_[wheel] += dt;
      continue;
    }
    if ((moving & bit) && offGround_[wheel] >= kAirborne)
      squeal[wheel] = kMainSqueal * std::min(speed / kFullSqueal, 1.f);
    offGround_[wheel] = 0;
  }

  const float share = std::min(speed / kFullRoll, 1.f);
  const float gain = moving ? kRollGain * share : 0.f;
  if (moving) rollRate = 0.6f + 0.6f * share;
  rollGain += (gain - rollGain) * std::min(dt / kRollFade, 1.f);
  if (!moving && rollGain < 0.005f) rollGain = 0;
}

std::string soundName(uint16_t id) {
  static const char *const kEngine[] = {"engine start", "engine, low loop",
                                        "engine, high loop", "engine catching"};
  if (id >= 0x4b0 && id < 0x4c0)
    return std::string(aircraftName(*aircraftFromIndex((id - 0x4b0) / 4))) +
           ": " + kEngine[(id - 0x4b0) % 4];
  switch (id) {
  case kWindSound:
    return "wind rush";
  case 0x4c1:
    return "woof: engine, low loop (the 'woof' setting)";
  case 0x4c2:
    return "woof: engine, high loop (the 'woof' setting)";
  case 0x4c3:
  case 0x4c7:
    return "click";
  case kCrashSound:
    return "crash";
  case 0x4c6:
  case 0x4c9:
  case 0x4ca:
  case 0x4cb:
  case 0x4cc:
  case 0x4cd:
  case 0x4ce:
  case 0x4cf:
  case 0x4d0:
  case 0x4d1:
    return "a piece of the wreck hitting the ground (one of ten)";
  case 0x4d2:
    return "aircraft flying by";
  case 0x4d3:
    return "instructor: \"good\"";
  case 0x4d4:
    return "game startup";
  case 0x4d5:
    return "Looking Glass logo";
  case 0x4d6:
    return "hoop passed";
  case 0x4d7:
  case 0x4d8:
    return "high RPM?";
  case kSquealSound:
    return "tire squeal";
  case kRollSound:
    return "tires rolling";
  case 0x4db:
    return "stall horn";
  case 0x4dc:
    return "mission accomplished jingle?";
  case 0x4dd:
    return "cracking open a beer";
  case 0x4de:
  case 0x4df:
  case 0x4e0:
  case 0x4e1:
  case 0x4e2:
  case 0x4e3:
  case 0x4e4:
    return "FBO arcade cabinet";
  case kLoadSound:
    return "airframe creaking under load";
  case kSpeedSound:
    return "airframe rattling, too fast";
  default:
    return "";
  }
}

} // namespace fu
