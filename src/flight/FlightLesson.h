#pragma once
// A lesson flown in flight_unlimited: the lessons there are, the analyzer that
// judges (fuinstructor) and what it says of the flight, in words. The panel's
// Lesson window and the headless run show it; Flight feeds it the flight.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "fu/FuBriefing.h"
#include "fu/FuInstructor.h"
#include "fu/FuLessons.h"
#include "fu/FuRecording.h"
#include "fu/FuStrings.h"
#include "fu/GameData.h"
#include "fuengine/Simulation.h"
#include "fuinstructor/AnalyzerRegistry.h"
#include "fuinstructor/LessonBreak.h"
#include "fuinstructor/LessonFollower.h"

namespace fu {

// The game's notes on a lesson (lessonNotes()), from its files in `data`;
// nothing without them, and what is wrong is reported.
std::optional<Image> readLessonNotes(const std::string &data, int lesson);

class FlightLesson {
public:
  struct Choice {
    int number = 0; // the game's, 0..34
    std::string name;
    std::shared_ptr<const LessonScript> script;
    // The game's flying demonstrations and its unfinished lesson have no
    // maneuver to judge.
    bool flyable = true;
    // The instructor flying it (DEMO.nn), as recorded; null without one.
    std::shared_ptr<const Recording> demo;
    bool demoSeen = false;     // since the program started
    bool tried = false;        // likewise, or its demo was seen
    bool hasBriefing = false;  // a whiteboard to read before it
    bool briefingSeen = false; // since the program started
    // What it is flown in: the instructor's airplane, else the Decathlon.
    Aircraft aircraft() const {
      return demo ? demo->aircraft : Aircraft::Decathlon;
    }
  };
  // A line of the log.
  struct Line {
    enum class Kind { Say, Good, Bad, Note };
    Kind kind = Kind::Note;
    double time = 0; // the flight's
    std::string text;
    bool written = false; // on the notepad, now or once it is spoken
  };
  // A step of the script that is over, and what it cost.
  struct Step {
    int step = 0;
    double time = 0;    // when it began
    double penalty = 0; // before its weight
  };

  // What the level game says of one of its targets.
  struct Correction {
    std::string text;  // "rise 313 feet"
    bool held = false; // near enough
  };

  FlightLesson();

  // The game's 35 lessons, with its instructor's lines and names, in English.
  // What is missing is reported and done without.
  void load(const GameFiles &files);
  // Three lessons of our own, for flying without the game's data.
  void loadPlaceholders();

  // What to fly and who judges it. Neither changes a lesson in progress:
  // start() does.
  fuinstructor::AnalyzerRegistry analyzers;
  std::string analyzer = "fu1995";
  std::vector<Choice> lessons;
  int selected = 0; // an index into lessons
  // Start back over the runway at the lesson's altitude, instead of going on
  // from where the airplane is and climbing there.
  bool atAltitude = false;
  // The ground that a try from this place is measured from (LessonSetup::
  // highestGround), for the tries that follow by themselves. Empty: start()'s.
  std::function<float(const glm::dvec3 &)> groundAt;
  // The first time in a lesson its whiteboard comes before everything else,
  // as in the game.
  bool briefingFirst = true;
  // The first time in a lesson the instructor shows it, as in the game.
  bool demoFirst = true;
  // After a failed maneuver, or too low, the lesson starts again by itself,
  // from where the airplane is, as in the game.
  bool retry = true;
  bool voice = true;    // say the instructor's lines, not only show them
  bool captions = true; // the latest words, over the picture too
  // The arrow before the airplane and the symbols of the stick and the
  // pedals, turned and shown by the errors of the step, as in the game.
  bool guide = true;
  // The heading with the level game's targets; the game notes only the others.
  bool noteHeading = false;
  // The greeting of the day (Christmas, New Year's) was said, or there was
  // none: only the first lesson since the program started has it.
  bool greeted = false;
  // For the level game's targets; the next start takes the next one.
  uint32_t seed = 1;

  // Whether starting the selected lesson starts with its whiteboard.
  bool briefingDue() const;
  // The selected lesson's whiteboard, from its first step; it counts as seen.
  // Throws if there is none or it is damaged.
  BriefingPlayer briefing();
  // Whether starting the selected lesson starts with its demo.
  bool demoDue() const;
  // Starts the selected lesson with the next state fed, the student's try or
  // the instructor's demo (the states are then the recording's). Throws if it
  // can't.
  using Flyer = fuinstructor::LessonSetup::Flyer;
  // What the instructor says before the student's try, as in the game; the
  // lesson's first step waits for it. Nothing where the lesson has no words.
  enum class Opening {
    None,
    Welcome,  // the introduction (a "welcome back" once the lesson was tried),
              // then a tip or, if it is due, the demo
    YourTurn, // after the demo
  };
  // `altimeterOffset`: feet it shows less than the height over z = 0.
  void start(Aircraft aircraft, float highestGround, float altimeterOffset,
             Flyer flyer = Flyer::Student, Opening opening = Opening::None);
  // Whether the selected lesson has an introduction.
  bool hasWelcome() const;
  // The introduction is over and the demo is next, since the last call.
  bool takeDemo() { return std::exchange(demoNow_, false); }
  // The lesson being flown from its first step again, if there is one.
  void restart(float highestGround);
  void stop();
  // `voiceBusy`: the instructor is speaking.
  void feed(const std::vector<fuengine::FlownStep> &steps,
            bool voiceBusy = false);
  // The height over the ground under the airplane and how fast it climbs, each
  // frame: the instructor warns before a crash.
  void watchGround(double aboveGround, float climb);
  // The clips (AUDINSTR.RES) of what was said since the last call.
  std::vector<uint16_t> takeClips();
  // The scores (0 ... 100) of the student's tries graded since the last call.
  std::vector<int> takeScores() { return std::exchange(scores_, {}); }

