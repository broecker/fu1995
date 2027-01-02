#include "FlightLesson.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <utility>

#include "fu/FuFlightTrail.h"
#include "fu/FuScreens.h"
#include "fu/FuSound.h"
#include "fuinstructor/eastereggs.h"

namespace fu {
namespace {

using fuinstructor::LessonEvent;
using fuinstructor::LessonProgress;

// The game's coaching with numbers, "rise %d feet" (docs/FORMATS.md).
constexpr uint16_t kCoaching = 0x25c;

// The instructor's unbidden remarks, without the game's text: the first
// clips of the three groups (docs/FORMATS.md).
const char *remarkText(int clip) {
  switch (clip) {
  case 0x239a:
    return "Level the airplane out.";
  case 0x239e:
    return "Climb higher first.";
  case 0x23a2:
    return "Dive to gain speed.";
  }
  return "";
}

// Why a maneuver failed (the reasons the ported checks give).
const char *abortText(int reason) {
  switch (reason) {
  case 0:
    return "the nose was too far off";
  case 3:
    return "banked too far off";
  case 7:
    return "it went off the maneuver, or part of it was skipped";
  }
  return "the maneuver failed";
}

// The game's own format with its one value; it has no others.
std::string filled(std::string format, const std::string &value) {
  for (const char *mark : {"%d", "%s"})
    if (const auto at = format.find(mark); at != std::string::npos)
      return format.replace(at, 2, value);
  return format;
}

LessonSegment segment(int type, int param = 0, double value = 0, int score = -1,
                      double weight = 0) {
  LessonSegment g;
  g.type = static_cast<uint8_t>(type);
  g.param = param;
  g.value = static_cast<int32_t>(std::lround(value * 65536));
  g.score = score;
  g.weight = static_cast<int32_t>(std::lround(weight * 65536));
  return g;
}

// What the pilot has to do in a step, from what its check tests
// (docs/FORMATS.md, "What the checks measure").
std::string taskText(const LessonSegment &g, int altitude) {
  const std::string param = std::to_string(g.param);
  const bool option = (g.option & 0xff) != 0;
  char seconds[16];
  std::snprintf(seconds, sizeof seconds, "%.3g s", g.seconds());
  // Checkpoints 0..7: every 45 degrees.
  const std::string round =
      ", " + std::to_string(45 * (g.param + 1)) + "° next";
  switch (g.type) {
  case 4:
    return "climb to " + std::to_string(altitude) +
           " m above the highest ground";
  case 5:
    return "meet all three targets and hold them";
  case 7:
    return std::string("fly level, hold it for ") + seconds;
  case 8:
    return std::string("fly level ") + (g.param < 0 ? "under " : "over ") +
           std::to_string(std::abs(g.param)) + " mph, hold it for " + seconds;
  case 9:
    return option ? "push into the loop" : "pull up";
  case 10:
    return "keep the loop round and straight" + round;
  case 11:
  case 25:
  case 37:
    return "start the roll";
  case 12:
    return "roll on, the same way";
  case 13:
  case 26:
  case 38:
    return "keep rolling at a steady rate" + round;
  case 14:
    return std::string("hold the knife edge for ") + seconds;
  case 15:
    return std::string("hold it inverted for ") + seconds;
  case 16:
    return std::string("hold it straight up for ") + seconds;
  case 17:
    return std::string("hold it straight down for ") + seconds;
  case 20:
    return "slide back, then let the nose drop";
  case 21:
    return "pivot over the wing to straight down";
  case 22:
    return "straight up, until it has nearly stopped";
  case 23:
    return "straight down, until " + param + " mph";
  case 24:
    return "hold a " + param + "° line" +
           (option ? ", inverted, for " : " for ") + seconds;
  case 27:
    return "roll into the turn, " + std::to_string(std::abs(g.param)) +
           "° of bank";
  case 28:
    return "start the turn";
  case 29:
    return "keep turning" + round;
  case 30:
    return option ? "push and kick the rudder: snap roll"
                  : "pull and kick the rudder: snap roll";
  case 31:
    return "keep the wing stalled" + round;
  case 32:
    return "throttle back and slow down to the stall";
  case 34:
    return "kick the rudder: into the spin";
  case 35:
    return "keep it spinning" + round;
  case 36:
    return "stop the spin, nose down";
  case 39:
    return "start the turn, rolling";
  case 40:
    return "keep turning and rolling" + round;
  case 41:
    return "dive until " + param + " mph" + (option ? ", inverted" : "");
  }
  return "";
}

bool flyable(const LessonScript &script) {
  constexpr uint8_t kUnderConstruction = 51;
  return std::none_of(script.segments.begin(), script.segments.end(),
                      [](const LessonSegment &g) {
                        return g.type == uint8_t(SegmentType::StartDemo) ||
                               g.type == kUnderConstruction;
                      });
}

// The placeholder lessons' demos: made up, 60 m/s to the north, level or with
// a loop of 120 m radius after two seconds.
std::shared_ptr<const Recording> placeholderDemo(bool loop) {
  constexpr float kStep = 0.1f, kSpeed = 60.f, kRadius = 120.f;
  constexpr float kEntry = 2.f, kLevel = 6.f; // seconds
  const float turn = 2 * 3.14159265f, round = turn * kRadius / kSpeed;
  Recording r;
  r.name = "placeholder demo";
  r.aircraft = Aircraft::Decathlon;
  const float length = kEntry + kLevel + (loop ? round : 0.f);
  for (int i = 0; float(i) * kStep <= length; ++i) {
    RecordingSample s;
    s.time = float(i) * kStep;
    const float in = loop ? std::clamp(s.time - kEntry, 0.f, round) : 0.f;
    const float a = in / round * turn; // nose up by this
    const glm::vec3 forward(0, std::cos(a), std::sin(a));
    s.axes = {glm::vec3(1, 0, 0), forward,
              glm::vec3(0, -std::sin(a), std::cos(a))};
    s.velocity = forward * kSpeed;
    s.position = {0, (s.time - in) * kSpeed + kRadius * std::sin(a),
                  kRadius * (1 - std::cos(a))};
    s.rpm = 2400;
    r.samples.push_back(s);
  }
  r.computeLoads();
  return std::make_shared<const Recording>(std::move(r));
}

// The placeholder lessons' whiteboard, plainly not the game's: an empty board
// on which the path is drawn in eight steps, a loop or a level line, and the
// FLY and FBO signs where the game has them.
Movie placeholderBriefing(bool loop) {
  constexpr int kWidth = 320, kHeight = 240, kSteps = 8, kFrame = 12,
                kEdge = 210;      // the board's lower one
  constexpr float kPace = 1.714f; // seconds a step, as the game's
  constexpr uint8_t kWood = 0, kBoard = 1, kPen = 2, kGround = 3;
  Movie m;
  m.width = kWidth;
  m.height = kHeight;
  m.seconds = kPace * (kSteps + 1);
  m.palette[kWood] = {130, 90, 50};
  m.palette[kBoard] = {240, 242, 240};
  m.palette[kPen] = {40, 70, 170};
  m.palette[kGround] = {60, 130, 60};
  IndexedImage img{kWidth, kHeight,
                   std::vector<uint8_t>(size_t(kWidth) * kHeight, kWood)};
  const auto dot = [&](float x, float y, int size, uint8_t color) {
    for (int dy = -size; dy <= size; ++dy)
      for (int dx = -size; dx <= size; ++dx)
        img.pixels[size_t(int(y) + dy) * kWidth + int(x) + dx] = color;
  };
  for (int y = kFrame; y < kEdge; ++y)
    for (int x = kFrame; x < kWidth - kFrame; ++x)
      img.pixels[size_t(y) * kWidth + x] = y == 200 ? kGround : kBoard;
  const auto sign = [&](const BoardSign &where, const char *const(&word)[5]) {
    const int left = int(where.left * kWidth + 0.5f),
              top = int(where.top * kHeight + 0.5f);
    for (int y = top; y < int(where.bottom * kHeight); ++y)
      for (int x = left; x < int(where.right * kWidth); ++x)
        img.pixels[size_t(y) * kWidth + x] = kBoard;
    for (int y = 0; y < 5; ++y)
      for (int x = 0; word[y][x]; ++x)
        if (word[y][x] == '#')
          img.pixels[size_t(top + 3 + y) * kWidth + left + 9 + x] = kPen;
  };
  sign(kFlySign, {"### #   # #", "#   #   # #", "##  #    # ", "#   #    # ",
                  "#   ###  # "});
  sign(kFboSign, {"### ##   # ", "#   # # # #", "##  ##  # #", "#   # # # #",
                  "#   ##   # "});
  m.frames.push_back({0, img});
  constexpr int kDots = 60; // a step
  for (int step = 0; step < kSteps; ++step) {
    for (int i = 0; i <= kDots; ++i) {
      const float at = (float(step) + float(i) / kDots) / kSteps;
      const float a = at * 2 * 3.14159265f;
      const float x = loop ? 160 + 70 * std::sin(a) : 40 + 240 * at,
                  y = loop ? 110 + 70 * std::cos(a) : 110;
      dot(x, y, i == kDots ? 4 : 1, kPen);
    }
    m.frames.push_back({kPace * float(step + 1), img});
  }
  return m;
}

} // namespace

FlightLesson::FlightLesson() {
  fuinstructor::registerBuiltinAnalyzers(analyzers);
}

void FlightLesson::load(const GameFiles &files) {
  const char *folder = kInstructorLanguages[0].folder;
  try {
    if (const auto path = files.find(folder, StringLibrary::kFile))
      strings_ = std::make_unique<StringLibrary>(
          ResFile::fromBytes(files.read(*path), *path));
  } catch (const std::exception &e) {
    std::fprintf(stderr, "no text for the lessons: %s\n", e.what());
  }
  const auto exe = files.find(InstructorScript::kFile);
  try {
    if (exe)
      script_ = std::make_unique<InstructorScript>(
          InstructorScript::fromExe(files.read(*exe)));
  } catch (const std::exception &e) {
    // Another build of the game: the lessons work, without the lines.
    std::fprintf(stderr, "no instructor's lines: %s: %s\n", e.what(),
                 files.where(*exe).c_str());
  }
  try {
    if (const auto path = files.find(folder, BriefingLibrary::kFile))
      briefings_ = std::make_unique<BriefingLibrary>(
          ResFile::fromBytes(files.read(*path), *path));
  } catch (const std::exception &e) {
    std::fprintf(stderr, "no briefings: %s\n", e.what());
  }
  try {
    const LessonLibrary library(files.openRes(LessonLibrary::kFile));
    for (const LessonScript &s : library.lessons()) {
      Choice c;
      c.number = static_cast<int>(lessons.size());
      c.name = text(TextLine{kLessonNames, static_cast<uint16_t>(c.number)});
      if (c.name.empty()) c.name = "lesson " + std::to_string(c.number);
      c.flyable = flyable(s);
      c.script = std::make_shared<const LessonScript>(s);
      c.demo = loadDemo(files, c.number);
      c.hasBriefing = briefings_ && briefings_->has(c.number);
      lessons.push_back(std::move(c));
    }
  } catch (const std::exception &e) {
    std::fprintf(stderr, "no lessons: %s\n", e.what());
  }
}

std::shared_ptr<const Recording> FlightLesson::loadDemo(const GameFiles &files,
                                                        int number) const {
  // The game shows a demo if the instructor has words for it; the lessons
  // without have a placeholder on the airfield's tiles for a recording.
  if (script_ &&
      !script_->say(number, 0, InstructorScript::kSayRuns - 1).has_value())
    return nullptr;
  char name[16];
  std::snprintf(name, sizeof name, "DEMO.%02d", number);
  try {
    const auto path = files.find("RECORD", name);
    if (!path) return nullptr;
    auto r =
        std::make_shared<Recording>(Recording::parse(files.read(*path), name));
    if (r->samples.empty() || r->onAirfieldTiles()) return nullptr;
    return r;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "no demo of lesson %d: %s\n", number, e.what());
    return nullptr;
  }
}

