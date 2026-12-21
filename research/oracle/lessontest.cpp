// The lesson code, run by the game itself. From a dump taken in a lesson
// while the student flies (the manager's mode 3), each frame as the main
// loop does: the aircraft step (0x60724: the flight model, then position,
// velocity and attitude out), the sample the lesson code reads (0x11FE8),
// and the manager's frame (0x4DA98: the lesson object's tracking, the
// panel, the mode's handler, which runs the script's interpreter at
// 0x545E0). Prints the step, the panel and the penalties as they change,
// and at the end each step's penalties and the grade, if the debrief ran.
//
//   lessontest DUMP.flat FRAMES [PITCH ROLL YAW LEVER] [options]
//
// The stick is held as given (-127..127; the lever 0..127), or flown by
// --pilot: by the type of the step the script is on, it climbs, dives for
// speed, flies level, pulls a loop and levels out again.
//   --from-step N  rewind the lesson to step N first (its penalties and
//                  reports from N on cleared), to fly the steps before the
//                  dump's
//   --pull P       the pilot's stick in the loop (default 60)
//   --frozen       the aircraft stays as it is (no flight model)
//   --no-lesson    the flight model only
//   -v             a line every second
//   --trace        on a fault, write what ran to oracle-fault-trace.txt
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "oracle.h"

using oracle::call;
using oracle::i32;
using oracle::mem;
using oracle::Regs;

