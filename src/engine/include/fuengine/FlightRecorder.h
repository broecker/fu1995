#pragma once
// Makes a recording, in the game's format, of a flight as it is flown: the
// counterpart of ReplayEngine.

#include "fu/FuRecording.h"
#include "fuengine/AircraftState.h"

namespace fuengine {

class FlightRecorder {
public:
  // Simulated seconds between two samples. The game's own recordings have one
  // about every quarter; a quick roll turns 100 degrees in that time, and a
  // replay would be 30 off between them.
  static constexpr double kInterval = 0.05;

  // Starts anew. `about` has the header: the aircraft, the area and the size of
  // its terrain; its samples are dropped.
  void start(fu::Recording about);
  bool recording() const { return on_; }
  // The next state of the flight, as often as the engine steps: it keeps those
  // that are due. The recording's time starts at 0 with the first.
  void add(const AircraftState &state);
  double seconds() const; // recorded so far
  // The recording, up to the last state added.
  fu::Recording stop();

private:
  void keep(const AircraftState &state);

  bool on_ = false;
  fu::Recording flown_;
  AircraftState last_;
  double from_ = 0;
  bool any_ = false; // a state was added
};

} // namespace fuengine
