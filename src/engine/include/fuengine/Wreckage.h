#pragma once
// A wrecked aircraft's pieces on their way to the ground: the game's physics of
// them (Fu1995Wreck.h) for a flight's AircraftState, whichever engine flew it.
// Deliberately free of models: the pieces are boxes here.

#include <cstddef>
#include <memory>
#include <vector>

#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>

#include "fuengine/AircraftState.h"
#include "fuengine/FlightEngine.h"

namespace fuengine {

class Wreckage {
public:
  // In the game's model axes (x toward the tail, y right, z up; metres), as
  // fu::ModelPart has them.
  struct Part {
    glm::vec3 halfSize{0.f}, center{0.f};
  };
  // Position and axes as AircraftState's, but of the middle of the piece.
  struct Piece {
    glm::dvec3 position{0.0};
    glm::mat3 axes{1.f};
  };

  Wreckage();
  ~Wreckage();
  Wreckage(Wreckage &&) noexcept;
  Wreckage &operator=(Wreckage &&) noexcept;

  // The aircraft comes apart where it is, its pieces moving as it did.
  void start(const std::vector<Part> &parts, const AircraftState &aircraft,
             std::shared_ptr<const World> world);
  void clear();
  bool empty() const { return pieces_.empty(); }
  // In steps like the game's, 0.03 s and a rest. Returns in how many of them a
  // piece hit the ground hard.
  int advance(double seconds);

  const std::vector<Piece> &pieces() const { return pieces_; }
  double time() const { return time_; } // s since it came apart
  // The middle of all pieces, and how far they are from it: the
  // root of the mean square (m), so that one stray piece doesn't count much.
  glm::dvec3 middle() const;
  float spread() const;
  // Where the aircraft would be if it were still whole around its first piece:
  // the pilot stays with that one.
  Piece pilots() const;

private:
  struct Fall; // the physics
  void publish();

  std::unique_ptr<Fall> fall_;
  std::vector<Piece> pieces_;
  glm::vec3 firstCenter_{0.f};
  double time_ = 0;
};

} // namespace fuengine