void FlightLesson::loadPlaceholders() {
  placeholders_ = true;
  LessonScript level;
  level.minAltitude = 300;
  level.segments = {segment(4), segment(2), segment(7, 0, 5, 0, 1),
                    segment(42)};
  LessonScript game;
  game.minAltitude = 100;
  game.segments = {segment(4), segment(5), segment(6)};
  LessonScript loop;
  loop.minAltitude = 500;
  loop.segments = {segment(4), segment(7, 0, 1), segment(2),
                   segment(9, 0, 180, 0, 1)};
  for (int k = 0; k < 8; ++k)
    loop.segments.push_back(segment(10, k, 180, 1 + k / 2, 1));
  loop.segments.push_back(segment(7, 0, 1, 5, 1));
  loop.segments.push_back(segment(42));
  lessons = {
      {0, "Straight and level (placeholder)",
       std::make_shared<const LessonScript>(std::move(level)), true,
       placeholderDemo(false)},
      {2, "Level game (placeholder)",
       std::make_shared<const LessonScript>(std::move(game)), true, nullptr},
      {6, "Loop (placeholder)",
       std::make_shared<const LessonScript>(std::move(loop)), true,
       placeholderDemo(true)},
  };
  for (Choice &c : lessons) c.hasBriefing = true;
}

