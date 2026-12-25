#include "fuinstructor/InstructorVoice.h"

#include <exception>

namespace fuinstructor {

void InstructorVoice::say(uint16_t clip) {
  if (waiting_.size() >= kMaxWaiting) waiting_.pop_front();
  waiting_.push_back(clip);
}

void InstructorVoice::update(fuview::Mixer &mixer, const Clips &clips,
                             bool paused) {
  // At rate 0 a voice stays where it is.
  fuview::VoiceSettings settings;
  if (paused) settings.rate = settings.gain = 0.f;
  speaking_ = mixer.set(voice_, settings);
  while (!paused && !speaking_ && !waiting_.empty()) {
    const uint16_t clip = waiting_.front();
    waiting_.pop_front();
    clip_ = clip;
    try {
      voice_ = mixer.play(clips(clip), settings);
    } catch (const std::exception &) {
      voice_ = fuview::Mixer::kNoVoice;
    }
    speaking_ = voice_ != fuview::Mixer::kNoVoice;
  }
}

void InstructorVoice::clear(fuview::Mixer &mixer) {
  waiting_.clear();
  mixer.stop(voice_);
  voice_ = fuview::Mixer::kNoVoice;
  speaking_ = false;
}

} // namespace fuinstructor
