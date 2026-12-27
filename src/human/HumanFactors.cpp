#include "fuhuman/HumanFactors.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace fuhuman {

void applyVision(fuview::Image &picture, const Vision &v) {
  if (v.clear()) return;
  const float glare = std::clamp(v.glare, 0.f, 1.f),
              gray = std::clamp(v.gray, 0.f, 1.f),
              fade = std::clamp(v.fade, 0.f, 1.f);
  // The glare and the fade are the same for every pixel: glared[c] for each
  // value a channel can have, then a scale and an offset.
  std::array<std::array<float, 256>, 3> glared;
  for (int c = 0; c < 3; ++c)
    for (int i = 0; i < 256; ++i)
      glared[c][i] =
          static_cast<float>(i) * (1.f - glare) + v.glareColor[c] * 255 * glare;
  const glm::vec3 offset = v.fadeColor * (255.f * fade) + 0.5f;
  const float keep = 1.f - fade;
  for (size_t p = 0; p + 3 < picture.rgba.size(); p += 4) {
    uint8_t *at = &picture.rgba[p];
    const float r = glared[0][at[0]], g = glared[1][at[1]],
                b = glared[2][at[2]];
    const float mean = (r + g + b) / 3.f * gray;
    const auto out = [&](float c, float o) {
      return static_cast<uint8_t>(
          std::clamp((c * (1.f - gray) + mean) * keep + o, 0.f, 255.f));
    };
    at[0] = out(r, offset.x);
    at[1] = out(g, offset.y);
    at[2] = out(b, offset.z);
  }
}

} // namespace fuhuman
