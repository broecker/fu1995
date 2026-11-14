// Writes the parameters file for the fu1995 flight engine from a DOSBox
// memory dump of the player's own game (MEMDUMPBIN ds:0 2000000, made flat
// with research/flat.py). For each aircraft it runs the game's own set-up
// (0x42CC0) natively and reads what it set. The file is the player's: it
// holds numbers from their copy of the game and is not to be committed.
//
//   fu1995_params DUMP.flat OUT.params
#include "fuengine/Fu1995Params.h"
#include "oracle.h"

#include <cstdio>
#include <cstring>
#include <vector>

using namespace oracle;
using fuengine::Fixed16;

int main(int argc, char **argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: fu1995_params DUMP.flat OUT.params\n");
    return 2;
  }
  load(argv[1]);
  std::FILE *out = std::fopen(argv[2], "wb");
  if (!out) {
    std::perror(argv[2]);
    return 1;
  }
  const int32_t count = 5;
  std::fwrite("FU1995P1", 1, 8, out);
  std::fwrite(&count, 4, 1, out);
  for (int32_t aircraft = 0; aircraft < count; ++aircraft) {
    reset();
    Regs in;
    in.eax = uint32_t(aircraft);
    call(0x42CC0, in); // the game's set-up of the aircraft
    std::vector<int32_t> values;
    fuengine::fu1995::Parameters<Fixed16> p;
    fuengine::fu1995::forEachParameter(
        p, [&](const char *name, Fixed16 *, int n, uint32_t address) {
          if (!std::strcmp(name, "limits")) address = 0x19D600 + 12 * aircraft;
          for (int i = 0; i < n; ++i) values.push_back(i32(address + 4 * i));
        });
    const int32_t n = int32_t(values.size());
    std::fwrite(&aircraft, 4, 1, out);
    std::fwrite(&n, 4, 1, out);
    std::fwrite(values.data(), 4, values.size(), out);
    std::printf("aircraft %d: %d values, mass %.1f\n", aircraft, n,
                65536.0 / i32(0x1AD930 + 0x54));
  }
  std::fclose(out);
}