  // A lesson was started and not stopped; it may be over.
  bool active() const { return follower_.active(); }
  bool following() const {
    return follower_.following() && !crashed_ && !break_.on();
  }
  bool crashed() const { return crashed_; }
  // The student's try is over, graded or not, and no other follows by itself.
  bool over() const {
    return active() && !demonstrating() && !following() && !break_.on();
  }
  // Between two tries (None: it isn't).
  using Break = fuinstructor::LessonBreak;
  Break::Phase pause() const { return break_.phase(); }
  // The instructor's words before the first try.
  bool opening() const { return opening_ != Opening::None; }
  // The instructor breaks off what is being said, since the last call.
  bool takeHush() { return std::exchange(hush_, false); }
  // It started, or started over, or was stopped, since the last call.
  bool takeFresh() { return std::exchange(fresh_, false); }
  // The instructor flies: nothing is graded.
  bool demonstrating() const {
    return active() && follower_.setup().flyer == Flyer::Instructor;
  }
  // The demo's script is over and its last words have been up for a while.
  bool demoSaid() const;
  // The rest needs an active lesson.
  const Choice &lesson() const { return lessons[flying_]; }
  const fuinstructor::LessonFollower &follower() const { return follower_; }
  // The step it is on: "looping...", from the game's panel, else what the
  // step is.
  std::string phase() const;
  std::string stepName(int step) const;
  // What to do in the step now, in our own words ("dive until 160 mph").
  std::string task() const;
  // The errors for the arrow and the symbols; none when they don't show.
  std::optional<fuinstructor::LessonGuidance> guidance() const;
  // The level game's targets as the game notes them, a line each ("Targets:",
  // "149 mph", "3661 feet", and with noteHeading "heading 045"), and what is left to do for the altitude, the
  // heading and the airspeed; empty in other lessons.
  std::vector<std::string> targets() const;
  std::vector<Correction> corrections() const;
  // All the errors are small, or nothing is judged: the trail's green.
  bool onCourse() const;
  // What the panel's other slots show now ("pull back more").
  std::vector<std::string> panel() const;
  const std::vector<Line> &log() const { return log_; }
  // What the game's notepad shows: the instructor's last words, or the level
  // game's targets, until something else is written there.
  const std::string &notepad() const { return notepad_; }
  // Ours, under them once a try is graded: how to go on. Else empty.
  std::string restartHint() const;
  // Each frame: the clip being spoken, 0 for none. The words go on the notepad
  // as they are spoken, or at once if they aren't.
  void write(uint16_t speaking);
  const std::vector<Step> &steps() const { return steps_; }
  // A line of the game's text; empty without it.
  std::string gameText(uint16_t table, uint16_t line) const {
    return text(TextLine{table, line});
  }
  // The debrief's own line about the grade, if the game's text has one.
  std::string debrief() const;
  double now() const { return now_; }

private:
  // Null if the lesson has none.
  std::shared_ptr<const Recording> loadDemo(const GameFiles &files,
                                            int number) const;
  std::string text(std::optional<TextLine> line) const;
  // A line of the game's coaching (0x25c) with its %d or %s filled in, or
  // `ours` without the game's text.
  std::string coaching(uint16_t line, const std::string &value,
                       const char *ours) const;
  void clear();
  void noteEvents();
  void noteTargets();
  void open(double time); // says the opening's first words
  void tip();
  void sayDemoLine();
  void again(float highestGround); // the next try, keeping the log
  void note(const fuinstructor::LessonEvent &e);
  void add(Line::Kind kind, double time, std::string text);
  // On the notepad too; `clip` speaks it, 0 if none does.
  void say(double time, const std::string &text, uint16_t clip = 0);
  // Over whatever is being said.
  void breakOff(uint16_t clip);

  fuinstructor::LessonFollower follower_;
  std::unique_ptr<StringLibrary> strings_;
  std::unique_ptr<InstructorScript> script_;
  std::unique_ptr<BriefingLibrary> briefings_; // null: placeholders
  fuinstructor::LessonBreak break_;
  unsigned tipsTaken_ = 0; // so far, to vary them
  bool hush_ = false, fresh_ = false;
  bool warned_ = false; // until it is out of danger
  int flying_ = 0;      // the lesson started, an index into lessons
  bool crashed_ = false;
  double now_ = 0;
  std::vector<std::string> notedTargets_; // those in the log
  size_t noted_ = 0;                 // the follower's events in the log so far
  std::vector<uint16_t> clips_;
  std::vector<int> scores_; // not taken yet
  unsigned remarks_ = 0;    // made so far, to vary them
  std::vector<Line> log_;
  std::string notepad_;
  std::vector<std::pair<uint16_t, std::string>> unwritten_; // by clip
  bool greet_ = false; // with the next state
  Opening opening_ = Opening::None;
  bool opened_ = false;   // its first words were said
  bool demoNext_ = false; // it leads to the demo
  bool demoNow_ = false;  // it is over, the demo is next
  bool placeholders_ = false;
  uint32_t pick_ = 0; // the try's, to vary what is said
  std::vector<Step> steps_;
};

} // namespace fu
