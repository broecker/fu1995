#pragma once
// Scores a flight engine against one of the game's flight recordings.
//
// A recording holds, about four times a second, the aircraft's position,
// attitude and velocity, the flight model's control values and the engine
// RPM: the game's own flight model observed from outside. validate() uses it
// as a set of short experiments. At a recorded sample the engine is reset to
// the recorded state, flown for a short horizon under the recorded controls,
// and compared with where the recording is by then:
//
//   for every stride-th sample i:
//     engine.reset(state of sample i)
//     step to time(i) + horizon with the controls the recording holds
//     compare position, velocity and attitude with the recording there
//
// Short horizons, restarted often, because aerobatics magnify small
// differences: a whole flight flown open-loop says little, a second at a
// time says how well the engine follows the game from the same state.
//
// What a recording does not hold limits what this can show:
// - the turn rates (estimated here from the neighbouring samples);
// - the engine's hidden state: each run starts it from the recorded RPM;
// - the pilot's stick and throttle: the recorded control values are turned
//   back into Controls by controlsFromSample(), which is provisional
//   (AircraftState.h).
// It is a measure of how closely an engine follows the game, not a proof of
// equality; the exact check for the decoded model is a step-by-step
// comparison with the game's own code (docs/REVERSE_ENGINEERING.md).

#include <memory>
#include <string>
#include <vector>

#include "fuengine/FlightEngine.h"
#include "fuview/FuRecording.h"

namespace fuengine {

struct ValidationOptions {
  float horizon = 1.f; // seconds each run flies on its own
  int stride = 4;      // a run starts at every stride-th sample (about 1 s)
  // The step for engines that take any (EngineInfo::step == 0).
  float step = 1.f / 60.f;
};

// The engine's error at the end of one run.
struct ValidationRun {
  float start = 0;    // the recording's time where the run began
  float position = 0; // m
  float velocity = 0; // m/s
  float attitude = 0; // degrees between the two orientations
};

struct ValidationResult {
  std::string engine; // its id
  float horizon = 0;  // seconds actually flown per run
  std::vector<ValidationRun> runs;
  // Root mean square over the runs, and the largest position error.
  float position = 0, velocity = 0, attitude = 0;
  float worstPosition = 0;
};

// Runs the engine along the recording as described above. The aircraft is
// the recording's; `world` gives the ground (empty: flat at 0, which is only
// right for the airborne parts). A wrapped recording is unwrapped first.
// Returns no runs for a recording shorter than the horizon.
ValidationResult validate(FlightEngine &engine,
                          const fuview::Recording &recording,
                          std::shared_ptr<const World> world = nullptr,
                          const ValidationOptions &options = {});

} // namespace fuengine
