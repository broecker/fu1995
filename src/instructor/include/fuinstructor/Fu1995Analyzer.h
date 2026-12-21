#pragma once
// The game's own instructor: FLIGHT.EXE's lesson code (the interpreter at
// 0x545E0 and its checks), carried over as far as it is decoded
// (docs/FORMATS.md, "Lesson scripts"; docs/INSTRUCTOR.md).
//
// Every 1/20 s it runs a frame of the game's interpreter, ported to the bit
// (fu1995::interpretFrame, Fu1995Checks.h): the panel, the tracking, the
// step's check, the steps it goes on to, and the penalties the manager
// makes of the checks' errors. Ported, and checked frame by frame against
// the game's code: the steps that go on by themselves (begin, say, wait,
// ...), the climb, the dive for speed, fly level, the loop (the pull and
// its checkpoints), rolls (the start, the checkpoints, the point of a point
// roll), the holds (inverted, knife edge) and the debriefs. So it follows
// those steps as the game does, shows what the game's panel shows, and
// grades the student's flight at the debrief as the game does
// (fuview::gradeLesson).
//
// Its input is an AircraftState, not the game's own samples: the attitude,
// the speeds and the acceleration go into the game's 16.16 numbers as they
// are, the roll rate is angularVelocity.y, and without an acceleration
// (a recording) the part along the up axis comes from the load. On the
// game's own flight model (the fu1995 engine) that comes close to the
// game's judgement (research/oracle/analyzertest: the same score in most
// flights, one off in the rest; the engine's axes come from a float
// quaternion, not the game's matrix); on another engine it is what the
// game's code would make of that flight.
//
// Not ported yet, followed by rules fitted to the demonstrations, with no
// penalties (so a lesson with any of them isn't graded):
// - hammerheads: up the line until the speed is down to `param` m/s (22),
//   then down to `param` mph after the pivot (23); guessed: the pivot (21:
//   the path within 15 degrees of straight down) and the vertical lines
//   (16, 17: the path past 66 degrees, held);
// - a 45-degree line (24): the path within 7 of `param` and the wings
//   level (option 1: inverted), held; a roll on one (25, 26) as a roll.
// The other step types (spins, snaps, turns, ...) it can't follow: there
// its progress() turns Unsupported. Nor is what the manager does after an
// abort (restart the lesson, retry the maneuver): it stops there.
//
// The demonstration's climb passes at once (the game lifts the airplane to
// the lesson's altitude before it), its voice is never free for a remark
// (the game's recorder is playing), and it has no debrief.

#include <optional>
#include <vector>

#include "fuinstructor/Fu1995Checks.h"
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
  // At the debrief, for a student, when every step before it was judged by
  // the game's own checks.
  std::optional<fuview::LessonGrade> grade() const override { return grade_; }

  // The game's lesson state as the checks left it (the panel's errors, the
  // tracked angles, the exit) and the penalties so far, for a host that
  // shows more than the events.
  const fu1995::CheckState &checks() const { return st_; }
  const fu1995::Penalties &penalties() const { return pen_; }
  // A step's penalty, the three tables summed.
  double penalty(int step) const;

  // The game's sample of an aircraft state (16.16): the axes, position,
  // velocity and acceleration as they are (without an acceleration, along
  // the up axis from the load).
  static fu1995::Sample sampleOf(const fuengine::AircraftState &state);

private:
  // The steps the port doesn't cover, by the fitted rules above.
  bool other(fu1995::CheckState &st, int step);
  void emitStep(int step, double t);
  void finish(LessonProgress::Status status, double t);
  void updateManeuver();

  // An angle that keeps counting past +-180 as it turns.
  struct Unwrapped {
    float value = 0;
    bool started = false;
    void add(float a);
  };

  LessonSetup setup_;
  std::vector<fu1995::ScriptStep> script_;
  fu1995::CheckContext ctx_;
  fu1995::CheckState st_;
  fu1995::Penalties pen_;
  std::optional<fuview::LessonGrade> grade_;
  std::vector<LessonEvent> events_;
  LessonProgress progress_;
  // The scored part: from the first "begin" step to the first debrief.
  int begin_ = -1, debrief_ = -1;
  // Every step so far judged by the game's checks (else no grade).
  bool exact_ = true;

  // For other(), this update's: the speed, flight path and bank in degrees,
  // the bank unwrapped; the steps it entered by a guessed rule.
  float speed_ = 0, path_ = 0, bank_ = 0;
  Unwrapped roll_;
  float rollStart_ = 0, rollBase_ = 0, holdSince_ = -1;
  int holdStep_ = -1;
  std::vector<int> guessedEntries_;
};

} // namespace fuinstructor
