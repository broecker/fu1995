// The lesson's arrow (src/core/FuLessonArrow) against the game's: its points,
// turned by random errors, and its faces' colours, from the game's own
// drawing (0x1B8F8) into a 3D view set to the identity.
//
//   arrowtest DUMP.flat [RUNS]
#include "fuview/FuLessonArrow.h"
#include "oracle.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <vector>

using namespace oracle;

namespace {

constexpr uint32_t kPoints = 0x50000000 + 0x1000; // the oracle's scratch
constexpr uint32_t kLog = kPoints + 0x2000, kLogEnd = kPoints + 0xFF0;
constexpr uint32_t kPointSize = 0x1C, kPointCount = 40;

int32_t &at(uint32_t linear) {
  return *reinterpret_cast<int32_t *>(uintptr_t(linear));
}

// The polygon routine 0xA2DFA (eax the colour, ecx how many, esi the points)
// replaced by one that logs its arguments.
void logPolygons() {
  uint8_t code[] = {0x57, 0x56, 0x51,            // push edi, esi, ecx
                    0x8B, 0x3D, 0,    0,   0, 0, // mov edi, [end]
                    0x89, 0x07,                  // mov [edi], eax
                    0x89, 0x4F, 0x04,            // mov [edi+4], ecx
                    0x83, 0xC7, 0x08,            // add edi, 8
                    0xF3, 0xA5,                  // rep movsd
                    0x89, 0x3D, 0,    0,   0, 0, // mov [end], edi
                    0x59, 0x5E, 0x5F, 0xC3};     // pop, ret
  const uint32_t end = kLogEnd;
  std::memcpy(code + 5, &end, 4);
  std::memcpy(code + 21, &end, 4);
  std::memcpy(mem(0xA2DFA), code, sizeof code);
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: arrowtest DUMP.flat [RUNS]\n");
    return 2;
  }
  load(argv[1]);
  const int runs = argc > 2 ? std::atoi(argv[2]) : 1000;
  for (uint32_t a = 0; a < 5; ++a) {
    reset();
    Regs in;
    in.eax = a;
    call(0x42CC0, in);
    std::printf("aircraft %u: [0x19D784] = 0x%X\n", a, i32(0x19D784));
  }

  // The colours: palette ramps of ten, red from 1, green 11, blue 21.
  const auto colour = [](int index) {
    const int shade = (index - 1) % 10;
    const uint8_t v = shade == 3 ? 207 : shade == 4 ? 166 : 125;
    const int ramp = (index - 1) / 10;
    return fuview::Rgba{uint8_t(ramp == 0 ? v : 0), uint8_t(ramp == 1 ? v : 0),
                        uint8_t(ramp == 2 ? v : 0)};
  };
  const fuview::Mesh ours = fuview::lessonArrow();
  std::mt19937 random(1);
  std::uniform_int_distribution<int> degrees(-180, 180);
  double worst = 0;
  int bad = 0;
  for (int run = 0; run < runs; ++run) {
    reset();
    logPolygons();
    stub(0x8F512); // gives the points back
    const int pitch = run ? degrees(random) : 0,
              roll = run ? degrees(random) : 0, yaw = run ? degrees(random) : 0;
    // The panel's errors in slots 1 to 3, through 0x2DBF0 and 0x1BE20.
    const uint32_t panel = kPoints + 0x4000;
    at(panel + 0x646) = roll;
    at(panel + 0x64A) = pitch;
    at(panel + 0x64E) = yaw;
    Regs in;
    in.eax = panel;
    call(0x2DBF0, in);
    in.eax = uint32_t(at(panel + 0x65A) >> 16);
    in.edx = uint32_t(at(panel + 0x65E) >> 16);
    in.ebx = uint32_t(at(panel + 0x662) >> 16);
    call(0x1BE20, in);
    // The identity for the view, and a fresh list of points.
    for (uint32_t m : {0x13B0FAu, 0x13B2F6u})
      for (uint32_t i = 0; i < 12; ++i)
        i32(m + 4 * i) = i < 9 && i % 4 == 0 ? 0x10000 : 0;
    for (uint32_t i = 0; i < kPointCount; ++i)
      at(kPoints + i * kPointSize) =
          i + 1 < kPointCount ? int32_t(kPoints + (i + 1) * kPointSize) : 0;
    i32(0x13B0D2) = int32_t(kPoints);
    at(kLogEnd) = int32_t(kLog);
    const uint32_t object = uint32_t(i32(0x138C78));
    in.eax = uint32_t(at(object + 0x40));
    in.edx = object;
    call(0x1B8F8, in);

    // Every polygon of the game's must be one of ours: the same corners (in
    // any order) and colour.
    const glm::mat3 turn = fuview::lessonArrowTurn(pitch, roll, yaw);
    uint32_t p = kLog;
    int polygons = 0;
    for (; p < uint32_t(at(kLogEnd)); ++polygons) {
      const fuview::Rgba want = colour(at(p));
      const int n = at(p + 4);
      for (int k = 0; k < n; ++k) {
        const uint32_t q = uint32_t(at(p + 8 + 4 * uint32_t(k)));
        const glm::vec3 g(at(q) / 65536.f, at(q + 4) / 65536.f,
                          at(q + 8) / 65536.f);
        const glm::vec3 v(g.y, g.z, g.x); // the viewer's axes
        double nearest = 1e9;
        for (const fuview::Triangle &t : ours.triangles)
          if (t.color == want)
            for (uint32_t i : t.v)
              nearest = std::min(
                  nearest, double(glm::length(turn * ours.positions[i] - v)));
        worst = std::max(worst, nearest);
        if (nearest > 0.02) ++bad;
      }
      p += 8 + 4 * uint32_t(n);
    }
    if (polygons != 10) ++bad;
  }
  std::printf("%d runs: %d corners off, the furthest by %.4f m\n", runs, bad,
              worst);
  return bad != 0;
}
