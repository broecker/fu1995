// The whole frame: the game's 0x36BB4 against the port's controls and step,
// with the port's parameters read from a parameters file, from a dump's
// state, with the stick held at given positions.
//   frametest DUMP.flat PARAMS FRAMES PITCH ROLL YAW LEVER
#include "bind.h"
#include "fuengine/Fu1995Engine.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static void setInputs(int pitch, int roll, int yaw, int lever) {
  for (uint32_t a = 0x189610; a < 0x189628; a += 4)
    i32(a) = 0; // keyboard filter
  for (uint32_t a = 0x1396A8; a <= 0x1396B0; a += 4) i32(a) = 0;
  *mem(0x19D884) = 0;
  i32(0x139698) = pitch;
  i32(0x13969C) = roll;
  i32(0x1396A0) = yaw;
  *reinterpret_cast<int8_t *>(mem(0x19DFD3)) = int8_t(-lever);
}

int main(int argc, char **argv) {
  oracle::load(argv[1]);
  // The frame can start a sound (0x37A74 calls 0x1D704), which reads its
  // data from disk with DOS calls: out. (A crash goes on to read more from
  // disk and stops the oracle.)
  oracle::stub(0x1D704);
  const int frames = std::atoi(argv[3]);
  const int pitch = std::atoi(argv[4]), roll = std::atoi(argv[5]),
            yaw = std::atoi(argv[6]), lever = std::atoi(argv[7]);
  const auto aircraft = fuview::aircraftFromIndex(i32(0x19D5FC)).value();
  std::vector<std::array<int32_t, 36>> want;
  setInputs(pitch, roll, yaw, lever);
  int32_t *dt = reinterpret_cast<int32_t *>(uintptr_t(0x50000000));
  for (int n = 0; n < frames; ++n) {
    *dt = fuengine::Fu1995Engine::kStepRaw;
    Regs r;
    r.eax = 0x50000000;
    call(0x36BB4, r);
    std::array<int32_t, 36> s;
    std::memcpy(s.data(), mem(kBody), sizeof s);
    want.push_back(s);
    if (i32(0x1AF108)) {
      std::printf("game: crashed at frame %d\n", n);
      break;
    }
  }
  // Divide errors the game's handler saturated (see oracle.h).
  const unsigned long long divides = oracle::divideFixes();
  oracle::reset();
  setInputs(pitch, roll, yaw, lever);
  auto m = std::make_unique<M>();
  fromMemory(*m);
  m->engineHook = nullptr; // all ported
  std::string error;
  fuengine::fu1995::Parameters<S> fromFile;
  if (!fuengine::Fu1995Engine::loadParameters(argv[2], aircraft, fromFile,
                                              &error)) {
    std::printf("%s\n", error.c_str());
    return 1;
  }
  // The file must hold what the game holds in memory.
  int differ = 0;
  fuengine::fu1995::forEachParameter(
      m->params, [&](const char *name, S *p, int n, uint32_t) {
        fuengine::fu1995::forEachParameter(
            fromFile, [&](const char *name2, S *q, int, uint32_t) {
              if (std::strcmp(name, name2) || !std::strcmp(name, "limits"))
                return;
              for (int i = 0; i < n; ++i)
                if (p[i].raw() != q[i].raw() && differ++ < 5)
                  std::printf("parameter %s[%d]: memory %#x file %#x\n", name,
                              i, p[i].raw(), q[i].raw());
            });
      });
  m->params = fromFile;
  for (size_t n = 0; n < want.size(); ++n) {
    m->controls(pitch, roll, yaw, lever);
    m->step(S::fromRaw(fuengine::Fu1995Engine::kStepRaw));
    std::array<int32_t, 36> got;
    for (int j = 0; j < 12; ++j) {
      got[3 * j] = m->body.s[j].x.raw();
      got[3 * j + 1] = m->body.s[j].v.raw();
      got[3 * j + 2] = m->body.s[j].a.raw();
    }
    if (got != want[n]) {
      std::printf("frame %zu differs (%d parameter differences)\n", n, differ);
      for (int k = 0; k < 36; ++k)
        if (got[k] != want[n][k])
          std::printf("  slot %d %c: port %#x game %#x\n", k / 3, "xva"[k % 3],
                      got[k], want[n][k]);
      return 1;
    }
  }
  std::printf("%zu frames identical (stick %d %d %d, lever %d); parameters %s; "
              "%llu divide errors\n",
              want.size(), pitch, roll, yaw, lever,
              differ ? "DIFFER" : "as in memory", divides);
}
