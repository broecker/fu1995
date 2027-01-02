#pragma once
// The pilot's logbook: a line for each flight, kept as a table in a text file
// (CSV), and the game's own (HD/LOGS/PILOTnnn.LOG). LogbookPage.h draws it.
//
//   date,type,ident,airport,remarks,minutes
//   2027-01-02,8KCAB,8944F,SEZ (AZ),"Flight lesson. Loop: scored 7.8.",12

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "fu/Aircraft.h"
#include "fu/Binary.h"

namespace fu {

struct LogEntry {
  std::string date;     // "2027-01-02"
  std::string aircraft; // its type's designation, "8KCAB"
  std::string ident;    // "8944F"
  std::string airport;  // "SEZ (AZ)"
  std::string remarks;
  int minutes = 0; // whole ones

  bool operator==(const LogEntry &) const = default;
};

// "EA-300S", "8KCAB", "S-2B", "SU-31", "G103": short, for the column. The game
// writes "Extra", "Decath.", ...
const char *aircraftType(Aircraft aircraft);

// Where it is kept: logbook.csv in the data folder, or the file that
// $FU1995_LOGBOOK names.
std::optional<std::filesystem::path> logbookFile();

// The entries in a text of this form, in its order. The first line names the
// columns, in any order; others are left out. Throws FormatError if it names
// none of them.
std::vector<LogEntry> parseLogbook(const std::string &text);
// The same of a file, or the game's own log if it ends in .LOG. Empty without
// one. Throws if it is there and can't be read.
std::vector<LogEntry> readLogbook(const std::filesystem::path &file);
// Adds a line to the file, which is made if need be (and its folder). The rest
// of it stays as it is, also columns that aren't ours. Throws if it can't be.
void appendLogEntry(const std::filesystem::path &file, const LogEntry &entry);

// The flights in the game's own log, in its order. Throws FormatError.
std::vector<LogEntry> gameLogbook(ByteView data);

// An identifier as the game makes them up (0x6DF18): three to five digits, then
// letters, five characters in all. `random` gives numbers >= 0.
std::string makeIdent(const std::function<int()> &random);
// As in the game an aircraft keeps its identifier at an airport, and has another
// elsewhere: that of the last such entry, else a new one.
std::string identFor(const std::vector<LogEntry> &entries,
                     const std::string &aircraft, const std::string &airport,
                     const std::function<int()> &random);

// What is flown, while it is: for one entry.
class FlightLog {
public:
  struct About {
    LogEntry entry;     // the date, the aircraft and the airport
    std::string place;  // "Sedona, Arizona"
    std::string lesson; // the maneuver; empty: a free flight
    bool glider = false;
  };
  void begin(About about);
  bool running() const { return running_; }
  // `seconds` more of it, and where that led: feet above sea level.
  void fly(double seconds, float feet, bool towed);
  void score(int score); // of a maneuver, 0 ... 100
  // Whether the airplane is a wreck now; the remarks say so if it is at the end.
  void crashed(bool is) { crashed_ = is; }
  // It is over. Nothing if it isn't worth a line: under a minute, without a
  // maneuver scored or a crash.
  std::optional<LogEntry> end();

private:
  std::string remarks() const;

  bool running_ = false;
  About about_;
  double seconds_ = 0;
  bool flown_ = false, towed_ = false, crashed_ = false;
  float released_ = 0, highest_ = 0; // feet
  std::vector<int> scores_;
};

} // namespace fu