std::optional<Image> readLessonNotes(const std::string &data, int lesson) {
  if (data.empty()) return std::nullopt;
  try {
    const GameFiles files(data);
    return lessonNotes(files.openRes(kScreensFile), lesson,
                       files.find(sceneryFileName("6")).has_value());
  } catch (const std::exception &e) {
    std::fprintf(stderr, "no notes on lesson %d: %s\n", lesson, e.what());
    return std::nullopt;
  }
}

bool FlightLesson::briefingDue() const {
  if (selected < 0 || selected >= static_cast<int>(lessons.size()))
    return false;
  const Choice &c = lessons[selected];
  return briefingFirst && c.hasBriefing && !c.briefingSeen &&
         (c.flyable || c.demo);
}

BriefingPlayer FlightLesson::briefing() {
  if (selected < 0 || selected >= static_cast<int>(lessons.size()))
    throw std::runtime_error("no such lesson");
  Choice &c = lessons[selected];
  if (!c.hasBriefing)
    throw std::runtime_error("\"" + c.name + "\" has no briefing");
  c.briefingSeen = true; // a damaged one isn't tried again and again
  if (!briefings_) return BriefingPlayer(placeholderBriefing(c.number == 6));
  return BriefingPlayer(briefings_->briefing(c.number),
                        briefings_->pageStarts(c.number));
}

