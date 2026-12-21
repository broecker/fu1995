// The debrief's grade: the game's routines against fuview::gradeLesson, on
// random penalties, extra points off and exits, for every lesson the dump's
// lesson object holds. 0x4F2A8 grades debrief types 42-44 (eax the
// manager, edx the heading, ebx the altitude, whole degrees and metres);
// 0x4F09C type 45 (edx the heading alone). Both sum the penalties in
// 0x4F750. From a dump taken in a lesson (the manager at [0x1AA158]).
//   gradetest DUMP.flat [TRIALS]
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>

#include "fuview/FuLessons.h"
#include "oracle.h"

using oracle::call;
using oracle::i32;
using oracle::Regs;

namespace {

constexpr uint32_t kManager = 0x1AA158;
constexpr uint32_t kScript = 0xC1B, kLessonNumber = 0x190;
constexpr uint32_t kPenalties[3] = {0x1823, 0x1923, 0x1A23};
constexpr uint32_t kScore = 0x1B4F, kDebrief = 0x1B53, kItemPenalty = 0x1B57,
                   kAltitude = 0x1B5B, kHeading = 0x1B4B, kExtra = 0xC1F;
// The lesson object's tables for lesson n: types at +0x9F + 64 n (bytes),
// weights at +0x59C3 + 256 n and score items at +0x7CC3 + 256 n (dwords),
// the steps before the debrief at +0x58AB + 4 n.
constexpr uint32_t kTypes = 0x9F, kWeights = 0x59C3, kItems = 0x7CC3,
                   kSteps = 0x58AB;
constexpr uint32_t kScratch = 0x50000000;
constexpr uint32_t kPlaceholder = kScratch + 0x200;

int32_t &at(uint32_t linear) {
  return *reinterpret_cast<int32_t *>(uintptr_t(linear));
}
uint8_t byteAt(uint32_t linear) {
  return *reinterpret_cast<uint8_t *>(uintptr_t(linear));
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fprintf(stderr, "gradetest DUMP.flat [TRIALS]\n");
    return 2;
  }
  oracle::load(argv[1]);
  const int trials = argc > 2 ? std::atoi(argv[2]) : 2000;
  // Sound, speech and resources come from disk: out (see lessontest).
  oracle::stub(0x1D704);
  oracle::stub(0x1C0E4);
  std::strcpy(reinterpret_cast<char *>(uintptr_t(kPlaceholder)), "<%d>");
  oracle::stub(0x407D0, kPlaceholder);
  const uint32_t mgr = uint32_t(i32(kManager));
  const uint32_t lesson = uint32_t(at(mgr + kScript));
  const int dumpLesson = at(mgr + kLessonNumber);
  std::mt19937 rng(1995);
  auto uniform = [&](int lo, int hi) {
    return std::uniform_int_distribution<int>(lo, hi)(rng);
  };
  int compared = 0, differ = 0, shown = 0;
  int scoreDiffers = 0, debriefDiffers = 0, penaltyDiffers = 0;
  int perType[46] = {};
  for (int t = 0; t < trials; ++t) {
    const int n = t % fuview::LessonLibrary::kLessons;
    const int steps = at(lesson + kSteps + 4 * n);
    if (steps <= 0 || steps >= 63) continue;
    const int debriefType = byteAt(lesson + kTypes + 64 * n + steps);
    if (debriefType < 42 || debriefType > 45) continue;
    at(mgr + kLessonNumber) = n;
    // The lesson as gradeLesson takes it: the steps, then the debrief.
    fuview::LessonScript script;
    for (int i = 0; i <= steps; ++i) {
      fuview::LessonSegment g;
      g.type = byteAt(lesson + kTypes + 64 * n + i);
      if (i < steps) {
        g.weight = at(lesson + kWeights + 256 * n + 4 * i);
        g.score = at(lesson + kItems + 256 * n + 4 * i);
      }
      script.segments.push_back(g);
    }
    // Random penalties: often none, else up to 60, in 16.16.
    std::vector<double> sums(steps, 0.0);
    for (int i = 0; i < 64; ++i)
      for (uint32_t table : kPenalties) {
        const int32_t raw = uniform(0, 2) == 0 ? 0 : uniform(0, 60 << 16);
        at(mgr + table + 4 * i) = raw;
        if (i < steps) sums[i] += raw / 65536.0;
      }
    const int extra = uniform(0, 3) == 0 ? uniform(0, 30) : 0;
    const int altitude = uniform(-400, 400), heading = uniform(-45, 45);
    at(mgr + kExtra) = extra;
    at(mgr + kAltitude) = at(mgr + kHeading) = -9999;
    at(mgr + kItemPenalty) = 0;
    at(mgr + kDebrief) = -1;
    at(mgr + kScore) = -1;
    Regs r;
    r.eax = mgr;
    r.edx = uint32_t(heading);
    r.ebx = uint32_t(altitude);
    call(debriefType == 45 ? 0x4F09C : 0x4F2A8, r);
    const int score = at(mgr + kScore), debrief = at(mgr + kDebrief);
    const double itemPenalty = at(mgr + kItemPenalty) / 65536.0;
    const fuview::LessonGrade g =
        fuview::gradeLesson(script, sums, extra, altitude, heading);
    const double portPenalty =
        g.debrief >= 0 && g.debrief < 32 ? g.items[g.debrief] : -1;
    ++compared;
    ++perType[debriefType];
    const bool same = g.score == score && g.debrief == debrief &&
                      (debrief >= 100 || std::abs(portPenalty - itemPenalty) <
                                             0.5 / 65536 + 1e-9);
    scoreDiffers += g.score != score;
    debriefDiffers += g.debrief != debrief;
    penaltyDiffers += debrief < 100 && g.debrief == debrief &&
                      std::abs(portPenalty - itemPenalty) >= 0.5 / 65536 + 1e-9;
    if (!same && ++differ <= 8) {
      ++shown;
      std::printf("lesson %2d (debrief %d): game score %d item %d penalty "
                  "%.6f | port %d item %d penalty %.6f  (altitude %d, heading "
                  "%d, extra %d)\n",
                  n, debriefType, score, debrief, itemPenalty, g.score,
                  g.debrief, portPenalty, altitude, heading, extra);
    }
  }
  at(mgr + kLessonNumber) = dumpLesson;
  std::printf("%d grades compared (debrief 42: %d, 43: %d, 44: %d, 45: %d), "
              "%d differ: score %d, debrief %d, its penalty %d\n",
              compared, perType[42], perType[43], perType[44], perType[45],
              differ, scoreDiffers, debriefDiffers, penaltyDiffers);
  return differ != 0;
}
