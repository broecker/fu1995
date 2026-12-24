#include "FlightLesson.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <utility>

#include "fuview/FuSound.h"

namespace fuview {
namespace {

using fuinstructor::LessonEvent;
using fuinstructor::LessonProgress;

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
    return "hold the heading, airspeed and altitude asked for";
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
  try {
    if (const auto path = files.find(InstructorScript::kFile))
      script_ = std::make_unique<InstructorScript>(
          InstructorScript::fromExe(files.read(*path)));
  } catch (const std::exception &e) {
    // Another build of the game: the lessons work, without the lines.
    std::fprintf(stderr, "no instructor's lines: %s\n", e.what());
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
      lessons.push_back(std::move(c));
    }
  } catch (const std::exception &e) {
    std::fprintf(stderr, "no lessons: %s\n", e.what());
  }
}

void FlightLesson::loadPlaceholders() {
  LessonScript level;
  level.minAltitude = 300;
  level.segments = {segment(4), segment(2), segment(7, 0, 5, 0, 1),
                    segment(42)};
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
       std::make_shared<const LessonScript>(std::move(level)), true},
      {6, "Loop (placeholder)",
       std::make_shared<const LessonScript>(std::move(loop)), true},
  };
}

void FlightLesson::start(int aircraft, float highestGround) {
  if (selected < 0 || selected >= static_cast<int>(lessons.size()))
    throw std::runtime_error("no such lesson");
  const Choice &c = lessons[selected];
  if (!c.flyable)
    throw std::runtime_error("\"" + c.name + "\" has nothing to fly");
  fuinstructor::LessonSetup setup;
  setup.lesson = c.number;
  setup.script = c.script;
  setup.aircraft = aircraft;
  setup.highestGround = highestGround;
  follower_.start(analyzers.create(analyzer), setup);
  flying_ = selected;
  clear();
}

void FlightLesson::restart() {
  if (!active()) return;
  follower_.restart();
  clear();
}

void FlightLesson::stop() {
  follower_.stop();
  clear();
}

void FlightLesson::clear() {
  crashed_ = false;
  noted_ = 0;
  clips_.clear();
  log_.clear();
  steps_.clear();
}

std::vector<uint16_t> FlightLesson::takeClips() {
  return std::exchange(clips_, {});
}

void FlightLesson::feed(const std::vector<fuengine::FlownStep> &flown,
                        bool voiceBusy) {
  if (!flown.empty()) now_ = flown.back().state.time;
  if (!following()) return;
  follower_.setVoiceBusy(voiceBusy);
  for (const fuengine::FlownStep &s : flown) {
    if (s.state.crashed) {
      crashed_ = true;
      add(Line::Kind::Bad, s.state.time, "Crashed.");
      break;
    }
    follower_.add(s.state, s.controls);
    if (!follower_.following()) break;
  }
  const auto &events = follower_.events();
  for (; noted_ < events.size(); ++noted_) note(events[noted_]);
}

void FlightLesson::add(Line::Kind kind, double time, std::string text) {
  if (!text.empty()) log_.push_back({kind, time, std::move(text)});
}

void FlightLesson::note(const LessonEvent &e) {
  using Kind = LessonEvent::Kind;
  switch (e.kind) {
  case Kind::Step:
    steps_.push_back({e.step, e.time, 0});
    break;
  case Kind::Say: {
    std::string line = e.text;
    if (line.empty() && script_)
      if (const auto s = script_->say(lesson().number, e.line, e.run)) {
        line = text(s->text);
        clips_.push_back(s->clip);
      }
    add(Line::Kind::Say, e.time, line);
    break;
  }
  case Kind::Remark: {
    std::string line = e.text;
    if (line.empty() && script_) {
      // The game takes one of three at random; in turn does as well.
      const auto clip = static_cast<uint16_t>(e.item + remarks_++ % 3);
      line = text(script_->clip(clip).text);
      clips_.push_back(clip);
    }
    if (line.empty()) line = remarkText(e.item);
    add(Line::Kind::Say, e.time, line);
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
    const auto g = follower_.grade();
    if (!g) {
      add(Line::Kind::Good, e.time, "The maneuver is over.");
      break;
    }
    char score[48];
    std::snprintf(score, sizeof score, "Score %.1f of 10.", g->score / 10.);
    add(g->score >= 60 ? Line::Kind::Good : Line::Kind::Note, e.time, score);
    add(Line::Kind::Say, e.time, debrief());
    // Its clip, if FLIGHT.EXE's tables tell (docs/FORMATS.md: not decoded).
    if (script_)
      if (const auto l = script_->debrief(lesson().number, g->debrief))
        if (const auto clip = script_->clipOf(*l)) clips_.push_back(*clip);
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
  const std::string shown = text(fuinstructor::panelLine(
      fuinstructor::kPhase, p.panel[fuinstructor::kPhase]));
  return shown.empty() ? stepName(p.step) : shown;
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

} // namespace fuview
