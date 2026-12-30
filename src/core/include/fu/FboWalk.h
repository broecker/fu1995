#pragma once
// Walking around in the FBO, and what the player looks at. Our own, not the
// game's: its mouse steered by how far it was from the middle of the picture.
// Nothing here draws or reads a device, so another way to walk can take its
// place: FboView only asks for eye(), direction() and lookedAt().

#include <array>
#include <span>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "fu/FuFbo.h"
#include "fu/Mesh.h"

namespace fu {

class FboWalk {
public:
  FboWalk() = default;
  // At the scene's start. `bounds`: of each object's model, as it is loaded.
  FboWalk(const FboScene &scene, std::span<const Bounds> bounds);

  // Radians; positive to the left and up. Up and down has its limits.
  void look(float turn, float tilt);
  // Goes on for `dt` seconds towards `forward` and `right`, -1 ... 1 each.
  // Walls and what stands on the floor stop it; it slides along them.
  void walk(float forward, float right, float dt);

  // In the scene's axes.
  const glm::vec3 &eye() const { return eye_; }
  glm::vec3 direction() const; // of the line of sight
  float heading() const { return heading_; }
  float tilt() const { return tilt_; }

  // The place in the scene's list of the object that a click takes, or -1: the
  // nearest whose box the line of sight goes through, else the one it misses
  // the least, by 4 degrees at most. Not through walls.
  int lookedAt() const { return lookedAt(direction()); }
  // The same along another line from the eye, of unit length.
  int lookedAt(const glm::vec3 &ray) const;

private:
  struct Edge { // of a wall, on the floor
    glm::vec2 from, to;
  };
  struct Box { // of an object, in its model's axes
    Bounds bounds;
    glm::mat4 toScene, fromScene;
    int place;
  };

  glm::vec2 pushedOut(glm::vec2 at) const;
  // How far the ray goes until a wall, floor or ceiling, in units of it.
  float toWall(const glm::vec3 &direction) const;

  glm::vec3 eye_{0.f};
  float heading_ = 0, tilt_ = 0;
  glm::vec2 speed_{0.f}; // units per second
  // Of a custom room: its edges are where its triangles are, seen from above,
  // from what one steps over up to the eye.
  void addSolid(const FboScene &scene);

  std::vector<Edge> edges_;
  std::vector<std::array<glm::vec3, 3>> triangles_; // stop the line of sight
  std::vector<Box> solid_, clickable_;
  float floor_ = 0, ceiling_ = 1;
};

} // namespace fu
