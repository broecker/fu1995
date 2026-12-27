// Tests for the human factors (src/human).

#include <cmath>
#include <cstdio>
#include <stdexcept>

#include "fuhuman/Fu1995HumanFactors.h"
#include "fuhuman/HumanFactorsRegistry.h"
#include "fuhuman/NoHumanFactors.h"

namespace fuhuman {
namespace {

int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,    \
                   #cond);                                                     \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

bool near(float a, float b, float by) { return std::abs(a - b) <= by; }

constexpr float kG = 9.8f, kFrame = 1.f / 30.f;

void fly(HumanFactors &h, float g, int frames) {
  for (int i = 0; i < frames; ++i) h.feel(g * kG, kFrame);
}

void testRegistry() {
  HumanFactorsRegistry r;
  registerBuiltinHumanFactors(r);
  CHECK(r.models().size() == 2);
  CHECK(r.contains("none") && r.contains("fu1995"));
  CHECK(r.create("fu1995")->info().id == "fu1995");
  bool threw = false;
  try {
    r.create("superman");
  } catch (const std::out_of_range &) {
    threw = true;
  }
  CHECK(threw);
}

void testNone() {
  NoHumanFactors h;
  h.reset();
  fly(h, 12.f, 300);
  h.see({1.f, 1.f}, 1.f);
  CHECK(h.vision().clear());
}

// The values are what the game's own routine (0x38644) gave for these loads,
// 30 times a second.
void testStrain() {
  Fu1995HumanFactors h;
  h.reset();
  const auto is = [&](float strain, float gray, float fade) {
    return near(h.strain(), strain, 0.01f) &&
           near(h.vision().gray, gray, 0.001f) &&
           near(h.vision().fade, fade, 0.001f);
  };
  fly(h, 8.f, 30);
  CHECK(is(5.6781f, 0.5677f, 0.f));
  fly(h, 8.f, 45);
  CHECK(is(14.1953f, 1.f, 0.4194f));
  fly(h, 8.f, 45);
  CHECK(is(22.7124f, 1.f, 1.f));
  fly(h, 1.f, 30); // and back to 1 g
  CHECK(is(14.6741f, 1.f, 0.4673f));
  fly(h, 1.f, 45);
  CHECK(is(2.6166f, 0.2616f, 0.f));
  fly(h, 1.f, 75);
  CHECK(is(-1.f, 0.f, 0.f));

  h.reset();
  fly(h, 6.f, 180);
  CHECK(is(10.5551f, 1.f, 0.0554f));
  // No red-out: negative g does nothing.
  h.reset();
  fly(h, -4.f, 60);
  CHECK(is(-1.f, 0.f, 0.f));
  CHECK(h.vision().clear());
  // 5 g can be held for ever.
  fly(h, 5.f, 30 * 600);
  CHECK(h.vision().clear());
  // No time, no load to speak of: nothing happens.
  h.feel(1000.f, 0.f);
  h.feel(1000.f, -1.f);
  h.feel(NAN, 1.f);
  CHECK(h.vision().clear());
}

void testGlare() {
  Fu1995HumanFactors h;
  h.reset();
  h.see({1.f, 1.f}, 10.f); // straight at it, until it has settled
  const float full = h.vision().glare;
  CHECK(near(full, 0.8f, 0.01f));
  h.see({-1.f, 0.f}, kFrame); // away: half of it left after a frame
  CHECK(near(h.vision().glare, full / 2, 0.001f));
  h.see({-1.f, 0.f}, 5.f);
  CHECK(h.vision().clear());
  h.see({1.f, 0.f}, 5.f); // behind a hill
  CHECK(h.vision().clear());
  h.see({0.69f, 1.f}, 5.f); // too far to the side
  CHECK(h.vision().clear());
  // The same whatever the frame rate.
  Fu1995HumanFactors a, b;
  a.reset();
  b.reset();
  a.see({0.95f, 1.f}, 0.1f);
  for (int i = 0; i < 10; ++i) b.see({0.95f, 1.f}, 0.01f);
  CHECK(a.vision().glare > 0 &&
        near(a.vision().glare, b.vision().glare, 1e-3f));
}

void testApply() {
  const auto pixel = [](const Vision &v) {
    fu::Image image(1, 1);
    uint8_t *p = image.pixel(0, 0);
    p[0] = 200;
    p[1] = 100;
    p[2] = 0;
    p[3] = 77;
    applyVision(image, v);
    CHECK(image.pixel(0, 0)[3] == 77);
    return glm::ivec3(p[0], p[1], p[2]);
  };
  Vision v;
  CHECK(pixel(v) == glm::ivec3(200, 100, 0));
  v.gray = 1.f;
  CHECK(pixel(v) == glm::ivec3(100, 100, 100));
  v.gray = 0.5f;
  CHECK(pixel(v) == glm::ivec3(150, 100, 50));
  v = {};
  v.glare = 1.f;
  CHECK(pixel(v) == glm::ivec3(255, 255, 255));
  v = {};
  v.fade = 1.f; // a red-out, for a model that has one
  v.fadeColor = {1.f, 0.f, 0.f};
  CHECK(pixel(v) == glm::ivec3(255, 0, 0));

  // Only over a part of the picture.
  fu::Image part(4, 3);
  applyVision(part, v, {1, 1}, {2, 1});
  for (int y = 0; y < 3; ++y)
    for (int x = 0; x < 4; ++x)
      CHECK(part.pixel(x, y)[0] == (y == 1 && (x == 1 || x == 2) ? 255 : 0));
}

} // namespace
} // namespace fuhuman

int main() {
  using namespace fuhuman;
  testRegistry();
  testNone();
  testStrain();
  testGlare();
  testApply();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all human factors tests passed\n");
  return 0;
}