bool FlightLesson::demoDue() const {
  if (selected < 0 || selected >= static_cast<int>(lessons.size()))
    return false;
  const Choice &c = lessons[selected];
  return c.demo && (!c.flyable || (demoFirst && !c.demoSeen));
}

bool FlightLesson::demoSaid() const {
  constexpr double kShown = 3; // seconds
  return demonstrating() && !following() &&
         (log_.empty() || now_ - log_.back().time >= kShown);
}

bool FlightLesson::hasWelcome() const {
  if (selected < 0 || selected >= static_cast<int>(lessons.size()))
    return false;
  const Choice &c = lessons[selected];
  if (!c.flyable) return false;
  return placeholders_ ? c.demo != nullptr
                       : script_ && script_->welcome(c.number, 0).has_value();
}

void FlightLesson::start(Aircraft aircraft, float highestGround,
                         float altimeterOffset, Flyer flyer, Opening opening) {
  if (selected < 0 || selected >= static_cast<int>(lessons.size()))
    throw std::runtime_error("no such lesson");
  Choice &c = lessons[selected];
  const bool demo = flyer == Flyer::Instructor;
  if (demo && !c.demo)
    throw std::runtime_error("\"" + c.name + "\" has no demonstration");
  if (!demo && !c.flyable)
    throw std::runtime_error("\"" + c.name + "\" has nothing to fly");
  fuinstructor::LessonSetup setup;
  setup.lesson = c.number;
  setup.script = c.script;
  setup.aircraft = aircraft;
  setup.highestGround = highestGround;
  setup.altimeterOffset = altimeterOffset;
  setup.seed = pick_ = seed++;
  setup.flyer = flyer;
  follower_.start(analyzers.create(analyzer), setup);
  // The same lesson goes on: what is on the notepad stays.
  if (flying_ != selected) notepad_.clear();
  flying_ = selected;
  // The game greets before a lesson's introduction, and those without any
  // words have none.
  if (!greeted && (!script_ || script_->say(c.number, 0, 0) || demo))
    greeted = greet_ = true;
  if (demo) c.demoSeen = true;
  clear();
  if (!demo && hasWelcome()) opening_ = opening;
  demoNext_ = opening_ == Opening::Welcome && demoDue();
}

