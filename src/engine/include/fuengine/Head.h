#pragma once
// The pilot's head on its neck, for an engine to fill AircraftState::head:
// two damped springs, across and up, pushed by what the pilot feels. Under
// g the head sinks, in a skid it swings to the side, and it settles in a
// fraction of a second. Flight Unlimited's model has the same two springs
// (docs/FLIGHT_MODEL.md, slots 7 and 8); these are our own: round numbers
// chosen to move the eye about as much, not the game's.

#include <algorithm>
#include <cmath>

#include <glm/vec3.hpp>

namespace fuengine {

class Head {
public:
  // One spring: how far the eye moves per m/s² it feels (held steady),
  // how quickly it gets there and how much it overshoots.
  struct Spring {
    float travel = 0;       // m per m/s², away from the force
    float frequency = 1;    // Hz, undamped
    float dampingRatio = 1; // 1: no overshoot
  };
  // About 2.5 cm per g to the side and 1.2 cm per g down at the eye.
  Spring across{0.0025f, 2.f, 1.f};
  Spring up{0.0012f, 3.f, 1.f};

  // Puts the head where it rests under a steady force, m/s² in the
  // aircraft's (right, forward, up) axes: 1 g level is (0, 0, 9.8).
  void settle(const glm::vec3 &felt) {
    x_ = -across.travel * felt.x;
    z_ = -up.travel * felt.z;
    vx_ = vz_ = 0;
  }

  // Moves it by dt under what the pilot feels; returns the head (right,
  // forward, up), m, for AircraftState::head.
  glm::vec3 update(const glm::vec3 &felt, float dt) {
    move(across, felt.x, x_, vx_, dt);
    move(up, felt.z, z_, vz_, dt);
    return offset();
  }

  glm::vec3 offset() const { return glm::vec3(x_, 0.f, z_); }

private:
  // x'' = w² (-travel f - x) - 2 zeta w x', semi-implicit Euler in steps
  // short enough to stay stable whatever dt the engine takes.
  static void move(const Spring &s, float f, float &x, float &v, float dt) {
    const float w = 6.2831853f * s.frequency;
    const int n = std::max(1, static_cast<int>(std::ceil(w * dt / 0.25f)));
    const float h = dt / static_cast<float>(n);
    for (int i = 0; i < n; ++i) {
      const float a =
          w * w * (-s.travel * f - x) - 2.f * s.dampingRatio * w * v;
      v += a * h;
      x += v * h;
    }
  }

  float x_ = 0, z_ = 0, vx_ = 0, vz_ = 0;
};

} // namespace fuengine
