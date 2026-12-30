#pragma once
// Flight Unlimited's sounds: the effects (HD/GENPILE/SOUNDFX.RES, Creative
// Voice files) and the flight instructor's voice (CDROM/xxxPILE/AUDINSTR.RES,
// Looking Glass movies holding only sound), one per resource. See
// docs/FORMATS.md.
//
// The input is untrusted: block lengths are checked against the data and
// anything this reader can't decode throws FormatError.

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "fu/Aircraft.h"
#include "fu/Binary.h"
#include "fu/ResFile.h"

namespace fu {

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

// Decodes the sound of a Looking Glass movie ("MOVI", as in System Shock):
// a 0x400-byte header (the sample rate at 0x24, 16.16), an index of 8-byte
// entries at 0x400 (24-bit time, chunk type, offset) and the chunks. Audio
// chunks (type 2) hold 8-bit unsigned PCM; other chunks are skipped. Throws
// FormatError if there is no sound or the index points outside the data.
Sound decodeMovi(ByteView data);
// A movie's length in seconds, from its header, without decoding it.
float moviSeconds(ByteView data);

// The sounds in a resource file (Creative Voice files or movies), decoded on
// first use.
class SoundLibrary {
public:
  static constexpr const char *kFile = "SOUNDFX.RES";

  explicit SoundLibrary(ResFile res);

  // Every resource id, ascending.
  const std::vector<uint16_t> &ids() const { return ids_; }
  // Throws FormatError for an id that isn't there or doesn't decode.
  std::shared_ptr<const Sound> sound(uint16_t id) const;
  // Its length, without decoding a movie; throws like sound().
  float seconds(uint16_t id) const;
  // The file, and the sounds decoded so far.
  size_t memoryBytes() const;

private:
  ResFile res_;
  std::vector<uint16_t> ids_;
  mutable std::map<uint16_t, std::shared_ptr<const Sound>> cache_;
  mutable std::map<uint16_t, float> seconds_;
};

// The instructor's voice: 1,571 clips (0x1db0..0x23d2) in each language, in
// a folder of its own on the CD.
struct InstructorLanguage {
  const char *name;
  const char *folder;
};
constexpr const char *kInstructorFile = "AUDINSTR.RES";
// Played for a line that has no recording (identified by ear).
constexpr uint16_t kInstructorFallback = 0x1db0;
constexpr InstructorLanguage kInstructorLanguages[] = {
    {"English", "ENGPILE"}, {"French", "FRNPILE"}, {"German", "GERPILE"}};

// The engine sounds of the powered aircraft (the glider has none):
// FLIGHT.EXE plays 0x4b0 + 4 * aircraft + part (0x1cd00..0x1d1a0).
enum class EngineSound {
  Start = 0,    // the starter, once
  LowLoop = 1,  // looped; recorded at 400 RPM
  HighLoop = 2, // looped; recorded at 2200 RPM
  Catch = 3,    // the engine catching, once
};
constexpr uint16_t engineSound(Aircraft aircraft, EngineSound part) {
  return static_cast<uint16_t>(0x4b0 + 4 * aircraftIndex(aircraft) +
                               static_cast<int>(part));
}
constexpr uint16_t kWindSound = 0x4c0; // the rush of the wind, looped

// How FLIGHT.EXE plays the two engine loops at an RPM (0x1d810): both at
// once, each pitched by the RPM it was recorded at, their volumes
// cross-fading over a band around 1300 RPM.
struct EngineMix {
  float lowRate = 1, highRate = 1; // playback speed of each loop
  float lowGain = 0, highGain = 0; // 0..1 (the game's volume / 127)
};
// For a powered aircraft; timeScale scales both rates (the game's time
// compression, clamped to 0.5..2 as the game does). RPM below 100 counts as
// 100.
EngineMix engineMix(Aircraft aircraft, float rpm, float timeScale = 1.f);

// How FLIGHT.EXE plays the wind (kWindSound, 0x1da5a), for every aircraft:
// louder with airspeed, full at 300 mph. Only the glider's, which has no
// engine to cover it, also rises in pitch: 0.8 + mph / 500.
struct WindMix {
  float rate = 1;
  float gain = 0; // 0..1
};
// speed: along the nose, in m/s (the airspeed indicator's input).
WindMix windMix(Aircraft aircraft, float speed);

// The airframe's complaints before it breaks, as FLIGHT.EXE plays them
// (0x1d704): a creak from 70 % of the load that breaks it, once each time the
// load comes back, and a looped rattle from 85 % of the airspeed.
constexpr uint16_t kLoadSound = 0x4e5, kSpeedSound = 0x4e6;
constexpr uint16_t kCrashSound = 0x4c8;
// One of these for a piece of the wreck that hits the ground hard.
constexpr std::array<uint16_t, 10> kKnockSounds = {
    0x4c6, 0x4c9, 0x4ca, 0x4cc, 0x4cd, 0x4cb, 0x4ce, 0x4cf, 0x4d0, 0x4d1};
struct StressMix {
  float load = 0, speed = 0; // gains, 0..1
  bool creak = false;        // the load's sound starts (again)

