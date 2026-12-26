#pragma once
// The interface every lesson analyzer implements: the flight instructor's
// judgement, as a black box. Aircraft states go in; out come where the pilot
// is in the lesson and its maneuver, what the instructor says and shows, the
// penalties and, at the end, the grade.
//
//   analyzer.reset(setup);                     // a lesson, flown by whom
//   for (;;) {
//     engine.step(controls, dt);
//     analyzer.update(engine.state(), controls);
//     for (const LessonEvent &e : analyzer.events()) show(e);
//     drawProgress(analyzer.progress());
//   }
//
// An analyzer only watches: unlike flight engines, several can follow the
// same flight side by side (the game's own judgement and a homegrown one),
// and switching between them is a matter of which one's output is shown.
//
// The lesson around the maneuver (the briefing, the instructor taking the
// controls for the demonstration and handing them back) is the program's:
// it resets an analyzer with LessonSetup::Flyer::Instructor while a demo
// replays and with Flyer::Student when the student flies.

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "fuengine/AircraftState.h"
#include "fuengine/Controls.h"
#include "fuview/FuInstructor.h"
#include "fuview/FuLessons.h"
#include "fuview/FuRecording.h"

namespace fuinstructor {

struct AnalyzerInfo {
  std::string id;          // "fu1995": the registry's key
  std::string name;        // for a menu
  std::string description; // one or two sentences
  // The interval it wants updates at, in seconds; a host feeds it states at
  // exactly this interval (analyzeRecording() interpolates a recording's
  // samples). 0: any interval will do.
  float step = 0;
  // Whether it grades a student's flight (LessonAnalyzer::grade()).
  bool grades = false;
};

// What is being flown, and by whom.
struct LessonSetup {
  int lesson = -1; // 0..34, the game's numbering (DEMO.nn is lesson nn's)
  std::shared_ptr<const fuview::LessonScript> script; // LESSRES.RES
  fuview::Aircraft aircraft = fuview::Aircraft::Extra;

  enum class Flyer {
    // The instructor's demonstration: the game narrates (the lesson's third
    // run of lines, with the demo-only ones) and drives the panel, but
    // grades nothing.
    Instructor,
    // The student: the first or second run of lines, and a grade.
    Student,
  };
  Flyer flyer = Flyer::Student;
  // The student's run of lines (0 or 1; the game picks it from the
  // logbook's scores). The instructor always speaks run 2.
  int run = 0;

