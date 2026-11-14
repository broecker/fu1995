// Runs the game's aerodynamics (0x6F5A0) and the port's on the same state
// and compares every global the port keeps. The engine (0x742FC) and the
// undercarriage (0x662CC) are still the game's, called from the port.
#include "bind.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int main(int argc, char **argv) {
  oracle::load(argv[1]);
  // Set the evaluation state as the integrator would, then run the game's.
  for (int j = 0; j < 12; ++j) {
    i32(kEval + 12 * j) = i32(kBody + 12 * j);
    i32(kEval + 12 * j + 4) = i32(kBody + 12 * j + 4);
  }
  M m;
  fromMemory(m);
  m.atmosphere(m.body.s[2].x);
  put(0x18A16C, m.density);
  put(0x156A90, m.densityRatio);
  std::vector<uint8_t> before(mem(0x1AC500), mem(0x1AC500) + 0x900);
  Regs r;
  r.eax = 0;
  call(0x6F5A0, r);
  M want;
  fromMemory(want);
  readBody(want.body);
  // Now the port, from the same memory.
  oracle::reset();
  for (int j = 0; j < 12; ++j) {
    i32(kEval + 12 * j) = i32(kBody + 12 * j);
    i32(kEval + 12 * j + 4) = i32(kBody + 12 * j + 4);
  }
  M got;
  fromMemory(got);
  got.atmosphere(got.body.s[2].x);
  got.aerodynamics();
  int bad = 0;
  auto wb = aeroBindings(want), gb = aeroBindings(got);
  for (size_t k = 0; k < wb.size(); ++k)
    for (int i = 0; i < wb[k].count; ++i)
      if (wb[k].p[i].raw() != gb[k].p[i].raw() && bad++ < 40)
        std::printf("%-9s[%d] game %#10x %10.4f  port %#10x %10.4f\n",
                    wb[k].name, i, wb[k].p[i].raw(), wb[k].p[i].value(),
                    gb[k].p[i].raw(), gb[k].p[i].value());
  for (int j = 0; j < 12; ++j)
    if (want.body.s[j].a.raw() != got.body.s[j].a.raw() && bad++ < 60)
      std::printf("slot %d a: game %#x port %#x\n", j, want.body.s[j].a.raw(),
                  got.body.s[j].a.raw());
  std::printf("%s: %d differences\n", bad ? "FAIL" : "identical", bad);
}
