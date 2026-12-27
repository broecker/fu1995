#pragma once
// The time before a lesson and between two tries of it, as the game's manager has it
// (FLIGHT.EXE 0x4da98, docs/FORMATS.md, "Between two tries"): the airplane
// flies on, and the lesson starts again at its first step, wherever that is.
//
//   if (new lesson) say its welcome, pause.welcome();
//   else if (after its demo) say "now it's your turn", pause.tell();
//   if (lesson aborted) pause.fail(now);
//   else if (LessonBreak::tooLow(z, ground)) pause.sink();
//   each step of the flight while pause.on():
//     switch (pause.update(now, z, ground, voiceBusy)) {
//     case Next::Tip:   say one of the lesson's tips
//     case Next::Again: restart the lesson
//     }

namespace fuinstructor {

// Close to the ground under the airplane and sinking fast: under 50 m and
// faster than 5 m/s (0x4f9bc; the game checks it every frame of a lesson, but
// does nothing with the answer).
bool aboutToCrash(double aboveGround, float climb);

class LessonBreak {
public:
  enum class Phase {
    None,    // no break: the lesson is flown, or over
    Welcome, // the instructor's introduction, and 2 s more (mode 8)
    Failed,  // the maneuver was aborted: 2 s (mode 7)
    Tip,     // the instructor says how to do it, and 1 s more (mode 21)
    Low,     // too close to the ground, until it is higher (mode 25)
  };
  enum class Next { Wait, Tip, Again };

  // Seconds.
  static constexpr double kFailed = 2, kAfterWelcome = 2, kAfterTip = 1;
  // Metres above the area's highest ground: the lesson stops under the
  // first and starts again from the second.
  static constexpr int kLow = 100, kHighEnough = 110;

  // Compared in whole metres, as the game does.
  static bool tooLow(double altitude, float highestGround);

  // The introduction is being said; a tip follows.
  void welcome();
  // The last words before the try are being said: a tip's phase without one.
  void tell();
  void fail(double now);
  void sink() { phase_ = Phase::Low; }
  void clear() { phase_ = Phase::None; }
  Phase phase() const { return phase_; }
  bool on() const { return phase_ != Phase::None; }

  // The next state of the flight during a break. Tip comes once, as its phase
  // begins; Again ends the break.
  Next update(double now, double altitude, float highestGround, bool voiceBusy);

private:
  Phase phase_ = Phase::None;
  double since_ = 0;    // when it failed, or the instructor fell silent
  bool silent_ = false; // the words are over, as of since_
  // The instructor has been silent for so many seconds.
  bool silentFor(double seconds, double now, bool voiceBusy);
};

} // namespace fuinstructor
