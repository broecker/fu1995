#pragma once
// Where the drawn wheels stand. The game's flight model lets its contact
// points sink into the ground (docs/FLIGHT_MODEL.md, "The undercarriage"), and
// the game draws the model at the flight model's position. It paints the
// airplane over the ground, so nobody sees the wheels in it; a renderer with a
// depth buffer cuts them off.

#include <functional>
#include <span>
#include <vector>

#include <glm/glm.hpp>

namespace fu {

class DrawnWheels {
public:
  DrawnWheels() = default;
  // Finds the wheels in an exterior model at rest: the lowest points under
  // the wing, on each side, and those of the tail. In the viewer's axes (x
  // right, y up, z towards the tail), metres.
  explicit DrawnWheels(std::span<const glm::vec3> model);

  // Moves an airplane (x east, y north, z up; axes: right, forward, up) so
  // that none of its wheels is under the ground, by as little as that takes:
  // nothing while they are all above it.
  void stand(glm::dvec3 &position, glm::mat3 &axes,
             const std::function<float(double x, double y)> &ground) const;

private:
  // The points of each that may touch: right, forward, up.
  std::vector<glm::vec3> left_, right_, tail_;
};

} // namespace fu
