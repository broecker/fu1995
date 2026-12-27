#pragma once
// What the light sees of an airplane: a small depth buffer drawn from its
// direction, and what lies in the airplane's shadow by it.

#include <cstddef>
#include <vector>

#include <Pipeline.h>

#include <glm/glm.hpp>

namespace fu {

class ShadowMap {
public:
  // A square of `size` texels across the light, `radius` metres to each side
  // of `center`. What casts shadows is up to `depth` metres before or behind
  // it. The texels are turned with `model`, so that they lie still on an
  // airplane that flies straight.
  void begin(int size, const glm::vec3 &towardsLight, const glm::mat4 &model,
             const glm::vec3 &center, float radius, float depth);
  void draw(const glm::mat4 &model, const gfx1993::VertexList &vertices,
            const gfx1993::IndexList &triangles);

  // How much of the light reaches a point of the airplane itself, 0 ... 1.
  // `normal`, of unit length, points to the light's side of the surface there.
  float lightOnSelf(const glm::vec3 &p, const glm::vec3 &normal) const;
  // The same for something else, farther away. The sun isn't a point: the
  // shadow's edge gets softer with the distance, until nothing is left of it.
  float lightOnOther(const glm::vec3 &p) const;
  // Whether lightOnSelf() knows this point.
  bool covers(const glm::vec3 &p) const;
  // Whether the shadow can fall on anything in this box.
  bool reaches(const glm::vec3 &min, const glm::vec3 &max) const;
  size_t memoryBytes() const {
    return depth_.capacity() * sizeof(float) +
           corners_.capacity() * sizeof(glm::vec3);
  }

private:
  // Texels across, and metres away from the light.
  glm::vec3 toMap(const glm::vec3 &p) const {
    return glm::vec3(toMap_ * glm::vec4(p, 1.f));
  }
  // Lit there? Outside the map nothing is in the way.
  bool lit(int x, int y, float depth) const {
    return x < 0 || y < 0 || x >= size_ || y >= size_ ||
           depth <= depth_[static_cast<size_t>(y) * size_ + x];
  }
  // Texels the shadow's edge is wide on each side, at this depth.
  float blur(float depth) const;

  int size_ = 0;
  float texel_ = 0;  // metres
  float middle_ = 0; // the center's depth
  glm::mat4 toMap_{1.f};
  std::vector<float> depth_;       // metres; far away where nothing is
  std::vector<glm::vec3> corners_; // draw()'s
};

} // namespace fu
