#pragma once
// The game's own instructor: FLIGHT.EXE's lesson code (the interpreter at
// 0x545E0 and its checks), with every step type the lessons use
// (docs/FORMATS.md, "Lesson scripts"; docs/INSTRUCTOR.md).
//
// Every 1/20 s it runs a frame of the game's interpreter, ported to the bit
// (fu1995::interpretFrame, Fu1995Checks.h): the panel, the tracking, the
// step's check, the steps it goes on to, and the penalties the manager
// makes of the checks' errors. Ported, and checked frame by frame against
// the game's code: the steps that go on by themselves (begin, say, wait,
// ...), the climb, the dive for speed, fly level, the loop (the pull and
// its checkpoints), rolls (the start, the checkpoints, the point of a point
// roll, on a level or a climbing or diving line), the holds (inverted,
// knife edge, a line at an angle, vertical lines), the hammerhead, the
// spins, the tail slide, rolls on a vertical line, snaps, turns, rolling
// turns, the level game and the debriefs. So it follows those steps as the game does, shows
// what the game's panel shows, and grades the student's flight at the
// debrief as the game does (fuview::gradeLesson).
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
// The hints (LessonProgress::hints) are not the game's: which condition puts
// its "push forward more" on the panel isn't decoded. They are the errors the
// ported checks leave in the panel's slots, those the penalties are made of,
// put into words by what each slot's sign means (updateHints()).
//
// What the manager does after an abort (restart the lesson, retry the
// maneuver) isn't followed: it stops there. Lesson 32 is unfinished in the
// game ("Under construction!") and never ends. The level game's targets are
// drawn from LessonSetup::seed; checks() has them.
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
  void setVoiceBusy(bool busy) override { voiceBusy_ = busy; }
  const std::vector<LessonEvent> &events() const override { return events_; }
  const LessonProgress &progress() const override { return progress_; }
  // At the debrief, for a student.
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
  // the up axis from the load); not the frame's length.
  static fu1995::Sample sampleOf(const fuengine::AircraftState &state);

private:
  void emitStep(int step, double t);
  void finish(LessonProgress::Status status, double t);
  void updateManeuver();
  void updateHints();

  LessonSetup setup_;
  std::vector<fu1995::ScriptStep> script_;
  fu1995::CheckContext ctx_;
  fu1995::CheckState st_;
  fu1995::Penalties pen_;
  fu1995::SampleHistory history_;
  std::optional<fuview::LessonGrade> grade_;
  std::vector<LessonEvent> events_;
  LessonProgress progress_;
  // The scored part: from the first "begin" step to the first debrief.
  int begin_ = -1, debrief_ = -1;
  bool voiceBusy_ = false;
};

} // namespace fuinstructor
