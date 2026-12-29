#pragma once

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include <glm/glm.hpp>

#include "fu/Mesh.h"

namespace fu {

// Shows how the air moves: light blue stream lines over the tile the aircraft
// is over and the eight around it. Each follows the air's velocity from a spot
// some way above the ground, so it climbs over hills with the wind and bends
// up in a thermal. Pulses run along it as fast as the air does, bright in front
// and fading behind.
//
// In the game's coordinates (x east, y north, z up, metres) except for mesh().
// The lines start on a grid that is fixed to the ground and lies along the
// wind: they stay in place as the aircraft flies on, new ones come at one end
// and old ones go at the other.
class WindLines {
public:
  static constexpr double kTile = 768;
  static constexpr double kHalf = 1.5 * kTile; // of the square with the lines
  static constexpr double kApart = 256;        // from a line to the next
  static constexpr double kLength = 960;       // of a line, over the ground
  static constexpr int kSteps = 32;            // it is made of
  static constexpr std::array<double, 3> kAbove{40, 150, 400}; // the ground

  struct Air {
    std::function<glm::vec3(const glm::dvec3 &)> velocity; // m/s
    std::function<double(double x, double y)> ground;
  };

  // dt simulated seconds later, with the aircraft at `at`; realDt for what
  // moves on the screen only. No lines where the wind is calm.
  void update(const Air &air, const glm::dvec2 &at, float dt, float realDt);
  // The air is another from now on.
  void clear();

  struct Point {
    glm::dvec3 position;
    float time; // seconds the air takes to it from the line's start
  };
  using Line = std::vector<Point>;
  std::vector<const Line *> lines() const;

  // Ribbons that face the eye, at least a pixel wide (`pixel`: pixelSize()),
  // with vertex colours to blend. toScene turns the game's coordinates into
  // the mesh's, which `eye` is in.
  Mesh mesh(const std::function<glm::vec3(const glm::dvec3 &)> &toScene,
            const glm::vec3 &eye, float pixel) const;

private:
  using Key = std::array<int, 3>; // across the wind, along it, and the layer
  Line trace(const Air &air, const glm::dvec2 &from, double above) const;

  std::optional<glm::dvec2> along_; // the grid's direction, the wind's
  float speed_ = 0;                 // of the wind over the ground, m/s
  std::map<Key, Line> lines_;
  glm::dvec2 center_{0.0}; // of the square, following the aircraft's tile
  double time_ = 0;
};

} // namespace fu
