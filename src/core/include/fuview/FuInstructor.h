#pragma once
// Which of the instructor's clips (AUDINSTR.RES) speaks which line of the
// game's text (STRINGS.RES). FLIGHT.EXE keeps no table of all of them: the
// lesson code plays a group of lines as a run, clip + n with line + n, from
// pairs of per-lesson tables (a string reference and the clip of its first
// line). This reads those tables from FLIGHT.EXE itself, adds the runs it
// starts from constants in its code, and what was identified by ear. See
// docs/FORMATS.md.

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "fuview/Binary.h"

namespace fuview {

// A line of a string table.
struct TextLine {
  uint16_t table = 0;
  uint16_t line = 0;
  bool operator<(const TextLine &o) const {
    return table != o.table ? table < o.table : line < o.line;
  }
  bool operator==(const TextLine &o) const = default;
};

// What is known about a clip.
struct InstructorClip {
  std::optional<TextLine> text; // the line it speaks, if known
  bool byEar = false;           // found by listening, not in FLIGHT.EXE
  std::string note;             // e.g. "empty", "an easter egg"
};

class InstructorScript {
public:
  // The FLIGHT.EXE this reads (the one on the CD; 2,358,231 bytes).
  static constexpr const char *kFile = "FLIGHT.EXE";

  // Reads the lesson tables from FLIGHT.EXE; throws FormatError if it is
  // not the build these addresses are for.
  static InstructorScript fromExe(ByteView exe);

  // What is known about a clip (an empty record if nothing).
  InstructorClip clip(uint16_t id) const;
  // The clip that speaks a line, if any.
  std::optional<uint16_t> clipOf(TextLine line) const;
  // Every clip with a line.
  const std::map<uint16_t, TextLine> &lines() const { return lines_; }

  // What a lesson's "say" segment (LESSRES.RES type 47) speaks: line n of one
  // of the lesson's three runs (FLIGHT.EXE 0x17530). The game takes one of
  // the first two by a byte it derives from the student's scores in the
  // lesson, the third when the instructor flies (the demonstrations; lessons
  // 3 and 34 only have that one). Lessons 2 and 32 say nothing.
  static constexpr int kSayRuns = 3;
  struct Spoken {
    TextLine text;
    uint16_t clip = 0;
  };
  std::optional<Spoken> say(int lesson, int line, int run) const;

  // The lesson's tips: the instructor says one before a try, for the run of
  // lines the student gets (0x1822c). As many as there are, 0..5; the game
  // picks one of max(4, that) at random and is silent if there are fewer.
  int tips(int lesson, int run) const;
  std::optional<Spoken> tip(int lesson, int n, int run) const;

  // What a lesson opens with (0x17b2c): "Welcome to the Hammerhead..." (n = 0)
  // until the student has flown it, then one of three "welcome back"s at
  // random (1..3). None in the level game, 32 and the two demonstrations.
  static constexpr int kWelcomes = 4;
  std::optional<Spoken> welcome(int lesson, int n) const;
  // Then, before its demonstration: "I'm going to demonstrate..." (0x18138).
  std::optional<Spoken> demoLine(int lesson) const;
  // And after it: "now it's your turn" (0x180b4), one of turnLines() at random.
  int turnLines(int lesson) const;
  std::optional<Spoken> turnLine(int lesson, int n) const;

  // Said when a maneuver fails (0x4d8dc): "Maneuver aborted." (by ear; the
  // game has no text for it).
  static constexpr uint16_t kFailedClip = 0x2356;
  // A scream: the airplane crashed in a lesson (0x4fb68).
  static constexpr uint16_t kCrashClip = 0x2357;
  // "Jeez, you kill us flying like that." (by ear): a warning. The game
  // never plays it, though it checks for the danger (0x4f9bc).
  static constexpr uint16_t kWarningClip = 0x2358;

  // The debrief line about a lesson's score item (LessonGrade::debrief):
  // 0x258, from the lesson's first (0x139734) plus the item; the heading and
  // altitude ones are #0 and #1.
  std::optional<TextLine> debrief(int lesson, int item) const;

private:
  std::map<uint16_t, TextLine> lines_; // clip -> line
  std::map<TextLine, uint16_t> clips_; // line -> clip
  std::map<uint16_t, bool> byEar_;
  struct Run {
    TextLine first;
    uint16_t clip = 0; // 0: none
  };
  std::array<std::array<Run, 35>, kSayRuns> sayRuns_{};
  std::array<std::array<Run, 35>, kSayRuns> tipRuns_{};
  std::array<std::array<uint8_t, 35>, kSayRuns> tipCounts_{};
  std::array<Run, 35> welcomes_{}, demoLines_{}, turnLines_{};
  std::array<uint8_t, 35> turnCounts_{};
  std::array<uint16_t, 35> debriefs_{}; // 0: none
  static std::optional<Spoken> spoken(const std::array<Run, 35> &runs,
                                      int lesson, int n);
  void add(uint16_t clip, TextLine line, bool byEar = false);
};

} // namespace fuview
