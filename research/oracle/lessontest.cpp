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
//   --engine       fly with the port of the flight model (src/engine)
//                  instead of the game's: each frame the port's state is
//                  written into the game's memory, and the rest of the
//                  aircraft step and the lesson code run on it
//   --frozen       the aircraft stays as it is (no flight model)
//   --no-lesson    the flight model only
//   -v             a line every second
//   --trace        on a fault, write what ran to oracle-fault-trace.txt
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "lesson.h"

using namespace lesson;

namespace {

// The panel's six items.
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
                         "[--pilot] [--from-step N] [--pull P] [--frozen] "
                         "[--no-lesson] [-v] [--trace]\n");
    return 2;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0); // a fault ends it without a flush
  oracle::load(argv[1]);
  const int frames = std::atoi(argv[2]);
  bool frozen = false, noLesson = false, traced = false, verbose = false;
  bool piloted = false, every = false, engine = false;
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
    else if (a == "--engine")
      engine = true;
    else if (a == "--every")
      every = true; // a line every frame
    else if (a == "--from-step" && i + 1 < argc)
      fromStep = std::atoi(argv[++i]);
    else if (a == "--pull" && i + 1 < argc)
      pilot.pull = std::atof(argv[++i]);
    else if (n < 4)
      stick[n++] = std::atoi(argv[i]);
  }
  stubDisk();
  Flight flight(engine);
  const Lesson &ls = flight.lesson;
  const uint32_t mgr = ls.mgr, lesson = ls.object;
  const int number = ls.number, steps = ls.steps;
  auto typeOf = [&](int step) { return ls.type(step); };
  // The manager's clock runs on from where the lesson's is.
  int32_t &clock = flight.clock;
  std::printf("manager %#x, lesson object %#x, lesson %d (%d steps), mode %d, "
              "step %d, clock %.4f\n",
              mgr, lesson, number, steps, at(mgr + kMode), at(lesson),
              real(clock));
  if (fromStep >= 0) {
    ls.rewind(fromStep);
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
      int p = 0, r = 0, y = 0, lever = 127;
      pilot.fly(ls, attitude(), real(oracle::i32(0x156BDC)), real(kFrame), p, r,
                y, lever);
      setInputs(p, r, y, std::min(lever, stick[3]));
      lastStick[0] = p, lastStick[1] = r;
    }
    if (!frozen) flight.aircraft();
    if (noLesson)
      clock += kFrame;
    else
      flight.manager();
    const int s = at(lesson);
    if (s < 64 && entered[s] < 0) entered[s] = real(clock);
    const std::string p = panel(mgr);
    double pen[3];
    for (int k = 0; k < 3; ++k)
      pen[k] = s < 64 ? real(at(mgr + kPenalties[k] + 4 * s)) : 0;
    const Attitude a = attitude();
    const bool changed =
        s != step || p != lastPanel || every || (verbose && f % 20 == 0);
    if (changed || f == frames - 1)
      std::printf("frame %4d t %7.3f  mode %2d  step %2d (type %2d)  panel "
                  "%-22s  penalties %7.3f %7.3f %7.3f  z %6.1f  pitch %6.1f "
                  "bank %6.1f  %s  %5.1f mph  stick %4d %4d  load %5.2f g\n",
                  f, real(clock), at(mgr + kMode), s, typeOf(s), p.c_str(),
                  pen[0], pen[1], pen[2], real(oracle::i32(0x156BD0)), a.pitch,
                  a.bank, a.upZ < 0 ? "inv" : "   ", a.speed * 2.232,
                  lastStick[0], lastStick[1],
                  real(oracle::i32(0x1ACA95)) / 9.8);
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
    for (uint32_t t : kPenalties) sum += std::abs(real(at(mgr + t + 4 * s)));
    if (entered[s] < 0 && sum == 0) continue;
    std::printf("%4d  %4d  %7.2f  ", s, typeOf(s), entered[s]);
    for (uint32_t t : kPenalties)
      std::printf(" %12.6f", real(at(mgr + t + 4 * s)));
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
                real(at(mgr + kItemPenalty)), at(mgr + kAltitude),
                at(mgr + kHeading), at(mgr + kExtra));
  else
    std::printf("\nno grade yet (score %d)\n", at(mgr + kScore));
  std::printf("divide errors handled as the game does: %llu\n",
              (unsigned long long)oracle::divideFixes());
}