void FlightLesson::restart(float highestGround) {
  if (!active()) return;
  follower_.restart(highestGround);
  clear();
}

void FlightLesson::stop() {
  follower_.stop();
  clear();
}

void FlightLesson::clear() {
  crashed_ = false;
  break_.clear();
  hush_ = warned_ = false;
  opening_ = Opening::None;
  opened_ = demoNext_ = demoNow_ = false;
  fresh_ = true;
  noted_ = 0;
  notedTargets_ = {};
  clips_.clear();
  unwritten_.clear();
  log_.clear();
  steps_.clear();
}

std::vector<uint16_t> FlightLesson::takeClips() {
  return std::exchange(clips_, {});
}

void FlightLesson::feed(const std::vector<fuengine::FlownStep> &flown,
                        bool voiceBusy) {
  if (!flown.empty()) now_ = flown.back().state.time;
  if (crashed_ || !active()) return;
  if (greet_ && !flown.empty()) {
    greet_ = false;
    if (const auto g = fuinstructor::greetingToday()) {
      const std::string line = text(g->spoken.text);
      say(flown.front().state.time, line.empty() ? g->text : line,
          g->spoken.clip);
    }
  }
  if (opening() && !opened_ && !flown.empty()) open(flown.front().state.time);
  follower_.setVoiceBusy(voiceBusy);
  // The try's, and that of one that would start here: looked up once at most.
  float ground = follower_.setup().highestGround;
  std::optional<float> here;
  const auto groundHere = [&](const glm::dvec3 &at) {
    if (!here) here = groundAt ? groundAt(at) : ground;
    return *here;
  };
  // The landing demo goes down to the runway; no demo is flown too low.
  const bool retrying = retry && !demonstrating();
  for (const fuengine::FlownStep &s : flown) {
    if (s.state.crashed) {
      crashed_ = true;
      opening_ = Opening::None;
      std::string what = fuengine::crashText(s.state.cause);
      what[0] =
          static_cast<char>(std::toupper(static_cast<unsigned char>(what[0])));
      add(Line::Kind::Bad, s.state.time, what + ".");
      notepad_.clear(); // 0x2F56E
      break_.clear();
      breakOff(InstructorScript::kCrashClip);
      break;
    }
    if (!follower_.following() && !break_.on()) continue; // over
    const double now = s.state.time, z = s.state.position.z;
    if (!break_.on()) {
      if (retrying && Break::tooLow(z, ground) &&
          Break::tooLow(z, groundHere(s.state.position))) {
        break_.sink();
      } else {
        lessons[flying_].tried = true;
        follower_.add(s.state, s.controls);
        noteTargets();
        if (follower_.following()) continue;
        noteEvents();
        if (!retrying ||
            follower_.progress().status != LessonProgress::Status::Aborted)
          break; // the end
        break_.fail(now);
        breakOff(InstructorScript::kFailedClip);
      }
    } else {
      const auto before = break_.phase();
      switch (break_.update(now, z, groundHere(s.state.position),
                            voiceBusy || !clips_.empty())) {
      case Break::Next::Tip:
        if (demoNext_)
          sayDemoLine();
        else
          tip();
        break;
      case Break::Next::Again:
        opening_ = Opening::None;
        if (demoNext_) {
          demoNext_ = false;
          demoNow_ = true;
          return; // the rest is the instructor's
        }
        ground = groundHere(s.state.position);
        again(ground);
        break;
      case Break::Next::Wait:
        break;
      }
      if (break_.phase() == before) continue;
    }
    if (break_.phase() == Break::Phase::Low)
      add(Line::Kind::Bad, now,
          "Too low: climb to " + std::to_string(Break::kHighEnough) +
              " m above the highest ground.");
  }
  noteEvents();
}

