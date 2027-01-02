#pragma once
// Where a frame's time goes, by stage: a coarse profiler. Every moment of the
// frame belongs to a stage, so they add up to the time between frames.

#include <array>
#include <chrono>
#include <cstddef>

namespace fu {

enum class FrameStage {
  Events,     // input, the window, the settings' file
  Fly,        // the flight: lesson, sound, placing the airplane
  Draw,       // gfx1993
  Convert,    // the picture to 8 bits a channel, and the pilot's sight over it
  Upload,     // the picture to the graphics card, and into the window
  ImguiBuild, // Dear ImGui's windows: their contents, and their triangles
  ImguiDraw,  // those triangles to the graphics card
  Present,    // showing it: mostly the wait for the display
};
inline constexpr size_t kFrameStages = 8;
const char *frameStageName(FrameStage s);

class FrameTimes {
public:
  // The time since the last call, or since restart(), went to this stage. A
  // stage may come more than once in a frame.
  void add(FrameStage s);
  void endFrame();
  // Leaves out the time since the last call (a flight was loaded).
  void restart();

  // Milliseconds a frame, smoothed over the last ones.
  double ms(FrameStage s) const { return smooth_[static_cast<size_t>(s)]; }
  double frame() const;
  // What the panel calls "render".
  double render() const { return ms(FrameStage::Fly) + ms(FrameStage::Draw); }
  // Of the frame that is being made, so far.
  double nowMs(FrameStage s) const { return now_[static_cast<size_t>(s)]; }
  // Averaged over all frames since restart().
  double averageMs(FrameStage s) const;

private:
  using Clock = std::chrono::steady_clock;
  Clock::time_point last_ = Clock::now();
  std::array<double, kFrameStages> now_{}, smooth_{}, sum_{};
  long frames_ = 0;
};

} // namespace fu
