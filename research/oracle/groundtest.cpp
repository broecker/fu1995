// The port's undercarriage against the game's (0x662CC): each aircraft is set
// up by the game (0x42CC0) and put near the ground in a random attitude and
// at a random speed, with random controls and brakes, and the game's step
// (0x7CCFC) flies it. From the game's state before each step, compares the
// routine (forces, moments, the body, what touches), then the whole step. A
// few whole steps differ, out of the ground's reach too: a propeller in air
// that hardly moves looks past the end of the arcsine's table, into the code
// after it, and the port doesn't (fufixed/FixMath.h, atan2InTables); and a
// structural failure (0x7D71C) goes on to change the attitude.
//   groundtest DUMP.flat [RUNS] [STEPS]
//   groundtest DUMP.flat --parked    standing with both brakes on for 60 s
//   groundtest DUMP.flat --terrain   the rule between the terrain's points
#include "bind.h"
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <string>

namespace {

constexpr int32_t kStep = 0x7AE;

std::array<int32_t, 36> bodyOf(const M &m) {
  std::array<int32_t, 36> v;
  for (int j = 0; j < 12; ++j) {
    v[3 * j] = m.body.s[j].x.raw();
    v[3 * j + 1] = m.body.s[j].v.raw();
    v[3 * j + 2] = m.body.s[j].a.raw();
  }
  return v;
}

// Between the points of the terrain's grid (12 m) the game takes the plane of
// a triangle; TerrainArea::heightAt does the same.
int terrain() {
  std::mt19937 random(1);
  std::uniform_real_distribution<double> part(0, 1);
  const auto h = [](double x, double y) {
    return gameGround(S::from(x), S::from(y)).value();
  };
  double worst = 0, bilinear = 0;
  for (int n = 0; n < 100000; ++n) {
    const double x = 12 * int(500 * part(random)),
                 y = -12 * int(1 + 380 * part(random));
    const double u = part(random), v = part(random);
    const double a = h(x, y), b = h(x + 12, y), c = h(x, y - 12),
                 d = h(x + 12, y - 12);
    const double plane = u + v < 1 ? a + (b - a) * u + (c - a) * v
                                   : d + (c - d) * (1 - u) + (b - d) * (1 - v);
    const double game = h(x + 12 * u, y - 12 * v);
    worst = std::max(worst, std::abs(plane - game));
    bilinear = std::max(bilinear, std::abs((a + (b - a) * u) * (1 - v) +
                                           (c + (d - c) * u) * v - game));
  }
  std::printf("100000 points: at most %.4f m off by triangles, %.4f m off "
              "bilinear\n",
              worst, bilinear);
  return worst > 0.01;
}

// Each aircraft set down with both brakes on and the lever closed, its
// propeller standing and then turning, flown for 60 s by the game's step and
// by the port's, each from its own last step. They part by a few units where
// the propeller hardly moves the air (above).
int parked() {
  int bad = 0;
  for (int run = 0; run < 10; ++run) {
    const int a = run / 2;
    const bool turning = run % 2 && a != 4;
    oracle::reset();
    Regs r;
    r.eax = uint32_t(a);
    call(0x42CC0, r);
    i32(0x19D5FC) = a;
    for (int j = 0; j < 36; ++j) i32(kBody + 4 * j) = 0;
    const S x = S::from(2300), y = S::from(-2000);
    put(kBody, x);
    put(kBody + 12, y);
    put(kBody + 24, gameGround(x, y) + S::from(1.5));
    put(kBody + 36, S::from(1.0));
    put(kBody + 0x88, S::from(turning ? 60 : 0));
    i32(0x18A194) = i32(0x18A190) = 0;
    i32(0x1396B8) = i32(0x1396B4) = 1;
    i32(0x19D504) = i32(0x1AF108) = i32(0x1AA2FC) = 0;
    auto m = std::make_unique<M>();
    fromMemory(*m);
    int differ = 0;
    const auto speed = [](S u, S v) {
      return std::hypot(u.value(), v.value());
    };
    for (int n = 0; n < 60 * 65536 / kStep; ++n) {
      *reinterpret_cast<int32_t *>(uintptr_t(0x50000000)) = kStep;
      Regs step;
      step.eax = 0x50000000;
      call(0x7CCFC, step);
      m->step(S::fromRaw(kStep));
      const auto port = bodyOf(*m);
      for (int j = 0; j < 33; ++j)
        if (port[j] != i32(kBody + 4 * j)) {
          ++differ;
          break;
        }
    }
    const double game = speed(fx(kBody + 4), fx(kBody + 16)),
                 port = speed(m->body.s[0].v, m->body.s[1].v);
    std::printf("aircraft %d, propeller %s: the game's rolls at %.3f m/s, "
                "%.1f m away; the port's at %.3f m/s; %d steps differ\n",
                a, turning ? "turning" : "standing", game,
                speed(fx(kBody) - x, fx(kBody + 12) - y), port, differ);
    bad += std::abs(game - port) > 0.01;
  }
  return bad != 0;
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fprintf(stderr, "groundtest DUMP.flat [RUNS] [STEPS] | --parked | "
                         "--terrain\n");
    return 2;
  }
  oracle::load(argv[1]);
  if (argc > 2 && std::string(argv[2]) == "--terrain") return terrain();
  if (argc > 2 && std::string(argv[2]) == "--parked") return parked();
  const int runs = argc > 2 ? std::atoi(argv[2]) : 100;
  const int steps = argc > 3 ? std::atoi(argv[3]) : 200;
  std::mt19937 random(1);
  std::uniform_real_distribution<double> part(-1, 1);
  int bad = 0;
  long compared = 0, onGround = 0, points[8] = {}, deep = 0, strikes = 0,
       wholeDiffer = 0, calmDiffer = 0;
  for (int run = 0; run < runs; ++run) {
    oracle::reset();
    Regs r;
    r.eax = uint32_t(run % 5);
    call(0x42CC0, r);
    i32(0x19D5FC) = run % 5;
    // Every fourth run upright and slow, as on a runway; the rest anyhow.
    const bool calm = run % 4 == 0;
    const double wild = calm ? 0.05 : 1;
    const S x = S::from(2300 + 1500 * part(random)),
            y = S::from(-2000 + 1500 * part(random));
    double q[4] = {1, wild * part(random), wild * part(random),
                   wild * part(random)};
    const double length =
        std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int j = 0; j < 36; ++j) i32(kBody + 4 * j) = 0;
    put(kBody, x);
    put(kBody + 12, y);
    put(kBody + 24,
        gameGround(x, y) + S::from(calm ? 1.7 : 2 + 2 * part(random)));
    put(kBody + 4, S::from((calm ? 15 : 40) * part(random)));
    put(kBody + 16, S::from((calm ? 1 : 40) * part(random)));
    put(kBody + 28, S::from((calm ? 1 : 25) * part(random)));
    for (int i = 0; i < 4; ++i)
      put(kBody + 36 + 12 * i, S::from(q[i] / length));
    put(kBody + 0x88, S::from(run % 5 == 4 ? 0 : 150 + 100 * part(random)));
    i32(0x18A194) = int32_t(63 + 63 * part(random)) << 16;
    put(0x18A190, S::from(0.8 * part(random)));
    i32(0x1396B8) = part(random) > 0;
    i32(0x1396B4) = part(random) > 0;
    const bool towed = run / 5 % 2; // for the routine only
    i32(0x1AF108) = 0;
    i32(0x1AA2FC) = 0;
    for (int n = 0; n < steps; ++n) {
      auto m = std::make_unique<M>();
      fromMemory(*m);
      const std::array<int32_t, 36> before = bodyOf(*m);
      for (int j = 0; j < 12; ++j) { // the state the step starts with
        m->eval.x[j] = m->body.s[j].x;
        m->eval.v[j] = m->body.s[j].v;
        put(kEval + 12 * j, m->eval.x[j]);
        put(kEval + 12 * j + 4, m->eval.v[j]);
      }
      const S lever = m->throttle;
      i32(0x1AA2FC) = 0; // as each frame does
      S f[3]{}, t[3]{};
      m->towed = towed;
      i32(0x19D504) = towed ? 100 << 16 : 0;
      m->undercarriage(f, t);
      int32_t *out = reinterpret_cast<int32_t *>(uintptr_t(0x50000040));
      Regs in;
      in.eax = 0, in.edx = 0x50000040, in.ebx = 0x5000004C;
      call(0x662CC, in);
      bool same =
          m->throttle == fx(0x18A194) && m->tooDeep == (i32(0x1AA2FC) != 0);
      for (int i = 0; i < 3; ++i)
        same = same && out[i] == f[i].raw() && out[3 + i] == t[i].raw();
      for (int j = 0; j < 36; ++j)
        same = same && i32(kBody + 4 * j) == bodyOf(*m)[j];
      unsigned marked = 0;
      for (int k = 0; k < 8; ++k) {
        const int32_t mark = i32(0x1AA288 + 16 * k);
        if (mark) marked |= 1u << k;
        if (mark == int32_t(0xF8300000)) ++deep;
      }
      // From the point that went too deep on, all that touch are marked.
      same = same &&
             (m->tooDeep ? (marked & ~m->touching) == 0 : marked == m->sliding);
      ++compared;
      onGround += m->touching != 0;
      strikes += m->noseStruck;
      for (int k = 0; k < 8; ++k) points[k] += m->touching >> k & 1;
      if (!same && bad++ < 3)
        std::printf("run %d, aircraft %d, step %d: the undercarriage differs\n",
                    run, run % 5, n);

      // The whole step, from the same state, not on tow.
      i32(0x19D504) = 0;
      for (int j = 0; j < 36; ++j) i32(kBody + 4 * j) = before[j];
      put(0x18A194, lever);
      i32(0x1AA2FC) = 0;
      auto w = std::make_unique<M>();
      fromMemory(*w);
      *reinterpret_cast<int32_t *>(uintptr_t(0x50000000)) = kStep;
      Regs step;
      step.eax = 0x50000000;
      w->step(S::fromRaw(kStep));
      call(0x7CCFC, step);
      const auto port = bodyOf(*w);
      bool whole = w->crashed == i32(0x1AF108);
      // Not the engine's angle (33): the game adds to it what its stack
      // happened to hold, and nothing reads it.
      for (int j = 0; j < 36; ++j)
        whole = whole && (j == 33 || port[j] == i32(kBody + 4 * j));
      wholeDiffer += !whole;
      if (!whole && w->touching && calm) ++calmDiffer;
      if (i32(0x1AF108)) break;
    }
  }
  std::printf("%ld steps compared, %ld on the ground (tail %ld, mains %ld %ld, "
              "nose %ld, fin %ld, canopy %ld, tips %ld %ld), %ld marks too "
              "deep, %ld with the engine stopped by the nose; %d differ\n"
              "whole steps: %ld differ, %ld of them on the ground in the calm "
              "runs\n",
              compared, onGround, points[0], points[1], points[2], points[3],
              points[4], points[5], points[6], points[7], deep, strikes, bad,
              wholeDiffer, calmDiffer);
  return bad != 0;
}
