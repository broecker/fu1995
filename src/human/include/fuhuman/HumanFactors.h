#pragma once
// The interface every model of the pilot's body implements: what the g-load
// and the sun do to what the pilot sees. A model is a black box, as a flight
// engine is (fuengine/FlightEngine.h): the load and the sun go in, a Vision
// comes out, and applyVision() puts it over the finished picture.
//
//   factors.reset();                        // a fresh pilot
//   for (;;) {
//     factors.feel(state.load, stepSeconds); // every step flown
//     draw();
//     factors.see(sunSight, frameSeconds);   // every picture drawn
//     applyVision(picture, factors.vision());
//   }

#include <string>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "fu/Mesh.h"

namespace fuhuman {

struct HumanFactorsInfo {
  std::string id;          // "fu1995": the registry's key
  std::string name;        // for a menu
  std::string description; // one or two sentences
};

// The sun as the pilot has it before the eyes.
struct SunSight {
  // The cosine of the angle between the line of sight and the sun.
  float cosine = -1.f;
  // How much of its disc shows, 0 ... 1: not behind the ground, the airplane
  // or the cockpit, and not outside the picture.
  float visible = 0.f;
};

// What is wrong with the pilot's sight, 0 ... 1 each, laid over the picture
// in this order.
struct Vision {
  float glare = 0.f; // dazzled: towards glareColor
  glm::vec3 glareColor{1.f};
  float gray = 0.f; // the colours go
  float fade = 0.f; // the sight goes: towards fadeColor
  // Near black for a black-out, red for a red-out.
  glm::vec3 fadeColor{0.f};

  bool clear() const { return glare <= 0 && gray <= 0 && fade <= 0; }
};

class HumanFactors {
public:
  virtual ~HumanFactors() = default;

  virtual const HumanFactorsInfo &info() const = 0;

  // A rested pilot, at the start of a flight.
  virtual void reset() = 0;
  // `load` (m/s² along the aircraft's up axis, 9.8 = 1 g, as
  // fuengine::AircraftState has it) for `dt` seconds of the flight.
  virtual void feel(float load, float dt) = 0;
  // The sun in the picture just drawn, `dt` real seconds after the last.
  virtual void see(const SunSight &sun, float dt) = 0;

  virtual const Vision &vision() const = 0;
};

// Lays a vision over a picture. Alpha is left alone.
void applyVision(fu::Image &picture, const Vision &vision);
// Only over the pixels from `first` to `last`, both included.
void applyVision(fu::Image &picture, const Vision &vision,
                 const glm::ivec2 &first, const glm::ivec2 &last);

} // namespace fuhuman
