// Checks the port (integrator, derivative, aerodynamics, propeller) against
// the game's integrator step (0x7CCFC), step by step from a dump's state:
//   steptest DUMP.flat [STEPS]
// ENGINE_HOOK=1 puts the game's propeller in place of the port's.
#include "bind.h"
#include <cstdio>
#include <cstring>
#include <vector>

int main(int argc, char **argv) {
  const int steps = argc > 2 ? std::atoi(argv[2]) : 200;
  oracle::load(argv[1]);
  const int32_t dt = 0x7AE;
  std::vector<std::array<int32_t, 36>> want;
  int32_t *arg = reinterpret_cast<int32_t *>(uintptr_t(0x50000000));
  for (int n = 0; n < steps; ++n) {
    *arg = dt;
    Regs r;
    r.eax = 0x50000000;
    call(0x7CCFC, r);
    std::array<int32_t, 36> s;
    std::memcpy(s.data(), mem(kBody), sizeof s);
    want.push_back(s);
  }
  oracle::reset();
  M m;
  fromMemory(m);
  int firstBad = -1;
  for (int n = 0; n < steps; ++n) {
    m.step(Fixed16::fromRaw(dt));
    std::array<int32_t, 36> got;
    for (int j = 0; j < 12; ++j) {
      got[3 * j] = m.body.s[j].x.raw();
      got[3 * j + 1] = m.body.s[j].v.raw();
      got[3 * j + 2] = m.body.s[j].a.raw();
    }
    if (got != want[n]) {
      firstBad = n;
      std::printf("step %d differs:\n", n);
      for (int k = 0; k < 36; ++k)
        if (got[k] != want[n][k])
          std::printf("  slot %d %c: port %#x game %#x\n", k / 3, "xva"[k % 3],
                      got[k], want[n][k]);
      break;
    }
  }
  if (firstBad < 0)
    std::printf("%d steps identical; z %.3f m, engine %.2f rad/s\n", steps,
                m.body.s[2].x.value(), m.body.s[11].v.value());
}
