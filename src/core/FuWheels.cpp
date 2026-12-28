#include "fu/FuWheels.h"

#include <algorithm>

namespace fu {
namespace {

// Metres. The propeller, which may reach as low, is ahead of kFront.
constexpr float kFront = 1.4f, kBack = -0.5f, kTail = -2.f;
constexpr float kAside = 0.2f; // off the centre line
constexpr float kLow = -0.6f;  // the main wheels are below this
constexpr float kRound = 0.3f; // as much of a wheel as may touch
// The deepest a wheel is lifted out of the ground.
constexpr float kDeepest = 0.6f;

} // namespace

DrawnWheels::DrawnWheels(std::span<const glm::vec3> model) {
  const auto find = [&](const auto &inside) {
    std::vector<glm::vec3> wheel;
    float lowest = 1e30f;
    for (const glm::vec3 &v : model)
      if (const glm::vec3 p(v.x, -v.z, v.y); inside(p))
        lowest = std::min(lowest, p.z);
    for (const glm::vec3 &v : model)
      if (const glm::vec3 p(v.x, -v.z, v.y); inside(p) && p.z < lowest + kRound)
        wheel.push_back(p);
    return wheel;
  };
  const auto main = [](const glm::vec3 &p) {
    return p.y < kFront && p.y > kBack && p.z < kLow;
  };
  left_ = find([&](const glm::vec3 &p) { return main(p) && p.x < -kAside; });
  right_ = find([&](const glm::vec3 &p) { return main(p) && p.x > kAside; });
  tail_ = find([](const glm::vec3 &p) { return p.y < kTail && p.z < 0; });
}

void DrawnWheels::stand(
    glm::dvec3 &position, glm::mat3 &axes,
    const std::function<float(double x, double y)> &ground) const {
  // The glider's wheels are on its centre line: left as it is.
  if (left_.empty() || right_.empty() || tail_.empty()) return;
  struct Sunk {
    glm::vec3 at; // the wheel's lowest point
    float deep;
  };
  const auto sunk = [&](const std::vector<glm::vec3> &wheel) {
    Sunk s{{}, -1e30f};
    for (const glm::vec3 &v : wheel) {
      const glm::dvec3 p = position + glm::dvec3(axes * v);
      const auto deep = static_cast<float>(ground(p.x, p.y) - p.z);
      if (deep > s.deep) s = {v, deep};
    }
    s.deep = std::clamp(s.deep, 0.f, kDeepest);
    return s;
  };
  // Turning it takes the wheels round a little: once more for the rest.
  for (int pass = 0; pass < 3; ++pass) {
    const Sunk l = sunk(left_), r = sunk(right_), t = sunk(tail_);
    if (l.deep <= 0 && r.deep <= 0 && t.deep <= 0) return;
    // The plane through the three lifts: at the middle, per metre to the
    // right and per metre forward.
    const float roll = (r.deep - l.deep) / (r.at.x - l.at.x);
    const float pitch = ((l.deep + r.deep) * 0.5f - t.deep) /
                        ((l.at.y + r.at.y) * 0.5f - t.at.y);
    position.z += t.deep - pitch * t.at.y;
    const glm::vec3 up(0.f, 0.f, 1.f);
    const glm::vec3 forward = glm::normalize(axes[1] + up * pitch);
    glm::vec3 wing = axes[0] + up * roll;
    wing = glm::normalize(wing - forward * glm::dot(wing, forward));
    axes = glm::mat3(wing, forward, glm::cross(wing, forward));
  }
}

} // namespace fu
