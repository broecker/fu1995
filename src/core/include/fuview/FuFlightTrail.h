#pragma once
// The game's little 3D view of the path flown (FLIGHT.EXE's 0x85D24;
// docs/FORMATS.md, "The flight path's view"): crumbs dropped behind the
// airplane, green where all the errors were small, red where not, in a cube
// the camera circles.

#include <deque>
#include <vector>

#include <glm/glm.hpp>

#include "fuview/Mesh.h"

namespace fuview {

class FlightTrail {
public:
  static constexpr int kCrumbs = 150;
  // The game drops one every fourth frame, so how long its trail is depends
  // on the computer; this one is 15 s long on any.
  static constexpr double kInterval = 0.1; // seconds of the flight
  // The error (in the panel's slots) up to which a crumb is green.
  static constexpr int kGoodError = 8;

  void clear();
  // The airplane's position now: metres, x east, y north, z up. A time before
  // the last one's starts the trail afresh.
  void add(const glm::dvec3 &position, double time, bool good);

  struct Crumb {
    glm::vec3 offset; // from the airplane
    bool good;
  };
  // The airplane itself, then the crumbs, the newest first. Empty after
  // clear().
  std::vector<Crumb> crumbs() const;

private:
  struct Dropped {
    glm::dvec3 position;
    bool good;
  };
  std::deque<Dropped> dropped_; // the newest first
  glm::dvec3 position_{0.0};
  double time_ = 0, due_ = 0;
  bool good_ = true, started_ = false;
};

// The size of the game's picture at 640 x 480, inside its frame.
constexpr int kTrailWidth = 118, kTrailHeight = 200;
// The cube's edge in a lesson, metres (0x54776).
constexpr float kTrailCube = 300.f;

// The view as the game draws it, on black: the crumbs, the airplane in five
// green lines and the cube's floor and ceiling in white. `axes`: the
// airplane's right, forward and up. `turn`: how far round the camera is, in
// radians, anticlockwise from above; the game's turns by 1 a second.
Image trailPicture(const std::vector<FlightTrail::Crumb> &crumbs,
                   const glm::mat3 &axes, float turn, float cube = kTrailCube,
                   int width = kTrailWidth, int height = kTrailHeight);

} // namespace fuview