  // Metres: the area's highest ground, which the lesson's climb is measured
  // from (Scenery::highestGround).
  float highestGround = 0;
  // Feet the altimeter shows less than the height over z = 0
  // (fuview::Altimeter): the level game's altitude is one to read off it.
  float altimeterOffset = 0;
  // The lesson's demonstration, for analyzers that compare the student's
  // flight with it. May be null.
  std::shared_ptr<const fuview::Recording> demo;
  // Picks what a lesson draws at random: the level game's targets.
  uint32_t seed = 1;
};

// Something the instructor does or notices. Times are the flight's.
struct LessonEvent {
  enum class Kind {
    Step,    // the script moved on to `step`
    Say,     // the instructor speaks `line` of the run (`run`)
    Remark,  // the instructor speaks up unbidden: `item` is the first of
             // the clips it picks from (the game takes one of three)
    Panel,   // the panel's `slot` shows `item` (-1: clears it)
    Penalty, // a penalty `value` against `step` (adds to the step's sum)
    Abort,   // the maneuver failed (`item`: the reason)
    Debrief, // the maneuver is over: grade() is ready, if it grades
  };
  Kind kind = Kind::Step;
  double time = 0;
  int step = -1; // the script step it belongs to
  // Say: the line within the run, and which run (see LessonSetup).
  int line = -1, run = -1;
  // Panel: the slot (see PanelSlot) and the game's item there; Abort: the
  // reason; Remark: the clip.
  int slot = -1, item = -1;
  double value = 0; // Penalty: the step's (fu1995: its three summed)
  // What it says or shows, when not one of the game's lines (homegrown
  // analyzers), or a note on how it was decided.
  std::string text;
  // The decision rests on a rule that was guessed, not decoded or checked
  // against the game.
  bool guessed = false;
};

// The panel's six slots (the manager's panel at +0x5a5; docs/FORMATS.md).
enum PanelSlot : int {
  kPhase = 0,    // what the maneuver is at: "looping...", "level"
  kStick = 2,    // "push forward more", "pull back more"
  kRudder = 3,   // turning and the rudder
  kAirspeed = 4, // too fast, too slow
  kThrottle = 5, // the throttle, turning
  kPanelSlots = 6,
};

// The line of the game's text (STRINGS.RES) an item of the panel shows; none
// for the items whose text the game makes itself (targets, the grade) and
// for those a slot doesn't have. From the panel's text objects in memory
// dumps of three lessons, which agree (docs/FORMATS.md).
std::optional<fuview::TextLine> panelLine(int slot, int item);

// What the pilot should do about an error now, in plain words.
struct LessonHint {
  std::string text; // "push forward", "roll left"
  // How far off, for sorting and a bar: the analyzer's own measure, in
  // fu1995 mostly degrees.
  float error = 0;
};

// How far the airplane's attitude is off what the step asks for, in degrees:
// what the game's arrow and stick symbols show (fuview/FuLessonArrow.h).
struct LessonGuidance {
  int noseHigh = 0;    // the nose too far up, in the airplane's own frame
  int rolledRight = 0; // rolled too far right (in a roll: too fast, if to
                       // the right)
  int noseRight = 0;   // the nose too far to the airplane's right
};

// The level game (lesson 2): what to fly, and how far off it the airplane is.
struct LevelGameTargets {
  int airspeed = 0; // mph
  int altitude = 0; // feet, as the altimeter shows it
  // Off by, and whether that is near enough. The heading has no number of
  // its own in the game, only how far to turn.
  int turnRight = 0; // degrees still to turn; < 0 to the left
  int tooFast = 0;   // mph
  int tooHigh = 0;   // feet
  bool headingHeld = false, airspeedHeld = false, altitudeHeld = false;
  // With all three held, the seconds left to hold them, as the game counts.
  std::optional<int> secondsLeft;
};

// Where the flight is in the lesson.
struct LessonProgress {
  enum class Status {
    Waiting,     // not updated since the reset
    Running,     // following the script
    Ended,       // reached the debrief
    Aborted,     // the maneuver failed
    Unsupported, // at a step this analyzer cannot follow (`step`)
  };
  Status status = Status::Waiting;
  int step = 0; // the script step it is on
  // How far along the scored part of the maneuver (from the script's
  // "begin" step to its debrief), 0..1; -1 before it begins. An analyzer
  // with a finer notion (along a reference flight) refines it between steps.
  float maneuver = -1;
  // The panel as it is now: an item per slot, -1 empty.
  std::array<int, kPanelSlots> panel{-1, -1, -1, -1, -1, -1};
  // What to correct now, the largest error first; empty when all is well.
  std::vector<LessonHint> hints;
  // The same as an attitude; none if the step isn't judged by one.
  std::optional<LessonGuidance> guidance;
  // Only while the level game is on.
  std::optional<LevelGameTargets> targets;
  // The largest error in the panel's slots, whatever its unit (degrees, mostly):
  // the game's trail is green up to 8 (fuview/FuFlightTrail.h).
  int worstError = 0;
};

class LessonAnalyzer {
public:
  virtual ~LessonAnalyzer() = default;

  virtual const AnalyzerInfo &info() const = 0;

  // Starts following a lesson from its first step. Throws
  // std::invalid_argument without a script.
  virtual void reset(const LessonSetup &setup) = 0;

  // The aircraft's state now (state.time later than the last update's) and
  // the pilot's controls. Makes this update's events().
  virtual void update(const fuengine::AircraftState &state,
                      const fuengine::Controls &controls) = 0;

  // Whether the instructor is speaking, for the updates from now on: the
  // game's doesn't make a remark then. A reset makes it false.
  virtual void setVoiceBusy(bool /*busy*/) {}

  // What happened in the last update (empty after a reset).
  virtual const std::vector<LessonEvent> &events() const = 0;
  virtual const LessonProgress &progress() const = 0;

  // The grade, once the debrief is reached, from an analyzer that grades a
  // student's flight; otherwise nothing.
  virtual std::optional<fuview::LessonGrade> grade() const = 0;
};

// Follows a recorded flight (a demo, or a student's attempt) with an
// analyzer from its first sample to its last, or until it stops following:
// resets it with `setup`, then feeds it the samples interpolated at its step
// (20 Hz for those that take any), as the game runs its lesson code every
// frame on a replay. The angular velocity is the turn between the samples
// around the time; the controls are the samples' control values. Returns
// all the events, in time order; the analyzer's progress() and grade() are
// where it ended.
std::vector<LessonEvent>
analyzeRecording(LessonAnalyzer &analyzer, const LessonSetup &setup,
                 std::span<const fuview::RecordingSample> samples);

} // namespace fuinstructor
