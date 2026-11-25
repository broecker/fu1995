// Traces one integrator step (0x7CCFC) on a dump by single-stepping: writes
// the file address of every instruction executed, one per line (hex), for
// research/agg.py and research/dec.py.
//   trace DUMP.flat OUT.txt
#include "oracle.h"
#include <cstdio>
using namespace oracle;
int main(int argc, char **argv) {
  load(argv[1]);
  *reinterpret_cast<int32_t *>(uintptr_t(0x50000000)) = 0x7AE;
  Regs r;
  r.eax = 0x50000000;
  std::vector<uint32_t> t;
  t.reserve(1 << 22);
  trace(&t);
  call(0x7CCFC, r);
  trace(nullptr);
  FILE *f = std::fopen(argv[2], "w");
  for (uint32_t a : t) std::fprintf(f, "%x\n", a);
  std::fclose(f);
  std::printf("%zu instructions\n", t.size());
}
