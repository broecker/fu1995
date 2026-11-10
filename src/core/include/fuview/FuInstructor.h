#pragma once
// Which of the instructor's clips (AUDINSTR.RES) speaks which line of the
// game's text (STRINGS.RES). FLIGHT.EXE keeps no table of all of them: the
// lesson code plays a group of lines as a run, clip + n with line + n, from
// pairs of per-lesson tables (a string reference and the clip of its first
// line). This reads those tables from FLIGHT.EXE itself, adds the runs it
// starts from constants in its code, and what was identified by ear. See
// docs/FORMATS.md.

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

private:
  std::map<uint16_t, TextLine> lines_; // clip -> line
  std::map<TextLine, uint16_t> clips_; // line -> clip
  std::map<uint16_t, bool> byEar_;
  void add(uint16_t clip, TextLine line, bool byEar = false);
};

} // namespace fuview
