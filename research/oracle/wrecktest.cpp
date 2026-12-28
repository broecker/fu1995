// What breaks an aircraft and what becomes of it, the port against the game:
// the frame's checks of load and airspeed (0x3773C to 0x3795C), the turn it
// gets as it breaks (0x7DA34, 0x7D71C), and the parts falling and bouncing
// (0x30E14, 0x30AD8, 0x2FBAC under the step 0x7CCFC), which must agree to the
// bit. The parts here are made up: the game's are in MODELRES.RES, not in a
// dump.
//   wrecktest DUMP.flat [RUNS] [STEPS]
#include "bind.h"
#include "fuengine/Fu1995Wreck.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <random>

namespace {

constexpr int32_t kStep = 0x7AE;
constexpr uint32_t kFrameTime = 0x50000000; // where the routines find it
constexpr uint32_t kMarks = 0x1AA288; // 16 bytes a point; -1000 after a crash

using Wreck = fuengine::fu1995::Wreck<S>;
using Part = fuengine::fu1995::WreckPart<S>;

void frameTime(int32_t raw) {
  *reinterpret_cast<int32_t *>(uintptr_t(kFrameTime)) = raw;
}

void aircraft(int a) {
  oracle::reset();
  Regs r;
  r.eax = uint32_t(a);
  call(0x42CC0, r);
  i32(0x19D5FC) = a;
  i32(0x1AF108) = 0;
  i32(0x19D504) = 0; // not on tow
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fprintf(stderr, "wrecktest DUMP.flat [RUNS] [STEPS]\n");
    return 2;
  }
  oracle::load(argv[1]);
  const int runs = argc > 2 ? std::atoi(argv[2]) : 200;
  const int steps = argc > 3 ? std::atoi(argv[3]) : 400;
  std::mt19937 random(1);
  std::uniform_real_distribution<double> part(-1, 1);
  int bad = 0;

  // The checks: any load and airspeed, high up.
  long broke = 0, checked = 0;
  for (int run = 0; run < 20 * runs; ++run) {
    aircraft(run % 5);
    i32(0x1895F0) = run / 5 % 2; // both strengths
    oracle::stub(0x30E14);       // the wreck, below
    oracle::stub(0x1D704);       // the warning sounds
    for (int k = 0; k < 8; ++k) i32(kMarks + 16 * k) = 0;
    put(kBody + 24, S::from(3000));
    put(0x1ACA95, S::from(250 * part(random)));
    put(0x1AC615, S::from(200 * part(random)));
    auto m = std::make_unique<M>();
    fromMemory(*m);
    const bool port = m->failure() != fuengine::CrashCause::None;
    frameTime(0); // no steps: only the checks
    Regs r;
    r.eax = kFrameTime;
    call(0x36BB4, r);
    const bool game = i32(kMarks) == int32_t(0xFC180000);
    broke += game;
    ++checked;
    if (port != game && bad++ < 5)
      std::printf("run %d: %.2f g, %.1f m/s: the game %s\n", run,
                  m->aero.load.value() / 9.8, m->aero.air[0].value(),
                  game ? "breaks it, the port doesn't" : "leaves it whole");
  }
  std::printf("%ld checks of load and airspeed, %ld broke; %d differ\n",
              checked, broke, bad);

