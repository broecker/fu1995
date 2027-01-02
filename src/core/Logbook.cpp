#include "fu/Logbook.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iterator>
#include <numeric>
#include <stdexcept>
#include <utility>

#include "fu/ConfigFile.h"
#include "fu/FuStrings.h"

namespace fs = std::filesystem;

namespace fu {
namespace {

constexpr std::array kColumns{"date",    "type",    "ident",  "airport",
                              "remarks", "minutes", "lesson", "score"};
constexpr int kLessonColumn = 6, kScoreColumn = 7;
using Row = std::vector<std::string>;

// The rows of a CSV file (RFC 4180): fields between commas, in quotes if they
// hold one, a quote or a new line; lines of any system. Empty lines are left
// out.
std::vector<Row> rows(const std::string &text) {
  std::vector<Row> out;
  Row row;
  std::string field;
  bool quoted = false;
  const auto endField = [&] { row.push_back(std::exchange(field, {})); };
  const auto endRow = [&] {
    if (row.empty() && field.empty()) return;
    endField();
    out.push_back(std::exchange(row, {}));
  };
  size_t i = text.starts_with("\xef\xbb\xbf") ? 3 : 0; // as spreadsheets do
  for (; i < text.size(); ++i) {
    const char c = text[i];
    if (quoted) {
      if (c != '"')
        field += c;
      else if (i + 1 < text.size() && text[i + 1] == '"')
        field += text[++i];
      else
        quoted = false;
    } else if (c == '"') {
      quoted = true;
    } else if (c == ',') {
      endField();
    } else if (c == '\n') {
      endRow();
    } else if (c != '\r') {
      field += c;
    }
  }
  endRow();
  return out;
}

std::string quotedField(const std::string &s) {
  if (s.find_first_of(",\"\r\n") == std::string::npos) return s;
  std::string out = "\"";
  for (const char c : s) {
    if (c == '"') out += '"';
    out += c;
  }
  return out + '"';
}

// Which of ours each column is; -1: none. Throws if none is.
std::vector<int> columns(const Row &names) {
  std::vector<int> out;
  for (std::string name : names) {
    std::erase_if(name, [](unsigned char c) { return std::isspace(c); });
    for (char &c : name)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto it = std::find(kColumns.begin(), kColumns.end(), name);
    out.push_back(it == kColumns.end() ? -1 : int(it - kColumns.begin()));
  }
  if (std::all_of(out.begin(), out.end(), [](int c) { return c < 0; }))
    throw FormatError("not a logbook: its first line has to name the columns "
                      "(date,type,ident,airport,remarks,minutes)");
  return out;
}

std::string points(double score) { // as the game shows it, of 10
  char text[16];
  std::snprintf(text, sizeof text, "%.1f", score / 10);
  return text;
}

std::string field(const LogEntry &e, int column) {
  switch (column) {
  case 0:
    return e.date;
  case 1:
    return e.aircraft;
  case 2:
    return e.ident;
  case 3:
    return e.airport;
  case 4:
    return e.remarks;
  case 5:
    return std::to_string(e.minutes);
  case kLessonColumn:
    return e.lesson < 0 ? "" : std::to_string(e.lesson);
  case kScoreColumn:
    return e.score < 0 ? "" : points(e.score);
  }
  return "";
}

void setField(LogEntry &e, int column, const std::string &value) {
  switch (column) {
  case 0:
    e.date = value;
    break;
  case 1:
    e.aircraft = value;
    break;
  case 2:
    e.ident = value;
    break;
  case 3:
    e.airport = value;
    break;
  case 4:
    e.remarks = value;
    break;
  case 5: {
    int minutes = 0; // what is no number stays 0
    std::from_chars(value.data(), value.data() + value.size(), minutes);
    e.minutes = std::max(minutes, 0);
    break;
  }
  case kLessonColumn: {
    int lesson = -1;
    std::from_chars(value.data(), value.data() + value.size(), lesson);
    e.lesson = std::max(lesson, -1);
    break;
  }
  case kScoreColumn: { // "7.8"
    double score = -1;
    std::from_chars(value.data(), value.data() + value.size(), score);
    e.score = score >= 0 && score <= 10 ? int(std::lround(score * 10)) : -1;
    break;
  }
  }
}

std::string readText(const fs::path &file) {
  if (!fs::exists(file)) return "";
  std::ifstream in(file, std::ios::binary);
  std::string text{std::istreambuf_iterator<char>(in), {}};
  if (!in) throw std::runtime_error("can't read " + file.string());
  return text;
}

// "1,200 ft"
std::string feet(float value) {
  std::string s = std::to_string(std::lround(value));
  for (int at = int(s.size()) - 3; at > (s[0] == '-' ? 1 : 0); at -= 3)
    s.insert(size_t(at), ",");
  return s + " ft";
}

} // namespace

std::optional<fs::path> logbookFile() {
  if (const char *own = std::getenv("FU1995_LOGBOOK"); own && *own)
    return fs::path(own);
  const auto folder = dataFolder();
  return folder ? std::optional(*folder / "logbook.csv") : std::nullopt;
}

std::vector<LogEntry> parseLogbook(const std::string &text) {
  const std::vector<Row> all = rows(text);
  if (all.empty()) return {};
  const std::vector<int> which = columns(all[0]);
  std::vector<LogEntry> out;
  for (size_t r = 1; r < all.size(); ++r) {
    LogEntry e;
    for (size_t i = 0; i < std::min(which.size(), all[r].size()); ++i)
      setField(e, which[i], all[r][i]);
    if (e != LogEntry{}) out.push_back(std::move(e));
  }
  return out;
}

std::vector<LogEntry> readLogbook(const fs::path &file) {
  const std::string text = readText(file);
  std::string ext = file.extension().string();
  for (char &c : ext)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (ext == ".log")
    return gameLogbook(
        {reinterpret_cast<const uint8_t *>(text.data()), text.size()});
  return parseLogbook(text);
}

void appendLogEntry(const fs::path &file, const LogEntry &entry) {
  const std::string before = readText(file);
  const std::vector<Row> all = rows(before);
  std::string added, names;
  std::vector<int> which;
  if (all.empty()) {
    for (size_t i = 0; i < kColumns.size(); ++i) {
      added += (i ? "," : "") + std::string(kColumns[i]);
      which.push_back(int(i));
    }
    added += '\n';
  } else {
    which = columns(all[0]);
    if (before.back() != '\n') added = "\n";
    if (entry.lesson >= 0) // a file from before there were these
      for (const int column : {kLessonColumn, kScoreColumn})
        if (std::find(which.begin(), which.end(), column) == which.end()) {
          names += "," + std::string(kColumns[size_t(column)]);
          which.push_back(column);
        }
  }
  for (size_t i = 0; i < which.size(); ++i)
    added += (i ? "," : "") + quotedField(field(entry, which[i]));
  added += '\n';
  if (file.has_parent_path()) fs::create_directories(file.parent_path());
  const auto write = [&](const fs::path &to, const std::string &text,
                         std::ios::openmode mode) {
    std::ofstream out(to, std::ios::binary | mode);
    out << text;
    out.close();
    if (!out) throw std::runtime_error("can't write " + to.string());
  };
  if (names.empty()) return write(file, added, std::ios::app);
  // The first line grows, so all of it is written, and only then takes the
  // file's place.
  std::string whole = before;
  const size_t line = whole.find_first_not_of("\r\n");
  whole.insert(std::min(whole.find_first_of("\r\n", line), whole.size()),
               names);
  const fs::path target = fs::canonical(file); // not a link to it
  fs::path next = target;
  next += ".new";
  write(next, whole + added, std::ios::trunc);
  fs::rename(next, target);
}

// docs/FORMATS.md, "The logbook".
std::vector<LogEntry> gameLogbook(ByteView data) {
  constexpr size_t kHeader = 0xa34, kSize = 0x100;
  constexpr int kAirports = 11;
  constexpr const char *kCodes[kAirports] = {
      "5MK (AK)", "B21 (ME)", "SEZ (AZ)", "VSF (VT)", "W92 (VA)", "Dinan",
      "ROY (VA)", "GLC (AK)", "SCR (NH)", "Bordeaux", "DKW (CA)"};
  if (data.size() < kHeader || (data.size() - kHeader) % kSize != 0)
    throw FormatError("not a pilot's log");
  const size_t count = (data.size() - kHeader) / kSize;
  const auto at = [&](size_t i) {
    return data.subspan(kHeader + i * kSize, kSize);
  };
  const auto flight = [&](size_t i) { return at(i)[0] >= 1 && at(i)[0] <= 3; };
  std::vector<LogEntry> out;
  size_t next = 0;
  // The first is the one without another before it; each names the next.
  while (next < count &&
         !(flight(next) && readU32(at(next), 0xd) == 0xffffffff))
    ++next;
  for (size_t seen = 0; next < count && seen < count; ++seen) {
    const ByteView e = at(next);
    next = readU32(e, 9);
    if (e[0] < 1 || e[0] > 3) continue; // a certificate, say
    LogEntry entry;
    const std::time_t t = readU32(e, 0x11);
    if (const std::tm *day = std::gmtime(&t)) {
      char text[40];
      std::snprintf(text, sizeof text, "%04d-%02d-%02d", day->tm_year + 1900,
                    day->tm_mon + 1, day->tm_mday);
      entry.date = text;
    }
    entry.minutes = int(readU32(e, 0x15) / 60);
    if (const auto a = aircraftFromIndex(readU16(e, 0x19)))
      entry.aircraft = aircraftType(*a);
    entry.ident = utf8FromCp437(e.subspan(0x1b, 6));
    entry.remarks = utf8FromCp437(e.subspan(0x21, 0xa5 - 0x21));
    if (const int a = readU16(e, 0xa5); a < kAirports)
      entry.airport = kCodes[a];
    out.push_back(std::move(entry));
  }
  return out;
}

std::string makeIdent(const std::function<int()> &random) {
  constexpr int kLength = 5;
  const int digits = 3 + random() % 3;
  std::string out;
  for (int i = 0; i < kLength; ++i)
    out += static_cast<char>(i < digits ? '0' + random() % 10
                                        : 'A' + random() % 26);
  return out;
}

std::string identFor(const std::vector<LogEntry> &entries,
                     const std::string &aircraft, const std::string &airport,
                     const std::function<int()> &random) {
  for (auto e = entries.rbegin(); e != entries.rend(); ++e)
    if (e->aircraft == aircraft && e->airport == airport && !e->ident.empty())
      return e->ident;
  return makeIdent(random);
}

int lessonScore(const std::vector<int> &tries) {
  constexpr size_t kCount = 3; // tries that count
  int best = -1;
  for (size_t end = 1; end <= tries.size(); ++end) {
    const size_t n = std::min(end, kCount);
    const auto last = tries.begin() + std::ptrdiff_t(end);
    int score = std::accumulate(last - std::ptrdiff_t(n), last, 0) /
                static_cast<int>(n);
    if (score >= 80 && (n < 3 || last[-1] < 80)) score = 79;
    if (score >= 65 && (n < 2 || last[-1] < 65)) score = 64;
    best = std::max(best, score);
  }
  return best;
}

int bestScore(const std::vector<LogEntry> &entries, int lesson) {
  int best = -1;
  for (const LogEntry &e : entries)
    if (e.lesson == lesson) best = std::max(best, e.score);
  return best;
}

void FlightLog::begin(About about) {
  *this = {};
  about_ = std::move(about);
  running_ = true;
}

void FlightLog::fly(double seconds, float feet, bool towed) {
  if (!running_ || seconds < 0) return;
  seconds_ += seconds;
  // Released where the tow ends, or where a flight without one starts.
  if (!towed && (!flown_ || towed_)) released_ = feet;
  highest_ = flown_ ? std::max(highest_, feet) : feet;
  towed_ = towed;
  flown_ = true;
}

void FlightLog::score(int score) {
  if (running_) scores_.push_back(score);
}

std::string FlightLog::remarks() const {
  if (!about_.lesson.empty()) {
    std::string out = "Flight lesson. " + about_.lesson;
    if (watched_) return out + ": watched the instructor.";
    if (scores_.empty()) return out + ": no maneuver completed.";
    if (scores_.size() == 1)
      return out + ": scored " + points(scores_[0]) + ".";
    const double sum = std::accumulate(scores_.begin(), scores_.end(), 0.);
    return out + ": average " + points(sum / double(scores_.size())) +
           ", best " +
           points(*std::max_element(scores_.begin(), scores_.end())) + " in " +
           std::to_string(scores_.size()) + " maneuvers.";
  }
  if (about_.glider)
    return "Soaring over " + about_.place + ". " +
           (towed_ ? "Not released" : "Released at " + feet(released_)) +
           ", highest " + feet(highest_) + ".";
  return "Solo flight over " + about_.place + ".";
}

std::optional<LogEntry> FlightLog::end() {
  if (!std::exchange(running_, false)) return std::nullopt;
  const int minutes = static_cast<int>(seconds_ / 60);
  if (minutes == 0 && scores_.empty() && !crashed_ && !watched_)
    return std::nullopt;
  LogEntry e = about_.entry;
  e.minutes = minutes;
  // The game writes down 9.9 for one that is only watched.
  if (e.lesson >= 0) e.score = watched_ ? 99 : lessonScore(scores_);
  e.remarks = remarks() + (crashed_ ? " Crashed." : "");
  return e;
}

} // namespace fu
