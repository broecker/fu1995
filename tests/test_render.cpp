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

// The sun: where it stands, what hides it, and its flare.
void testSun() {
  constexpr int w = 200, h = 150;
  SceneRenderer renderer(w, h);
  renderer.setTerrain(hills());
  RenderOptions options;
  options.mirror = true;
  options.mirrorRadius = 2;
  // From above the hills, looking level along -z.
  OrbitCamera camera;
  OrbitCamera::Pose pose;
  pose.eye = {0.f, 50.f, 0.f};
  camera.pose = pose;
  const auto draw = [&](const glm::vec3 &sun) {
    options.sunDirection = glm::normalize(sun);
    renderer.render(camera, options);
    return renderer.image();
  };
  const Image without = draw({0, 0.2f, -1});
  CHECK(renderer.sun().cosine == -1.f && renderer.sun().visible == 0.f);

  options.sun = true;
  const Image with = draw({0, 0.2f, -1});
  CHECK(std::abs(renderer.sun().cosine - 1.f / std::sqrt(1.04f)) < 1e-3f);
  CHECK(renderer.sun().visible == 1.f);
  // White at its middle, 0.2 / tan(35 degrees) of the way up.
  const int row = static_cast<int>(h / 2 * (1 - 0.2f / 0.7002f));
  CHECK(with.pixel(w / 2, row)[0] == 255);
  CHECK(without.pixel(w / 2, row)[0] < 255);
  options.lensFlare = true;
  CHECK(differing(with, draw({0, 0.2f, -1})) > 50);

  // Behind the ground, behind the camera, and out of the picture: no flare.
  for (const glm::vec3 sun :
       {glm::vec3(0, -0.5f, -1), glm::vec3(0, 0.2f, 1), glm::vec3(0, 1, -1)}) {
    options.lensFlare = true;
    const Image flare = draw(sun);
    CHECK(renderer.sun().visible == 0.f);
    options.lensFlare = false;
    CHECK(differing(flare, draw(sun)) == 0);
  }
}

} // namespace
} // namespace fuview

int main() {
  using namespace fuview;
  testBackfaceCulling();
  testSun();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all render tests passed\n");
  return 0;
}
