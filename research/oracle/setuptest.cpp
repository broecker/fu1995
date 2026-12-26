// The port of the aircraft's set-up (fuengine/Fu1995SetUp.h) against the
// game's own (0x42CC0): every parameter of the five aircraft. The port
// follows the code in the dump, as it does the one in FLIGHT.EXE.
//
//   setuptest DUMP.flat
#include "fuengine/Fu1995Params.h"
#include "fuengine/Fu1995SetUp.h"
#include "oracle.h"

#include <cstdio>
#include <cstring>

using namespace oracle;

int main(int argc, char **argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: setuptest DUMP.flat\n");
    return 2;
  }
  load(argv[1]);
  const fuengine::fu1995::GameCode code{[](uint32_t address, size_t size) {
                                          return fuview::ByteView(mem(address),
                                                                  size);
                                        },
                                        kDataShift};
  int compared = 0, different = 0;
  for (const fuview::Aircraft aircraft : fuview::kAllAircraft) {
    const uint32_t index = uint32_t(fuview::aircraftIndex(aircraft));
    reset();
    const auto port = fuengine::fu1995::setUp(code, aircraft);
    Regs in;
    in.eax = index;
    call(0x42CC0, in);
    fuengine::fu1995::Parameters<fufixed::Fixed16> p;
    fuengine::fu1995::forEachParameter(
        p, [&](const char *name, fufixed::Fixed16 *, int n, uint32_t address) {
          if (!std::strcmp(name, "limits")) address = 0x19D600 + 12 * index;
          for (int i = 0; i < n; ++i, ++compared) {
            const auto it = port.find(address + 4 * i);
            const int32_t game = i32(address + 4 * i);
            if (it != port.end() && it->second == game) continue;
            ++different;
            std::printf("%s, %s[%d]: %#x, the game %#x\n",
                        fuview::aircraftName(aircraft), name, i,
                        it == port.end() ? 0 : it->second, game);
          }
        });
  }
  std::printf("%d parameters compared, %d different\n", compared, different);
  return different != 0;
}
