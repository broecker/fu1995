// Tests for the terrain renderer (SceneRenderer) on a made-up area.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <utility>

#include "SceneRenderer.h"

namespace fu {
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
  constexpr int n = kTileSamples;
  constexpr float tile = 100.f, step = tile / (n - 1);
  auto a = std::make_shared<TerrainArea>();
  a->columns = a->rows = 2;
  a->tileSize = tile;
  for (int t = 0; t < 4; ++t) {
    TileSource source;
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i) {
        const float x = (t % 2 - 1) * tile + i * step,
                    z = (t / 2 - 1) * tile + j * step;
        source.heights.push_back(4.f * std::sin(x / 15.f + z / 40.f));
      }
    source.photo = [](int) { return nullptr; };
    a->addTile(source, 1, 0.f);
    a->tiles.back().levels[0].color = Rgba{90, 140, 70};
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

// The picture in 8 bits: the same by tiles and at once, into a picture that is
// used again, and filtered everywhere exactly once.
void testPicture() {
  constexpr int w = 200, h = 150; // no multiple of a tile
  SceneRenderer renderer(w, h);
  Image image(3, 2);
  renderer.image(image); // before anything is drawn: black
  CHECK(image.width == w && image.height == h);
  CHECK(image.rgba.size() == size_t{w} * h * 4);
  CHECK(image.rgba[0] == 0 && image.rgba[3] == 255);

  renderer.setTerrain(hills());
  RenderOptions options;
  Image first;
  for (const bool tiled : {true, false}) {
    options.tiled = tiled;
    renderer.render(OrbitCamera{}, options);
    const Image plain = renderer.image();
    if (tiled) first = plain;
    CHECK(plain.rgba == first.rgba);
    renderer.image(image);
    CHECK(image.rgba == plain.rgba);
    renderer.image(image,
                   [](Image &p, const glm::ivec2 &from, const glm::ivec2 &to) {
                     for (int y = from.y; y <= to.y; ++y)
                       for (int x = from.x; x <= to.x; ++x) ++p.pixel(x, y)[0];
                   });
    size_t wrong = 0;
    for (size_t i = 0; i < image.rgba.size(); ++i)
      wrong += image.rgba[i] != uint8_t(plain.rgba[i] + (i % 4 == 0));
    CHECK(wrong == 0);
  }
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

  // Partly behind the ground: it shows in the sky only, and neither changes the
  // ground (without haze, whose colour is the sky's).
  options.lensFlare = options.sun = options.haze = false;
  const glm::vec3 low(0, -0.22f, -1);
  const Image ground = draw(low);
  options.sun = true;
  const Image half = draw(low);
  CHECK(renderer.sun().visible > 0.2f && renderer.sun().visible < 0.8f);
  options.sky = false;
  options.sun = false;
  const Image bare = draw(low);
  options.sky = true;
  size_t onGround = 0, inSky = 0, skyOnGround = 0;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const auto same = [&](const Image &a, const Image &b) {
        return std::equal(a.pixel(x, y), a.pixel(x, y) + 3, b.pixel(x, y));
      };
      // Without a sky the background is one colour, which no ground has.
      if (std::equal(bare.pixel(x, y), bare.pixel(x, y) + 3, bare.pixel(0, 0)))
        inSky += !same(half, ground);
      else {
        onGround += !same(half, ground);
        skyOnGround += !same(ground, bare);
      }
    }
  CHECK(onGround == 0 && inSky > 10 && skyOnGround == 0);
  options.sun = options.haze = true;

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

// Smooth shading: the normals, and the picture they make.
void testSmoothTerrain() {
  const auto area = hills();
  const float s = area->sampleSpacing();
  // Against the hills' own slope, inside a tile and on the edge of two.
  for (const glm::vec2 p : {glm::vec2(-50, 25), glm::vec2(0, 25)}) {
    const float c = 4.f * std::cos(p.x / 15.f + p.y / 40.f);
    const glm::vec3 want = glm::normalize(glm::vec3(-c / 15.f, 1, -c / 40.f));
    CHECK(glm::distance(area->normalAt(p.x, p.y, s), want) < 0.01f);
  }
  // Where the area meets its reflection the ground is level across the edge.
  CHECK(std::abs(area->normalAt(100, 25, s).x) < 1e-3f);
  CHECK(std::abs(area->normalAt(25, -100, s).z) < 1e-3f);
  CHECK(TerrainArea{}.normalAt(0, 0, 1) == glm::vec3(0, 1, 0));

  constexpr int w = 160, h = 120;
  SceneRenderer renderer(w, h);
  renderer.setTerrain(area);
  RenderOptions options;
  options.sky = options.haze = false;
  options.mirror = true;
  options.mirrorRadius = 2;
  // The greatest step in brightness between pixels side by side, close up.
  const auto steps = [&](const glm::vec3 &target, bool smooth) {
    OrbitCamera camera;
    camera.target = target;
    camera.distance = 12.f;
    camera.sceneRadius = 100.f;
    camera.pitch = 80.f;
    options.smoothTerrain = smooth;
    renderer.render(camera, options);
    const Image image = renderer.image();
    int most = 0;
    for (int y = 2; y < h - 2; ++y)
      for (int x = 2; x < w - 3; ++x)
        most = std::max(most, std::abs(int(image.pixel(x, y)[1]) -
                                       int(image.pixel(x + 1, y)[1])));
    return most;
  };
  // In a tile, where four meet, and across the area's edges.
  for (const glm::vec3 target : {glm::vec3(-50, 0, 25), glm::vec3(0, 0, 0),
                                 glm::vec3(100, 0, 25), glm::vec3(25, 0, 100)})
    CHECK(steps(target, true) <= 1);
  CHECK(steps({-50, 0, 25}, false) > 1);

  // Without light there is nothing to smooth.
  options.lighting = false;
  options.smoothTerrain = true;
  renderer.render(OrbitCamera{}, options);
  const Image unlit = renderer.image();
  options.smoothTerrain = false;
  renderer.render(OrbitCamera{}, options);
  CHECK(differing(unlit, renderer.image()) == 0);
}

// The airplane's shadows: a board of 8 x 8 m that hangs over the ground, with a
// smaller one above it.
void testShadows() {
  constexpr int w = 160, h = 120;
  const auto area = hills();
  Mesh boards;
  for (const auto &[half, y] : {std::pair{4.f, 0.f}, std::pair{1.f, 2.f}}) {
    const uint32_t a = boards.addVertex({-half, y, -half}),
                   b = boards.addVertex({-half, y, half}),
                   c = boards.addVertex({half, y, half}),
                   d = boards.addVertex({half, y, -half});
    boards.addQuad(a, b, c, d, {200, 200, 200});
  }
  SceneRenderer renderer(w, h);
  renderer.setTerrain(area);
  renderer.setActor(boards);
  RenderOptions options;
  options.sky = options.haze = false;
  options.mirror = true;
  options.mirrorRadius = 2;
  options.lightDirection = glm::normalize(glm::vec3(1, 1, 0));

  // What the pixel at the middle shows, looking from `eye` at `at`.
  const auto look = [&](const glm::vec3 &eye, const glm::vec3 &at, bool self,
                        bool ground) {
    OrbitCamera camera;
    OrbitCamera::Pose pose;
    pose.eye = eye;
    pose.axes = glm::transpose(
        glm::mat3(glm::lookAt(eye, at, glm::vec3(0.1f, 0.2f, 1))));
    pose.fovY = 30.f;
    pose.nearPlane = 0.1f;
    camera.pose = pose;
    camera.target = at;
    options.shadowOnAirplane = self;
    options.shadowOnGround = ground;
    renderer.render(camera, options);
    return int(renderer.image().pixel(w / 2, h / 2)[1]);
  };
  const auto groundAt = [&](float x, float z) {
    return glm::vec3(x, *area->heightAtMirrored(x, z), z);
  };

  // On the ground, down the light from the board and beside that; the picture
  // is taken from below the board.
  renderer.setActorTransform(
      glm::translate(glm::mat4(1.f), glm::vec3(0, 20, 0)), true);
  const float down = 20.f - groundAt(-20, 0).y;
  const glm::vec3 in = groundAt(-down, 0), out = groundAt(-down, 12);
  const glm::vec3 above(0, 6, 0);
  const int lit = look(in + above, in, true, false);
  CHECK(look(in + above, in, false, true) < lit * 3 / 4);
  CHECK(look(out + above, out, false, true) ==
        look(out + above, out, false, false));
  // Not on what is between the board and the sun.
  const glm::vec3 up = groundAt(30, 0);
  renderer.setActorTransform(
      glm::translate(glm::mat4(1.f), up - glm::vec3(30, 30, 0)), true);
  CHECK(look(up + above, up, false, true) ==
        look(up + above, up, false, false));
  // From far away the sun shines around it: a fainter shadow, then none.
  const auto from = [&](float distance) {
    renderer.setActorTransform(
        glm::translate(glm::mat4(1.f), in + options.lightDirection * distance),
        true);
    return look(in + above, in, false, true);
  };
  CHECK(from(100) < from(1500) && from(1500) < lit && from(100000) == lit);

  // On itself: the small board's shadow on the large one, 2 m to the side.
  const glm::vec3 place(0, 50, 0);
  renderer.setActorTransform(glm::translate(glm::mat4(1.f), place), true);
  for (const bool cockpit : {false, true}) {
    renderer.setActorInCockpit(cockpit);
    const glm::vec3 shaded = place + glm::vec3(-2, 0, 0),
                    open = place + glm::vec3(2, 0, 0), side(-1, 1.5f, 0.5f);
    const int light = look(open + side, open, true, false);
    CHECK(look(shaded + side, shaded, true, false) < light * 3 / 4);
    CHECK(std::abs(look(shaded + side, shaded, false, true) - light) <= 1);
    // Nothing shades itself where the light falls on it, and the underside is
    // dark.
    const glm::vec3 below(0.5f, -2, 0.5f);
    CHECK(look(open + below, open, true, false) < light * 3 / 4);
    for (float z = -3.5f; z < 3.6f; z += 0.35f) {
      const glm::vec3 p = place + glm::vec3(2.5f, 0, z);
      CHECK(look(p + side, p, true, false) == light);
    }
  }

  // In a cockpit the airplane from outside casts the shadow on the ground.
  renderer.setActorTransform(
      glm::translate(glm::mat4(1.f), glm::vec3(0, 20, 0)), true);
  Mesh away = boards;
  for (glm::vec3 &p : away.positions) p.z += 12.f;
  renderer.setOutside(away);
  renderer.setOutsideTransform(
      glm::translate(glm::mat4(1.f), glm::vec3(0, 20, 0)), away.positions);
  CHECK(look(in + above, in, false, true) == lit);
  CHECK(look(out + above, out, false, true) <
        look(out + above, out, false, false) * 3 / 4);
}

// What the renderer says it holds: its copies of the meshes, not the photos,
// which it reads in place, and nothing of the terrain once it is gone.
void testMemory() {
  auto area = hills();
  const auto photo = std::make_shared<Image>(32, 16);
  // Tiles 0 and 1 share one, 2 has its own, 3 has none.
  for (const int t : {0, 1}) area->tiles[t].levels[0].texture = photo;
  area->tiles[2].levels[0].texture = std::make_shared<Image>(8, 8);

  SceneRenderer renderer(100, 50);
  const RenderMemory empty = renderer.memory();
  CHECK(empty.terrain == 0 && empty.models == 0);
  CHECK(empty.picture >= 100 * 50 * 20);

  renderer.setTerrain(area);
  // Nothing is made before it is drawn.
  constexpr size_t vertices = 65 * 65 * sizeof(gfx1993::Vertex);
  CHECK(renderer.memory().terrain < vertices);

  OrbitCamera camera;
  camera.pitch = 60.f;
  camera.distance = 300.f;
  camera.sceneRadius = 100.f;
  RenderOptions options;
  options.culling = false; // every tile
  renderer.render(camera, options);
  const RenderMemory drawn = renderer.memory();
  // 65 x 65 vertices per tile, and once for all of them 64 x 64 x 2
  // triangles, wound both ways, and their edges.
  constexpr size_t triangles = 2 * 64 * 64 * 6 * sizeof(unsigned int);
  CHECK(drawn.terrain >= 4 * vertices + triangles);
  CHECK(drawn.terrain < 4 * vertices + 3 * triangles);
  CHECK(drawn.models == 0);
  const Image picture = renderer.image();

  // Looking away, the vertices are kept for a while, then dropped; looking
  // back brings the same picture.
  OrbitCamera away = camera;
  away.target = glm::vec3(1e5f, 0.f, 0.f);
  options.culling = true;
  renderer.render(away, options);
  CHECK(renderer.memory().terrain == drawn.terrain);
  for (int i = 0; i < 700; ++i) renderer.render(away, options);
  CHECK(renderer.memory().terrain <= drawn.terrain - 4 * vertices);
  options.culling = false;
  renderer.render(camera, options);
  CHECK(renderer.memory().terrain == drawn.terrain);
  CHECK(differing(renderer.image(), picture) == 0);

  // A model with a texture of its own.
  Mesh model;
  model.materials.push_back({"skin", Rgba{}, std::make_shared<Image>(10, 10)});
  for (const glm::vec3 p :
       {glm::vec3(0.f), glm::vec3(1, 0, 0), glm::vec3(0, 1, 0)})
    model.addVertex(p);
  Triangle tri;
  tri.v = {0, 1, 2};
  tri.material = 0;
  model.triangles.push_back(tri);
  renderer.setActor(model);
  CHECK(renderer.memory().models >= 3 * sizeof(gfx1993::Vertex));

  renderer.setTerrain(nullptr);
  // (Emptied lists keep a little room.)
  CHECK(renderer.memory().terrain < drawn.terrain / 100);
  CHECK(model.memoryBytes() >= 3 * sizeof(glm::vec3) + sizeof(Triangle));
}

// Far from the middle of a large area the picture is as steady as in it: the
// mirrored hills repeat every 400 m, so 30 km on they look the same, and so does
// the cockpit around the eye.
void testFarFromTheMiddle() {
  constexpr int w = 160, h = 120;
  SceneRenderer renderer(w, h);
  renderer.setTerrain(hills());
  Mesh cockpit; // posts close to the eye
  for (int i = -4; i <= 4; ++i) {
    const float x = 0.1f * i;
    cockpit.addQuad(cockpit.addVertex({x, -0.4f, -0.5f}),
                    cockpit.addVertex({x + 0.02f, -0.4f, -0.5f}),
                    cockpit.addVertex({x + 0.05f, 0.1f, -0.5f}),
                    cockpit.addVertex({x + 0.03f, 0.1f, -0.5f}), {200, 60, 40});
  }
  renderer.setActor(cockpit);
  renderer.setActorInCockpit(true);
  RenderOptions options;
  options.mirror = true;
  options.mirrorRadius = 3;
  const glm::mat4 turned = glm::rotate(
      glm::mat4(1.f), 0.6f, glm::normalize(glm::vec3(0.1f, 1.f, 0.2f)));
  const auto from = [&](const glm::vec3 &origin, const glm::vec3 &eye) {
    OrbitCamera camera;
    camera.origin = origin;
    OrbitCamera::Pose pose;
    pose.eye = eye;
    pose.axes = glm::mat3(turned);
    camera.pose = pose;
    camera.target = eye;
    renderer.setActorTransform(glm::translate(glm::mat4(1.f), eye) * turned,
                               true);
    renderer.render(camera, options);
    return renderer.image();
  };
  for (const bool tiled : {false, true}) {
    options.tiled = tiled;
    for (int i = 0; i < 5; ++i) {
      const glm::vec3 eye(0.137f * i, 0.211f * i, -0.173f * i);
      const Image middle = from({0, 12, 0}, eye);
      CHECK(differing(middle, from({30000, 12, -15600}, eye)) == 0);
      // The origin is only where the numbers start: the same place as counted
      // from the scene's own.
      CHECK(differing(middle, from({0, 0, 0}, eye + glm::vec3(0, 12, 0))) <
            w * h / 100);
    }
  }
}

// The FBO's room: holes in the mesh's picture, and models beside it that are
// placed, brightened and taken away with it.
void testModels() {
  constexpr int w = 90, h = 60;
  SceneRenderer renderer(w, h);
  auto picture = std::make_shared<Image>(2, 1); // the left half is a hole
  const uint8_t texels[8] = {9, 9, 9, 0, 0, 0, 200, 255};
  std::copy(std::begin(texels), std::end(texels), picture->rgba.begin());
  Mesh wall;
  wall.materials.push_back({"pane", {}, picture});
  for (const glm::vec3 &p :
       {glm::vec3(-9, 9, -5), {9, 9, -5}, {9, -9, -5}, {-9, -9, -5}})
    wall.addVertex(p);
  const Uv uv[] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  for (const std::array<uint32_t, 3> &t :
       {std::array{0u, 1u, 2u}, {0u, 2u, 3u}})
    wall.triangles.push_back({t, {}, 0, {uv[t[0]], uv[t[1]], uv[t[2]]}});
  Mesh box;
  for (const glm::vec3 &p :
       {glm::vec3(-1, 1, 0), {1, 1, 0}, {1, -1, 0}, {-1, -1, 0}})
    box.addVertex(p);
  box.addQuad(0, 1, 2, 3, {100, 0, 0});

  OrbitCamera camera;
  camera.pose = OrbitCamera::Pose{};
  RenderOptions options;
  options.sky = options.lighting = false;
  const auto at = [&](int x) {
    const Image img = renderer.image();
    const uint8_t *p = img.pixel(x, h / 2);
    return Rgba{p[0], p[1], p[2]};
  };
  for (const bool tiled : {false, true}) {
    options.tiled = tiled;
    renderer.setMesh(wall);
    options.cutout = false;
    renderer.render(camera, options);
    CHECK((at(20) == Rgba{9, 9, 9}) && (at(70) == Rgba{0, 0, 200}));
    options.cutout = true;
    renderer.render(camera, options);
    const Rgba background = at(20);
    CHECK((background != Rgba{9, 9, 9}) && (at(70) == Rgba{0, 0, 200}));
    // One behind the hole, one in front of the rest.
    renderer.addModel(box);
    renderer.addModel(box);
    renderer.placeModel(0, glm::translate(glm::mat4(1.f), {-5, 0, -8}));
    renderer.placeModel(1, glm::translate(glm::mat4(1.f), {2, 0, -4}), 1.5f);
    renderer.render(camera, options);
    CHECK((at(w / 2 - 26) == Rgba{100, 0, 0}));
    CHECK((at(w / 2 + 21) == Rgba{150, 0, 0}));
    // Moved in its own coordinates.
    std::vector<glm::vec3> moved = box.positions;
    for (glm::vec3 &p : moved) p.x -= 100;
    renderer.setModelPositions(1, moved);
    renderer.render(camera, options);
    CHECK((at(w / 2 + 21) == Rgba{0, 0, 200}));
    renderer.setMesh(wall);
    renderer.render(camera, options);
    CHECK(at(w / 2 - 26) == background);

    // A shadow from the light above, on a level face but not on an upright one.
    Mesh top, sheet;
    for (const glm::vec3 &p :
         {glm::vec3(-9, -2, -9), {9, -2, -9}, {9, -2, 0}, {-9, -2, 0}})
      top.addVertex(p);
    top.addQuad(0, 1, 2, 3, {200, 200, 200});
    for (const glm::vec3 &p :
         {glm::vec3(-1, 5, -9), {1, 5, -9}, {1, 5, 0}, {-1, 5, 0}})
      sheet.addVertex(p);
    sheet.addQuad(0, 1, 2, 3, {9, 9, 9});
    options.lightDirection = {0, 1, 0};
    options.cutout = false;
    const auto low = [&](int x) {
      const Image img = renderer.image();
      return int(img.pixel(x, h - 8)[0]);
    };
    for (const bool casts : {false, true}) {
      renderer.setMesh(Mesh{});
      renderer.addModel(top);
      renderer.addModel(sheet, false,
                        casts ? SceneRenderer::ModelShadow::Casts
                              : SceneRenderer::ModelShadow::Receives);
      renderer.render(camera, options);
      CHECK(low(4) == 200 && (low(w / 2) < 150) == casts);
    }
  }
}

// Models over an area are a room around the eye: before the terrain however far
// off they are, with the terrain in their holes; a small picture repeats.
void testRoomOverTerrain() {
  constexpr int w = 90, h = 60;
  auto picture = std::make_shared<Image>(2, 1); // the left half is a hole
  const uint8_t texels[8] = {9, 9, 9, 0, 0, 0, 200, 255};
  std::copy(std::begin(texels), std::end(texels), picture->rgba.begin());
  Mesh wall;
  wall.materials.push_back({"pane", {}, picture});
  // Ten copies side by side, 1 up and down from the eye.
  for (const glm::vec3 &p :
       {glm::vec3(-9, 4, -5), {9, 4, -5}, {9, 2, -5}, {-9, 2, -5}})
    wall.addVertex(p);
  const Uv uv[] = {{0, 0}, {10, 0}, {10, 1}, {0, 1}};
  for (const std::array<uint32_t, 3> &t :
       {std::array{0u, 1u, 2u}, {0u, 2u, 3u}})
    wall.triangles.push_back({t, {}, 0, {uv[t[0]], uv[t[1]], uv[t[2]]}});
  OrbitCamera camera;
  camera.pose = OrbitCamera::Pose{};
  camera.pose->eye = {0, 3, 0}; // in a dip, among the hills
  RenderOptions options;
  options.lighting = false;
  options.cutout = true;
  SceneRenderer renderer(w, h);
  renderer.setTerrain(hills());
  renderer.render(camera, options);
  const Image outside = renderer.image();
  for (const bool repeats : {false, true}) {
    wall.materials[0].repeats = repeats;
    renderer.setTerrain(hills());
    renderer.addModel(wall, false, SceneRenderer::ModelShadow::None);
    renderer.render(camera, options);
    const Image room = renderer.image();
    int blue = 0, same = 0, changes = 0;
    bool last = false;
    for (int x = 0; x < w; ++x) {
      const uint8_t *p = room.pixel(x, h / 2), *q = outside.pixel(x, h / 2);
      const bool wallHere = p[0] == 0 && p[1] == 0 && p[2] == 200;
      blue += wallHere;
      same += !wallHere && std::equal(p, p + 3, q);
      changes += x > 0 && wallHere != last;
      last = wallHere;
    }
    CHECK(blue + same == w && blue > 20);
    CHECK(repeats ? changes > 5 : changes <= 2);
    CHECK(std::equal(room.pixel(5, 2), room.pixel(5, 2) + 3,
                     outside.pixel(5, 2))); // over the wall
  }
}

} // namespace
} // namespace fu

int main() {
  using namespace fu;
  testPicture();
  testBackfaceCulling();
  testSun();
  testSmoothTerrain();
  testShadows();
  testMemory();
  testFarFromTheMiddle();
  testModels();
  testRoomOverTerrain();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all render tests passed\n");
  return 0;
}
