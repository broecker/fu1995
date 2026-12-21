// The port of the lesson checks (src/instructor/Fu1995Checks) against the
// game's lesson code, frame by frame. The port of the flight model flies
// lessons from a dump with the probe pilot set differently each run (pull,
// aileron and rudder in the loop, level flight held off level); each frame
// the game's lesson code runs, and the port computes from the frame's
// sample and the lesson's state before the frame what the game should have
// written: the tracked angles, the panel's errors and the step changes of
// the steps it covers (types 7, 9 and 10), and the penalties.
//
//   checktest DUMP.flat [RUNS] [FRAMES] [--from-step N] [--seed S] [-v]
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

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

checks::CheckState readState(const Lesson &ls) {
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
  for (int k = 0; k < 6; ++k) st.slots[k] = ls.slot(k);
  return st;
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

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fprintf(stderr, "checktest DUMP.flat [RUNS] [FRAMES] [--from-step N]"
                         " [--seed S] [-v]\n");
    return 2;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  int runs = 20, frames = 700, fromStep = 4, n = 0;
  uint64_t seed = 1;
  for (int i = 2; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--from-step" && i + 1 < argc)
      fromStep = std::atoi(argv[++i]);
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
    Flight flight(true);
    const Lesson &ls = flight.lesson;
    const checks::CheckContext ctx{ls.number, at(ls.mgr + kTolerance)};
    ls.rewind(fromStep);
    Pilot pilot;
    pilot.seed = seed * 7919 + run;
    if (run) { // run 0 flies the plain pilot; every third one is rough
      const double rough = run % 3 == 0 ? 3 : 1;
      pilot.pull = std::min(127.0, 40 + 50 * rough * (pilot.random() + 1) / 2);
      pilot.loopRoll = 12 * rough * pilot.random();
      pilot.loopYaw = std::min(127.0, 40 * rough) * pilot.random();
      pilot.pullWander = 8 * rough * (pilot.random() + 1) / 2;
      pilot.levelPitch = 6 * rough * pilot.random();
      pilot.levelBank = 15 * rough * pilot.random();
    }
    setInputs(0, 0, 0, 127);
    for (int f = 0; f < frames; ++f) {
      int p = 0, r = 0, y = 0;
      pilot.fly(ls.type(ls.step()), attitude(), real(oracle::i32(0x156BDC)),
                real(kFrame), p, r, y);
      setInputs(p, r, y, 127);
      const checks::CheckState before = readState(ls);
      const checks::Penalties penaltiesBefore = readPenalties(ls);
      flight.aircraft();
      flight.manager();
      const checks::CheckState after = readState(ls);
      const checks::Penalties penaltiesAfter = readPenalties(ls);
      const checks::Sample sample = readSample(ls.sample());
      const int step = before.step;
      if (step >= 64 || at(ls.mgr + kMode) != 3) break; // aborted, crashed

      // The tracking: run before the step's handler, on this frame's sample.
      checks::CheckState st = before;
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
      if (after.heading == before.heading && step != 0)
        expect("tracking: off track", st.offTrack == after.offTrack, "%ld",
               st.offTrack, after.offTrack, run, f);

      // The step's handler, on the angles the game tracked this frame (so
      // that it is checked apart from the tracking).
      st.bank = after.bank, st.climb = after.climb, st.pitch = after.pitch;
      st.offTrack = after.offTrack;
      const int type = ls.type(step);
      const bool changed = after.step != step;
      st.option = ls.option(step);
      st.now = after.now;
      const int value = ls.value(step) >> 16;
      bool covered = true;
      if (type == 10)
        checks::loopCheckpoint(ctx, st, sample, ls.param(step), value);
      else if (type == 9)
        checks::loopStart(ctx, st, sample, value);
      else if (type == 7)
        checks::levelTest(ctx, st);
      else
        covered = false;
      if (covered) {
        const std::string name = "type " + std::to_string(type) + ": ";
        // A step change runs the next step's handler in the same frame;
        // compare the decision then, and the errors otherwise.
        if (type != 7)
          expect(name + "step",
                 st.step == after.step ||
                     (changed && st.step != step && after.step != 0x40 &&
                      st.step != 0x40),
                 "%ld", st.step, after.step, run, f);
        if (after.step == 0x40)
          expect(name + "abort reason", st.abortReason == after.abortReason,
                 "%ld", st.abortReason, after.abortReason, run, f);
        if (!changed) {
          for (int k = 1; k <= 3; ++k)
            expect(name + "slot " + std::to_string(k),
                   st.slots[k] == after.slots[k], "%ld", st.slots[k],
                   after.slots[k], run, f);
          if (type == 10)
            expect(name + "reference curvature",
                   st.curvature == after.curvature, "%ld", st.curvature,
                   after.curvature, run, f);
        }
      }
      // The penalties: this frame's errors into the step's mean.
      if (!changed) {
        checks::Penalties pen = penaltiesBefore;
        checks::accumulate(pen, step, after.slots);
        bool same = pen.count == penaltiesAfter.count;
        for (int t = 0; t < 3; ++t)
          same = same && pen.tables[t][step] == penaltiesAfter.tables[t][step];
        expect("penalties", same, "%ld", pen.tables[0][step],
               penaltiesAfter.tables[0][step], run, f);
        if (!same && std::getenv("DEBUG_PENALTIES"))
          std::printf(
              "  step %d count %d -> %d (port %d), slots %d %d %d, "
              "tables before %d %d %d after %d %d %d port %d %d %d\n",
              step, penaltiesBefore.count, penaltiesAfter.count, pen.count,
              after.slots[1], after.slots[2], after.slots[3],
              penaltiesBefore.tables[0][step], penaltiesBefore.tables[1][step],
              penaltiesBefore.tables[2][step], penaltiesAfter.tables[0][step],
              penaltiesAfter.tables[1][step], penaltiesAfter.tables[2][step],
              pen.tables[0][step], pen.tables[1][step], pen.tables[2][step]);
      }
      if (after.step >= 64 || at(ls.mgr + kScore) >= 0) break;
    }
    ++endings[ls.step()];
  }
  std::printf("\n%d runs from step %d; they ended at:", runs, fromStep);
  for (auto &[s, k] : endings)
    std::printf(" %s %d (%d)", s == 0x40 ? "abort" : "step", s, k);
  std::printf("\n\n%-34s %9s %9s\n", "check", "frames", "differ");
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
