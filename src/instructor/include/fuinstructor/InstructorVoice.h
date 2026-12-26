#pragma once
// Speaks the instructor's clips (AUDINSTR.RES) through a mixer, one after
// another: a line said while another is spoken waits its turn, but not many
// do, or the talk would be about a part of the maneuver long flown.
//
//   voice.say(clip);
//   every frame:
//     voice.update(mixer, [&](uint16_t id) { return library.sound(id); },
//                  paused);

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>

#include "fuview/FuAudio.h"

namespace fuinstructor {

class InstructorVoice {
public:
  using Clips =
      std::function<std::shared_ptr<const fuview::Sound>(uint16_t id)>;
  // Lines waiting for the one spoken; one more, and the oldest is dropped.
  static constexpr size_t kMaxWaiting = 2;

  void say(uint16_t clip);
  // Starts the next line when the last is over; holds it in mid-word while
  // paused. A clip that isn't there or doesn't decode is skipped.
  void update(fuview::Mixer &mixer, const Clips &clips, bool paused);
  // Silence, and nothing waiting.
  void clear(fuview::Mixer &mixer);
  // Speaking, or about to.
  bool busy() const { return speaking_ || !waiting_.empty(); }
  // The clip spoken as of the last update(); 0 if none is.
  uint16_t clip() const { return speaking_ ? clip_ : 0; }

private:
  std::deque<uint16_t> waiting_;
  fuview::Mixer::VoiceId voice_ = fuview::Mixer::kNoVoice;
  uint16_t clip_ = 0;     // the last one started
  bool speaking_ = false; // as of the last update()
};

} // namespace fuinstructor
