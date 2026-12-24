// The port of the lesson checks (src/instructor/Fu1995Checks) against the
// game's lesson code, frame by frame. The port of the flight model flies
// lessons from a dump with the probe pilot set differently each run (pull,
// aileron and rudder in the loop, level flight held off level); each frame
// the game's lesson code runs, and the port computes from the frame's
// sample and the lesson's state before the frame what the game should have
// written: the tracked angles, the panel's errors and the step changes of
// the steps it covers (types 4-17, 20-32, 34-41 and 51), the penalties, and what
// the lesson code reads from the flight model (the roll rate, the
// airspeed).
//
//   checktest DUMP.flat [RUNS] [FRAMES] [--from-step N] [--seed S]
//             [--lower M] [--lesson N] [--busy P] [-v]
//
// --lower M starts the aircraft M metres lower (for the climb); --lesson N
// flies lesson N's script from the dump instead of its own; --busy P
// makes the instructor's voice busy in a share P of the frames; --turned D
// turns the aircraft and its flight path D degrees to the left first.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "fufixed/FixMath.h"
#include "fuinstructor/Fu1995Checks.h"
#include "lesson.h"

using namespace lesson;
namespace checks = fuinstructor::fu1995;

namespace {

checks::Sample readSample(uint32_t r) {
  checks::Sample s;
  s.time = at(r);
  for (int i = 0; i < 3; ++i) {
    s.position[i] = at(r + 0x10 + 4 * i);
    s.velocity[i] = at(r + 0x1C + 4 * i);
    s.aft[i] = at(r + 0x28 + 4 * i);
    s.right[i] = at(r + 0x34 + 4 * i);
    s.up[i] = at(r + 0x40 + 4 * i);
    s.acceleration[i] = at(r + 0x58 + 4 * i);
  }
  return s;
}

// `busy`: whether 0x1C254 is stubbed to say the voice is busy (1) or free
// (0); -1, it isn't stubbed and reads its flag.
checks::CheckState readState(const Lesson &ls, int busy = -1) {
  checks::CheckState st;
  const uint32_t o = ls.object;
  st.step = at(o);
  st.abortReason = at(o + 0x4F);
  st.option = *reinterpret_cast<uint8_t *>(uintptr_t(o + 0x26));
  st.bank = at(o + 0xA);
  st.climb = at(o + 0xE);
  st.pitch = at(o + 0x12);
  st.offTrack = at(o + 0x16);
  st.heading = at(o + 0x1A);
  st.entryPitch = at(o + 0x7F);
  st.curvature = at(o + 0x53);
  st.maxAngle = at(o + 0x93);
  st.loopStart = at(o + 0x9B);
  st.now = at(o + kNow);
  st.started = at(o + kStepStarted);
  auto byte = [&](uint32_t a) {
    return *reinterpret_cast<uint8_t *>(uintptr_t(o + a));
  };
  st.level = byte(0x8) != 0;
  st.wasLevel = byte(0x9) != 0;
  st.entryBank = at(o + 0x8B);
  st.entryTrack = at(o + 0x87);
  st.waitUntil = at(o + 0x5F);
  st.rollStartBank = at(o + 0x8F);
  st.rollCapture = at(o + 0x97);
  st.rollSign = at(o + 0x27);
  st.rollStartRate = at(o + 0x47);
  st.referenceRate = at(o + 0x5B);
  st.turnReference = at(o + 0x57);
  st.gameHeading = at(o + 0x22);
  st.gameSpeed = at(o + 0x33);
  st.gameAltitude = at(o + 0x2F);
  st.random = uint32_t(oracle::i32(0x13B860));
  st.airspeed = at(ls.mgr + 0x58C);
  st.lastRemark = at(o + 0x3F);
  st.entryAltitude = at(o + 0x1E);
  st.lastSaid = at(o + 0x4);
  st.exitAltitude = at(ls.mgr + 0x1B5B);
  st.exitHeading = at(ls.mgr + 0x1B4B);
  for (int k = 0; k < 6; ++k) {
    st.slots[k] = ls.slot(k);
    st.items[k] = at(ls.mgr + kPanel + kItems + 4 * k);
    for (int s = 0; s < 64; ++s)
      st.reports[k][s] = at(ls.mgr + kReports + 0x100 * k + 4 * s);
  }
  // The instructor's voice busy (0x1C254's flag), a demo playing (the
  // recorder's state).
  st.voiceBusy = (busy >= 0 ? busy != 0 : oracle::i32(0x156D4C) != 0) ||
                 at(uint32_t(oracle::i32(0x1AA180)) + 0x23) == 1;
  return st;
}

// The manager's history of samples.
checks::SampleHistory readHistory(const Lesson &ls) {
  checks::SampleHistory h;
  const uint32_t at0 = ls.mgr + kHistory;
  for (int i = 0; i < 8; ++i) {
    h.entries[i].time = at(at0 + 0x68 * i);
    for (int k = 0; k < 3; ++k)
      h.entries[i].aft[k] = at(at0 + 0x68 * i + 0x28 + 4 * k);
  }
  h.next = at(at0 + 0x364);
  return h;
}
int32_t gameTurnRate(const Lesson &ls) {
  oracle::Regs r;
  r.edx = ls.mgr + kHistory;
  r.ebx = kScratch + 0x40;
  oracle::call(0x65EC8, r);
  return at(kScratch + 0x40);
}

// The roll rate from the game's body (slots 3..6: q0..q3 and their rates).
int32_t portRollRate() {
  std::array<int32_t, 4> q, qRate;
  for (int i = 0; i < 4; ++i) {
    q[i] = oracle::i32(kBody + 12 * (3 + i));
    qRate[i] = oracle::i32(kBody + 12 * (3 + i) + 4);
  }
  return checks::rollRate(q, qRate);
}
int32_t gameRollRate() {
  oracle::Regs r;
  r.eax = kScratch + 0x40;
  oracle::call(0x387C4, r);
  return -at(kScratch + 0x40);
}

checks::Penalties readPenalties(const Lesson &ls) {
  checks::Penalties p;
  for (int t = 0; t < 3; ++t)
    for (int s = 0; s < 64; ++s) p.tables[t][s] = ls.penalty(t, s);
  p.count = at(ls.mgr + kCount);
  return p;
}

struct Tally {
  long frames = 0, bad = 0;
};
std::map<std::string, Tally> tallies;
int reported = 0;
bool verbose = false;
long remarks = 0, busyFrames = 0; // the game's remarks, frames it couldn't
long restarts = 0;           // runs ended by the manager restarting the lesson
std::map<int, int> unported; // runs ended at a step type not ported, by type

void expect(const std::string &what, bool ok, const char *fmt = nullptr,
            long a = 0, long b = 0, int run = 0, int frame = 0) {
  Tally &t = tallies[what];
  ++t.frames;
  if (ok) return;
  ++t.bad;
  if (reported++ < 25 || verbose)
    std::printf("run %d frame %d: %s: %s\n", run, frame, what.c_str(),
                fmt ? (std::to_string(a) + " (port) vs " + std::to_string(b) +
                       " (game)")
                          .c_str()
                    : "differs");
}

// Turns the aircraft about the vertical, D degrees to the left: the
// velocity, and the attitude quaternion and its rate.
void turn(M &m, double degrees) {
  auto rotate = [](S &x, S &y, double by) {
    const double a = x.value(), b = y.value();
    x = S::from(std::cos(by) * a - std::sin(by) * b);
    y = S::from(std::sin(by) * a + std::cos(by) * b);
  };
  const double by = degrees / kDegrees;
  auto &b = m.body;
  rotate(b.s[0].v, b.s[1].v, by);
  auto quaternion = [&](S &w, S &x, S &y, S &z) {
    rotate(w, z, by / 2);
    rotate(x, y, by / 2);
  };
  quaternion(b.q(0).x, b.q(1).x, b.q(2).x, b.q(3).x);
  quaternion(b.q(0).v, b.q(1).v, b.q(2).v, b.q(3).v);
  writeState(m);
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fprintf(stderr, "checktest DUMP.flat [RUNS] [FRAMES] [--from-step N]"
                         " [--seed S] [-v]\n");
    return 2;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  int runs = 20, frames = 700, fromStep = 4, n = 0, lesson = -1;
  double lower = 0, busy = 0, turned = 0;
  uint64_t seed = 1;
  for (int i = 2; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--from-step" && i + 1 < argc)
      fromStep = std::atoi(argv[++i]);
    else if (a == "--lower" && i + 1 < argc)
      lower = std::atof(argv[++i]);
    else if (a == "--turned" && i + 1 < argc)
      turned = std::atof(argv[++i]);
    else if (a == "--busy" && i + 1 < argc)
      busy = std::atof(argv[++i]);
    else if (a == "--lesson" && i + 1 < argc)
      lesson = std::atoi(argv[++i]);
    else if (a == "--seed" && i + 1 < argc)
      seed = std::strtoull(argv[++i], nullptr, 0);
    else if (a == "-v")
      verbose = true;
    else if (n++ == 0)
      runs = std::atoi(argv[i]);
    else
      frames = std::atoi(argv[i]);
  }
  oracle::load(argv[1]);
  std::map<int, int> endings; // the step each run ended at (0x40: aborted)
  for (int run = 0; run < runs; ++run) {
    if (run) oracle::reset();
    stubDisk();
    if (lesson >= 0)
      at(uint32_t(oracle::i32(kManager)) + kLessonNumber) = lesson;
    Flight flight(true);
    const Lesson &ls = flight.lesson;
    if (turned != 0) turn(*flight.model, turned);
    if (lower > 0) {
      flight.model->body.s[2].x -= S::from(lower);
      writeState(*flight.model);
    }
    const int highest = at(uint32_t(oracle::i32(0x1AA17C)) + 0x13C);
    const checks::CheckContext ctx{ls.number, at(ls.mgr + kTolerance), highest,
                                   ls.altitude(), oracle::i32(0x19E04C)};
    ls.rewind(fromStep);
    std::vector<checks::ScriptStep> script(ls.last() + 1);
    for (int s = 0; s < int(script.size()); ++s)
      script[s] = {ls.type(s), ls.param(s), ls.value(s), ls.option(s)};
    Pilot pilot;
    pilot.seed = seed * 7919 + run;
    if (run) { // run 0 flies the plain pilot; every third one is rough
      oracle::i32(0x13B860) = int32_t(pilot.seed); // rand()'s, for lesson 2
      const double rough = run % 3 == 0 ? 3 : 1;
      pilot.pull = std::min(127.0, 40 + 50 * rough * (pilot.random() + 1) / 2);
      pilot.loopRoll = 12 * rough * pilot.random();
      pilot.loopYaw = std::min(127.0, 40 * rough) * pilot.random();
      pilot.pullWander = 8 * rough * (pilot.random() + 1) / 2;
      pilot.levelPitch = 6 * rough * pilot.random();
      pilot.levelBank = 15 * rough * pilot.random();
      pilot.aileron = (pilot.random() < 0 ? -1 : 1) *
                      std::min(127.0, 40 + 40 * rough * (pilot.random() + 1));
      pilot.rollPitch = 10 * rough * pilot.random();
      pilot.rollYaw = std::min(127.0, 30 * rough) * pilot.random();
      pilot.line = 6 * rough * pilot.random();
      pilot.wings = 6 * rough * pilot.random();
      pilot.kick = 127 - 20 * rough * (pilot.random() + 1) / 2;
      if (pilot.random() < 0) pilot.kick = -pilot.kick;
      pilot.snap = 127 - 30 * rough * (pilot.random() + 1) / 2;
      pilot.turnYaw = (pilot.random() < 0 ? -1 : 1) *
                      std::min(127.0, 60 + 30 * rough * (pilot.random() + 1));
    }
    setInputs(0, 0, 0, 127);
    for (int f = 0; f < frames; ++f) {
      int p = 0, r = 0, y = 0, lever = 127;
      pilot.fly(ls, attitude(), real(oracle::i32(0x156BDC)), real(kFrame), p, r,
                y, lever);
      setInputs(p, r, y, lever);
      // The voice busy at random: 0x1C254, which reads its flag, answers
      // yes (the flag itself would make the speech code look for a clip).
      const bool busyNow = busy > 0 && 0.5 * (pilot.random() + 1) < busy;
      if (busy > 0) oracle::stub(0x1C254, busyNow);
      const checks::CheckState before =
          readState(ls, busy > 0 ? int(busyNow) : -1);
      const checks::Penalties penaltiesBefore = readPenalties(ls);
      checks::SampleHistory history = readHistory(ls);
      flight.aircraft();
      const uint32_t random = uint32_t(oracle::i32(0x13B860));
      flight.manager();
      const checks::CheckState after = readState(ls);
      const checks::Penalties penaltiesAfter = readPenalties(ls);
      const checks::Sample sample = readSample(ls.sample());
      const int step = before.step;
      if (step >= 64 || at(ls.mgr + kMode) != 3) break; // aborted, crashed
      // The manager restarting the lesson, or retrying the maneuver from its
      // start (no check moves the step back).
      if (after.step < step) {
        ++restarts;
        break;
      }

      // The tracking: run before the step's handler, on this frame's sample.
      checks::CheckState st = before;
      if (step == 0) checks::begin(st, sample); // every frame on step 0
      checks::track(st, sample);
      // Where the axes are so close to vertical that the game's arcsine
      // reads past the end of its tables, into code (fufixed/FixMath.h:
      // atan2InTables), the port can't follow: counted apart.
      namespace lg = fufixed::lg;
      if (!lg::atan2InTables(sample.up[2], sample.right[2]))
        expect("tracking: bank, axes near vertical", st.bank == after.bank);
      else
        expect("tracking: bank", st.bank == after.bank, "%ld", st.bank,
               after.bank, run, f);
      if (st.bank != after.bank && std::getenv("DEBUG_BANK"))
        std::printf("  bank: right.z %#x up.z %#x atan2 %#x\n", sample.right[2],
                    sample.up[2],
                    fufixed::lg::atan2Angle(sample.up[2], sample.right[2]));
      expect("tracking: climb", st.climb == after.climb, "%ld", st.climb,
             after.climb, run, f);
      if (!lg::atan2InTables(-sample.aft[2], sample.up[2]))
        expect("tracking: pitch, knife edge", st.pitch == after.pitch);
      else
        expect("tracking: pitch", st.pitch == after.pitch, "%ld", st.pitch,
               after.pitch, run, f);
      if (step == 0 && after.step == 0)
        expect("begin, on step 0",
               st.heading == after.heading &&
                   st.entryAltitude == after.entryAltitude,
               "%ld", st.heading, after.heading, run, f);
      if (after.heading == st.heading)
        expect("tracking: off track", st.offTrack == after.offTrack, "%ld",
               st.offTrack, after.offTrack, run, f);

      expect("flight model: roll rate", portRollRate() == gameRollRate(), "%ld",
             portRollRate(), gameRollRate(), run, f);
      history.add(sample);
      const checks::SampleHistory gameHistory = readHistory(ls);
      bool sameHistory = history.next == gameHistory.next;
      for (int i = 0; i < 8; ++i)
        sameHistory = sameHistory &&
                      history.entries[i].time == gameHistory.entries[i].time &&
                      history.entries[i].aft == gameHistory.entries[i].aft;
      expect("samples: the history", sameHistory);
      const int32_t turnRate = history.turnRate();
      // (With the nose near vertical in one of them, the same tables.)
      bool inTables = true;
      for (const auto &e : history.entries)
        inTables = inTables && fufixed::lg::atan2InTables(e.aft[0], e.aft[1]);
      if (inTables)
        expect("samples: turn rate", turnRate == gameTurnRate(ls), "%ld",
               turnRate, gameTurnRate(ls), run, f);
      else
        expect("samples: turn rate, axes near vertical",
               turnRate == gameTurnRate(ls));
      const int32_t mph = checks::airspeedMph(oracle::i32(0x1AC615));
      expect("flight model: airspeed", mph == after.airspeed, "%ld", mph,
             after.airspeed, run, f);
      if (!lg::atan2InTables(sample.up[2], sample.right[2]) ||
          !lg::atan2InTables(-sample.aft[2], sample.up[2])) {
        // The tracking can't be followed here (above): neither can what
        // the steps make of it.
        expect("interpreter: axes near vertical (not compared)", true);
        continue;
      }

      // The interpreter's frame (and the manager's accumulation after it),
      // from the state before it with this frame's inputs, against what the
      // game's left: every field the port keeps.
      checks::CheckState port = before;
      port.now = after.now;
      port.rollRate = portRollRate();
      port.airspeed = after.airspeed;
      port.turnRate = turnRate;
      port.random = random;
      port.elevator = oracle::i32(0x18A19C);
      checks::Penalties pen = penaltiesBefore;
      const checks::Frame fr =
          checks::interpretFrame(ctx, port, pen, sample, script);
      if (fr.end == checks::Frame::End::Unsupported) {
        ++unported[ls.type(port.step)];
        break;
      }
      checks::accumulate(pen, port.step, port.slots);
      remarks += after.lastRemark != before.lastRemark;
      busyFrames += before.voiceBusy;
      // By the step types the frame ran.
      std::vector<int> ran{ls.type(step)};
      for (int s : fr.entered) ran.push_back(ls.type(s));
      std::sort(ran.begin(), ran.end());
      ran.erase(std::unique(ran.begin(), ran.end()), ran.end());
      const auto &a = after;
      const auto &q = port;
      const bool same[] = {
          q.step == a.step &&
              (a.step != 0x40 || q.abortReason == a.abortReason),
          q.slots == a.slots,
          q.items == a.items,
          q.reports == a.reports,
          pen.tables == penaltiesAfter.tables &&
              pen.count == penaltiesAfter.count,
          q.started == a.started && q.level == a.level &&
              q.wasLevel == a.wasLevel && q.lastRemark == a.lastRemark &&
              q.lastSaid == a.lastSaid,
          q.heading == a.heading && q.entryAltitude == a.entryAltitude &&
              q.entryPitch == a.entryPitch && q.entryBank == a.entryBank &&
              q.entryTrack == a.entryTrack,
          // (+0x93, the loop's angle reached, is left out: the start of
          // the pull also stores a radius estimate there, which isn't
          // ported, and nothing reads it.)
          q.curvature == a.curvature && q.loopStart == a.loopStart,
          q.rollStartBank == a.rollStartBank &&
              q.rollCapture == a.rollCapture && q.rollSign == a.rollSign &&
              q.rollStartRate == a.rollStartRate &&
              q.referenceRate == a.referenceRate &&
              q.turnReference == a.turnReference,
          q.exitAltitude == a.exitAltitude && q.exitHeading == a.exitHeading,
          (ls.type(step) != 5 && ls.type(step) != 6) ||
              (q.gameHeading == a.gameHeading && q.gameSpeed == a.gameSpeed &&
               q.gameAltitude == a.gameAltitude && q.random == a.random),
      };
      static const char *const what[] = {
          "step",      "panel slots", "panel items", "reports",
          "penalties", "timing",      "references",  "loop",
          "roll",      "exit",        "level game"};
      for (int type : ran)
        for (int i = 0; i < 11; ++i)
          expect("type " + std::to_string(type) + ": " + what[i], same[i],
                 "%ld", i == 0 ? q.step : 0, i == 0 ? a.step : 0, run, f);
      if (verbose &&
          !(same[0] && same[1] && same[2] && same[3] && same[4] && same[5] &&
            same[6] && same[7] && same[8] && same[9] && same[10])) {
        std::printf("  run %d frame %d: steps %d", run, f, step);
        for (int s : fr.entered) std::printf(" > %d", s);
        std::printf(" (port), %d (game)\n", a.step);
        auto field = [&](const char *n, long x, long y) {
          if (x != y)
            std::printf("    %s: %ld (port) vs %ld (game)\n", n, x, y);
        };
        for (int k = 0; k < 6; ++k) {
          const std::string n = " " + std::to_string(k);
          field(("slot" + n).c_str(), q.slots[k], a.slots[k]);
          field(("item" + n).c_str(), q.items[k], a.items[k]);
          for (int s = 0; s < 64; ++s)
            field(("report" + n + " step " + std::to_string(s)).c_str(),
                  q.reports[k][s], a.reports[k][s]);
        }
        for (int tb = 0; tb < 3; ++tb)
          for (int s = 0; s < 64; ++s)
            field("penalty", pen.tables[tb][s], penaltiesAfter.tables[tb][s]);
        field("count", pen.count, penaltiesAfter.count);
        field("started", q.started, a.started);
        field("level", q.level, a.level);
        field("lastRemark", q.lastRemark, a.lastRemark);
        field("lastSaid", q.lastSaid, a.lastSaid);
        field("heading", q.heading, a.heading);
        field("curvature", q.curvature, a.curvature);
        field("maxAngle", q.maxAngle, a.maxAngle);
        field("loopStart", q.loopStart, a.loopStart);
        field("entryAltitude", q.entryAltitude, a.entryAltitude);
        field("referenceRate", q.referenceRate, a.referenceRate);
        field("rollCapture", q.rollCapture, a.rollCapture);
        field("exitAltitude", q.exitAltitude, a.exitAltitude);
        field("exitHeading", q.exitHeading, a.exitHeading);
        field("abortReason", q.abortReason, a.abortReason);
      }
      if (after.step >= 64 || at(ls.mgr + kScore) >= 0) break;
    }
    ++endings[ls.step()];
  }
  std::printf("\n%d runs from step %d; they ended at:", runs, fromStep);
  for (auto &[s, k] : endings)
    std::printf(" %s %d (%d)", s == 0x40 ? "abort" : "step", s, k);
  std::printf("\n\n%-34s %9s %9s\n", "check", "frames", "differ");
  std::printf("remarks started %ld; frames the voice was busy %ld; runs "
              "ended by a restart %ld",
              remarks, busyFrames, restarts);
  for (auto [type, count] : unported)
    std::printf("; at type %d, not ported: %d", type, count);
  std::printf("\n\n");
  long bad = 0, past = 0;
  for (auto &[what, t] : tallies) {
    std::printf("%-34s %9ld %9ld\n", what.c_str(), t.frames, t.bad);
    if (what.find("near vertical") != std::string::npos ||
        what.find("knife edge") != std::string::npos)
      past += t.bad;
    else
      bad += t.bad;
  }
  std::printf("\n%s", bad ? "DIFFERENCES" : "all identical");
  if (past)
    std::printf(" apart from %ld frames where the game reads past its tables",
                past);
  std::printf("\n");
  return bad ? 1 : 0;
}