namespace {

constexpr uint32_t kManager = 0x1AA158; // [file] -> the lesson's manager
constexpr uint32_t kMode = 0x1B3F, kScript = 0xC1B, kPanel = 0x5A5;
constexpr uint32_t kLessonNumber = 0x190;
constexpr uint32_t kItems = 0x5D0, kReports = 0x1223;
constexpr uint32_t kPenalties[3] = {0x1823, 0x1923, 0x1A23};
constexpr uint32_t kScore = 0x1B4F, kDebrief = 0x1B53, kItemPenalty = 0x1B57,
                   kAltitude = 0x1B5B, kHeading = 0x1B4B, kExtra = 0xC1F;
// The lesson object: the step (+0), when it started (+0x37), now (+0x3B);
// the step types of lesson n at +0x9F + 64 n.
constexpr uint32_t kStepStarted = 0x37, kNow = 0x3B, kTypes = 0x9F;
constexpr uint32_t kScratch = 0x50000000;
// The manager keeps the aircraft's recent samples (the lesson code reads
// nothing else): a history object at +0x1D4, 0x68-byte records (the time,
// position +0x10, the body's velocity +0x1C, the matrix transposed +0x28,
// the body's acceleration +0x58; filled by 0x11D80), the current one at
// +0x368. 0x11FE8 adds one: eax the history, edx the position, ecx the
// matrix, and on the stack a pointer to the time. The oracle passes
// registers only, so a trampoline in a run of zeros in the code object
// pushes that argument.
constexpr uint32_t kHistory = 0x1D4, kAddSample = 0x11FE8;
constexpr uint32_t kTrampoline = 0x106140; // file address, 57 zero bytes
constexpr uint32_t kTimeArg = kScratch + 0x10;
constexpr int32_t kFrame = 0x0CCD;                  // 0.05 s
constexpr uint32_t kPlaceholder = kScratch + 0x200; // a resource's string
constexpr double kDegrees = 57.29578;

void installTrampoline() {
  uint8_t *t = mem(kTrampoline);
  const uint32_t at = oracle::live(kTrampoline);
  int n = 0;
  t[n++] = 0xFF, t[n++] = 0x35; // push dword [kTimeArg]
  std::memcpy(t + n, &kTimeArg, 4), n += 4;
  const int32_t rel = int32_t(oracle::live(kAddSample) - (at + n + 5));
  t[n++] = 0xE8; // call 0x11FE8
  std::memcpy(t + n, &rel, 4), n += 4;
  t[n++] = 0xC3; // ret (0x11FE8 pops its argument: ret 4)
}

int32_t &at(uint32_t linear) {
  return *reinterpret_cast<int32_t *>(uintptr_t(linear));
}
double fx(int32_t v) { return v / 65536.0; }

void setInputs(int pitch, int roll, int yaw, int lever) {
  for (uint32_t a = 0x189610; a < 0x189628; a += 4) i32(a) = 0;
  for (uint32_t a = 0x1396A8; a <= 0x1396B0; a += 4) i32(a) = 0;
  *mem(0x19D884) = 0;
  i32(0x139698) = pitch;
  i32(0x13969C) = roll;
  i32(0x1396A0) = yaw;
  *reinterpret_cast<int8_t *>(mem(0x19DFD3)) = int8_t(-lever);
}

std::string panel(uint32_t mgr) {
  std::string s;
  for (int k = 0; k < 6; ++k)
    s += std::to_string(at(mgr + kPanel + kItems + 4 * k)) + (k < 5 ? "," : "");
  return s;
}

// The aircraft as the recorder sees it: the matrix at 0x156BA0 (row-major;
// forward is -column 0, right column 1, up column 2) and the velocity at
// 0x156BD4.
struct Attitude {
  double pitch, bank, upZ, speed; // degrees, degrees, -, m/s
};
Attitude attitude() {
  auto m = [](int r, int c) { return fx(i32(0x156BA0 + 4 * (3 * r + c))); };
  const double fz = -m(2, 0), rz = m(2, 1), uz = m(2, 2);
  const double vx = fx(i32(0x156BD4)), vy = fx(i32(0x156BD8)),
               vz = fx(i32(0x156BDC));
  return {std::asin(std::clamp(fz, -1.0, 1.0)) * kDegrees,
          std::atan2(-rz, uz) * kDegrees, uz,
          std::sqrt(vx * vx + vy * vy + vz * vz)};
}

int clampStick(double v) {
  return int(std::lround(std::clamp(v, -127.0, 127.0)));
}

// Flies by the step's type: pitch and wings held by proportional-derivative
// control, a steady pull in the loop. The stick moves at most `slew` a frame
// (full deflection in about half a second), as a pilot's would: this flight
// model answers a full-stick jump within a frame.
struct Pilot {
  double pull = 60, slew = 12;
  double lastPitch = 0, lastBank = 0, pitchStick = 0, rollStick = 0;
  bool started = false;
  void fly(int type, const Attitude &a, double vz, double dt, int &pitch,
           int &roll) {
    if (!started) lastPitch = a.pitch, lastBank = a.bank, started = true;
    const double pitchRate = (a.pitch - lastPitch) / dt;
    const double bankRate = std::remainder(a.bank - lastBank, 360.0) / dt;
    lastPitch = a.pitch, lastBank = a.bank;
    double wantPitch, wantRoll;
    if (type == 9 || type == 10) { // the loop: a steady pull, no aileron
      wantPitch = pull;
      wantRoll = 0;
    } else {
      // About level at speed, nudged by the climb rate; climb and dive.
      double target = 3 - std::clamp(0.5 * vz, -6.0, 6.0);
      if (type == 4)
        target = 12;
      else if (type == 41)
        target = -25;
      wantPitch = 2.0 * (target - a.pitch) - 0.15 * pitchRate;
      wantRoll = -2.0 * a.bank - 0.3 * bankRate;
    }
    auto toward = [&](double &stick, double want) {
      stick += std::clamp(std::clamp(want, -127.0, 127.0) - stick, -slew, slew);
    };
    toward(pitchStick, wantPitch);
    toward(rollStick, wantRoll);
    pitch = clampStick(pitchStick);
    roll = clampStick(rollStick);
  }
};

} // namespace

