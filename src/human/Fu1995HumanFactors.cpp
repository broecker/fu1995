#include "fuhuman/Fu1995HumanFactors.h"

#include <algorithm>
#include <cmath>

namespace fuhuman {
namespace {

// The g (0x37A79, and 0x38644 in a replay), 16.16 constants as decimals.
constexpr float kEasyLoad = 50.f; // m/s²: under it the pilot recovers
constexpr float kStrainRate = 0x3333 / 65536.f;  // 0.2
constexpr float kStrainScale = 0x1999 / 65536.f; // 0.1
constexpr float kMinStrain = -1.f, kMaxStrain = 50.f;
constexpr float kOutGray = 0x50 / 255.f; // what the picture fades to

// The sun (0x7E648).
constexpr float kDazzleCosine = 0xB333 / 65536.f; // within 45.6 degrees
constexpr float kDazzleOffset = 0xAAC0 / 65536.f, kDazzleScale = 3.f;
constexpr float kMaxGlare = 0xCCCC / 65536.f; // 0.8
// The game goes half the way to the new glare with every frame it draws,
// however long that took; here that is a frame of this length.
constexpr float kGlareFrame = 1.f / 30.f;

} // namespace

const HumanFactorsInfo &Fu1995HumanFactors::info() const {
  static const HumanFactorsInfo info{
      kId, "Flight Unlimited",
      "The game's own: over 5.1 g the colours go, then the picture turns "
      "dark gray; looking at the sun dazzles. It has no red-out."};
  return info;
}

void Fu1995HumanFactors::reset() {
  strain_ = 0.f;
  vision_ = {};
  vision_.fadeColor = glm::vec3(kOutGray);
}

void Fu1995HumanFactors::feel(float load, float dt) {
  if (!(dt > 0) || !std::isfinite(load)) return;
  strain_ = std::clamp(strain_ + (load - kEasyLoad) * dt * kStrainRate,
                       kMinStrain, kMaxStrain);
  const float level = strain_ * kStrainScale;
  vision_.gray = std::clamp(level, 0.f, 1.f);
  vision_.fade = std::clamp(level - 1.f, 0.f, 1.f);
  vision_.fadeColor = glm::vec3(kOutGray);
}

void Fu1995HumanFactors::see(const SunSight &sun, float dt) {
  if (!(dt > 0)) return;
  float glare = 0.f;
  if (sun.cosine > kDazzleCosine) {
    const float near =
        (std::min(sun.cosine, 1.f) - kDazzleOffset) * kDazzleScale;
    glare = kMaxGlare * std::pow(near, 8.f) * std::clamp(sun.visible, 0.f, 1.f);
  }
  vision_.glare =
      glare + (vision_.glare - glare) * std::exp2(-dt / kGlareFrame);
  if (vision_.glare < 1e-3f) vision_.glare = 0.f;
}

} // namespace fuhuman
