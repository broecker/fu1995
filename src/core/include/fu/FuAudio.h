#pragma once
// A small software mixer: a handful of voices, each a Sound played once or
// looped, at its own rate (pitch), gain and pan, mixed into stereo float
// samples. Enough for the game's needs (FLIGHT.EXE asks the same of Miles:
// rate, volume, pan, loop) with no dependency on an audio API: the viewer
// feeds SDL from mix(), tests check the samples directly.
//
// Thread-safe: mix() runs on the audio thread while the other calls come from
// the UI; one mutex guards the voices.

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "FuSound.h"

namespace fu {

// What a voice belongs to, each with a volume of its own.
enum class SoundGroup { Effects, Speech, Vario };
inline constexpr size_t kSoundGroups = 3;

struct VoiceSettings {
  float rate = 1.f; // playback speed: 2 is twice as fast, an octave up
  float gain = 1.f; // linear; changes ramp over one mix() call, without clicks
  float pan = 0.f;  // -1 left .. 1 right: balance, centre leaves both at full
  bool loop = false;
  SoundGroup group = SoundGroup::Effects;
};

class Mixer {
public:
  using VoiceId = uint32_t;
  static constexpr VoiceId kNoVoice = 0;

  explicit Mixer(int outputRate);

  int outputRate() const { return outputRate_; }

  // Starts a voice; kNoVoice for an empty sound.
  VoiceId play(std::shared_ptr<const Sound> sound,
               const VoiceSettings &settings = {});
  // Changes a playing voice; false if it has ended or was stopped.
  bool set(VoiceId voice, const VoiceSettings &settings);
  void stop(VoiceId voice);
  void stopAll();
  bool playing(VoiceId voice) const;
  size_t voiceCount() const;
  // How far a voice has got, in seconds of its sound.
  std::optional<float> position(VoiceId voice) const;

  float masterGain() const;
  void setMasterGain(float gain);
  // On top of that, for the voices of one group.
  float groupGain(SoundGroup group) const;
  void setGroupGain(SoundGroup group, float gain);

  // Writes `frames` stereo frames (left, right) into `out`, replacing what
  // is there, clamped to -1..1. Voices that run out are removed.
  void mix(float *out, size_t frames);

private:
  struct Voice {
    VoiceId id = kNoVoice;
    std::shared_ptr<const Sound> sound;
    VoiceSettings settings;
    double position = 0; // in frames of the sound
    float gain = 0;      // what the last mix() ended at
    bool started = false;
  };

  const int outputRate_;
  mutable std::mutex mutex_;
  std::vector<Voice> voices_;
  VoiceId next_ = 1;
  float master_ = 1.f;
  std::array<float, kSoundGroups> groups_{1.f, 1.f, 1.f};
};

} // namespace fu