void FlightLesson::watchGround(double aboveGround, float climb) {
  constexpr double kClear = 100; // ours: high enough to warn again
  if (!active() || crashed_ || demonstrating()) return;
  if (aboveGround > kClear) warned_ = false;
  if (warned_ || !fuinstructor::aboutToCrash(aboveGround, climb)) return;
  warned_ = true;
  add(Line::Kind::Say, now_, "Jeez, you kill us flying like that.");
  breakOff(InstructorScript::kWarningClip); // it can't wait
}

void FlightLesson::noteEvents() {
  const auto &events = follower_.events();
  for (; noted_ < events.size(); ++noted_) note(events[noted_]);
}

// As the game notes them once, when it picks them.
void FlightLesson::noteTargets() {
  const std::vector<std::string> now = targets();
  if (now.empty() || notedTargets_ == now) return;
  notedTargets_ = now;
  std::string line;
  notepad_.clear();
  unwritten_.clear();
  for (const std::string &s : now) {
    line += (line.empty() ? "" : " ") + s;
    notepad_ += (notepad_.empty() ? "" : "\n") + s;
  }
  add(Line::Kind::Note, now_, line);
  log_.back().written = true;
}

// The first words, and the script waits. The game goes by the score in the
// logbook, or the demo, for whether the lesson is new; here only what was
// flown since the program started counts.
void FlightLesson::open(double time) {
  opened_ = true;
  if (opening_ == Opening::Welcome)
    break_.welcome();
  else
    break_.tell();
  if (placeholders_) {
    say(time, opening_ == Opening::YourTurn ? "Now it's your turn."
              : lesson().tried ? "Welcome back to this placeholder of a lesson."
                               : "Welcome to this placeholder of a lesson.");
    return;
  }
  const Choice &c = lesson();
  const auto one = [this](int count) {
    return static_cast<int>(pick_ % static_cast<unsigned>(std::max(count, 1)));
  };
  const auto line =
      opening_ == Opening::YourTurn
          ? script_->turnLine(c.number, one(script_->turnLines(c.number)))
          : script_->welcome(c.number,
                             c.tried ? 1 + one(InstructorScript::kWelcomes - 1)
                                     : 0);
  if (line) say(time, text(line->text), line->clip);
}

void FlightLesson::sayDemoLine() {
  if (placeholders_) {
    say(now_, "I'll show you first.");
    return;
  }
  if (const auto line = script_->demoLine(lesson().number))
    say(now_, text(line->text), line->clip);
}

// How to do it, from the lesson's tips for the student's run of lines. The
// game takes one at random, or none; in turn does as well.
void FlightLesson::tip() {
  if (!script_) return;
  const int run = follower_.setup().run;
  const int count = script_->tips(lesson().number, run);
  const auto n = static_cast<int>((pick_ + tipsTaken_++) %
                                  static_cast<unsigned>(std::max(count, 4)));
  const auto t = script_->tip(lesson().number, n, run);
  if (!t) return;
  say(now_, text(t->text), t->clip);
}

void FlightLesson::again(float highestGround) {
  noteEvents(); // of the try before
  follower_.restart(highestGround);
  noted_ = 0;
  steps_.clear();
  fresh_ = true;
}

