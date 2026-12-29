#include "fu/FuInstructor.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <set>

namespace fu {

namespace {

// The program came for DOS, twice, and for Windows 95. The tables are the same
// in all, in the same order; the addresses below are the first DOS one's.
struct Build {
  size_t exeSize;
  // Where the file has them: the address + this, for the tables but the last
  // (kDebriefs), that one, and the code (research/le_load.py maps the DOS
  // edition's).
  uint32_t tables, debriefs, code;
  // Places in the code, below, by this edition's own addresses.
  uint32_t endBase;
  std::array<uint32_t, 2> codeRuns;
  std::array<uint32_t, 3> prompts;
  // The prompts' code names the clip before the reference.
  bool clipFirst;
};
constexpr Build kBuilds[] = {
    {2358231,
     0x578a4,
     0x578a4,
     0x728a4,
     0x1878a,
     {0x175be, 0x175cd},
     {0x550f1, 0x56a58, 0x57e07},
     true},
    // DOS, of January 1996.
    {1699645,
     0x52e18,
     0x52e24,
     0x67454,
     0x1882a,
     {0x1765e, 0x1766d},
     {0x55371, 0x56cd8, 0x58097},
     true},
    // Windows 95: loaded at 0x400000, its code 0x40FC00 and its data 0x419A00
    // above their places in the file.
    {2107270,
     0x1653c,
     0x16584,
     0u - 0x40fc00,
     0x41f2f1,
     {0x41df8e, 0x41df9d},
     {0x47354f, 0x47557b, 0x476e45},
     false}};
constexpr int kLessons = 35;
constexpr uint16_t kFirstClip = 0x1db0, kLastClip = 0x23d2;

// Per-lesson tables used in pairs (0x17b00..0x18900): string references
// (u32: table << 16 | line) and the clip of each first line (u16), 0 where a
// lesson has none.
struct TablePair {
  uint32_t refs, clips;
};
constexpr TablePair kDemoLines = {0x1384b0, 0x13876c}; // before it (line 0)
constexpr TablePair kTurnLines = {0x138aec, 0x138aa4}; // "now it's your turn"
constexpr TablePair kWelcomeLines = {0x138654, 0x13899c}; // and "welcome back"s
constexpr TablePair kLessonRuns[] = {
    kDemoLines,           kTurnLines,
    kWelcomeLines,        {0x13830c, 0x138884}, // tips
    {0x138398, 0x1388ca}, {0x138424, 0x138910},
    {0x138168, 0x1387b2}, // setting up ("Make sure we're at 3,000 feet")
    {0x1381f4, 0x1387f8}, {0x138280, 0x13883e},
    {0x1385c8, 0x138956}, // "review the demo"
    {0x1386e0, 0x138a28}, // comments on the score
};
// The end of a lesson (0x18700..0x187e0): by grade, one of three lines from
// the reference at 0x13853c. The best two are clips base + 2 * lesson + 0
// and + 1, the base an operand (Build::endBase); the third is in a table of its own.
constexpr uint32_t kEndRefs = 0x13853c, kEndThird = 0x1389e2;
// Comments on any maneuver (0x18500..0x18580): nine groups of five, the
// references at 0x138A80, their clips at 0x138A6E.
constexpr uint32_t kGroupRefs = 0x138a80, kGroupClips = 0x138a6e;
constexpr int kGroups = 9;
// Runs started by constants in the code (Build::codeRuns): mov ecx, clip;
// mov edx, reference. The flight fundamentals demo and the landing demo.
//
// The prompts the lesson code repeats while the student isn't there yet
// ("You need more altitude", "Okay, dive for your airspeed", "Now level
// out", Build::prompts): mov edx, clip; mov ebx, reference; mov ecx, 3, then
// one of the three at random (0x18AA8). Each is the first of four lines and
// clips.
//
// The runs a lesson's "say" segments speak from (0x17530), the first two by
// the student's scores, the third in the demonstrations.
constexpr TablePair kSayTables[] = {
    {0x138168, 0x1387b2}, {0x1381f4, 0x1387f8}, {0x138280, 0x13883e}};
// The tips by the same runs, and how many there are: a byte per run and
// lesson (0x18291).
constexpr TablePair kTipTables[] = {
    {0x13830c, 0x138884}, {0x138398, 0x1388ca}, {0x138424, 0x138910}};
constexpr uint32_t kTipCounts = 0x1380fc;
constexpr int kMostTips = 5;
// How many "now it's your turn"s the game picks from: a byte per lesson
// (0x1810c), 0 for the first always. Not always as many as there are.
constexpr uint32_t kTurnCounts = 0x138b78;
constexpr int kMostTurns = 3;
// Per lesson, its first debrief line (0x4EF7E).
constexpr uint32_t kDebriefs = 0x139734;
constexpr uint16_t kDebriefTable = 0x258;
// The lessons whose demonstration is a run started in the code instead.
constexpr int kLandingDemo = 3, kFundamentalsDemo = 34;

struct Start {
  TextLine line;
  uint16_t clip = 0;
  int maxRun = 0x10000; // lines
  bool byEar = false;
};

TextLine fromRef(uint32_t ref) {
  return {static_cast<uint16_t>(ref >> 16), static_cast<uint16_t>(ref)};
}

bool isText(uint32_t ref) {
  const uint32_t table = ref >> 16;
  return table >= 0x200 && table < 0x300; // STRINGS.RES: 0x226..0x25e
}

} // namespace

void InstructorScript::add(uint16_t clip, TextLine line, bool byEar) {
  if (lines_.count(clip) || clips_.count(line)) return; // first one wins
  lines_[clip] = line;
  clips_[line] = clip;
  if (byEar) byEar_[clip] = true;
}

InstructorScript InstructorScript::fromExe(ByteView exe) {
  const Build *const build =
      std::find_if(std::begin(kBuilds), std::end(kBuilds),
                   [&](const Build &b) { return b.exeSize == exe.size(); });
  if (build == std::end(kBuilds) || exe[0] != 'M' || exe[1] != 'Z')
    throw FormatError("FLIGHT.EXE: not a build the lesson tables are for");
  const auto dataU32 = [&](uint32_t address) {
    return readU32(exe, address + build->tables);
  };
  const auto dataU16 = [&](uint32_t address) {
    return readU16(exe, address + build->tables);
  };
  const auto dataU8 = [&](uint32_t address) {
    return subspan(exe, address + build->tables, 1)[0];
  };
  std::vector<Start> starts;
  auto clipOk = [](uint32_t c) { return c >= kFirstClip && c <= kLastClip; };
  auto start = [&](uint32_t ref, uint32_t clip, int maxRun = 0x10000,
                   bool byEar = false) {
    if (!ref && !clip) return;
    if (!isText(ref) || !clipOk(clip))
      throw FormatError("FLIGHT.EXE: unexpected lesson table entry");
    starts.push_back(
        {fromRef(ref), static_cast<uint16_t>(clip), maxRun, byEar});
  };

  for (const TablePair &p : kLessonRuns)
    for (int l = 0; l < kLessons; ++l) {
      const uint32_t ref = dataU32(p.refs + 4 * l);
      const uint16_t clip = dataU16(p.clips + 2 * l);
      if (ref && clip) start(ref, clip);
    }
  const uint32_t endBase = readU32(exe, build->endBase + build->code);
  if (!clipOk(endBase) || !clipOk(endBase + 2 * kLessons - 1))
    throw FormatError("FLIGHT.EXE: unexpected lesson ending clips");
  for (int l = 0; l < kLessons; ++l) {
    const uint32_t ref = dataU32(kEndRefs + 4 * l);
    if (!ref) continue;
    start(ref, endBase + 2 * l, 1);
    start(ref + 1, endBase + 2 * l + 1, 1);
    if (const uint16_t third = dataU16(kEndThird + 2 * l))
      start(ref + 2, third, 1);
  }
  for (int g = 0; g < kGroups; ++g)
    start(dataU32(kGroupRefs + 4 * g), dataU16(kGroupClips + 2 * g));
  for (uint32_t at : build->codeRuns) {
    const size_t o = at + build->code;
    if (o + 10 > exe.size() || exe[o] != 0xb9 || exe[o + 5] != 0xba)
      throw FormatError("FLIGHT.EXE: unexpected demo code");
    start(readU32(exe, o + 6), readU32(exe, o + 1));
  }
  for (uint32_t at : build->prompts) {
    const size_t o = at + build->code;
    const size_t clip = build->clipFirst ? o : o + 5,
                 ref = build->clipFirst ? o + 5 : o;
    if (o + 15 > exe.size() || exe[clip] != 0xba || exe[ref] != 0xbb ||
        (build->clipFirst && exe[o + 10] != 0xb9))
      throw FormatError("FLIGHT.EXE: unexpected prompt code");
    start(readU32(exe, ref + 1), readU32(exe, clip + 1), 4);
  }
  // Identified by ear: the "begin" calls and the run of the score comments'
  // table (0x25d) that starts with "Happy Birthday!".
  start(0x2570000, 0x1fa5, 4, true);
  start(0x25d0013, 0x2397, 0x10000, true);

  // A run goes on until the next run starts: in its table's lines, or in the
  // clips (which the game allocated in blocks); the ending's clips are two a
  // lesson whether or not it has text.
  std::set<uint16_t> clipStarts;
  std::map<uint16_t, std::set<uint16_t>> lineStarts; // by table
  for (const Start &s : starts) {
    clipStarts.insert(s.clip);
    lineStarts[s.line.table].insert(s.line.line);
  }
  for (int i = 0; i < 2 * kLessons; ++i)
    clipStarts.insert(static_cast<uint16_t>(endBase + i));
  clipStarts.insert(kLastClip + 1);
  // Exe tables first, so they win over what was heard.
  std::stable_sort(
      starts.begin(), starts.end(),
      [](const Start &a, const Start &b) { return a.byEar < b.byEar; });
  InstructorScript script;
  for (int r = 0; r < kSayRuns; ++r)
    for (int l = 0; l < kLessons; ++l) {
      const uint32_t ref = dataU32(kSayTables[r].refs + 4 * l);
      const uint16_t clip = dataU16(kSayTables[r].clips + 2 * l);
      if (ref && clip) script.sayRuns_[r][l] = {fromRef(ref), clip};
      const uint32_t tipRef = dataU32(kTipTables[r].refs + 4 * l);
      const uint16_t tipClip = dataU16(kTipTables[r].clips + 2 * l);
      const uint8_t tips = dataU8(kTipCounts + 3 * l + r);
      if (!tipRef || !tipClip) continue;
      if (tips > kMostTips)
        throw FormatError("FLIGHT.EXE: unexpected number of tips");
      script.tipRuns_[r][l] = {fromRef(tipRef), tipClip};
      script.tipCounts_[r][l] = tips;
    }
  for (int l = 0; l < kLessons; ++l) {
    for (const auto &[table, runs] :
         {std::pair{kWelcomeLines, &script.welcomes_},
          std::pair{kDemoLines, &script.demoLines_},
          std::pair{kTurnLines, &script.turnLines_}}) {
      const uint32_t ref = dataU32(table.refs + 4 * l);
      const uint16_t clip = dataU16(table.clips + 2 * l);
      if (ref && clip) (*runs)[l] = {fromRef(ref), clip};
    }
    const uint8_t turns = dataU8(kTurnCounts + l);
    if (turns > kMostTurns)
      throw FormatError("FLIGHT.EXE: unexpected number of lines");
    script.turnCounts_[l] = turns;
  }
  for (int l = 0; l < kLessons; ++l) {
    const uint32_t ref = readU32(exe, kDebriefs + build->debriefs + 4 * l);
    if (ref >> 16 == kDebriefTable)
      script.debriefs_[l] = static_cast<uint16_t>(ref);
  }
  for (auto [lesson, at] : {std::pair{kFundamentalsDemo, build->codeRuns[0]},
                            std::pair{kLandingDemo, build->codeRuns[1]}}) {
    const size_t o = at + build->code;
    script.sayRuns_[kSayRuns - 1][lesson] = {
        fromRef(readU32(exe, o + 6)),
        static_cast<uint16_t>(readU32(exe, o + 1))};
  }
  for (const Start &s : starts) {
    const auto nextClip = clipStarts.upper_bound(s.clip);
    const auto &ls = lineStarts[s.line.table];
    const auto nextLine = ls.upper_bound(s.line.line);
    int run = std::min<int>(s.maxRun, *nextClip - s.clip);
    if (nextLine != ls.end()) run = std::min<int>(run, *nextLine - s.line.line);
    for (int n = 0; n < run; ++n)
      script.add(static_cast<uint16_t>(s.clip + n),
                 {s.line.table, static_cast<uint16_t>(s.line.line + n)},
                 s.byEar);
  }
  return script;
}

InstructorClip InstructorScript::clip(uint16_t id) const {
  InstructorClip c;
  if (auto it = lines_.find(id); it != lines_.end()) c.text = it->second;
  c.byEar = byEar_.count(id) > 0;
  switch (id) {
  case 0x1db0:
    c.note = "played for lines that have no recording";
    break;
  case 0x1e2f:
    c.note = "an easter egg from System Shock";
    break;
  case 0x2351:
    c.note = "by ear the words of 0x2353";
    break;
  case InstructorScript::kFailedClip:
    c.note = "by ear \"Maneuver aborted.\": a maneuver failed";
    break;
  case InstructorScript::kCrashClip:
    c.note = "a scream: the airplane crashed";
    break;
  case InstructorScript::kWarningClip:
    c.note = "by ear \"Jeez, you kill us flying like that.\": a warning the "
             "game never plays";
    break;
  default:
    // The ending clips of lessons without text (level game, the landing
    // demo, 32, 34): 0x2315 says "this one's looking good, let's do some
    // turns now".
    if (id >= 0x2310 && id < 0x2310 + 2 * kLessons && !c.text)
      c.note = "a lesson ending without text";
    break;
  }
  return c;
}

std::optional<TextLine> InstructorScript::debrief(int lesson, int item) const {
  if (item == 100 || item == 101)
    return TextLine{kDebriefTable, static_cast<uint16_t>(item - 100)};
  if (lesson < 0 || lesson >= kLessons || item < 0 || !debriefs_[lesson])
    return std::nullopt;
  return TextLine{kDebriefTable,
                  static_cast<uint16_t>(debriefs_[lesson] + item)};
}

std::optional<InstructorScript::Spoken>
InstructorScript::say(int lesson, int line, int run) const {
  if (run < 0 || run >= kSayRuns || lesson < 0 || lesson >= kLessons ||
      line < 0)
    return std::nullopt;
  const Run &r = sayRuns_[run][lesson];
  if (!r.clip) return std::nullopt;
  return Spoken{{r.first.table, static_cast<uint16_t>(r.first.line + line)},
                static_cast<uint16_t>(r.clip + line)};
}

int InstructorScript::tips(int lesson, int run) const {
  if (run < 0 || run >= kSayRuns || lesson < 0 || lesson >= kLessons) return 0;
  return tipCounts_[run][lesson];
}

std::optional<InstructorScript::Spoken> InstructorScript::tip(int lesson, int n,
                                                              int run) const {
  if (n < 0 || n >= tips(lesson, run)) return std::nullopt;
  const Run &r = tipRuns_[run][lesson];
  return Spoken{{r.first.table, static_cast<uint16_t>(r.first.line + n)},
                static_cast<uint16_t>(r.clip + n)};
}

std::optional<InstructorScript::Spoken>
InstructorScript::spoken(const std::array<Run, 35> &runs, int lesson, int n) {
  if (lesson < 0 || lesson >= kLessons || !runs[lesson].clip)
    return std::nullopt;
  const Run &r = runs[lesson];
  return Spoken{{r.first.table, static_cast<uint16_t>(r.first.line + n)},
                static_cast<uint16_t>(r.clip + n)};
}

std::optional<InstructorScript::Spoken> InstructorScript::welcome(int lesson,
                                                                  int n) const {
  if (n < 0 || n >= kWelcomes) return std::nullopt;
  return spoken(welcomes_, lesson, n);
}

std::optional<InstructorScript::Spoken>
InstructorScript::demoLine(int lesson) const {
  return spoken(demoLines_, lesson, 0);
}

int InstructorScript::turnLines(int lesson) const {
  if (lesson < 0 || lesson >= kLessons || !turnLines_[lesson].clip) return 0;
  return std::max<int>(turnCounts_[lesson], 1);
}

std::optional<InstructorScript::Spoken>
InstructorScript::turnLine(int lesson, int n) const {
  if (n < 0 || n >= turnLines(lesson)) return std::nullopt;
  return spoken(turnLines_, lesson, n);
}

std::optional<uint16_t> InstructorScript::clipOf(TextLine line) const {
  if (auto it = clips_.find(line); it != clips_.end()) return it->second;
  return std::nullopt;
}

} // namespace fu
