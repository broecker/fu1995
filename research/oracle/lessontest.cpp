// The lesson code, run by the game itself: from a dump taken in a lesson
// while the student flies (the manager's mode 3), each frame the aircraft
// step (0x60724: the flight model) with the stick held, then the manager's frame
// (0x4DA98: the lesson object's tracking, the panel, the mode's handler,
// which runs the script's interpreter at 0x545E0). Prints the step, the
// panel and the penalties as they change.
//   lessontest DUMP.flat FRAMES [PITCH ROLL YAW LEVER] [--frozen]
// --frozen: the aircraft stays as it is (no flight model), to see what the
// lesson code does on its own.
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
constexpr uint32_t kClock = 0x1AA140;   // the game's clock, 16.16 s
constexpr uint32_t kMode = 0x1B3F, kScript = 0xC1B, kPanel = 0x5A5;
constexpr uint32_t kItems = 0x5D0, kReports = 0x1223;
constexpr uint32_t kPenalties[3] = {0x1823, 0x1923, 0x1A23};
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

} // namespace

int main(int argc, char **argv) {
  if (argc < 3) {
    std::fprintf(stderr, "lessontest DUMP.flat FRAMES [PITCH ROLL YAW LEVER] "
                         "[--frozen]\n");
    return 2;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0); // a fault ends it without a flush
  oracle::load(argv[1]);
  const int frames = std::atoi(argv[2]);
  bool frozen = false, noLesson = false, traced = false, verbose = false;
  std::vector<uint32_t> sink;
  int stick[4] = {0, 0, 0, 127};
  int n = 0;
  for (int i = 3; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--frozen"))
      frozen = true;
    else if (!std::strcmp(argv[i], "--no-lesson"))
      noLesson = true;
    else if (!std::strcmp(argv[i], "-v"))
      verbose = true; // a line every second
    else if (!std::strcmp(argv[i], "--trace"))
      traced = true; // on a fault: oracle-fault-trace.txt
    else if (n < 4)
      stick[n++] = std::atoi(argv[i]);
  }
  // Sound reads its data from disk (DOS calls): out. The frame starts one
  // at 0x37A74 (0x1D704, with a value from the load).
  oracle::stub(0x1D704);
  installTrampoline();
  const uint32_t mgr = uint32_t(i32(kManager));
  const uint32_t lesson = uint32_t(at(mgr + kScript));
  std::printf("manager %#x, lesson object %#x, mode %d, step %d, clock %.4f, "
              "lesson's now %.4f\n",
              mgr, lesson, at(mgr + kMode), at(lesson), fx(i32(kClock)),
              fx(at(lesson + 0x3B)));
  setInputs(stick[0], stick[1], stick[2], stick[3]);
  if (traced) {
    sink.reserve(1 << 24);
    oracle::trace(&sink);
  }
  // The manager's clock runs on from where the lesson's is (the global at
  // kClock is something else).
  int32_t clock = at(lesson + 0x3B);
  int step = -1;
  std::string lastPanel;
  double last[3] = {0, 0, 0};
  for (int f = 0; f < frames; ++f) {
    if (!frozen) {
      // The main loop's aircraft step (0x621FD): the flight model's frame
      // (0x36BB4), then the position and velocity out to 0x156BC8 and
      // 0x156BD4 and the attitude matrix to 0x156BA0.
      at(kScratch) = 0x0CCD; // the frame's time: 0.05 s
      Regs r;
      r.eax = oracle::live(0x156BC8);
      r.edx = oracle::live(0x156BD4);
      r.ebx = kScratch;
      call(0x60724, r);
      // Then the sample the lesson code reads, as the game adds it.
      at(kScratch + 0x14) = 0x0CCD;
      at(kTimeArg) = kScratch + 0x14;
      Regs h;
      h.eax = mgr + kHistory;
      h.edx = oracle::live(0x156BC8);
      h.ecx = h.ebx = oracle::live(0x156BA0);
      call(kTrampoline, h);
    }
    clock += 0x0CCD;
    at(kScratch + 4) = clock;
    if (!noLesson) {
      Regs r;
      r.eax = mgr;
      r.edx = kScratch + 4;
      r.ebx = 3;
      call(0x4DA98, r);
    }
    const int now = at(lesson);
    const std::string p = panel(mgr);
    double pen[3];
    for (int k = 0; k < 3; ++k)
      pen[k] = now < 64 ? fx(at(mgr + kPenalties[k] + 4 * now)) : 0;
    const bool changed = now != step || p != lastPanel ||
                         std::memcmp(pen, last, sizeof pen) != 0;
    // The nose's pitch from the body's quaternion (slots 3-6; body x aft).
    const double q0 = fx(i32(0x189628 + 36)), q1 = fx(i32(0x189628 + 48)),
                 q2 = fx(i32(0x189628 + 60)), q3 = fx(i32(0x189628 + 72));
    const double noseZ = -2 * (q1 * q3 - q0 * q2);
    const double pitch =
        std::asin(std::max(-1.0, std::min(1.0, noseZ))) * 57.29578;
    if (verbose && f % 20 == 0) {
      // The global matrix (0x156BA0) and the player's object in the world
      // ([lesson + 0x63] + 0x1D4 + index [+0x53C] * 0x68; matrix at +0x14).
      const uint32_t world = uint32_t(at(lesson + 0x63));
      const uint32_t obj = world + 0x1D4 + at(world + 0x53C) * 0x68;
      std::printf("    global m[0..2] %.3f %.3f %.3f  pos z %.1f | object "
                  "m %.3f %.3f %.3f  z %.1f  (world %#x, index %d)\n",
                  fx(i32(0x156BA0)), fx(i32(0x156BA4)), fx(i32(0x156BA8)),
                  fx(i32(0x156BD0)), fx(at(obj + 0x14)), fx(at(obj + 0x18)),
                  fx(at(obj + 0x1C)), fx(at(obj + 0x40)), world,
                  at(world + 0x53C));
    }
    if (changed || f == frames - 1 || (verbose && f % 20 == 0))
      std::printf("frame %4d t %7.3f  mode %2d  step %2d  panel %-24s  "
                  "penalties %8.3f %8.3f %8.3f  z %.1f  pitch %.1f\n",
                  f, fx(clock), at(mgr + kMode), now, p.c_str(), pen[0], pen[1],
                  pen[2], fx(i32(0x189628 + 8 * 0 + 0x18)), pitch);
    step = now, lastPanel = p;
    std::memcpy(last, pen, sizeof pen);
    if (now >= 64) break;
  }
  std::printf("divide errors handled as the game does: %llu\n",
              (unsigned long long)oracle::divideFixes());
}