void FlightLesson::add(Line::Kind kind, double time, std::string text) {
  if (!text.empty()) log_.push_back({kind, time, std::move(text)});
}

void FlightLesson::say(double time, const std::string &text, uint16_t clip) {
  if (clip && script_) clips_.push_back(clip);
  if (text.empty()) return;
  add(Line::Kind::Say, time, text);
  log_.back().written = true;
  unwritten_.emplace_back(clip, text);
}

void FlightLesson::breakOff(uint16_t clip) {
  hush_ = true;
  clips_.clear();
  unwritten_.clear();
  if (script_) clips_.push_back(clip);
}

void FlightLesson::write(uint16_t speaking) {
  if (unwritten_.empty()) return;
  auto it = unwritten_.end() - 1;
  if (speaking) {
    it = std::find_if(unwritten_.begin(), unwritten_.end(),
                      [&](const auto &u) { return u.first == speaking; });
    if (it == unwritten_.end()) return; // still on one before
  }
  notepad_ = it->second;
  unwritten_.erase(unwritten_.begin(), it + 1);
}

void FlightLesson::note(const LessonEvent &e) {
  using Kind = LessonEvent::Kind;
  switch (e.kind) {
  case Kind::Step:
    steps_.push_back({e.step, e.time, 0});
    break;
  case Kind::Say: {
    std::string line = e.text;
    uint16_t clip = 0;
    if (line.empty() && script_)
      if (const auto s = script_->say(lesson().number, e.line, e.run)) {
        line = text(s->text);
        clip = s->clip;
      }
    say(e.time, line, clip);
    break;
  }
  case Kind::Remark: {
    std::string line = e.text;
    uint16_t clip = 0;
    if (line.empty() && script_) {
      // The game takes one of three at random; in turn does as well.
      clip = static_cast<uint16_t>(e.item + remarks_++ % 3);
      line = text(script_->clip(clip).text);
    }
    if (line.empty()) line = remarkText(e.item);
    say(e.time, line, clip);
    break;
  }
  case Kind::Penalty:
    for (auto s = steps_.rbegin(); s != steps_.rend(); ++s)
      if (s->step == e.step) {
        s->penalty = e.value;
        break;
      }
    break;
  case Kind::Abort:
    add(Line::Kind::Bad, e.time,
        "Maneuver failed: " +
            (e.text.empty() ? std::string(abortText(e.item)) : e.text) + ".");
    break;
  case Kind::Debrief: {
    if (demonstrating()) break; // the script's end; nothing is graded
    const auto g = follower_.grade();
    if (!g) {
      add(Line::Kind::Good, e.time, "The maneuver is over.");
      break;
    }
    scores_.push_back(g->score);
    char score[48];
    std::snprintf(score, sizeof score, "Score %.1f of 10.", g->score / 10.);
    if (lesson().script->segments[e.step].type == 6) // the level game's end
      add(Line::Kind::Good, e.time, text(TextLine{kCoaching, 15}));
    add(g->score >= 60 ? Line::Kind::Good : Line::Kind::Note, e.time, score);
    // Its clip, if FLIGHT.EXE's tables tell (docs/FORMATS.md: not decoded).
    uint16_t clip = 0;
    if (script_)
      if (const auto l = script_->debrief(lesson().number, g->debrief))
        clip = script_->clipOf(*l).value_or(0);
    say(e.time, debrief(), clip);
    break;
  }
  case Kind::Panel:
    break;
  }
}

std::string FlightLesson::text(std::optional<TextLine> line) const {
  if (!line || !strings_) return "";
  try {
    return strings_->get(line->table, line->line);
  } catch (const std::exception &) {
    return "";
  }
}

std::string FlightLesson::coaching(uint16_t line, const std::string &value,
                                   const char *ours) const {
  const std::string format = text(TextLine{kCoaching, line});
  return filled(format.empty() ? ours : format, value);
}

