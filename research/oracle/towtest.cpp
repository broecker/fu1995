// The port's tow rope against the game's (0x11A10 and the end of 0x6F5A0): the
// glider and the tow plane at random places and speeds, one call of the
// aerodynamics each.
//   towtest DUMP.flat [RUNS]
#include "bind.h"
#include <cstdio>
#include <memory>
#include <random>

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fprintf(stderr, "towtest DUMP.flat [RUNS]\n");
    return 2;
  }
  oracle::load(argv[1]);
  const int runs = argc > 2 ? std::atoi(argv[2]) : 10000;
  std::mt19937 random(1);
  std::uniform_real_distribution<double> part(-1, 1);
  int bad = 0, breaks = 0;
  for (int run = 0; run < runs; ++run) {
    oracle::reset();
    Regs r;
    r.eax = 4; // the glider
    call(0x42CC0, r);
    i32(0x19D5FC) = 4;
    for (int j = 0; j < 36; ++j) i32(kBody + 4 * j) = 0;
    double q[4] = {1, 0.4 * part(random), 0.4 * part(random), part(random)};
    const double size =
        std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    const double at[3] = {2300, -2000, 2500};
    double way[3], length = 0;
    for (double &w : way) w = part(random), length += w * w;
    length = (run % 3 ? 50 + 10 * part(random) : 150 * std::abs(part(random))) /
             std::sqrt(length);
    for (int j = 0; j < 3; ++j) {
      const double v = 30 * part(random);
      put(kBody + 12 * j, S::from(at[j]));
      put(kBody + 12 * j + 4, S::from(v));
      // The tow plane: its place and speed.
      const uint32_t plane = uint32_t(i32(0x1AA180));
      *reinterpret_cast<int32_t *>(uintptr_t(plane + 0xCF + 4 * j)) =
          S::from(at[j] + length * way[j]).raw();
      *reinterpret_cast<int32_t *>(uintptr_t(plane + 0xFF + 4 * j)) =
          S::from(v + (run % 2 ? 0.5 : 5) * part(random)).raw();
    }
    for (int j = 0; j < 4; ++j) put(kBody + 36 + 12 * j, S::from(q[j] / size));
    for (int j = 0; j < 12; ++j) {
      i32(kEval + 12 * j) = i32(kBody + 12 * j);
      i32(kEval + 12 * j + 4) = i32(kBody + 12 * j + 4);
    }
    i32(0x19D504) = 100 << 16;
    i32(0x19D508) = 0;
    auto m = std::make_unique<M>();
    fromMemory(*m);
    m->towed = true;
    for (int j = 0; j < 3; ++j) {
      const uint32_t plane = uint32_t(i32(0x1AA180));
      m->towAt[j] = S::fromRaw(
          *reinterpret_cast<int32_t *>(uintptr_t(plane + 0xCF + 4 * j)));
      m->towSpeed[j] = S::fromRaw(
          *reinterpret_cast<int32_t *>(uintptr_t(plane + 0xFF + 4 * j)));
    }
    m->atmosphere(m->body.s[2].x);
    put(0x18A16C, m->density);
    put(0x156A90, m->densityRatio);
    Regs step;
    step.eax = 0;
    call(0x6F5A0, step);
    m->aerodynamics();
    const bool broke = i32(0x19D508) == 100;
    bool same = broke == !m->towed;
    for (int j = 0; j < 3; ++j)
      same = same && m->force[j].raw() == i32(0x1ACA89 + 4 * j) &&
             m->omegaDot[j].raw() == i32(0x1AC69D + 4 * j);
    breaks += broke;
    if (!same && ++bad <= 5)
      std::printf("run %d: force %.4f %.4f %.4f, the game's %.4f %.4f %.4f; "
                  "broke %d, the game's %d\n",
                  run, m->force[0].value(), m->force[1].value(),
                  m->force[2].value(), fx(0x1ACA89).value(),
                  fx(0x1ACA8D).value(), fx(0x1ACA91).value(), !m->towed, broke);
  }
  std::printf("%d of %d differ; the rope broke in %d\n", bad, runs, breaks);
  return bad != 0;
}
