#pragma once
// Plays one of the game's flight recordings through the engine interface:
// the aircraft flies exactly what was recorded and the controls are ignored.
// It is the reference the other engines are compared with, and what a
// program switches to for the demos.
//
// reset() takes only the time from the start state: playback continues at
// that time of the recording (clamped to it). Positions are the recording's;
// unwrap() it first if the track should be continuous.

#include <memory>

#include "fuengine/FlightEngine.h"
#include "fuview/FuRecording.h"

namespace fuengine {

class ReplayEngine : public FlightEngine {
public:
  static constexpr const char *kId = "replay";

  // Throws std::invalid_argument for a null or empty recording.
  explicit ReplayEngine(std::shared_ptr<const fuview::Recording> recording);

  const EngineInfo &info() const override;
  void reset(const AircraftSetup &setup, const AircraftState &start) override;
  void step(const Controls &controls, float dt) override;
  const AircraftState &state() const override { return state_; }

  const fuview::Recording &recording() const { return *recording_; }
  // The recording has been played to its end.
  bool finished() const;

private:
  void sample(double time);

  std::shared_ptr<const fuview::Recording> recording_;
  AircraftState state_;
};

} // namespace fuengine