std::vector<std::string> FlightLesson::targets() const {
  const auto &t = follower_.progress().targets;
  if (!following() || !t) return {};
  std::vector<std::string> lines = {
      coaching(10, "", "Targets:"),
      coaching(11, std::to_string(t->airspeed), "%d mph"),
      coaching(12, std::to_string(t->altitude), "%d feet")};
  if (noteHeading) {
    const std::string degrees = std::to_string(t->heading);
    lines.push_back("heading " + std::string(3 - degrees.size(), '0') +
                    degrees);
  }
  return lines;
}

// The lines and their choice as in the game (0x5F930): the altitude, the
// heading and the airspeed, from the top.
std::vector<FlightLesson::Correction> FlightLesson::corrections() const {
  const auto &t = follower_.progress().targets;
  if (!following() || !t) return {};
  const auto line = [&](int error, bool held, uint16_t under, uint16_t over,
                        const char *ourUnder, const char *ourOver) {
    std::string s =
        coaching(error < 0 ? under : over, std::to_string(std::abs(error)),
                 error < 0 ? ourUnder : ourOver);
    return Correction{held ? coaching(14, s, "%s: good") : s, held};
  };
  return {
      t->tooHigh == 0 ? Correction{coaching(2, "", "altitude met"), true}
                      : line(t->tooHigh, t->altitudeHeld, 6, 7, "climb %d feet",
                             "descend %d feet"),
      t->turnRight == 0 ? Correction{coaching(1, "", "heading met"), true}
                        : line(t->turnRight, t->headingHeld, 5, 4,
                               "turn left %d degrees", "turn right %d degrees"),
      // The one line the game has in its code, not in its text.
      t->tooFast == 0 ? Correction{"PERFECT airspeed", true}
                      : line(t->tooFast, t->airspeedHeld, 8, 9,
                             "speed up %d mph", "slow down %d mph"),
  };
}

std::string FlightLesson::restartHint() const {
  if (!over() || crashed_ || !follower_.grade()) return "";
  return "Press T to restart lesson";
}

std::string FlightLesson::stepName(int step) const {
  const auto &segments = lesson().script->segments;
  if (step < 0 || step >= static_cast<int>(segments.size())) return "the end";
  return segmentName(segments[step].type);
}

std::string FlightLesson::task() const {
  const LessonScript &script = *lesson().script;
  const int step = follower_.progress().step;
  if (step < 0 || step >= static_cast<int>(script.segments.size())) return "";
  return taskText(script.segments[step], script.minAltitude);
}

std::string FlightLesson::phase() const {
  const LessonProgress &p = follower_.progress();
  if (p.targets && p.targets->secondsLeft)
    return coaching(0, std::to_string(*p.targets->secondsLeft),
                    "hold it: %d s");
  const std::string shown = text(fuinstructor::panelLine(
      fuinstructor::kPhase, p.panel[fuinstructor::kPhase]));
  if (!shown.empty()) return shown;
  return p.targets ? "off the targets" : stepName(p.step);
}

std::optional<fuinstructor::LessonGuidance> FlightLesson::guidance() const {
  if (!guide || !following()) return std::nullopt;
  return follower_.progress().guidance;
}

bool FlightLesson::onCourse() const {
  return !following() ||
         follower_.progress().worstError <= FlightTrail::kGoodError;
}

std::vector<std::string> FlightLesson::panel() const {
  std::vector<std::string> out;
  const LessonProgress &p = follower_.progress();
  for (int slot = 1; slot < fuinstructor::kPanelSlots; ++slot) {
    std::string s = text(fuinstructor::panelLine(slot, p.panel[slot]));
    if (!s.empty()) out.push_back(std::move(s));
  }
  return out;
}

std::string FlightLesson::debrief() const {
  const auto g = follower_.grade();
  if (!g || g->debrief < 0) return "";
  if (script_) {
    std::string line = text(script_->debrief(lesson().number, g->debrief));
    if (!line.empty()) return line;
  }
  if (g->debrief == LessonGrade::kHeading)
    return "Most was lost on the heading at the end.";
  if (g->debrief == LessonGrade::kAltitude)
    return "Most was lost on the altitude at the end.";
  return "";
}

} // namespace fu
