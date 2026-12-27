#pragma once
// What the player sets for every flight, in the menu's options or on the pause
// screen. It lasts until the program ends: a flight starts with it, and what
// was changed in the flight's own windows is taken back from it.

#include <string>

#include "SceneRenderer.h"

namespace fuview {

struct Flight;
struct FlightArgs;
enum class View;

struct Settings {
  explicit Settings(const FlightArgs &a);

  // For the next flight only: a flight in the air has its own.
  std::string engine; // a flight engine's id; empty: defaultEngine()
  View view;          // the one to start in
  // The rest changes a flight in the air too.
  bool sound = true;
  bool headMotion = true;
  bool briefingFirst = true, demoFirst = true; // FlightLesson
  bool voice = true, captions = true, guide = true, retry = true;
  std::string human;    // the human factors' id
  RenderOptions render; // and the lens flare
  int width, height;    // of the picture, in pixels

  // From and to a flight that is loaded.
  void take(const Flight &f);
  void apply(Flight &f) const;
  // To the command line a flight is loaded with.
  void apply(FlightArgs &a) const;
};

} // namespace fuview
