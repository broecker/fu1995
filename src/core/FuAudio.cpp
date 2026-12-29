#include "fu/FuAudio.h"

#include <algorithm>
#include <cmath>

namespace fu {

namespace {

constexpr float kToFloat = 1.f / 32768.f;

} // namespace

Mixer::Mixer(int outputRate) : outputRate_(std::max(outputRate, 1)) {}

Mixer::VoiceId Mixer::play(std::shared_ptr<const Sound> sound,
                           const VoiceSettings &settings) {
  if (!sound || sound->frames() == 0 || sound->rate <= 0) return kNoVoice;
  std::lock_guard lock(mutex_);
  Voice v;
  v.id = next_++;
  if (next_ == kNoVoice) ++next_;
  v.sound = std::move(sound);
  v.settings = settings;
  voices_.push_back(std::move(v));
  return voices_.back().id;
}

bool Mixer::set(VoiceId voice, const VoiceSettings &settings) {
  std::lock_guard lock(mutex_);
  for (Voice &v : voices_)
    if (v.id == voice) {
      v.settings = settings;
      return true;
    }
  return false;
}

void Mixer::stop(VoiceId voice) {
  std::lock_guard lock(mutex_);
  std::erase_if(voices_, [&](const Voice &v) { return v.id == voice; });
}

void Mixer::stopAll() {
  std::lock_guard lock(mutex_);
  voices_.clear();
}

bool Mixer::playing(VoiceId voice) const {
  std::lock_guard lock(mutex_);
  return std::any_of(voices_.begin(), voices_.end(),
                     [&](const Voice &v) { return v.id == voice; });
}

size_t Mixer::voiceCount() const {
  std::lock_guard lock(mutex_);
  return voices_.size();
}

std::optional<float> Mixer::position(VoiceId voice) const {
  std::lock_guard lock(mutex_);
  for (const Voice &v : voices_)
    if (v.id == voice) return static_cast<float>(v.position / v.sound->rate);
  return std::nullopt;
}

float Mixer::masterGain() const {
  std::lock_guard lock(mutex_);
  return master_;
}

void Mixer::setMasterGain(float gain) {
  std::lock_guard lock(mutex_);
  master_ = std::max(gain, 0.f);
}

float Mixer::groupGain(SoundGroup group) const {
  std::lock_guard lock(mutex_);
  return groups_[static_cast<size_t>(group)];
}

void Mixer::setGroupGain(SoundGroup group, float gain) {
  std::lock_guard lock(mutex_);
  groups_[static_cast<size_t>(group)] = std::max(gain, 0.f);
}

void Mixer::mix(float *out, size_t frames) {
  std::fill(out, out + 2 * frames, 0.f);
  if (frames == 0) return;
  std::lock_guard lock(mutex_);
  for (Voice &v : voices_) {
    const Sound &s = *v.sound;
    const size_t length = s.frames();
    const int ch = s.channels;
    const double step = std::max(v.settings.rate, 0.f) *
                        static_cast<double>(s.rate) / outputRate_;
    // The gain ramps from where it was to the new setting over this call;
    // a new voice starts at its gain.
    const float target = std::max(v.settings.gain, 0.f);
    const float from = v.started ? v.gain : target;
    const float pan = std::clamp(v.settings.pan, -1.f, 1.f);
    const float left = std::min(1.f, 1.f - pan),
                right = std::min(1.f, 1.f + pan);
    const float volume =
        master_ * groups_[static_cast<size_t>(v.settings.group)];
    bool ended = false;
    for (size_t i = 0; i < frames; ++i) {
      if (v.position >= length) {
        if (!v.settings.loop) {
          ended = true;
          break;
        }
        v.position = std::fmod(v.position, static_cast<double>(length));
      }
      // Linear interpolation; a loop's last frame blends into its first.
      const size_t a = static_cast<size_t>(v.position);
      const size_t b = a + 1 < length ? a + 1 : (v.settings.loop ? 0 : a);
      const float t = static_cast<float>(v.position - a);
      auto at = [&](size_t frame, int c) {
        return s.samples[frame * ch + c] * kToFloat;
      };
      const float l0 = at(a, 0), l1 = at(b, 0);
      const float r0 = at(a, ch - 1), r1 = at(b, ch - 1);
      const float g = volume * (from + (target - from) * (i + 1) / frames);
      out[2 * i] += (l0 + (l1 - l0) * t) * g * left;
      out[2 * i + 1] += (r0 + (r1 - r0) * t) * g * right;
      v.position += step;
    }
    v.gain = target;
    v.started = true;
    if (ended) v.sound.reset(); // removed below
  }
  std::erase_if(voices_, [](const Voice &v) { return !v.sound; });
  for (size_t i = 0; i < 2 * frames; ++i)
    out[i] = std::clamp(out[i], -1.f, 1.f);
}

} // namespace fu
