#pragma once
// The game's text: HD/xxxPILE/STRINGS.RES, one per language (ENGPILE,
// FRNPILE, GERPILE). Each string table is a compound resource with one
// null-terminated string per item, in code page 437 (the DOS character set:
// 0x82 is é, 0x81 ü). See docs/FORMATS.md.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "fu/Binary.h"
#include "fu/ResFile.h"

namespace fu {

// Code page 437 to UTF-8; stops at the first null.
std::string utf8FromCp437(ByteView text);
// And back; a question mark for what it doesn't have.
std::string cp437FromUtf8(const std::string &text);

// The string tables in a STRINGS.RES, decoded on first use, as UTF-8.
class StringLibrary {
public:
  static constexpr const char *kFile = "STRINGS.RES";

  explicit StringLibrary(ResFile res);

  // The ids of the string tables, ascending.
  const std::vector<uint16_t> &ids() const { return ids_; }
  // A whole table; throws FormatError for an id that isn't a string table.
  const std::vector<std::string> &table(uint16_t id) const;
  // One string; empty if there is no such table or item.
  std::string get(uint16_t id, size_t index) const;

private:
  ResFile res_;
  std::vector<uint16_t> ids_;
  mutable std::map<uint16_t, std::vector<std::string>> cache_;
};

// Known tables (FLIGHT.EXE and by reading them).
constexpr uint16_t kLessonNames = 0x22a;      // the 35 lessons
constexpr uint16_t kFirstLessonLines = 0x236; // .. 0x255: what is said
constexpr uint16_t kLastLessonLines = 0x255;
constexpr uint16_t kFundamentalsDemo = 0x256; // the flight fundamentals demo
constexpr uint16_t kInstructorCalls = 0x226;  // "good!", "start roll", ...
constexpr uint16_t kDebriefs = 0x258;         // the scoring's comments

} // namespace fu
