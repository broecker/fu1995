#pragma once
// Easing toward a target that moves.

#include <algorithm>

namespace fuview {

// A critically damped spring pulling x toward target (rate omega, 1/s).
template <typename T>
void spring(T &x, T &velocity, const T &target, float omega, float dt) {
  if (dt <= 0) return;
  for (float left = dt; left > 0;) {
    const float h = std::min(left, 1.f / 240.f);
    velocity += (omega * omega * (target - x) - 2.f * omega * velocity) * h;
    x += velocity * h;
    left -= h;
  }
}

} // namespace fuview
