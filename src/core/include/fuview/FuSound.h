#pragma once
// Flight Unlimited's sound effects (HD/GENPILE/SOUNDFX.RES): Creative Voice
// (VOC) files, one per resource, 0x4b0..0x4e6. See docs/FORMATS.md.
//
// The input is untrusted: block lengths are checked against the data and
// anything this reader can't decode throws FormatError.

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fuview/Binary.h"
#include "fuview/ResFile.h"

namespace fuview {

// Decoded PCM.
struct Sound {
  int rate = 0;     // frames per second
  int channels = 1; // 1 or 2; samples interleaved
  std::vector<int16_t> samples;

  size_t frames() const { return channels ? samples.size() / channels : 0; }
  float seconds() const {
    return rate > 0 ? static_cast<float>(frames()) / rate : 0.f;
  }
};

// Decodes a Creative Voice file: 8-bit unsigned PCM (blocks 1 and 2, with an
// extended block 8 for stereo), silence (block 3) and the newer format (block
// 9: 8-bit unsigned or 16-bit signed PCM). Markers, text and repeats are
// skipped. Throws FormatError for anything else.
Sound decodeVoc(ByteView data);

// The sounds in SOUNDFX.RES, decoded on first use.
class SoundLibrary {
public:
  static constexpr const char *kFile = "SOUNDFX.RES";

  explicit SoundLibrary(ResFile res);

  // Every resource id, ascending.
  const std::vector<uint16_t> &ids() const { return ids_; }
  // Throws FormatError for an id that isn't there or doesn't decode.
  std::shared_ptr<const Sound> sound(uint16_t id) const;

private:
  ResFile res_;
  std::vector<uint16_t> ids_;
  mutable std::map<uint16_t, std::shared_ptr<const Sound>> cache_;
};

// The engine sounds of the powered aircraft (0..3; the glider has none):
// FLIGHT.EXE plays 0x4b0 + 4 * aircraft + part (0x1cd00..0x1d1a0).
enum class EngineSound {
  Start = 0,   // the starter, once
  LowLoop = 1, // looped; recorded at 400 RPM
  HighLoop = 2, // looped; recorded at 2200 RPM
  Catch = 3,   // the engine catching, once
};
constexpr uint16_t engineSound(int aircraft, EngineSound part) {
  return static_cast<uint16_t>(0x4b0 + 4 * aircraft + static_cast<int>(part));
}
constexpr uint16_t kWindSound = 0x4c0; // the rush of the wind, looped

// How FLIGHT.EXE plays the two engine loops at an RPM (0x1d810): both at
// once, each pitched by the RPM it was recorded at, their volumes
// cross-fading over a band around 1300 RPM.
struct EngineMix {
  float lowRate = 1, highRate = 1; // playback speed of each loop
  float lowGain = 0, highGain = 0; // 0..1 (the game's volume / 127)
};
// aircraft 0..3; timeScale scales both rates (the game's time compression,
// clamped to 0.5..2 as the game does). RPM below 100 counts as 100.
EngineMix engineMix(int aircraft, float rpm, float timeScale = 1.f);

// How FLIGHT.EXE plays the wind (kWindSound, 0x1da5a), for every aircraft:
// louder with airspeed, full at 300 mph. Only the glider's, which has no
// engine to cover it, also rises in pitch: 0.8 + mph / 500.
struct WindMix {
  float rate = 1;
  float gain = 0; // 0..1
};
// speed: along the nose, in m/s (the airspeed indicator's input).
WindMix windMix(int aircraft, float speed);

// What a sound is, as far as known (from FLIGHT.EXE or by ear); empty if
// not known.
std::string soundName(uint16_t id);

} // namespace fuview
