#pragma once
// The game's own instructor: FLIGHT.EXE's lesson code (the interpreter at
// 0x545E0 and its checks), carried over as far as it is decoded
// (docs/FORMATS.md, "Lesson scripts"; docs/INSTRUCTOR.md).
//
// It steps through the lesson's script as the game does, every 1/20 s, each
// step waiting for its condition. What is in so far, checked against DOSBox
// dumps at the step changes of five demonstrations:
// - fly level: the flight path and the wings within 7 whole degrees, held
//   for `value` s; a 45-degree line (24): the path within 7 of `param` and
//   the wings level (option 1: inverted), held;
// - loops: the pull (9) once 16 degrees round from where it began, then
//   checkpoint k (10) past 45 k + 29, by the angle round the loop
//   (atan2(nose up, top up), the lesson object's +0x12);
// - rolls: the start (11, 25) after 27 degrees, checkpoint k (13, 26) past
//   45 k + 38.5 (from 180 if it started inverted);
// - hammerheads: up the line until the speed is down to `param` m/s (22),
//   then down to `param` mph after the pivot (23);
// - dive for speed waits for `param` mph; say doesn't wait for the speech.
// Guessed, and marked so in the events: the pivot (21: the path within 15
// of straight down), the vertical lines (16, 17: the path past 66 degrees,
// held), the holds (14, 15: `value` s) and the student's climb (to the
// lesson's altitude + 100 m above the highest ground; the instructor's
// passes at once, as the game lifts the airplane before a demo).
//
// Not yet: the checks' penalties (so it doesn't grade), the panel's hints,
// the aborts, and the step types it can't follow (spins, snaps, point
// rolls, turns, ...): there its progress() turns Unsupported.

#include "fuinstructor/LessonAnalyzer.h"

namespace fuinstructor {

class Fu1995Analyzer final : public LessonAnalyzer {
public:
  static constexpr float kStep = 0.05f; // the game's lesson code: 20 Hz

  const AnalyzerInfo &info() const override;
  void reset(const LessonSetup &setup) override;
  void update(const fuengine::AircraftState &state,
              const fuengine::Controls &controls) override;
  const std::vector<LessonEvent> &events() const override { return events_; }
  const LessonProgress &progress() const override { return progress_; }
  std::optional<fuview::LessonGrade> grade() const override {
    return std::nullopt;
  }

private:
  // An angle that keeps counting past +-180 as it turns.
  struct Unwrapped {
    float value = 0;
    bool started = false;
    void add(float a);
  };

  void enter(int step, float t);
  bool hold(bool ok, float t, float seconds);
  void finish(LessonProgress::Status status, float t);
  void updateManeuver();

  LessonSetup setup_;
  std::vector<LessonEvent> events_;
  LessonProgress progress_;
  // The scored part: from the first "begin" step to the first debrief.
  int begin_ = -1, debrief_ = -1;

  float stepStart_ = 0, holdSince_ = -1;
  bool guessed_ = false; // the step being left ended by a guessed rule
  // The references: the loop's angle when the pull began, where the roll
  // started and from which half (0 upright, 180 inverted).
  float loopStart_ = 0, rollStart_ = 0, rollBase_ = 0;
  Unwrapped roll_;
};

} // namespace fuinstructor