  // The shares of what breaks the aircraft (1: it does), dt seconds after the
  // last ones. The sounds fade once the stress is gone.
  void update(Aircraft aircraft, float loadShare, float speedShare, float dt);

private:
  bool strained_ = false; // in the last update
};

// The tires. FLIGHT.EXE squeals (0x62494) when the tail wheel starts to move
// over the ground at more than 1 m/s: at a touchdown, but also as a take-off
// run begins. Its table (0x13a788) holds the squeal for the main wheels too,
// but the code stops after the first. The rolling sound is on the disc and
// nothing in FLIGHT.EXE plays it. Here, not as in the game, the main wheels
// squeal when they touch down, and rolling is heard, faster and louder with
// the speed over the ground.
constexpr uint16_t kSquealSound = 0x4d9, kRollSound = 0x4da;
struct TireMix {
  // Volumes (0..1) of the squeals that start now, 0 for none: the tail wheel,
  // the right main wheel, the left.
  std::array<float, 3> squeal{};
  float rollRate = 1, rollGain = 0; // of the rolling sound, looped

  // The wheels on the ground and those moving over it at more than 1 m/s, a
  // bit each in the order above (AircraftState's wheelsDown and wheelsMoving);
  // the speed over the ground in m/s; dt seconds after the last ones.
  void update(unsigned down, unsigned moving, float speed, float dt);

private:
  unsigned moved_ = 0;               // moving in the last update
  std::array<float, 3> offGround_{}; // s since each was last on the ground
};

// The glider's variometer, heard as pilots have it today; the game has only the
// needle. Beeps while it climbs, higher and quicker the faster, a low steady
// tone while it sinks faster than a glider does in still air, and nothing in
// between. What counts is height and speed together ("total energy"), so
// trading one for the other, as in pulling up, isn't taken for rising air.
struct VarioMix {
  // m/s: beeps from here up, the low tone from there down.
  static constexpr float kClimb = 0.2f, kSink = -1.5f;
  float climb = 0;          // m/s, smoothed
  float rate = 1, gain = 0; // of varioTone(), looped

  // The height (m) and the airspeed (m/s) at `time` simulated seconds;
  // `realDt` seconds have really passed since the last ones.
  void update(double time, double height, float airspeed, float realDt);

private:
  double time_ = 0;              // of the last ones
  std::optional<double> energy_; // theirs, as a height
  float beep_ = 0;               // 0..1, how far into a beep and its pause
};
// A soft tone of 500 Hz to loop.
std::shared_ptr<const Sound> varioTone();

// What a sound is, as far as known (from FLIGHT.EXE or by ear); empty if
// not known.
std::string soundName(uint16_t id);

} // namespace fu
