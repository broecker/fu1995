// Tests for the terrain renderer (SceneRenderer) on a made-up area.

#include <cmath>
#include <cstdio>
#include <memory>

#include "SceneRenderer.h"

namespace fuview {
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

// 2 x 2 tiles of gentle hills, wound as Scenery::area() winds its tiles.
std::shared_ptr<TerrainArea> hills() {
  constexpr int n = 17;
  constexpr float tile = 100.f, step = tile / (n - 1);
  auto a = std::make_shared<TerrainArea>();
  a->columns = a->rows = 2;
  a->tileSize = tile;
  for (int t = 0; t < 4; ++t) {
    TerrainTile out;
    out.index = t;
    out.column = t % 2;
    out.row = t / 2;
    Mesh m;
    m.materials.push_back({"ground", Rgba{90, 140, 70}, nullptr});
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i) {
        const float x = (out.column - 1) * tile + i * step,
                    z = (out.row - 1) * tile + j * step;
        m.addVertex({x, 4.f * std::sin(x / 15.f + z / 40.f), z});
      }
    for (uint32_t j = 0; j + 1 < n; ++j)
      for (uint32_t i = 0; i + 1 < n; ++i) {
        const uint32_t v = j * n + i;
        Triangle tri;
        tri.material = 0;
        tri.v = {v, v + n, v + n + 1};
        m.triangles.push_back(tri);
        tri.v = {v, v + n + 1, v + 1};
        m.triangles.push_back(tri);
      }
    out.bounds = m.bounds();
    out.lods.push_back(std::move(m));
    a->tiles.push_back(std::move(out));
  }
  return a;
}

// Pixels that differ between two pictures of the same size.
size_t differing(const Image &a, const Image &b) {
  size_t n = 0;
  for (size_t i = 0; i < a.rgba.size(); i += 4)
    n += a.rgba[i] != b.rgba[i] || a.rgba[i + 1] != b.rgba[i + 1] ||
         a.rgba[i + 2] != b.rgba[i + 2];
  return n;
}

void testBackfaceCulling() {
  constexpr int w = 160, h = 120;
  SceneRenderer renderer(w, h);
  const Image empty = [&] {
    RenderOptions o;
    o.sky = false;
    renderer.render(OrbitCamera{}, o);
    return renderer.image();
  }();
  renderer.setTerrain(hills());

  RenderOptions options;
  options.sky = options.haze = false;
  options.mirror = true;
  options.mirrorRadius = 2;
  // Over the area, and over copies reflected east-west, north-south and both.
  for (const glm::vec3 target :
       {glm::vec3(0, 0, 0), glm::vec3(200, 0, 0), glm::vec3(0, 0, 200),
        glm::vec3(200, 0, 200)}) {
    OrbitCamera camera;
    camera.target = target;
    camera.distance = 90.f;
    camera.sceneRadius = 100.f;
    auto draw = [&](float pitch, bool cull) {
      camera.pitch = pitch;
      options.backfaceCulling = cull;
      renderer.render(camera, options);
      return renderer.image();
    };
    // From above every triangle faces the camera: culling changes nothing.
    // (Snapping vertices to pixels can leave a pinhole or two along the
    // screen's edge, with or without culling.)
    const Image all = draw(60.f, false), front = draw(60.f, true);
    CHECK(differing(all, empty) + 4 >= size_t{w} * h);
    CHECK(differing(all, front) == 0);
    // From below every one faces away.
    CHECK(differing(draw(-60.f, false), empty) + 4 >= size_t{w} * h);
    CHECK(differing(draw(-60.f, true), empty) == 0);
  }
}

} // namespace
} // namespace fuview

int main() {
  using namespace fuview;
  testBackfaceCulling();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all render tests passed\n");
  return 0;
}
