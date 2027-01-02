#include "FrameTimes.h"

#include <numeric>

namespace fu {

const char *frameStageName(FrameStage s) {
  switch (s) {
  case FrameStage::Events:
    return "events";
  case FrameStage::Fly:
    return "flight";
  case FrameStage::Draw:
    return "drawing";
  case FrameStage::Convert:
    return "to 8 bits, sight";
  case FrameStage::Upload:
    return "to graphics card";
  case FrameStage::ImguiBuild:
    return "imgui, building";
  case FrameStage::ImguiDraw:
    return "imgui, drawing";
  case FrameStage::Present:
    return "show, wait";
  }
  return "";
}

void FrameTimes::add(FrameStage s) {
  const auto now = Clock::now();
  now_[static_cast<size_t>(s)] +=
      std::chrono::duration<double, std::milli>(now - last_).count();
  last_ = now;
}

void FrameTimes::endFrame() {
  ++frames_;
  for (size_t i = 0; i < kFrameStages; ++i) {
    smooth_[i] = frames_ == 1 ? now_[i] : 0.9 * smooth_[i] + 0.1 * now_[i];
    sum_[i] += now_[i];
  }
  now_ = {};
}

void FrameTimes::restart() { *this = {}; }

double FrameTimes::frame() const {
  return std::accumulate(smooth_.begin(), smooth_.end(), 0.0);
}

double FrameTimes::averageMs(FrameStage s) const {
  return frames_ ? sum_[static_cast<size_t>(s)] / frames_ : 0;
}

} // namespace fu