  long turns = 0, compared = 0, hard = 0;
  int turnsDiffer = 0, wrecksDiffer = 0;
  for (int run = 0; run < runs; ++run) {
    aircraft(run % 5);
    double q[4];
    double length = 0;
    for (double &v : q) length += (v = part(random)) * v;
    length = std::sqrt(length);
    for (int j = 0; j < 36; ++j) i32(kBody + 4 * j) = 0;
    const S x = S::from(2300 + 1500 * part(random)),
            y = S::from(-2000 + 1500 * part(random));
    put(kBody, x);
    put(kBody + 12, y);
    put(kBody + 24, gameGround(x, y) + S::from(12 + 11 * part(random)));
    for (int i = 0; i < 3; ++i)
      put(kBody + 12 * i + 4, S::from(60 * part(random)));
    for (int i = 0; i < 4; ++i) {
      put(kBody + 36 + 12 * i, S::from(q[i] / length));
      put(kBody + 40 + 12 * i, S::from(4 * part(random)));
    }

    // The turn it breaks with, either way.
    for (const uint32_t routine : {0x7DA34u, 0x7D71Cu}) {
      for (int i = 0; i < 4; ++i) { // the last sound attitude
        put(0x1AF124 + 8 * i, S::from(0.5 * part(random)));
        put(0x1AF128 + 8 * i, S::from(12 * part(random)));
      }
      auto m = std::make_unique<M>();
      fromMemory(*m);
      for (int i = 0; i < 4; ++i) {
        m->lastGood.q(i).x = fx(0x1AF124 + 8 * i);
        m->lastGood.q(i).v = fx(0x1AF128 + 8 * i);
      }
      std::array<int32_t, 36> kept;
      for (int j = 0; j < 36; ++j) kept[j] = i32(kBody + 4 * j);
      call(routine);
      if (routine == 0x7DA34u)
        m->tumble();
      else
        m->spinApart();
      ++turns;
      for (int i = 0; i < 4; ++i)
        if (m->body.q(i).x != fx(kBody + 36 + 12 * i) ||
            m->body.q(i).v != fx(kBody + 40 + 12 * i)) {
          ++turnsDiffer;
          break;
        }
      if (routine == 0x7D71Cu) // the parts below start from the first
        for (int j = 0; j < 36; ++j) i32(kBody + 4 * j) = kept[j];
    }

    // The parts.
    std::vector<Part> parts(1 + random() % 19);
    i32(0x138EEC) = int32_t(parts.size());
    for (size_t k = 0; k < parts.size(); ++k)
      for (int i = 0; i < 3; ++i) {
        const uint32_t at = 0x188FE4 + 0x28 * uint32_t(k) + 4 * uint32_t(i);
        parts[k].center[i] = S::from((i == 1 ? 5 : 3) * part(random));
        parts[k].halfSize[i] = S::from(1 + part(random));
        put(at + 8, parts[k].center[i]);
        put(at + 0x14, parts[k].halfSize[i]);
      }
    Wreck::V3 at, v;
    Wreck::Q turn, rate;
    for (int i = 0; i < 3; ++i)
      at[i] = fx(kBody + 12 * i), v[i] = fx(kBody + 12 * i + 4);
    for (int i = 0; i < 4; ++i)
      turn[i] = fx(kBody + 36 + 12 * i), rate[i] = fx(kBody + 40 + 12 * i);
    Wreck wreck;
    wreck.ground = gameGround;
    wreck.start(parts, at, v, turn, rate);
    oracle::stub(0x2F4A0); // loads the models
    oracle::stub(0x2F73C); // plays the creaks
    *mem(0x138EF0) = 1;
    call(0x30E14);
    for (int n = 0; n <= steps; ++n) {
      bool same = true;
      for (size_t k = 0; k < parts.size(); ++k) {
        const Wreck::Piece &p = wreck.pieces[k];
        const uint32_t body = kBody + 0x90 * uint32_t(k);
        for (int i = 0; i < 3; ++i)
          same = same && p.x[i] == fx(body + 12 * i) &&
                 p.v[i] == fx(body + 12 * i + 4);
        for (int i = 0; i < 4; ++i)
          same = same && p.q[i] == fx(body + 36 + 12 * i) &&
                 p.dq[i] == fx(body + 40 + 12 * i);
      }
      ++compared;
      if (!same) {
        if (wrecksDiffer++ < 5)
          std::printf("run %d, %zu parts: step %d differs\n", run, parts.size(),
                      n);
        break;
      }
      frameTime(kStep);
      Regs r;
      r.eax = kFrameTime;
      call(0x7CCFC, r);
      wreck.step(S::fromRaw(kStep));
      hard += wreck.struck;
    }
  }
  std::printf("%ld turns as it breaks, %d differ\n"
              "%d wrecks, %ld steps compared, %ld with a hard knock; %d "
              "wrecks differ\n",
              turns, turnsDiffer, runs, compared, hard, wrecksDiffer);
  return bad || turnsDiffer || wrecksDiffer;
}
