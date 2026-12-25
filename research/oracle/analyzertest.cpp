// The fu1995 lesson analyzer (src/instructor/Fu1995Analyzer) against the
// game's own lesson code, on the same flights. The port of the flight model
// flies a lesson from its first step with the probe pilot set differently
// each run; every frame the game's code runs on its own samples, and the
// analyzer on the AircraftState the fu1995 engine publishes of the same
// state, as a host feeds it. So this measures what the analyzer's input
// costs (float axes, the roll rate from the body rates, the acceleration
// from the load) on top of the checks, which checktest compares to the bit:
// the steps, the panel, the aborts, the penalties and the grade.
//
//   analyzertest DUMP.flat [RUNS] [FRAMES] [--lesson N] [--lower M]
//                [--seed S] [--run K] [-v]
//
// --run K flies only run K (the same flight as in a full set).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fuengine/Fu1995Engine.h"
#include "fuinstructor/Fu1995Analyzer.h"
#include "lesson.h"

using namespace lesson;
using fuinstructor::Fu1995Analyzer;
using Status = fuinstructor::LessonProgress::Status;

namespace {

// The lesson object's weights and score items (16.16; an item per step).
constexpr uint32_t kWeights = 0x59C3, kScoreItems = 0x7CC3;

std::shared_ptr<fuview::LessonScript> scriptOf(const Lesson &ls) {
  auto script = std::make_shared<fuview::LessonScript>();
  script->minAltitude = ls.altitude();
  for (int s = 0; s <= ls.last(); ++s) {
    fuview::LessonSegment g;
    g.type = uint8_t(ls.type(s));
    g.param = ls.param(s);
    g.value = ls.value(s);
    g.option = ls.option(s);
    g.weight = at(ls.object + kWeights + 256 * ls.number + 4 * s);
    g.score = at(ls.object + kScoreItems + 256 * ls.number + 4 * s);
    script->segments.push_back(g);
  }
  return script;
}

struct Totals {
  long frames = 0, sameStep = 0, samePanel = 0;
  long entries = 0, entriesSameFrame = 0, entriesWithin2 = 0;
  long graded = 0, sameScore = 0, scoreWithin2 = 0, sameDebrief = 0;
  long aborts = 0, sameAborts = 0, notGraded = 0;
  double penaltyDiff = 0, penaltyMax = 0;
  long penaltySteps = 0;
  std::map<int, int> scoreDiffs;
};

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fprintf(stderr, "analyzertest DUMP.flat [RUNS] [FRAMES] [--lesson N]"
                         " [--lower M] [--seed S] [-v]\n");
    return 2;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  int runs = 20, frames = 2500, n = 0, lessonNumber = -1, only = -1;
  double lower = 0;
  uint64_t seed = 1;
  bool verbose = false;
  for (int i = 2; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--lower" && i + 1 < argc)
      lower = std::atof(argv[++i]);
    else if (a == "--lesson" && i + 1 < argc)
      lessonNumber = std::atoi(argv[++i]);
    else if (a == "--run" && i + 1 < argc)
      only = std::atoi(argv[++i]);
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
  Totals tot;
  bool fresh = true;
  for (int run = 0; run < runs; ++run) {
    if (only >= 0 && run != only) continue;
    if (!fresh) oracle::reset();
    fresh = false;
    stubDisk();
    if (lessonNumber >= 0)
      at(uint32_t(oracle::i32(kManager)) + kLessonNumber) = lessonNumber;
    Flight flight(true);
    const Lesson &ls = flight.lesson;
    if (lower > 0) {
      flight.model->body.s[2].x -= S::from(lower);
      writeState(*flight.model);
    }
    // The lesson from its first step, as the lesson's start leaves it.
    ls.rewind(0);
    at(ls.object + 0x4) = -1;    // no line said
    at(ls.object + 0x3F) = 0;    // no remark
    at(ls.mgr + 0x1B5B) = -9999; // the exit not taken
    at(ls.mgr + 0x1B4B) = -9999;
    at(ls.mgr + kScore) = -1;

    Fu1995Analyzer analyzer;
    fuinstructor::LessonSetup setup;
    setup.lesson = ls.number;
    setup.script = scriptOf(ls);
    setup.flyer = fuinstructor::LessonSetup::Flyer::Student;
    setup.highestGround = float(at(uint32_t(oracle::i32(0x1AA17C)) + 0x13C));
    setup.altimeterOffset = oracle::i32(0x19E04C) / 65536.f;
    if (run) oracle::i32(0x13B860) = int32_t(seed * 7919 + run); // rand()'s
    setup.seed = uint32_t(oracle::i32(0x13B860));
    analyzer.reset(setup);

    Pilot pilot;
    pilot.seed = seed * 7919 + run;
    if (run) { // as checktest's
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
    std::map<int, int> gameEntered, portEntered; // step -> frame
    int last = ls.step();
    gameEntered[last] = portEntered[last] = 0;
    std::string ending = "frames out";
    int gameScore = -1, gameDebrief = -1, waited = -1;
    int gameAbort = -1, gameAbortStep = -1, abortWait = -1;
    for (int f = 0; f < frames; ++f) {
      int p = 0, r = 0, y = 0, lever = 127;
      pilot.fly(ls, attitude(), real(oracle::i32(0x156BDC)), real(kFrame), p, r,
                y, lever);
      setInputs(p, r, y, lever);
      const int before = ls.step();
      flight.aircraft();
      flight.manager();
      const int step = ls.step();
      fuengine::AircraftState state;
      fuengine::Fu1995Engine::stateOf(*flight.model, state);
      state.time = real(at(ls.object + kNow));
      analyzer.update(state, {});
      const auto &progress = analyzer.progress();

      for (const auto &e : analyzer.events())
        if (e.kind == fuinstructor::LessonEvent::Kind::Step &&
            !portEntered.count(e.step))
          portEntered[e.step] = f;
      if (step != before && step != 0x40 && !gameEntered.count(step))
        gameEntered[step] = f;
      // The game's chain of steps within a frame: those between count too.
      for (int s = before + 1; s < step && step != 0x40; ++s)
        if (!gameEntered.count(s)) gameEntered[s] = f;

      ++tot.frames;
      const bool running = progress.status == Status::Running;
      if (running || step == progress.step)
        tot.sameStep += step == progress.step;
      bool panel = true;
      for (int k = 0; k < 6; ++k)
        panel =
            panel && at(ls.mgr + kPanel + kItems + 4 * k) == progress.panel[k];
      tot.samePanel += panel;
      if (verbose && (step != progress.step || !panel))
        std::printf("  run %d frame %d: step %d (game) %d (analyzer)%s\n", run,
                    f, step, progress.step, panel ? "" : ", panel differs");

      // An abort, which the manager then follows with its abort screen (a
      // mode of its own) or a restart.
      // (A frame apart, as a step change may be: up to 20 frames' wait for
      // the other.)
      // The game's abort: step 0x40, or the manager's restart or retry right
      // after it (a step back), the reason kept.
      if ((step == 0x40 || step < before) && gameAbort < 0)
        gameAbort = at(ls.object + 0x4F), gameAbortStep = before;
      const bool gameAborted = gameAbort >= 0;
      const bool portAborted = progress.status == Status::Aborted;
      if (!gameAborted && !portAborted && at(ls.mgr + kMode) != 3) {
        ending = "crashed";
        break;
      }
      if (!gameAborted && !portAborted && step < before) {
        ending = "the game restarted";
        break;
      }
      if (gameAborted || portAborted) {
        if (abortWait < 0) abortWait = 0;
        if (!(gameAborted && portAborted) && ++abortWait <= 20) continue;
        ++tot.aborts;
        const int reason = gameAbort;
        const bool same = gameAborted && portAborted &&
                          analyzer.checks().abortReason == reason;
        tot.sameAborts += same;
        char text[128];
        std::snprintf(text, sizeof text,
                      "aborted: the game %s (step %d, reason %d), the "
                      "analyzer %s (step %d, reason %d)",
                      gameAborted ? "yes" : "no", gameAbortStep, reason,
                      portAborted ? "yes" : "no", progress.step,
                      analyzer.checks().abortReason);
        ending = same ? "aborted, both" : text;
        break;
      }
      // The debrief: the grades, once both have one (the game's stays as it
      // was on its first frame; a step change a frame apart may put one
      // ahead of the other).
      const int score = at(ls.mgr + kScore);
      if (score >= 0 && gameScore < 0)
        gameScore = score, gameDebrief = at(ls.mgr + kDebrief);
      const bool ended = progress.status == Status::Ended;
      if (gameScore >= 0 || ended) {
        if (waited < 0) waited = 0;
        if ((gameScore < 0 || !ended) && ++waited <= 20) continue;
        const auto grade = analyzer.grade();
        ending = "debrief";
        if (gameScore >= 0 && grade) {
          ++tot.graded;
          const int d = grade->score - gameScore;
          ++tot.scoreDiffs[d];
          tot.sameScore += d == 0;
          tot.scoreWithin2 += std::abs(d) <= 2;
          tot.sameDebrief += grade->debrief == gameDebrief;
          char text[96];
          std::snprintf(text, sizeof text,
                        "debrief: score %d (game) %d (analyzer)", gameScore,
                        grade->score);
          ending = text;
          for (int s = 0; s < ls.last(); ++s) {
            double game = 0;
            for (uint32_t t : kPenalties) game += real(at(ls.mgr + t + 4 * s));
            const double diff = std::abs(game - analyzer.penalty(s));
            tot.penaltyDiff += diff;
            tot.penaltyMax = std::max(tot.penaltyMax, diff);
            ++tot.penaltySteps;
          }
        } else {
          ++tot.notGraded;
        }
        break;
      }
      if (progress.status == Status::Unsupported) {
        ending = "at a step type the analyzer can't follow";
        break;
      }
      last = step;
    }
    for (auto [s, f] : gameEntered) {
      if (!portEntered.count(s)) continue;
      ++tot.entries;
      tot.entriesSameFrame += portEntered[s] == f;
      tot.entriesWithin2 += std::abs(portEntered[s] - f) <= 2;
    }
    std::printf("run %2d: %s\n", run, ending.c_str());
  }

  auto pc = [](long a, long b) { return b ? 100.0 * a / b : 100.0; };
  std::printf("\nframes %ld: on the same step %.2f%%, the same panel %.2f%%\n",
              tot.frames, pc(tot.sameStep, tot.frames),
              pc(tot.samePanel, tot.frames));
  std::printf("steps entered by both %ld: in the same frame %.2f%%, within 2 "
              "frames %.2f%%\n",
              tot.entries, pc(tot.entriesSameFrame, tot.entries),
              pc(tot.entriesWithin2, tot.entries));
  std::printf("aborts %ld: by both, for the same reason, %ld\n", tot.aborts,
              tot.sameAborts);
  std::printf("graded by both %ld (not by the analyzer %ld): the same score "
              "%ld, within 2 %ld, the same debrief line %ld\n",
              tot.graded, tot.notGraded, tot.sameScore, tot.scoreWithin2,
              tot.sameDebrief);
  std::printf("score differences (analyzer - game):");
  for (auto [d, count] : tot.scoreDiffs) std::printf(" %+d: %d", d, count);
  std::printf("\nstep penalties: mean |difference| %.3f, largest %.3f\n",
              tot.penaltySteps ? tot.penaltyDiff / tot.penaltySteps : 0.0,
              tot.penaltyMax);
  return 0;
}