int main(int argc, char **argv) {
  if (argc < 3) {
    std::fprintf(stderr, "lessontest DUMP.flat FRAMES [PITCH ROLL YAW LEVER] "
                         "[--pilot] [--from-step N] [--pull P] [--frozen] "
                         "[--no-lesson] [-v] [--trace]\n");
    return 2;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0); // a fault ends it without a flush
  oracle::load(argv[1]);
  const int frames = std::atoi(argv[2]);
  bool frozen = false, noLesson = false, traced = false, verbose = false;
  bool piloted = false, every = false;
  int lastStick[2] = {0, 0};
  int fromStep = -1;
  Pilot pilot;
  std::vector<uint32_t> sink;
  int stick[4] = {0, 0, 0, 127};
  int n = 0;
  for (int i = 3; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--frozen")
      frozen = true;
    else if (a == "--no-lesson")
      noLesson = true;
    else if (a == "-v")
      verbose = true;
    else if (a == "--trace")
      traced = true;
    else if (a == "--pilot")
      piloted = true;
    else if (a == "--every")
      every = true; // a line every frame
    else if (a == "--from-step" && i + 1 < argc)
      fromStep = std::atoi(argv[++i]);
    else if (a == "--pull" && i + 1 < argc)
      pilot.pull = std::atof(argv[++i]);
    else if (n < 4)
      stick[n++] = std::atoi(argv[i]);
  }
  // Sound reads its data from disk (DOS calls): out. The frame starts one
  // at 0x37A74 (0x1D704, with a value from the load).
  oracle::stub(0x1D704);
  // The instructor's speech (a "say" step's 0x17530) loads its clip the
  // same way, through 0x1C0E4: out too; the say routine itself still runs.
  oracle::stub(0x1C0E4);
  // An aborted maneuver (0x54DC0: the step becomes 0x40, the reason 0..8 at
  // +0x4F) calls the manager's method +0x14 (0x4D8DC: a sound, then mode
  // 7, whose message loads resource 0x22B from disk and draws on the
  // panel). Out: the lesson stays in mode 3 with its step at 0x40, which
  // ends the run with the reason.
  oracle::stub(0x4D8DC);
  // The debrief's grading (0x4F2A8) formats coaching lines from string
  // table 0x25C ("rise %d feet", ...) with what the resource loader's thunk
  // 0x407D0 returns: a string from disk. A placeholder instead; the grade's
  // arithmetic doesn't use it.
  std::strcpy(reinterpret_cast<char *>(uintptr_t(kPlaceholder)), "<%d>");
  oracle::stub(0x407D0, kPlaceholder);
  installTrampoline();
  const uint32_t mgr = uint32_t(i32(kManager));
  const uint32_t lesson = uint32_t(at(mgr + kScript));
  const int number = at(mgr + kLessonNumber);
  auto typeOf = [&](int step) {
    return step < 64 ? int(*reinterpret_cast<uint8_t *>(
                           uintptr_t(lesson + kTypes + 64 * number + step)))
                     : -1;
  };
  int steps = 0;
  while (steps < 64 && typeOf(steps) != 0xFF && typeOf(steps) != 0) ++steps;
  for (int s = 0; s < 64; ++s)
    if (typeOf(s) >= 42 && typeOf(s) <= 45) {
      steps = s + 1;
      break;
    }
  // The manager's clock runs on from where the lesson's is.
  int32_t clock = at(lesson + kNow);
  std::printf("manager %#x, lesson object %#x, lesson %d (%d steps), mode %d, "
              "step %d, clock %.4f\n",
              mgr, lesson, number, steps, at(mgr + kMode), at(lesson),
              fx(clock));
  if (fromStep >= 0) {
    at(lesson) = fromStep;
    at(lesson + kStepStarted) = clock;
    for (int s = fromStep; s < 64; ++s) {
      for (uint32_t t : kPenalties) at(mgr + t + 4 * s) = 0;
      for (int k = 0; k < 6; ++k) at(mgr + kReports + 0x100 * k + 4 * s) = -1;
    }
    std::printf("rewound to step %d (type %d)\n", fromStep, typeOf(fromStep));
  }
  setInputs(stick[0], stick[1], stick[2], stick[3]);
  if (traced) {
    sink.reserve(1 << 24);
    oracle::trace(&sink);
  }
  std::vector<double> entered(64, -1);
  int step = -1;
  std::string lastPanel;
  double last[3] = {0, 0, 0};
  bool graded = false;
  for (int f = 0; f < frames; ++f) {
    const int now = at(lesson);
    if (piloted && !frozen) {
      int p = 0, r = 0;
      pilot.fly(typeOf(now), attitude(), fx(i32(0x156BDC)), fx(kFrame), p, r);
      setInputs(p, r, 0, stick[3]);
      lastStick[0] = p, lastStick[1] = r;
    }
    if (!frozen) {
      // The main loop's aircraft step (0x621FD): the flight model's frame
      // (0x36BB4), then the position and velocity out to 0x156BC8 and
      // 0x156BD4 and the attitude matrix to 0x156BA0.
      at(kScratch) = kFrame;
      Regs r;
      r.eax = oracle::live(0x156BC8);
      r.edx = oracle::live(0x156BD4);
      r.ebx = kScratch;
      call(0x60724, r);
      // Then the sample the lesson code reads, as the game adds it.
      at(kScratch + 0x14) = kFrame;
      at(kTimeArg) = kScratch + 0x14;
      Regs h;
      h.eax = mgr + kHistory;
      h.edx = oracle::live(0x156BC8);
      h.ecx = h.ebx = oracle::live(0x156BA0);
      call(kTrampoline, h);
    }
    clock += kFrame;
    at(kScratch + 4) = clock;
    if (!noLesson) {
      Regs r;
      r.eax = mgr;
      r.edx = kScratch + 4;
      r.ebx = 3;
      call(0x4DA98, r);
    }
    const int s = at(lesson);
    if (s < 64 && entered[s] < 0) entered[s] = fx(clock);
    const std::string p = panel(mgr);
    double pen[3];
    for (int k = 0; k < 3; ++k)
      pen[k] = s < 64 ? fx(at(mgr + kPenalties[k] + 4 * s)) : 0;
    const Attitude a = attitude();
    const bool changed =
        s != step || p != lastPanel || every || (verbose && f % 20 == 0);
    if (changed || f == frames - 1)
      std::printf("frame %4d t %7.3f  mode %2d  step %2d (type %2d)  panel "
                  "%-22s  penalties %7.3f %7.3f %7.3f  z %6.1f  pitch %6.1f "
                  "bank %6.1f  %s  %5.1f mph  stick %4d %4d  load %5.2f g\n",
                  f, fx(clock), at(mgr + kMode), s, typeOf(s), p.c_str(),
                  pen[0], pen[1], pen[2], fx(i32(0x156BD0)), a.pitch, a.bank,
                  a.upZ < 0 ? "inv" : "   ", a.speed * 2.232, lastStick[0],
                  lastStick[1], fx(i32(0x1ACA95)) / 9.8);
    if (s < 64) step = s;
    lastPanel = p;
    std::memcpy(last, pen, sizeof pen);
    if (at(mgr + kScore) >= 0) {
      graded = true;
      break;
    }
    if (s >= 64 || at(mgr + kMode) != 3) break;
  }
  std::printf("\nstep  type  entered   penalties (three tables)\n");
  for (int s = std::max(0, fromStep); s < steps; ++s) {
    double sum = 0;
    for (uint32_t t : kPenalties) sum += std::abs(fx(at(mgr + t + 4 * s)));
    if (entered[s] < 0 && sum == 0) continue;
    std::printf("%4d  %4d  %7.2f  ", s, typeOf(s), entered[s]);
    for (uint32_t t : kPenalties)
      std::printf(" %12.6f", fx(at(mgr + t + 4 * s)));
    std::printf("\n");
  }
  if (at(lesson) == 0x40 && !graded)
    std::printf("\nthe maneuver was aborted: reason %d (the lesson object's "
                "+0x4F), at step %d\n",
                at(lesson + 0x4F), step < 64 ? step : -1);
  if (graded)
    std::printf("\nthe game's grade: score %d (shows %.1f), debrief item %d "
                "(penalty %.3f), altitude off the entry %d m, heading %d deg, "
                "extra %d\n",
                at(mgr + kScore), at(mgr + kScore) / 10.0, at(mgr + kDebrief),
                fx(at(mgr + kItemPenalty)), at(mgr + kAltitude),
                at(mgr + kHeading), at(mgr + kExtra));
  else
    std::printf("\nno grade yet (score %d)\n", at(mgr + kScore));
  std::printf("divide errors handled as the game does: %llu\n",
              (unsigned long long)oracle::divideFixes());
}
