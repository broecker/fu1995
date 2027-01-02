// Tests for the Flight Unlimited decoders (bitmaps, models, scenery) on
// synthetic data built here, so they run without the game. If FU_DATA points at
// the game (folder or CD image), every model and the first tile of every
// scenery file are decoded as well.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <glm/ext/vector_relational.hpp>
#include <glm/geometric.hpp>
#include <glm/vector_relational.hpp>

#include "fu/FboWalk.h"
#include "fu/FuArcade.h"
#include "fu/FuBriefing.h"
#include "fu/FuCockpit.h"
#include "fu/FuContents.h"
#include "fu/FuFbo.h"
#include "fu/FuHoops.h"
#include "fu/FuInstructor.h"
#include "fu/FuLayout.h"
#include "fu/FuLessons.h"
#include "fu/FuModel.h"
#include "fu/FuRecording.h"
#include "fu/FuScreens.h"
#include "fu/FuSound.h"
#include "fu/FuStrings.h"
#include "fu/FuTerrain.h"
#include "fu/GameData.h"
#include "fu/LgFont.h"
#include "fu/LgImage.h"
#include "fu/Logbook.h"
#include "fu/LogbookPage.h"
#include "fuinstructor/Fu1995Analyzer.h"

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

template <typename F> bool throwsFormatError(F &&f) {
  try {
    f();
  } catch (const FormatError &) {
    return true;
  }
  return false;
}

bool near(float a, float b) { return std::abs(a - b) < 1e-4f; }
bool near(float a, float b, float tolerance) {
  return std::abs(a - b) < tolerance;
}
bool near(const glm::vec3 &a, glm::vec3 b, float tolerance = 1e-4f) {
  return glm::all(glm::equal(a, b, tolerance));
}

// Little-endian byte writer.
struct Writer {
  Bytes b;
  size_t pos() const { return b.size(); }
  void u8(uint8_t v) { b.push_back(v); }
  void u16(uint16_t v) {
    u8(v & 0xff);
    u8(v >> 8);
  }
  void u32(uint32_t v) {
    for (int i = 0; i < 4; ++i) u8((v >> (8 * i)) & 0xff);
  }
  void fix(double v) {
    u32(static_cast<uint32_t>(static_cast<int32_t>(std::lround(v * 65536.0))));
  }
  void vec(double x, double y, double z) {
    fix(x);
    fix(y);
    fix(z);
  }
  void put16(size_t at, uint16_t v) {
    b[at] = v & 0xff;
    b[at + 1] = v >> 8;
  }
  void append(const Bytes &o) { b.insert(b.end(), o.begin(), o.end()); }
};

// An uncompressed LG resource file. Compound resources are given as their
// items.
struct ResBuilder {
  struct Res {
    uint16_t id;
    uint8_t type;
    bool compound;
    std::vector<Bytes> items;
  };
  std::vector<Res> res;

  void add(uint16_t id, uint8_t type, Bytes data) {
    res.push_back({id, type, false, {std::move(data)}});
  }
  void addCompound(uint16_t id, uint8_t type, std::vector<Bytes> items) {
    res.push_back({id, type, true, std::move(items)});
  }

  Bytes build() const {
    Writer w;
    w.b.assign(128, 0);
    std::memcpy(w.b.data(), "LG Res File v2\r\n", 16);
    std::vector<std::pair<uint32_t, uint32_t>> sizes;
    for (const auto &r : res) {
      const size_t start = w.pos();
      if (r.compound) {
        w.u16(static_cast<uint16_t>(r.items.size()));
        uint32_t off = 2 + 4 * static_cast<uint32_t>(r.items.size() + 1);
        for (const auto &it : r.items) {
          w.u32(off);
          off += static_cast<uint32_t>(it.size());
        }
        w.u32(off);
      }
      for (const auto &it : r.items) w.append(it);
      const uint32_t size = static_cast<uint32_t>(w.pos() - start);
      sizes.push_back({size, size});
      while (w.pos() % 4) w.u8(0);
    }
    const uint32_t dir = static_cast<uint32_t>(w.pos());
    for (int i = 0; i < 4; ++i) w.b[124 + i] = (dir >> (8 * i)) & 0xff;
    w.u16(static_cast<uint16_t>(res.size()));
    w.u32(128);
    for (size_t i = 0; i < res.size(); ++i) {
      w.u16(res[i].id);
      w.u32(sizes[i].first |
            (uint32_t(res[i].compound ? kResFlagCompound : 0) << 24));
      w.u32(sizes[i].second | (uint32_t(res[i].type) << 24));
    }
    return w.b;
  }
};

Bytes bitmapHeader(int w, int h, int row) {
  Writer b;
  b.u32(0);
  b.u8(2);
  b.u8(0);
  b.u16(0);
  b.u16(static_cast<uint16_t>(w));
  b.u16(static_cast<uint16_t>(h));
  b.u16(static_cast<uint16_t>(row));
  b.u8(0);
  b.u8(0);
  return b.b;
}

void testBitmap() {
  Bytes bm = bitmapHeader(3, 2, 4);
  const uint8_t px[] = {1, 2, 3, 99,
                        4, 5, 6}; // row stride 4; the last row may be short
  bm.insert(bm.end(), std::begin(px), std::end(px));
  const IndexedImage img = decodeLgBitmap(bm);
  CHECK(img.width == 3 && img.height == 2);
  CHECK((img.pixels == std::vector<uint8_t>{1, 2, 3, 4, 5, 6}));

  Bytes wrongType = bm;
  wrongType[4] = 1;
  CHECK(throwsFormatError([&] { decodeLgBitmap(wrongType); }));
  Bytes truncated(bm.begin(), bm.end() - 2);
  CHECK(throwsFormatError([&] { decodeLgBitmap(truncated); }));

  Bytes pal(768, 0);
  pal[3 * 7] = 10;
  pal[3 * 7 + 1] = 20;
  pal[3 * 7 + 2] = 30;
  const Palette p = decodePalette(pal);
  CHECK((p[7] == Rgba{10, 20, 30, 255}));
  CHECK(throwsFormatError([&] { decodePalette(Bytes(767, 0)); }));
}

// A small model exercising branches, colours, textures, a sub-object and a
// line.
Bytes buildModel(size_t *jnormAt = nullptr, size_t *subAt = nullptr) {
  Writer w;
  w.u16(1);
  w.u16(10);
  w.u16(0);
  w.u16(0);
  w.u16(0); // name at 0x0a
  const char name[8] = {'t', 'e', 's', 't', 'o', 'b', 'j', 0};
  for (char c : name) w.u8(static_cast<uint8_t>(c));
  while (w.pos() < 0x68) w.u8(0);
  w.put16(0x4a, 4); // polygons
  w.put16(0x4c, 7); // points
  w.put16(0x4e, 1); // parameters
  w.b[0x51] = 1;    // one 12-byte vector before the program
  w.vec(9, 9, 9);

  w.u16(3);
  w.u16(4);
  w.u16(0); // multires: points 0..3
  w.vec(0, 0, 0);
  w.vec(1, 0, 0);
  w.vec(1, 1, 0);
  w.vec(0, 1, 0);
  w.u16(27);
  w.u16(1); // vcolor 1
  const size_t jnorm = w.pos();
  if (jnormAt) *jnormAt = jnorm;
  w.u16(1);
  w.u16(0); // jnorm, target patched below
  w.vec(0, 0, 1);
  w.vec(0, 0, 0);
  w.u16(4);
  w.u16(3);
  w.u16(0);
  w.u16(1);
  w.u16(2); // polygon 0,1,2 in colour 1
  w.u16(37);
  w.u16(3); // uvlist
  w.u16(0);
  w.fix(0);
  w.fix(0);
  w.u16(2);
  w.fix(1);
  w.fix(0);
  w.u16(3);
  w.fix(0);
  w.fix(1);
  w.u16(38);
  w.u16(0);
  w.u16(3);
  w.u16(0);
  w.u16(2);
  w.u16(3); // textured 0,2,3
  if (subAt) *subAt = w.pos();
  w.u16(40);
  w.u16(0); // sub-object at x = 10, turned by parameter 0
  w.vec(10, 0, 0);
  w.vec(1, 0, 0);
  w.vec(0, 1, 0);
  w.vec(0, 0, 1);
  w.u16(21);
  w.u16(5);
  w.vec(0, 0, 0); // point 5 = origin
  w.u16(44);
  w.u16(5);
  w.vec(7, 7, 7); // special point: not a vertex
  w.u16(12);
  w.u16(6);
  w.u16(5);
  w.fix(2); // point 6 = point 5 + 2 z
  w.u16(2);
  w.u16(5);
  w.u16(6); // line 5-6
  w.u16(0);
  const size_t branch = w.pos(); // jnorm target:
  w.u16(5);
  w.u16(2); //   colour 2
  w.u16(4);
  w.u16(3);
  w.u16(1);
  w.u16(2);
  w.u16(3); //   polygon 1,2,3
  w.u16(0);
  w.put16(jnorm + 2, static_cast<uint16_t>(branch - jnorm));
  return w.b;
}

void testModel() {
  const std::vector<Rgba> vcolors = {{255, 255, 255}, {200, 0, 0}, {0, 200, 0}};
  Material tex;
  tex.name = "t";
  tex.color = {1, 2, 3};
  const std::vector<Material> textures = {tex};

  const Bytes data = buildModel();
  const ModelHeader h = parseModelHeader(data);
  CHECK(h.name == "testobj" && h.polygons == 4 && h.points == 7 &&
        h.programStart == 0x68 + 12);

  const Mesh m = decodeModel(data, vcolors, textures);
  CHECK(m.name == "testobj");
  CHECK(m.triangles.size() == 3);
  CHECK(m.lines.size() == 1);
  CHECK(m.materials.size() == 1);
  if (m.triangles.size() == 3 && m.lines.size() == 1) {
    // Branch first (depth-first), in its own colour; the fall-through keeps
    // colour 1.
    CHECK(m.triangles[0].color == vcolors[2] && m.triangles[0].material == -1);
    CHECK(m.triangles[1].color == vcolors[1] && m.triangles[1].material == -1);
    const Triangle &t = m.triangles[2];
    CHECK(t.material == 0 && t.color == tex.color);
    CHECK(t.uv[0] == (Uv{0, 0}) && t.uv[1] == (Uv{1, 0}) &&
          t.uv[2] == (Uv{0, 1}));
    // FU (x tail, y right, z up) -> viewer (x right, y up, z tail).
    const Triangle &t1 = m.triangles[1];
    CHECK(near(m.positions[t1.v[0]], {0, 0, 0}));
    CHECK(near(m.positions[t1.v[1]], {0, 0, 1})); // FU (1, 0, 0)
    CHECK(near(m.positions[t1.v[2]], {1, 0, 1})); // FU (1, 1, 0)
    // The sub-object's points are moved by its origin; op 44 leaves point 5
    // alone.
    CHECK(near(m.positions[m.lines[0].v[0]], {0, 0, 10}));
    CHECK(near(m.positions[m.lines[0].v[1]], {0, 2, 10}));
  }

  // The sub-object is a joint: its points follow parameter 0.
  {
    const RiggedModel r = decodeRiggedModel(data, vcolors, textures);
    CHECK(h.parameters == 1 && r.rig.parameterCount == 1);
    CHECK(r.rig.joints.size() == 1 &&
          r.mesh.positions.size() == m.positions.size());
    if (r.rig.joints.size() == 1 && m.lines.size() == 1) {
      const ModelJoint &j = r.rig.joints[0];
      CHECK(j.parent == -1 && j.parameter == 0 && !j.slides);
      CHECK(near(j.origin, {0, 0, 10}) && near(j.hinge, {0, 0, 1}));
      const uint32_t a = m.lines[0].v[0], b = m.lines[0].v[1];
      CHECK(r.rig.vertexJoint[a] == 0 && r.rig.vertexJoint[b] == 0);
      CHECK(r.rig.vertexJoint[m.triangles[0].v[0]] == -1);
      // A quarter turn about the hinge (FU x): FU z -> -y, i.e. viewer up ->
      // viewer left. The hinge point stays.
      const float quarter[1] = {90.f};
      const auto turned = r.rig.posed(r.mesh.positions, quarter);
      CHECK(near(turned[a], {0, 0, 10}) && near(turned[b], {-2, 0, 10}));
      CHECK(
          near(turned[m.triangles[0].v[1]], m.positions[m.triangles[0].v[1]]));
      const auto rest = r.rig.posed(r.mesh.positions, {});
      CHECK(near(rest[b], m.positions[b]));
    }
    // Op 41 slides along the hinge instead (FU x = viewer z).
    size_t sub = 0;
    Bytes slide = buildModel(nullptr, &sub);
    slide[sub] = 41;
    const RiggedModel r2 = decodeRiggedModel(slide, vcolors, textures);
    if (r2.rig.joints.size() == 1 && r2.mesh.lines.size() == 1) {
      CHECK(r2.rig.joints[0].slides);
      const float out[1] = {0.5f};
      const auto moved = r2.rig.posed(r2.mesh.positions, out);
      CHECK(near(moved[r2.mesh.lines[0].v[1]], {0, 2, 10.5f}));
    } else {
      CHECK(false);
    }
  }

  // What the game passes for the recorded controls: aileron / 4 and its
  // negative, elevator / 6, rudder / 4 of a turn; the Pitts' upper ailerons
  // repeat the lower; the Grob's airbrakes slide out by up to 1/8 m as the
  // lever goes from 127 (closed) to 0.
  {
    const float c[3] = {0.6f, 0.2f, -0.4f};
    const auto p = aircraftParameters(Aircraft::Extra, c, 2400.f);
    CHECK(p.size() == 6 && near(p[0], 18.f) && near(p[1], -18.f) &&
          near(p[2], 36.f) && near(p[3], -36.f) && near(p[4], 18.f) &&
          near(p[5], -18.f));
    const auto closed = aircraftParameters(Aircraft::Grob, c, 127.f);
    const auto open = aircraftParameters(Aircraft::Grob, c, 0.f);
    CHECK(closed.size() == 10 && open.size() == 10);
    CHECK(near(closed[8], 0.f) && near(closed[4], 0.f));
    CHECK(std::abs(open[8] - 0.124f) < 0.001f && open[9] == open[8]);
    // Wing bend: the load * 0xA7 / 65536 / 12 of a turn on all four hinges,
    // 0.749 deg at 1 g; nothing for the powered aircraft.
    const auto bent =
        aircraftParameters(Aircraft::Grob, c, 127.f, kGameGravity);
    CHECK(std::abs(bent[4] - 0.7494f) < 0.001f && bent[7] == bent[4]);
    CHECK(aircraftParameters(Aircraft::Extra, c, 0.f, 30.f) == p);
  }

  // A texture index outside the model's list gets the placeholder colour, not a
  // crash.
  const Mesh noTex = decodeModel(data, vcolors, {});
  CHECK(noTex.triangles.size() == 3 && noTex.triangles[2].material == -1);

  // Malformed programs throw.
  size_t jnorm = 0;
  Bytes bad = buildModel(&jnorm);
  Bytes outOfRange = bad;
  outOfRange[jnorm + 2] = 0xff;
  outOfRange[jnorm + 3] = 0x7f; // jump far past the end
  CHECK(throwsFormatError([&] { decodeModel(outOfRange, vcolors, textures); }));
  Bytes unknownOp = bad;
  unknownOp[0x74] = 19; // first instruction becomes the unused opcode 19
  CHECK(throwsFormatError([&] { decodeModel(unknownOp, vcolors, textures); }));
  Bytes undefinedPoint = bad;
  undefinedPoint[0x74 + 4] =
      1; // multires defines points 1..4, so point 0 is undefined
  CHECK(throwsFormatError(
      [&] { decodeModel(undefinedPoint, vcolors, textures); }));
  for (size_t cut : {size_t(0x50), size_t(0x80), bad.size() - 3})
    CHECK(throwsFormatError([&] {
      decodeModel(Bytes(bad.begin(), bad.begin() + cut), vcolors, textures);
    }));
  Bytes notModel = bad;
  notModel[2] = 11;
  CHECK(throwsFormatError([&] { parseModelHeader(notModel); }));

  // A branch to itself is visited once and terminates.
  Bytes loop = bad;
  loop[jnorm + 2] = 0;
  loop[jnorm + 3] = 0;
  CHECK(!throwsFormatError([&] { decodeModel(loop, vcolors, textures); }));

  // Random corruption must end in a mesh or a FormatError, never a crash or a
  // hang.
  uint32_t s = 12345;
  auto rnd = [&] {
    s = s * 1103515245u + 12345u;
    return s >> 16;
  };
  for (int i = 0; i < 3000; ++i) {
    Bytes fuzz = bad;
    for (int k = 0, n = 1 + rnd() % 4; k < n; ++k)
      fuzz[0x68 + rnd() % (fuzz.size() - 0x68)] = static_cast<uint8_t>(rnd());
    try {
      decodeModel(fuzz, vcolors, textures);
    } catch (const FormatError &) {
    }
  }
}

// An aircraft's pieces: models without their first ten bytes.
void testParts() {
  Bytes model = buildModel();
  Writer box;
  box.vec(1.5, 0.5, 0.25);
  std::copy(box.b.begin(), box.b.end(), model.begin() + 0x12);
  Writer center;
  center.vec(2, -3, 0.5);
  std::copy(center.b.begin(), center.b.end(), model.begin() + 0x36);
  const Bytes cut(model.begin() + 10, model.end());
  Writer list;
  const uint32_t first = 2 + 3 * 4, size = static_cast<uint32_t>(cut.size());
  list.u16(2);
  for (uint32_t i = 0; i < 3; ++i) list.u32(first + i * size);
  list.append(cut);
  list.append(cut);
  const auto library = [](const Bytes &parts) {
    ResBuilder rb;
    rb.add(ModelLibrary::kFirstParts + 2, 0, parts);
    return ModelLibrary(ResFile::fromBytes(rb.build()));
  };
  const auto parts = library(list.b).parts(Aircraft::Pitts);
  CHECK(parts.size() == 2);
  for (const ModelPart &p : parts) {
    CHECK(p.name == "testobj" && p.mesh.triangles.size() == 3);
    CHECK(near(p.halfSize, {1.5f, 0.5f, 0.25f}) &&
          near(p.center, {2, -3, 0.5f}));
  }
  CHECK(throwsFormatError([&] { library(list.b).parts(Aircraft::Extra); }));
  for (size_t n = 0; n < list.b.size(); n += 7) { // cut short
    const Bytes some(list.b.begin(), list.b.begin() + n);
    CHECK(throwsFormatError([&] { library(some).parts(Aircraft::Pitts); }));
  }
  Bytes bad = list.b;
  bad[6 + 3] = 0xff; // a piece far outside
  CHECK(throwsFormatError([&] { library(bad).parts(Aircraft::Pitts); }));
}

// Heights are i + 2j + tile, or with `continuous` a ramp over the whole area so
// that neighbouring tiles share their edges as in the game.
Bytes scenery(int columns, int rows, bool continuous = false,
              bool airfield = false) {
  ResBuilder rb;
  if (airfield) {
    // Two start positions (tile column, row, texel x, y, 16.16 heading), then
    // the field elevation at +0x124.
    Writer w;
    const int32_t starts[2][6] = {{1, 1, 64, 32, 0, -0x10000},
                                  {0, 1, 128, 0, 0x10000, 0}};
    for (const auto &r : starts)
      for (int32_t v : r) w.u32(static_cast<uint32_t>(v));
    // A place for a thermal, and one outside the area.
    const int32_t thermals[2][6] = {{0, 1, 10, 20, 33 << 16, 4 << 16},
                                    {3, 0, 0, 0, 33 << 16, 4 << 16}};
    for (const auto &r : thermals)
      for (int32_t v : r) w.u32(static_cast<uint32_t>(v));
    for (int i = 0; i < 8 * 6; ++i) w.u32(0xFFFFFFFF); // the rest unused
    w.b.resize(0x124, 0);
    w.u32(1234);
    w.b.resize(312, 0);
    rb.add(Scenery::kAirfield, 55, w.b);
  }
  Bytes pal(768, 0);
  pal[3 * 7] = 10;
  pal[3 * 7 + 1] = 20;
  pal[3 * 7 + 2] = 30;
  rb.add(Scenery::kPalette, 48, pal);
  Writer hdr;
  hdr.u32(static_cast<uint32_t>(columns));
  hdr.u32(static_cast<uint32_t>(rows));
  hdr.u32(0);
  hdr.u32(0);
  hdr.u32(0x20000);
  rb.add(Scenery::kHeader, 51, hdr.b);
  for (int t = 0; t < columns * rows; ++t) {
    const uint16_t base =
        static_cast<uint16_t>(Scenery::kFirstTile + Scenery::kTileStride * t);
    rb.add(base, 54, Bytes(4, 0));
    for (int lod = 0, side = 65; lod < Scenery::kLods;
         ++lod, side = side == 3 ? 2 : (side + 1) / 2) {
      Bytes px(static_cast<size_t>(side) * side);
      for (int j = 0; j < side; ++j)
        for (int i = 0; i < side; ++i) {
          const int step = 64 / (side - 1);
          const int gi = (t % columns) * 64 + i * step,
                    gj = (t / columns) * 64 + j * step;
          px[static_cast<size_t>(j) * side + i] =
              static_cast<uint8_t>(continuous ? (gi + gj) / 2 : i + 2 * j + t);
        }
      rb.addCompound(static_cast<uint16_t>(base + 1 + lod), 52,
                     {bitmapHeader(side, side, side), px});
    }
    for (int mip = 0; mip < Scenery::kMips; ++mip) {
      const int side = 256 >> mip;
      rb.add(static_cast<uint16_t>(base + 8 + mip), 53,
             Bytes(static_cast<size_t>(side) * side, 7));
    }
  }
  return rb.build();
}

void testScenery() {
  CHECK(sceneryFileName("3") == "CAT03LG.RES");
  CHECK(sceneryFileName("cat03sm") == "CAT03SM.RES");
  CHECK(sceneryFileName("CAT01LG.RES") == "CAT01LG.RES");
  CHECK(sceneryFileName("sedona") == "CAT02LG.RES");
  CHECK(sceneryFileName("Sky Bryce") == "CAT04LG.RES");
  CHECK(sceneryFileName("SKYBRYCE") == "CAT04LG.RES");
  CHECK(sceneryDisplayName("CAT05SM.RES") == "Dinan, France");
  CHECK(sceneryDisplayName("/cd/CATS/CAT00LG.RES") == "Denali, Alaska");
  CHECK(sceneryDisplayName("CATTEST.RES").empty());
  // The Windows 95 edition's.
  CHECK(sceneryFileName("Front Royal") == "CAT06LG.RES");
  CHECK(sceneryFileName("california") == "CAT10LG.RES");
  CHECK(sceneryDisplayName("CAT09LG.RES") == "Bordeaux, France");
  CHECK(sceneryDisplayName("CAT08SM.RES") == "New Hampshire");
  CHECK(sceneryDisplayName("CAT11LG.RES").empty());
  CHECK(std::string(sceneryName(7)) == "Glacier");
  CHECK(std::string(sceneryName(11)) == "?" &&
        std::string(sceneryName(-1)) == "?");
  CHECK(std::string(sceneryLocation(3).name) == "Springfield");
  CHECK(sceneryLocation(2).airfieldTile == 26);
  bool threw = false;
  try {
    sceneryLocation(kSceneryCount);
  } catch (const std::out_of_range &) {
    threw = true;
  }
  CHECK(threw);

  Scenery sc(ResFile::fromBytes(scenery(1, 2), "CATTEST.RES"));
  CHECK(sc.columns() == 1 && sc.rows() == 2 && sc.tileCount() == 2);
  const IndexedImage h = sc.heightmap(1, 0);
  CHECK(h.width == 65 && h.height == 65 && h.pixels[65 * 3 + 2] == 2 + 6 + 1);
  CHECK(sc.heightmap(0, 6).width == 2);
  const IndexedImage tex = sc.texture(0, 2);
  CHECK(tex.width == 64 && tex.pixels.size() == 64 * 64 && tex.pixels[0] == 7);

  TerrainOptions o;
  o.tileSize = 640.f;
  o.heightScale = 2.f;
  const Mesh m = sc.tileMesh(1, o);
  CHECK(m.name == "CATTEST tile 1");
  CHECK(m.positions.size() == 65 * 65 && m.triangles.size() == 64 * 64 * 2);
  CHECK(m.materials.size() == 1 && m.materials[0].texture &&
        m.materials[0].texture->width == 256);
  CHECK((m.materials[0].color == Rgba{10, 20, 30, 255}));
  CHECK(near(m.positions[0], {-320.f, 1 * 2.f, -320.f})); // height (0+0+1) * 2
  CHECK(near(m.positions[65 * 3 + 2],
             {-320.f + 20.f, (2 + 6 + 1) * 2.f, -320.f + 30.f}));
  const Bounds b = m.bounds();
  CHECK(near(b.min.x, -320.f) && near(b.max.x, 320.f) &&
        near(b.min.z, -320.f) && near(b.max.z, 320.f));
  CHECK(m.triangles[0].uv[0] == (Uv{0, 0}));

  CHECK(throwsFormatError([&] { sc.heightmap(2); }));
  CHECK(throwsFormatError([&] { sc.texture(0, 9); }));
  ResBuilder empty;
  CHECK(throwsFormatError([&] { Scenery(ResFile::fromBytes(empty.build())); }));
}

void testAirfield() {
  Scenery plain(ResFile::fromBytes(scenery(2, 2, true), "CATAREA.RES"));
  CHECK(!plain.airfield() && !plain.area().altimeter);
  CHECK(plain.location() == -1);

  Scenery sc(ResFile::fromBytes(scenery(2, 2, true, true), "CAT03SM.RES"));
  CHECK(sc.index() == -1 && sc.location() == 3);
  const auto info = sc.airfield();
  CHECK(info.has_value());
  if (!info) return;
  CHECK(info->elevationFeet == 1234);
  // Game metres: 768 per tile, 3 per texel; y points north, so negative.
  CHECK(near(info->starts[0].x, 768.f + 64 * 3.f));
  CHECK(near(info->starts[0].y, -(768.f + 32 * 3.f)));
  CHECK(near(info->starts[0].headingX, 0.f) &&
        near(info->starts[0].headingY, -1.f));
  CHECK(near(info->starts[1].x, 128 * 3.f) && near(info->starts[1].y, -768.f));
  CHECK(near(info->starts[1].headingX, 1.f));
  CHECK(info->thermals.size() == 1);
  CHECK(near(info->thermals[0].x, 30.f) && near(info->thermals[0].y, -828.f));
  CHECK(near(info->thermals[0].core, 33.f) &&
        near(info->thermals[0].strength, 4.f));

  // The reference ground is under start 0: texel (64, 32) of tile (1, 1) is
  // sample (80, 72) of the continuous heights, (80 + 72) / 2 = 76 steps of
  // 3 * 2 game metres. The same at any tile size and height scale.
  TerrainOptions scaled;
  scaled.tileSize = 640.f;
  scaled.heightScale = 1.f;
  for (const TerrainOptions &o : {TerrainOptions{}, scaled}) {
    const TerrainArea a = sc.area(o);
    CHECK(a.location == 3 && a.altimeter.has_value());
    if (!a.altimeter) continue;
    CHECK(near(a.altimeter->referenceGround, 76 * 6.f));
    CHECK(near(a.altimeter->feet(76 * 6.f), 1234.f));
    CHECK(near(a.altimeter->feet(76 * 6.f + 100.f), 1234.f + 328.f));
    CHECK(near(a.altimeter->metres(76 * 6.f), 1234.f / 3.28f));
  }
}

// A course of two hoops: high scores, then 0x44 bytes per hoop.
Bytes hoopCourse() {
  Writer w;
  for (int i = 0; i < 5; ++i) {
    for (int k = 0; k < 4; ++k)
      w.u32(static_cast<uint32_t>((10 * (k + 1) + i) << 16));
    w.u32(static_cast<uint32_t>(i));
  }
  for (int i = 0; i < 5; ++i) {
    const std::string name = "Pilot" + std::to_string(i);
    for (size_t k = 0; k < 20; ++k)
      w.b.push_back(k < name.size() ? static_cast<uint8_t>(name[k]) : 0);
  }
  for (int i = 0; i < 5; ++i) w.u32(static_cast<uint32_t>(6 + 16 * i));
  w.b.push_back(2); // hoop count (i16) at 0xDC
  w.b.push_back(0);
  w.b.resize(HoopCourse::kHeaderSize, 0);
  // Hoop 0: kind 1, size 8, colour 21, at texel (100, 200, 300), flying
  // east (row 0 points west), wrapped once in x. Hoop 1: pulsing, kind 3.
  const uint8_t head[2][3] = {{1, 8, 21}, {0x43, 16, 51}};
  const int32_t rows[2][9] = {{-0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x10000},
                              {0, 0x10000, 0, -0x10000, 0, 0, 0, 0, 0x10000}};
  const int16_t wraps[2][2] = {{1, 0}, {0, -1}};
  for (int k = 0; k < 2; ++k) {
    w.b.push_back(head[k][0]);
    w.b.push_back(head[k][1]);
    w.b.push_back(head[k][2]);
    w.b.resize(w.b.size() + 13, 0xEE); // in-memory state
    for (int v : {100, 200, 300}) w.u32(static_cast<uint32_t>((v + k) << 16));
    for (int32_t v : rows[k]) w.u32(static_cast<uint32_t>(v));
    for (int16_t v : wraps[k]) {
      w.b.push_back(static_cast<uint8_t>(v & 0xFF));
      w.b.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    }
  }
  return w.b;
}

void testHoops() {
  CHECK(HoopCourse::numberFromName("HOOP013.DAT") == 11);
  CHECK(HoopCourse::numberFromName("hoop313g.rec") == 203);
  CHECK(HoopCourse::numberFromName("/x/HOOP100") == 64);
  CHECK(HoopCourse::numberFromName("HOOP018.DAT") == -1); // not octal
  CHECK(HoopCourse::numberFromName("DEMO.03") == -1);
  CHECK(HoopCourse::fileName(11) == "HOOP013.DAT");
  CHECK(HoopCourse::fileName(203) == "HOOP313.DAT");

  const Bytes data = hoopCourse();
  HoopCourse c = HoopCourse::parse(data, 5);
  CHECK(c.number == 5 && c.hoops.size() == 2);
  CHECK(near(c.scores[0].splits[0], 10.f) && near(c.scores[2].splits[3], 42.f));
  CHECK(c.scores[3].missed == 3 && c.scores[4].pilot == "Pilot4");
  CHECK(c.scores[0].aircraft == Aircraft::Extra &&
        c.scores[4].aircraft == Aircraft::Grob);
  if (c.hoops.size() != 2) return;
  const Hoop &h = c.hoops[0];
  CHECK(h.kind == 1 && !h.pulsing && h.size == 8 && h.colour == 21);
  // Texels times 3, y south becomes north, plus 1536 texels per wrap.
  CHECK(near(h.position, {(100 + 1536) * 3.f, -200 * 3.f, 300 * 3.f}));
  CHECK(near(h.direction(), {1, 0, 0})); // flying east
  CHECK(near(h.ringSize(), 9.f) && near(h.pyramidSize(), 1.5f));
  CHECK(near(h.angles()[0], -45.f) && near(h.angles()[4], 180.f));
  const Hoop &p = c.hoops[1];
  CHECK(p.kind == 3 && p.pulsing && p.size == 16 && p.colour == 51);
  CHECK(near(p.position, {101 * 3.f, -(201 - 1536) * 3.f, 301 * 3.f}));
  CHECK(near(p.direction(), {0, 1, 0})); // row 0 (0, 1, 0) south: north
  CHECK(near(p.pyramidSize(), 1.5f) && near(p.angles()[2], 54.f, 0.01f));
  CHECK(near(hoopPulse(p, 0, 1.f), 1.f) && near(hoopPulse(p, 0, 3.5f), 0.5f));
  CHECK(near(hoopPulse(p, 0, 0.f), 1.f / 16)); // at least one texel
  CHECK(near(hoopPulse(h, 0, 3.5f), 1.f));     // not pulsing

  // Shifted by whole 4608 m repeats to the start.
  HoopCourse moved = c;
  moved.alignTo({100.f, 0.f, 0.f});
  CHECK(near(moved.hoops[0].position.x, 300.f) && moved.hoops[0].wrapX == 0);
  CHECK(near(moved.hoops[1].position.x, 303.f - 4608.f));

  // Six pyramids of four faces; apexes 2s - 2r texels from the centre, bases
  // s + 2r, in planes through the ring's axis.
  Palette pal{};
  for (size_t i = 0; i < pal.size(); ++i)
    pal[i] = {static_cast<uint8_t>(i), 0, 0, 255};
  CHECK(hoopColour(h, 0) == 21 && hoopColour(h, 7, 0) == 23 &&
        hoopColour(h, 40, 0) == 25 && hoopColour(p, 5, 0) == 14);
  const Mesh m = hoopMesh(h, pal, hoopColour(h, 0), 2);
  CHECK(m.positions.size() == 24 && m.triangles.size() == 24);
  if (m.positions.size() != 24) return;
  auto dist = [&](size_t i) {
    const glm::vec3 d = m.positions[i] - h.position;
    return glm::length(glm::vec2(d.y, d.z)) / 3.f; // texels, off the axis
  };
  CHECK(near(dist(0), 2 * 9.f - 2 * 1.5f, 1e-3f));
  CHECK(std::abs(m.positions[0].x - h.position.x) < 1e-3f);
  CHECK(m.triangles[0].color == pal[21] && m.triangles[3].color == pal[24]);
  CHECK(m.triangles[8].color == pal[51]); // pyramid 2 highlighted
  // A pulse scales the ring, not the pyramids.
  const Mesh half = hoopMesh(h, pal, 21, -1, 0.5f);
  const glm::vec3 apex = half.positions[0];
  CHECK(near(std::hypot(apex.y - h.position.y, apex.z - h.position.z) / 3.f,
             9.f - 3.f, 1e-3f));

  Bytes cut = data;
  cut.pop_back();
  CHECK(throwsFormatError([&] { HoopCourse::parse(cut); }));
}

void testCockpitPanels() {
  using I = Instrument;
  for (Aircraft a : kAllAircraft) {
    const CockpitPanel &p = cockpitPanel(a);
    CHECK(p.texture >= 0x1b58 && p.dials.size() == 5);
    int airspeed = 0, altimeter = 0, g = 0;
    for (const Dial &d : p.dials) {
      airspeed += d.instrument == I::Airspeed;
      altimeter += d.instrument == I::Altimeter;
      g += d.instrument == I::GMeter;
      for (size_t k = 1; k < d.scale.size(); ++k) // ascending both ways
        CHECK(d.scale[k].first > d.scale[k - 1].first &&
              d.scale[k].second > d.scale[k - 1].second);
    }
    CHECK(airspeed == 1 && altimeter == 1 && g == 1);
  }

  // Scales: interpolated, held at the ends; the Grob's goes round past 360.
  const Dial &grob = cockpitPanel(Aircraft::Grob).dials[0];
  CHECK(grob.instrument == I::Airspeed);
  CHECK(near(dialAngle(grob, 100), 352.f) && near(dialAngle(grob, 150), 438.f));
  CHECK(near(dialAngle(grob, 500), 459.f) && near(dialAngle(grob, -5), -10.f));
  const Dial &vsi = cockpitPanel(Aircraft::Extra).dials[0];
  CHECK(near(dialAngle(vsi, 0), -90.f) && near(dialAngle(vsi, 1000), 0.f) &&
        near(dialAngle(vsi, -3000), -270.f));

  // Units: true values, or the game's (mph read as knots; x 1.852 for km/h).
  InstrumentReadings r;
  r.airspeed = 50; // m/s
  r.verticalSpeed = 5;
  r.asGame = false;
  CHECK(near(dialValue(grob, SpeedUnit::Knots, r), 97.1922f, 1e-3f));
  CHECK(near(dialValue(grob, SpeedUnit::MilesPerHour, r), 111.8468f, 1e-3f));
  CHECK(near(dialValue(grob, SpeedUnit::KilometresPerHour, r), 180.f, 1e-3f));
  CHECK(near(dialValue(vsi, SpeedUnit::Knots, r), 984.252f, 1e-2f));
  r.asGame = true;
  CHECK(near(dialValue(grob, SpeedUnit::Knots, r), 111.6f, 1e-2f));
  CHECK(near(dialValue(grob, SpeedUnit::KilometresPerHour, r), 206.68f, 1e-2f));
  CHECK(near(dialValue(vsi, SpeedUnit::Knots, r), 958.5f, 0.1f));

  // Painting: a needle at the reading, nothing else changed far from the
  // dials; on a distorted dial it follows the distortion.
  CockpitPanel p;
  p.dials = {
      {I::GMeter, {32.5f, 32.5f}, {0, -20}, {10, 0}, {{0, 0}, {10, 360}}}};
  Image clean(64, 64);
  std::fill(clean.rgba.begin(), clean.rgba.end(), uint8_t(0));
  Image out;
  auto bright = [&](float x, float y) {
    return out.rgba[(static_cast<size_t>(y) * 64 + static_cast<size_t>(x)) *
                    4] > 128;
  };
  r = {};
  r.load = 2.5f; // a quarter turn: 3 o'clock, 10 texels out
  paintNeedles(out, clean, p, r);
  CHECK(bright(32 + 6, 32) && !bright(32, 32 - 12) && !bright(32 - 6, 32));
  r.load = 0; // 12 o'clock, 20 texels up (the dial is twice as tall)
  paintNeedles(out, clean, p, r);
  CHECK(bright(32, 32 - 9) && !bright(32 + 6, 32));
  CHECK(out.rgba[0] == 0 && out.rgba[(64 * 64 - 1) * 4] == 0);
  // Telltales: red at the lowest load, green at the highest, under the
  // needle; only when asked for.
  auto texelAt = [&](float x, float y) {
    return out.pixel(static_cast<int>(x), static_cast<int>(y));
  };
  r = {};
  r.load = 0;       // up
  r.loadMin = 2.5f; // 3 o'clock
  r.loadMax = 5;    // 6 o'clock
  paintNeedles(out, clean, p, r);
  CHECK(texelAt(32 + 5, 32)[0] == 0 && texelAt(32, 32 + 5)[1] == 0);
  r.telltales = true;
  paintNeedles(out, clean, p, r);
  const uint8_t *low = texelAt(32 + 5, 32), *high = texelAt(32, 32 + 5);
  CHECK(low[0] > 128 && low[1] < 80);   // red
  CHECK(high[1] > 128 && high[0] < 80); // green
  CHECK(bright(32, 32 - 9));            // the needle still on top
  r.loadMin = r.loadMax = 50;           // held at +-10 g: a whole turn
  paintNeedles(out, clean, p, r);
  CHECK(texelAt(32, 32 - 5)[1] > 100); // green, under the needle's base

  // A painted needle is covered in the colour beside it.
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 64; ++x)
      clean.rgba[(static_cast<size_t>(y) * 64 + x) * 4] =
          x == 32 && y < 32 ? 255 : 20;
  p.paintedNeedles = {{0, 0.f}};
  p.dials[0].scale = {{0, 180}, {10, 181}}; // our needle points down
  paintNeedles(out, clean, p, r);
  CHECK(out.rgba[(static_cast<size_t>(20) * 64 + 32) * 4] < 40);
}

void testYawString() {
  // A canopy rising 0.3 m per metre aft (z), flat across.
  YawString s;
  s.anchor = {0, 0.416f, -0.68f}; // 2 cm above the surface there
  s.length = 0.1f;
  auto top = [](float z) { return 0.6f + 0.3f * z; };
  s.canopy = {{glm::vec3{-1, top(-2), -2}, glm::vec3{1, top(-2), -2},
               glm::vec3{1, top(2), 2}},
              {glm::vec3{-1, top(-2), -2}, glm::vec3{1, top(2), 2},
               glm::vec3{-1, top(2), 2}}};
  float h = 0;
  glm::vec3 n{0.f};
  CHECK(s.surface(0, -0.68f, h, n) && near(h, top(-0.68f), 1e-5f));
  CHECK(n.y > 0.9f && n.z < 0); // out and forward
  CHECK(!s.surface(3, 0, h, n));

  // Air straight aft: along the centre line, up the slope, 2 cm above it.
  auto points = s.lay({0, 0, 1}, 5);
  CHECK(points.size() == 6);
  const glm::vec3 end = points.back();
  CHECK(near(points[0], s.anchor));
  CHECK(std::abs(end.x) < 1e-5f && end.z > s.anchor.z + 0.09f);
  CHECK(near(end.y, top(end.z) + 0.02f, 1e-4f));
  float length = 0;
  for (size_t i = 1; i < points.size(); ++i)
    length += glm::distance(points[i], points[i - 1]);
  CHECK(near(length, 0.1f, 2e-3f));
  // Air from the right (x > 0 is right): the string blows to the left.
  points = s.lay({-0.3f, 0, 1}, 5);
  CHECK(points.back().x < -0.02f);
  // One segment: the game's straight line.
  CHECK(s.lay({0, 0, 1}, 1).size() == 2 && s.lay({0, 0, 1}, 99).size() == 9);
  // Still air: aft.
  CHECK(s.lay({0, 0, 0}, 3).back().z > s.anchor.z);

  // Flying ahead (z < 0) and slipping to the right, the air comes from the
  // right; turning the nose left (about up) at the string, ahead of the
  // origin, moves it left and the air comes from the left.
  CHECK(s.airflow({10, 0, -30}, {0, 0, 0}, {0, 0, 0}).x < 0);
  CHECK(s.airflow({0, 0, -30}, {0, 1, 0}, {0, 0, 0}).x > 0);
  StringFlow flow;
  flow.follow({-30, 0, 30}, 0.f); // there at once
  CHECK(near(flow.direction.x, -std::sqrt(0.5f), 1e-4f));
  flow.follow({0, 0, 30}, 0.02f); // eased
  CHECK(flow.direction.x < -0.3f);
  for (int i = 0; i < 60; ++i) flow.follow({0, 0, 30}, 0.02f);
  CHECK(near(flow.direction, {0, 0, 1}, 1e-3f));
  flow.follow({1, 0, 0}, 0.f); // hardly moving: aft
  CHECK(near(flow.direction, {0, 0, 1}));

  // The ribbon: one position for each vertex added to the mesh; 3 mm wide, or
  // about a pixel where that is wider.
  Mesh mesh;
  s.addRibbon(mesh);
  const glm::vec3 eye{0, 0.45f, 0};
  std::vector<glm::vec3> wide, thin;
  s.appendRibbon({0, 0, 1}, 5, eye, pixelSize(70.f, 200), wide);
  s.appendRibbon({0, 0, 1}, 5, eye, pixelSize(70.f, 2000), thin);
  CHECK(mesh.positions.size() == wide.size() && thin.size() == wide.size());
  CHECK(near(glm::distance(thin[0], thin[1]), 0.003f, 1e-5f));
  const float pixels = glm::distance(wide[0], wide[1]) /
                       (pixelSize(70.f, 200) * glm::distance(eye, s.anchor));
  CHECK(pixels > 1.f && pixels < 1.5f);
}

// An area built from heights in metres rather than from a scenery file.
void testAreaFromHeights() {
  // A slope in quarter metres, 1 m per sample going east, on 2 x 1 tiles.
  auto source = [](int index) {
    TileSource t;
    t.areaName = "MADEUP";
    t.index = index;
    for (int j = 0; j < kTileSamples; ++j)
      for (int i = 0; i < kTileSamples; ++i)
        t.heights.push_back(1700.25f + index * 64 + i + (j % 2) * 0.5f);
    t.photo = [](int lod) {
      auto photo = std::make_shared<Image>();
      photo->width = photo->height = 512 >> lod;
      photo->rgba.assign(size_t(photo->width) * photo->height * 4, 128);
      return photo;
    };
    return t;
  };
  TerrainArea a;
  a.columns = 2;
  a.rows = 1;
  a.tileSize = 768;
  for (int t = 0; t < 2; ++t) a.addTile(source(t), 3, 5.f);
  CHECK(a.tiles.size() == 2 && a.lodCount() == 3);
  CHECK(a.tiles[1].column == 1 && a.tiles[1].row == 0);
  CHECK(a.tileMesh(a.tiles[1], 2).name == "MADEUP tile 1 LOD2");
  CHECK(a.tiles[1].levels[1].texture->width == 256);
  CHECK(a.bounds().min.x == -768 && a.bounds().max.x == 768);
  CHECK(a.bounds().min.y == 1695.25f && a.bounds().max.y == 1828.75f);
  CHECK(a.heightAt(-768, -384) == 1700.25f);
  CHECK(a.heightAt(12, -384) == 1765.25f);
  // The north edge is straight. The west edge zigzags by half a metre, which
  // the coarser levels, taking every second sample, leave out.
  CHECK(tileEdgeGap(source(0).heights, 1) == 0);
  CHECK(tileEdgeGap(source(0).heights, 3) == 0.5f);
  bool threw = false;
  try {
    TileSource broken = source(0);
    broken.heights.pop_back();
    a.addTile(broken, 1, 0);
  } catch (const std::invalid_argument &) {
    threw = true;
  }
  CHECK(threw && a.tiles.size() == 2);
}

void testArea() {
  Scenery sc(ResFile::fromBytes(scenery(2, 2, true), "CATAREA.RES"));
  TerrainOptions o;
  o.tileSize = 640.f;
  o.heightScale = 1.f;
  o.lodCount = 3;
  const TerrainArea a = sc.area(o);
  CHECK(a.name == "CATAREA" && a.columns == 2 && a.rows == 2 &&
        a.tiles.size() == 4 && a.lodCount() == 3);
  if (a.tiles.size() != 4 || a.lodCount() != 3) return;

  // Row by row: tile 3 is column 1, row 1, centred at (+320, +320); full detail
  // plus skirts.
  const TerrainTile &t3 = a.tiles[3];
  CHECK(t3.column == 1 && t3.row == 1);
  for (int lod = 0; lod < 3; ++lod) {
    const size_t n = 64 / (1u << lod) + 1;
    const Mesh m = a.tileMesh(t3, lod);
    CHECK(m.positions.size() == n * n + 4 * n);
    CHECK(m.triangles.size() == 2 * (n - 1) * (n - 1) + 8 * (n - 1));
    CHECK(tileTriangleCount(lod, true) == m.triangles.size());
  }
  const Mesh full = a.tileMesh(t3, 0);
  CHECK(near(full.positions[0], {0.f, (64 + 64) / 2.f, 0.f}));
  CHECK(near(full.positions[64 * 65 + 64], {640.f, (128 + 128) / 2.f, 640.f}));
  const Bounds b = a.bounds();
  CHECK(near(b.min.x, -640.f) && near(b.max.x, 640.f) &&
        near(b.min.z, -640.f) && near(b.max.z, 640.f));
  CHECK(b.min.y < 0.f); // skirts hang below the lowest point (height 0)

  // Counter-clockwise is the front: the ground faces up, and each skirt faces
  // away from the tile.
  for (int lod = 0; lod < 3; ++lod) {
    const Mesh m = a.tileMesh(t3, lod);
    const size_t n = static_cast<size_t>(
        std::lround(std::sqrt(m.positions.size() + 4.0)) - 2);
    const size_t ground = 2 * (n - 1) * (n - 1);
    const glm::vec3 centre{320.f, 0.f, 320.f};
    bool up = true, outward = true;
    for (size_t t = 0; t < m.triangles.size(); ++t) {
      const auto &v = m.triangles[t].v;
      const glm::vec3 p = m.positions[v[0]];
      const glm::vec3 normal =
          glm::cross(m.positions[v[1]] - p, m.positions[v[2]] - p);
      if (t < ground)
        up = up && normal.y > 0;
      else
        outward = outward && glm::dot(normal, p - centre) > 0;
    }
    CHECK(up);
    CHECK(outward);
  }

  // Neighbours meet exactly at every level (coarser levels subsample the full
  // heights).
  for (int lod = 0; lod < 3; ++lod) {
    const int n = 64 / (1 << lod) + 1;
    const Mesh west = a.tileMesh(a.tiles[0], lod),
               east = a.tileMesh(a.tiles[1], lod);
    bool same = true;
    for (int j = 0; j < n; ++j) {
      const glm::vec3 &l = west.positions[static_cast<size_t>(j) * n + (n - 1)];
      const glm::vec3 &r = east.positions[static_cast<size_t>(j) * n];
      same = same && near(l, r);
    }
    CHECK(same);
  }

  // Ground height: exact at samples, interpolated between them, nothing
  // outside.
  CHECK(a.heightAt(0.f, 0.f) && near(*a.heightAt(0.f, 0.f), 64.f));
  CHECK(a.heightAt(-625.f, -640.f) &&
        near(*a.heightAt(-625.f, -640.f), 0.5f)); // halfway between 0 and 1
  CHECK(!a.heightAt(700.f, 0.f) && !a.heightAt(0.f, -641.f));
  // Within a square it is the plane of one of two triangles, as in the game:
  // of its corners toward -x and -z, or of the opposite one, and both the rest.
  {
    fu::TerrainArea b = a;
    auto &h = b.tiles[0].heights;
    h[0] = 1, h[1] = 5, h[65] = 3, h[66] = 27;
    const float s = b.sampleSpacing();
    const auto at = [&](float u, float v) {
      return *b.heightAt(-640.f + u * s, -640.f + v * s);
    };
    CHECK(near(at(0.25f, 0.25f), 1 + 0.25f * 4 + 0.25f * 2));
    CHECK(near(at(0.5f, 0.5f), 4.f));
    CHECK(near(at(0.75f, 0.75f), 27 - 0.25f * 24 - 0.25f * 22));
  }

  // Mirrored grid: the area itself, then reflected copies on every side.
  auto cell = [&](int c, int r) { return a.mirrorCell(c, r); };
  CHECK(cell(1, 0).tile == 1 && !cell(1, 0).flipX && !cell(1, 0).flipZ);
  CHECK(cell(2, 0).tile == 1 && cell(2, 0).flipX); // east edge reflects
  CHECK(cell(3, 0).tile == 0 && cell(3, 0).flipX);
  CHECK(cell(4, 0).tile == 0 && !cell(4, 0).flipX); // period of 2 columns
  CHECK(cell(-1, 0).tile == 0 && cell(-1, 0).flipX);
  // Two copies west the columns read forwards again; one row north is flipped.
  CHECK(cell(-3, -1).tile == 1 && !cell(-3, -1).flipX && cell(-3, -1).flipZ);
  CHECK(near(cell(2, -1).center, {960.f, 0.f, -960.f}));
  CHECK(a.cellAt(0.f, -1.f) == std::make_pair(1, 0));
  CHECK(a.cellAt(-641.f, 1300.f) == std::make_pair(-1, 3));
  // Heights continue across the edge as in a mirror, and match inside.
  CHECK(near(*a.heightAtMirrored(0.f, 0.f), *a.heightAt(0.f, 0.f)));
  CHECK(near(*a.heightAtMirrored(-655.f, -640.f), *a.heightAt(-625.f, -640.f)));
  CHECK(near(*a.heightAtMirrored(640.f + 2560.f + 10.f, 5.f),
             *a.heightAt(640.f - 10.f, 5.f)));
  CHECK(a.heightAtMirrored(640.f, 640.f).has_value()); // the far corner

  // Without skirts the tiles are bare grids.
  o.skirts = false;
  {
    const TerrainArea bare = sc.area(o);
    CHECK(bare.tileMesh(bare.tiles[0], 0).triangles.size() == 2 * 64 * 64);
  }

  // Level selection: full detail inside the distance, one level coarser per
  // doubling.
  Bounds box;
  box.extend(glm::vec3{0, 0, 0});
  box.extend(glm::vec3{10, 10, 10});
  CHECK(selectLod(box, {5, 5, 5}, 10.f, 3) == 0);
  CHECK(selectLod(box, {10 + 9.f, 5, 5}, 10.f, 3) == 0);
  CHECK(selectLod(box, {10 + 15.f, 5, 5}, 10.f, 3) == 1);
  CHECK(selectLod(box, {10 + 25.f, 5, 5}, 10.f, 3) == 2);
  CHECK(selectLod(box, {10 + 500.f, 5, 5}, 10.f, 3) ==
        2); // clamped to the coarsest
  CHECK(selectLod(box, {10 + 500.f, 5, 5}, 10.f, 1) == 0);

  // appendMesh remaps vertices and materials.
  Mesh merged;
  appendMesh(merged, a.tileMesh(a.tiles[0], 2));
  appendMesh(merged, a.tileMesh(a.tiles[1], 2));
  const Mesh second = a.tileMesh(a.tiles[1], 2);
  CHECK(merged.positions.size() == 2 * second.positions.size() &&
        merged.materials.size() == 2);
  const Triangle &last = merged.triangles.back();
  CHECK(last.material == 1 &&
        last.v[0] == second.triangles.back().v[0] + second.positions.size());
}

// A recording: 18-byte header, then blocks of 50 80-byte slots with samples
// from the front, status records from the back and two counters at +4000.
struct RecSample {
  double t, x, y, z;
  double heading; // degrees, 0 = north, 90 = east
  double vx, vy, vz;
};

void recBlock(Writer &w, const std::vector<RecSample> &samples,
              int statusSlots) {
  const size_t start = w.pos();
  for (const auto &s : samples) {
    w.fix(s.t);
    w.vec(s.x, s.y, s.z);
    const double h = s.heading * 3.14159265358979 / 180.0;
    // Rows: right, forward, up; stored about 1.6% short, as in the game.
    const double k = 0.984;
    w.vec(std::cos(h) * k, -std::sin(h) * k, 0);
    w.vec(std::sin(h) * k, std::cos(h) * k, 0);
    w.vec(0, 0, k);
    w.vec(s.vx, s.vy, s.vz);
    w.fix(0.25);
    w.fix(-0.5);
    w.fix(0);
    w.fix(2400);
  }
  // Stale slots (left over from an earlier flight), then the status records.
  while (w.pos() < start + (50 - statusSlots) * 80) w.u32(0xdeadbeef);
  for (int i = 0; i < statusSlots; ++i) {
    w.fix(samples.front().t + i);
    for (int v = 1; v < 20; ++v) w.u32(static_cast<uint32_t>(v));
  }
  w.u32(static_cast<uint32_t>(50 - statusSlots));
  w.u32(static_cast<uint32_t>(samples.size() - 1));
}

void testRecording() {
  Writer w;
  const uint8_t header[18] = {1, 2,  0, 0, 0, 3,  0, 0, 0,
                              0, 36, 0, 0, 0, 54, 0, 0, 0};
  for (uint8_t b : header) w.u8(b);
  recBlock(w,
           {{0.0, 100, -200, 50, 90, 40, 0, 0},
            {0.5, 120, -200, 50, 90, 40, 0, 0},
            {1.0, 140, -200, 52, 0, 0, 40, 0}},
           2);
  recBlock(w, {{1.5, 140, -180, 54, 0, 0, 40, 0}}, 1);
  const Recording r = Recording::parse(w.b, "DEMO.99");
  // Written, it is the same flight again.
  const auto same = [](const Recording &a, const Recording &b) {
    if (a.area != b.area || a.aircraft != b.aircraft || a.width != b.width ||
        a.depth != b.depth || a.samples.size() != b.samples.size())
      return false;
    for (size_t i = 0; i < a.samples.size(); ++i) {
      const RecordingSample &s = a.samples[i], &t = b.samples[i];
      if (s.time != t.time || s.position != t.position ||
          s.velocity != t.velocity || s.controls != t.controls ||
          s.rpm != t.rpm)
        return false;
      for (int k = 0; k < 3; ++k)
        if (!near(s.axes[k], t.axes[k], 3e-5f)) return false;
    }
    return true;
  };
  CHECK(same(r, Recording::parse(r.write(), "DEMO.99")));
  Recording longer = r; // more than a block
  longer.area = Recording::kOtherArea;
  while (longer.samples.size() < 101) {
    RecordingSample s = longer.samples.back();
    s.time += 0.25f;
    s.position.x -= 3.f;
    longer.samples.push_back(s);
  }
  CHECK(longer.write().size() == 18 + 3 * 4008);
  CHECK(same(longer, Recording::parse(longer.write(), "x")));
  // One over none of the game's areas goes by its name, and by the size.
  TerrainArea field;
  field.columns = 6;
  field.rows = 9;
  longer.name = "flights/Boulder-20261230-101146.rec";
  CHECK(longer.belongsTo(field, Recording::kOtherArea, "boulder"));
  CHECK(!longer.belongsTo(field, Recording::kOtherArea, "bould"));
  CHECK(!longer.belongsTo(field, Recording::kOtherArea, ""));
  CHECK(!longer.belongsTo(field, 2, "boulder"));
  CHECK(r.belongsTo(field, 2, "sedona") && !r.belongsTo(field, 3, "sedona"));
  field.rows = 8;
  CHECK(!longer.belongsTo(field, Recording::kOtherArea, "boulder"));
  longer.samples[7].position.x = 40000; // over 32767 m
  CHECK(throwsFormatError([&] { longer.write(); }));
  longer.samples.clear();
  CHECK(throwsFormatError([&] { longer.write(); }));
  Bytes unknown = w.b;
  unknown[5] = 5; // no sixth aircraft
  CHECK(throwsFormatError([&] { Recording::parse(unknown, "DEMO.99"); }));
  CHECK(r.area == 2 && r.aircraft == Aircraft::Sukhoi && r.width == 36 &&
        r.depth == 54);
  CHECK(r.samples.size() == 4 && r.status.size() == 3);
  CHECK(near(r.startTime(), 0.f) && near(r.endTime(), 1.5f));
  const RecordingSample &s0 = r.samples[0];
  CHECK(near(s0.position, {100, -200, 50}) && near(s0.velocity, {40, 0, 0}));
  CHECK(near(s0.axes[1], {1, 0, 0}));  // heading east: forward = +x
  CHECK(near(s0.axes[0], {0, -1, 0})); // right wing south
  CHECK(near(s0.axes[2], {0, 0, 1}));
  CHECK(near(s0.controls[0], 0.25f) && near(s0.controls[1], -0.5f) &&
        near(s0.rpm, 2400.f));
  CHECK(near(r.status[1].time, 1.f) && r.status[0].raw[5] == 5);
  // Level flight, wings level: the load is 1 g however the heading turns
  // (the turn here is horizontal, so it adds nothing along up).
  for (const auto &smp : r.samples) CHECK(near(smp.load, kGameGravity));
  {
    // Placing a demo: where it was flown over its own area, else over the
    // point given and clear of the ground.
    TerrainArea area;
    area.columns = 36 / 6, area.rows = 54 / 6;
    const auto first = [](const Recording &d) {
      return d.samples.front().position;
    };
    CHECK(near(first(placedDemo(r, area, true, 300, 500, {7, -8, 0})),
               {100, -200, 50}));
    const Recording moved = placedDemo(r, area, false, 300, 500, {7, -8, 0});
    CHECK(near(first(moved), {7, -8, 900}));
    CHECK(near(moved.samples[1].position, {27, -8, 900}));
    CHECK(near(moved.samples[1].velocity, r.samples[1].velocity));
    std::swap(area.columns, area.rows); // another layout of the same area
    CHECK(near(first(placedDemo(r, area, true, 300, 500, {7, -8, 0})),
               {7, -8, 900}));
    Recording deep = r; // ends 1000 m lower: raised by what is missing
    deep.samples.back().position.z -= 1000;
    CHECK(near(first(placedDemo(deep, area, false, 300, 500, {7, -8, 0})),
               {7, -8, 300 + 100 + 996}));
    // The landing stays on its runway, or isn't flown at all.
    Recording landing = r;
    landing.name = "DEMO.03";
    const float dz = replayHeightOffset("DEMO.03", 532.f);
    CHECK(near(first(placedDemo(landing, area, true, 532, 0, {7, -8, 0})),
               {100, -200, 50 + dz}));
    bool refused = false;
    try {
      placedDemo(landing, area, false, 532, 0, {7, -8, 0});
    } catch (const std::runtime_error &) {
      refused = true;
    }
    CHECK(refused);
  }
  {
    // A pull-up: vertical speed growing by 9.8 m/s each second is 2 g.
    Recording pull;
    for (int i = 0; i < 5; ++i) {
      RecordingSample smp;
      smp.time = 0.25f * i;
      smp.velocity = {50.f, 0.f, kGameGravity * smp.time};
      smp.axes = {glm::vec3{0, -1, 0}, glm::vec3{1, 0, 0}, glm::vec3{0, 0, 1}};
      pull.samples.push_back(smp);
    }
    pull.computeLoads();
    for (const auto &smp : pull.samples)
      CHECK(near(smp.load, 2.f * kGameGravity));
    CHECK(near(pull.at(0.6f).load, 2.f * kGameGravity));
  }

  // Between samples: on the straight segment exactly halfway; the turn
  // between 1.0 and 1.5 s slerps the heading.
  CHECK(near(r.at(0.25f).position, {110, -200, 50}));
  const RecordingSample mid = r.at(0.75f);
  const float yaw = std::atan2(mid.axes[1].x, mid.axes[1].y) * 57.29578f;
  CHECK(std::abs(yaw - 45.f) < 0.1f);
  CHECK(near(r.at(-5.f).position, s0.position));
  CHECK(near(r.at(99.f).position, r.samples.back().position));

  // Game metres to the area mesh: 768 m tiles, x east from the north-west
  // corner, y north (negative inside the area), z up.
  TerrainArea a;
  a.columns = 6;
  a.rows = 9;
  a.tileSize = 768.f;
  a.heightUnit = 1.25f;
  a.heightStep = 1.25f * 3.f;
  CHECK(r.matches(a));
  CHECK(near(gameToArea(a, {0, 0, 0}), {-2304, 0, -3456}));
  CHECK(near(gameToArea(a, {768, -768, 30}), {-1536, 30, -2688}));
  // Twice the tile size and a doubled height step: everything doubles.
  a.tileSize = 1536.f;
  a.heightStep = 7.5f;
  CHECK(near(gameToArea(a, {768, -768, 30}), {-3072, 60, -5376}));
  // Finer than a float, which has steps of 2 mm at 16 km.
  CHECK(std::abs(gameToAreaPrecise(a, {16500.0001, -768, 30}).x -
                 (33000.0002 - 4608)) < 1e-6);
  std::swap(a.columns, a.rows);
  CHECK(!r.matches(a));
  CHECK(near(r.origin(a), {0, 0, 0}));
  // Recorded on the SM file's 3 x 3 tiles around the airfield (tile 26 of a
  // 6 x 9 grid: column 2, row 4): its origin is one tile up and left of that.
  Recording sm = r;
  sm.width = sm.depth = 18;
  a.columns = 6;
  a.rows = 9;
  a.airfieldTile = 26;
  CHECK(sm.onAirfieldTiles() && near(sm.origin(a), {768, -2304, 0}));
  CHECK(near(gameDirection({1, 2, 3}), {1, 3, -2}));

  // Not recordings.
  Bytes bad = w.b;
  bad[0] = 2; // the size is another version's
  CHECK(throwsFormatError([&] { Recording::parse(bad, "SUPER.DMO"); }));
  bad[0] = 3;
  CHECK(throwsFormatError([&] { Recording::parse(bad, "new"); }));
  CHECK(throwsFormatError([] { Recording::parse(Bytes(100, 0), "short"); }));
  Bytes counts = w.b;
  counts[18 + 4004] = 60; // last sample slot past the block
  CHECK(throwsFormatError([&] { Recording::parse(counts, "bad"); }));
  // Wrapping: a 100 x 100 m area repeats every 200 m.
  Recording wrapped;
  for (float x : {150.f, 190.f, 30.f, 70.f, 190.f}) {
    RecordingSample s;
    s.position = {x, -10.f, 0.f};
    wrapped.samples.push_back(s);
  }
  wrapped.samples[3].position.y = -195.f; // and north past y = 0
  wrapped.samples[4].position.y = -10.f;
  CHECK(wrapped.unwrap(100.f, 100.f) == 4);
  CHECK(near(wrapped.samples[2].position.x, 230.f) &&
        near(wrapped.samples[3].position, {270.f, 5.f, 0.f}) &&
        near(wrapped.samples[4].position, {190.f, -10.f, 0.f}));

  CHECK(std::string(aircraftName(Aircraft::Grob)) == "Grob G103 Twin II" &&
        aircraftModel(Aircraft::Grob) == 0x1a94);
  // The game's numbers for the aircraft, there and back.
  for (Aircraft a : kAllAircraft) {
    CHECK(aircraftFromIndex(aircraftIndex(a)) == a);
    CHECK(aircraftOfModel(aircraftModel(a)) == a);
    CHECK(!aircraftOfModel(cockpitModel(a)));
  }
  CHECK(aircraftIndex(Aircraft::Extra) == 0 &&
        aircraftIndex(Aircraft::Grob) == 4);
  CHECK(!aircraftFromIndex(-1) && !aircraftFromIndex(5));
}

// A Creative Voice file from blocks (type, body).
Bytes voc(const std::vector<std::pair<uint8_t, Bytes>> &blocks) {
  Bytes b(26, 0);
  std::memcpy(b.data(), "Creative Voice File\x1a", 20);
  b[20] = 26;
  b[22] = 0x0a, b[23] = 0x01; // version 1.10
  b[24] = 0x29, b[25] = 0x11;
  for (const auto &[type, body] : blocks) {
    b.push_back(type);
    for (int i = 0; i < 3; ++i)
      b.push_back(static_cast<uint8_t>(body.size() >> (8 * i)));
    b.insert(b.end(), body.begin(), body.end());
  }
  b.push_back(0);
  return b;
}

// A Looking Glass movie with these chunks (type, data), at 11127 Hz.
Bytes movi(const std::vector<std::pair<uint8_t, Bytes>> &chunks,
           float seconds = 1.5f) {
  Bytes b(0x400 + 8 * (chunks.size() + 1), 0);
  std::memcpy(b.data(), "MOVI", 4);
  auto put32 = [&](size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + i] = static_cast<uint8_t>(v >> (8 * i));
  };
  put32(4, static_cast<uint32_t>(chunks.size() + 1));
  put32(8, static_cast<uint32_t>(8 * (chunks.size() + 1)));
  put32(0x10, static_cast<uint32_t>(seconds * 65536));
  b[0x20] = 1, b[0x22] = 1;
  put32(0x24, 11127u << 16);
  size_t e = 0x400;
  for (const auto &[type, data] : chunks) {
    put32(e, 0); // time
    b[e + 3] = type;
    put32(e + 4, static_cast<uint32_t>(b.size()));
    b.insert(b.end(), data.begin(), data.end());
    e += 8;
  }
  put32(e + 4, static_cast<uint32_t>(b.size())); // the end
  return b;
}

void testMovi() {
  Sound s = decodeMovi(movi({{2, {128, 255}}, {1, {9, 9, 9}}, {2, {0}}}));
  CHECK(s.rate == 11127 && s.channels == 1 &&
        s.samples == std::vector<int16_t>({0, 127 * 256, -128 * 256}));
  CHECK(near(moviSeconds(movi({{2, {128}}}, 6.68f)), 6.68f));
  CHECK(throwsFormatError([] { decodeMovi(movi({{1, {1, 2}}})); })); // silent
  CHECK(throwsFormatError([] { decodeMovi(Bytes(0x500, 0)); }));
  Bytes bad = movi({{2, {128, 128}}});
  bad[0x400 + 4] = 0xff, bad[0x400 + 5] = 0xff; // a chunk past the end
  CHECK(throwsFormatError([&] { decodeMovi(bad); }));
  bad = movi({{2, {128}}});
  bad[4] = 0xff; // more entries than fit
  CHECK(throwsFormatError([&] { decodeMovi(bad); }));
}

void testStrings() {
  CHECK(utf8FromCp437(Bytes{'d', 'e', 'g', 'r', 0x82, 's', 0, 'x'}) ==
        "degr\xc3\xa9s"); // é, cut at the null
  CHECK(utf8FromCp437(Bytes{'d', 'r', 0x81, 'c', 'k'}) == "dr\xc3\xbc"
                                                          "ck");
  CHECK(utf8FromCp437(Bytes{0xc9, 0xe1}) == "\xe2\x95\x94\xc3\x9f"); // ╔ß
}

void testVoc() {
  // 8-bit mono at 1e6 / (256 - 211) = 22222 Hz, continued by block 2.
  Sound s = decodeVoc(voc({{1, {211, 0, 128, 255, 0}}, {2, {64}}}));
  CHECK(s.rate == 22222 && s.channels == 1 && s.frames() == 4);
  CHECK(s.samples ==
        std::vector<int16_t>({0, 127 * 256, -128 * 256, -64 * 256}));
  CHECK(near(s.seconds(), 4.f / 22222));
  // Extended block: stereo at 22050 Hz (the raw rate is per sample).
  const int tc = 65536 - 256000000 / (22050 * 2);
  s = decodeVoc(
      voc({{8, {static_cast<uint8_t>(tc), static_cast<uint8_t>(tc >> 8), 0, 1}},
           {1, {0, 0, 128, 129, 130, 131}}}));
  CHECK(s.channels == 2 && std::abs(s.rate - 22050) <= 5 && s.frames() == 2);
  CHECK(s.samples[3] == 3 * 256);
  // Silence, text and markers.
  s = decodeVoc(voc(
      {{1, {156, 0, 200}}, {5, {'h', 'i', 0}}, {3, {2, 0, 156}}, {4, {1, 0}}}));
  CHECK(s.rate == 10000 && s.frames() == 4 && s.samples[3] == 0);
  // New format: 16-bit signed.
  s = decodeVoc(voc(
      {{9,
        {0x44, 0xac, 0, 0, 16, 1, 4, 0, 0, 0, 0, 0, 0x34, 0x12, 0xcc, 0xed}}}));
  CHECK(s.rate == 44100 &&
        s.samples == std::vector<int16_t>({0x1234, -0x1234}));
  // Broken files.
  CHECK(throwsFormatError([] { decodeVoc(Bytes(40, 0)); }));
  CHECK(throwsFormatError([] { decodeVoc(voc({})); })); // no sound
  CHECK(throwsFormatError([] { decodeVoc(voc({{1, {0, 1, 0}}})); })); // ADPCM
  CHECK(throwsFormatError([] { decodeVoc(voc({{2, {1, 2}}})); })); // no format
  Bytes cut = voc({{1, {211, 0, 128, 128, 128}}});
  cut.resize(cut.size() - 3); // a block running past the end
  CHECK(throwsFormatError([&] { decodeVoc(cut); }));
  CHECK(throwsFormatError([] {
    decodeVoc(voc({{8, {0, 0x80, 0, 1}},
                   {1, {0, 0, 1, 2}},
                   {9,
                    {0x44, 0xac, 0, 0, 8, 1, 0, 0, 0, 0, 0, 0,
                     1}}})); // stereo, then mono
  }));

  // Names and ids.
  CHECK(engineSound(Aircraft::Extra, EngineSound::Start) == 0x4b0 &&
        engineSound(Aircraft::Sukhoi, EngineSound::Catch) == 0x4bf);
  CHECK(soundName(0x4b5) == "Bellanca Decathlon: engine, low loop");
  CHECK(soundName(kWindSound) == "wind rush" &&
        soundName(0x4db) == "stall horn");
  CHECK(soundName(0x4af).empty() && soundName(0x4e7).empty());

  // The engine loops' cross-fade. Extra: across 715..1885 RPM.
  // The airframe creaks from 70 % of the load, once each time, and rattles
  // from 85 % of the speed.
  StressMix stress;
  stress.update(Aircraft::Extra, 0.69f, 0.84f, 0.02f);
  CHECK(stress.load == 0 && stress.speed == 0 && !stress.creak);
  stress.update(Aircraft::Extra, 0.75f, 0.9f, 0.02f);
  CHECK(stress.creak && near(stress.load, 0.7f * 1.13f, 1e-3f) &&
        near(stress.speed, 0.6f, 1e-3f));
  stress.update(Aircraft::Extra, 0.8f, 1.2f, 0.02f);
  CHECK(!stress.creak && stress.speed == 1);
  stress.update(Aircraft::Extra, 0.f, 0.f, 0.02f);
  CHECK(stress.load > 0.8f && stress.speed > 0.9f && stress.speed < 1);
  for (int i = 0; i < 600; ++i) stress.update(Aircraft::Extra, 0, 0, 0.02f);
  CHECK(stress.load == 0 && stress.speed == 0);

  // The tires. The tail wheel squeals whenever it starts to move, as in the
  // game; a main wheel only when it comes down from the air.
  CHECK(soundName(kSquealSound) == "tire squeal" &&
        soundName(kRollSound) == "tires rolling");
  const auto squeals = [](const TireMix &t) {
    return (t.squeal[0] > 0 ? 1 : 0) | (t.squeal[1] > 0 ? 2 : 0) |
           (t.squeal[2] > 0 ? 4 : 0);
  };
  TireMix t;
  t.update(7, 0, 0.2f, 0.02f); // parked
  CHECK(squeals(t) == 0 && t.rollGain == 0);
  t.update(7, 7, 1.5f, 0.02f); // the take-off run begins
  CHECK(squeals(t) == 1 && t.squeal[0] == 1 && t.rollGain > 0);
  for (int i = 0; i < 100; ++i) t.update(7, 7, 15, 0.02f);
  CHECK(squeals(t) == 0 && near(t.rollGain, 0.25f, 1e-3f) &&
        near(t.rollRate, 0.9f));
  t.update(0, 0, 30, 0.02f); // a hop
  CHECK(squeals(t) == 0 && t.rollGain > 0 && t.rollGain < 0.25f);
  t.update(6, 6, 30, 0.02f);
  CHECK(squeals(t) == 0);
  for (int i = 0; i < 50; ++i) t.update(0, 0, 30, 0.02f);
  CHECK(t.rollGain == 0);
  t.update(2, 2, 30, 0.02f); // lands on the right wheel, then the left
  CHECK(squeals(t) == 2);
  t.update(6, 6, 30, 0.02f);
  CHECK(squeals(t) == 4);
  t.update(7, 7, 20, 0.02f);
  CHECK(squeals(t) == 1);
  for (int i = 0; i < 50; ++i) t.update(0, 0, 1, 0.02f);
  t.update(6, 0, 0.5f, 0.02f); // set down without speed
  CHECK(squeals(t) == 0);

  EngineMix e = engineMix(Aircraft::Extra, 400);
  CHECK(near(e.lowRate, 1) && near(e.highRate, 0.75f)); // the high loop's floor
  CHECK(near(e.lowGain, 50 / 127.f) && e.highGain == 0);
  e = engineMix(Aircraft::Extra, 1300); // halfway: both at 3/4 of their level
  CHECK(near(e.lowGain, 37.5f / 127) && near(e.highGain, 67.5f / 127));
  e = engineMix(Aircraft::Extra, 2200);
  CHECK(near(e.lowRate, 5.5f) && near(e.highRate, 1));
  CHECK(e.lowGain == 0 && near(e.highGain, 90 / 127.f));
  // The others fade over a narrower band, 975..1625.
  CHECK(near(engineMix(Aircraft::Decathlon, 975).lowGain, 100 / 127.f) &&
        engineMix(Aircraft::Decathlon, 975).highGain == 0);
  CHECK(engineMix(Aircraft::Sukhoi, 1625).lowGain == 0 &&
        near(engineMix(Aircraft::Sukhoi, 1625).highGain, 100 / 127.f));
  // RPM floor, time scale and its clamp.
  CHECK(near(engineMix(Aircraft::Pitts, 0).lowRate, 0.25f));
  CHECK(near(engineMix(Aircraft::Pitts, 800, 2).lowRate, 4) &&
        near(engineMix(Aircraft::Pitts, 800, 5).lowRate, 4) &&
        near(engineMix(Aircraft::Pitts, 800, 0.1f).lowRate, 1));
  // The wind: 300 mph is full volume; only the glider's pitch rises.
  const float mph = 1 / 2.232f; // in m/s
  CHECK(near(windMix(Aircraft::Extra, 150 * mph).gain, 0.5f) &&
        windMix(Aircraft::Extra, 150 * mph).rate == 1);
  CHECK(near(windMix(Aircraft::Grob, -100 * mph).gain, 1 / 3.f) &&
        near(windMix(Aircraft::Grob, 100 * mph).rate, 1));
  CHECK(windMix(Aircraft::Decathlon, 400 * mph).gain == 1 &&
        windMix(Aircraft::Grob, 0).gain == 0 &&
        near(windMix(Aircraft::Grob, 0).rate, 0.8f));
}

// Two cubes side by side, open to each other: walls all around, a window in
// the west, a box to click on in the second one's east half and one behind the
// east wall.
Bytes fboScene() {
  Writer w;
  w.vec(0.5, 0.5, 0.625);
  w.u16(0);
  w.u16(0);
  w.u16(0xc000); // to the east
  w.u16(2);
  for (uint32_t x : {0u, 1u}) {
    w.u32(x);
    w.u32(0);
    w.u32(0);
    w.u16(5);
    for (uint16_t side : {0, 1, x == 0 ? 3 : 2, 4, 5}) {
      w.u16(side);
      w.u16(side == 3);
      w.u16(0x15 + side);
    }
    w.u16(0);
  }
  w.fix(1);
  w.fix(1);
  for (double x : {1.75, 2.5}) {
    w.u16(0);
    w.u8(4);
    w.u32(0x1aa4);
    w.u8(0);
    w.vec(x, 0.5, 0.5);
    w.u16(0x4000);
    for (uint8_t flag : {1, 0, 0, 1, 1}) w.u8(flag);
    w.fix(0.5);
  }
  w.u16(3);
  return w.b;
}

void testArcade() {
  // Standing still, a step to and fro, then moves of one step that all strike
  // from the ninth on. The tenth is the twelfth in the file.
  Bytes exe(7, 0x55);
  const auto add = [&](std::initializer_list<uint8_t> step) {
    exe.insert(exe.end(), step);
  };
  for (int i = 0; i < 13; ++i) {
    if (i == 1)
      add({1, 0, 0, 0, 0, 5});
    else if (i < 9)
      add({0, 0, 0, 0, 0, 5});
    else
      add({uint8_t(i == 11 ? 0xff : 0), 0, 2, 1, 9, 9});
    add({0, 0, 0xff, 0xff, 0, 0});
  }
  const std::vector<ArcadeMove> moves = arcadeMoves(exe);
  CHECK(moves.size() == 13 && moves[1][0].dx == 1 && moves[9][0].dx == -1);
  CHECK((moves[12][0].frame == std::array<uint8_t, 2>{2, 1}));
  for (size_t n = 0; n + 6 < exe.size(); ++n)
    CHECK(throwsFormatError([&] { arcadeMoves(ByteView(exe).first(n)); }));

  ArcadePictures pictures;
  pictures.background = Image(64, 64);
  pictures.fighters.assign(6, Image(27, 27));
  int seed = 1;
  const auto dice = [&] { return seed = (seed * 75 + 74) % 65537; };
  ArcadeFight fight(moves, pictures, dice);
  CHECK(fight.fighters()[0].x == 8 && fight.fighters()[1].x == 29);
  int wins = 0;
  bool over = false;
  for (int i = 0; i < 5000; ++i) {
    fight.step();
    int standing = 0;
    for (const ArcadeFight::Fighter &f : fight.fighters()) {
      standing += f.health > 0;
      CHECK(f.health >= 0 && f.health <= 100 && f.y >= 8 && f.y <= 25);
    }
    wins += standing < 2 && !over;
    over = standing < 2;
  }
  CHECK(wins > 2 && wins < 200); // it goes on after each
  Image screen;
  fight.draw(screen);
  CHECK(screen.width == 64 && screen.pixel(3, 3)[0] == 255);
}

void testFboTidy() {
  // A table and, sunk into it, an airplane at place 4; a machine at 11.
  FboScene s;
  s.objects.resize(13);
  std::vector<Bounds> bounds(13);
  bounds[4].extend({-1, -2, -1});
  bounds[4].extend({1, 1, 1});
  bounds[12].extend({-2, -1, -1});
  bounds[12].extend({2, 1, 1});
  s.objects[4].scale = 0.1f;
  s.objects[4].position = {1.5f, 0.5f, 1.15f}; // its bottom at 0.95
  s.objects[12].heading = 1.570796f;           // its long side is now along x
  s.objects[12].position = {0, 0, 0};
  FboScene other = s;
  tidyFboScene(s, 0, bounds);
  CHECK(near(s.objects[4].position, {1.5f, 0.5f, 1.2f}));
  CHECK(s.objects[11].clickable && near(s.objects[11].position, {0, 0, 0}));
  other.objects[4].position = {0.5f, 1.5f, 1.15f}; // beside it
  tidyFboScene(other, 2, bounds);
  CHECK(near(other.objects[4].position, {0.5f, 1.5f, 1.15f}));
  CHECK(other.objects[11].position.x > 2);

  // One face with a picture and one without, both ways round; one alone.
  Mesh m;
  for (const glm::vec3 &p :
       {glm::vec3(0, 0, 0), {1, 0, 0}, {0, 1, 0}, {0, 0, 1}})
    m.addVertex(p);
  const Uv at(0.5f, 0.5f);
  m.triangles.push_back({{0, 1, 2}, {}, 0, {at, at, at}});
  m.triangles.push_back({{2, 1, 0}, {}, 0, {Uv(0, 0), Uv(1, 0), Uv(1, 1)}});
  m.triangles.push_back({{0, 1, 3}, {}, 0, {at, at, at}});
  removeDoubles(m);
  CHECK(m.triangles.size() == 2 && m.triangles[0].uv[1] == Uv(1, 0));
}

void testFbo() {
  CHECK(fboFileName(2) == "FBO02RES.RES");
  CHECK(fboFileName(8) == "FBO10RES.RES");
  const Bytes data = fboScene();
  const FboScene s = parseFboScene(data);
  CHECK(near(s.start, {0.5f, 0.5f, 0.625f}) && near(s.heading, 4.712389f));
  CHECK(s.cubes.size() == 2 && s.cubes[1].x == 1);
  CHECK(s.cubes[0].walls.size() == 5);
  CHECK(s.cubes[0].walls[2].side == FboWall::West &&
        s.cubes[0].walls[2].seeThrough && s.cubes[0].walls[2].texture == 0x18);
  CHECK(!s.cubes[0].walls[0].seeThrough);
  CHECK(s.objects.size() == 2);
  const FboObject &o = s.objects[0];
  CHECK(o.group == 4 && o.model == 0x1aa4 && o.lit && o.clickable && o.turns);
  CHECK(near(o.position, {1.75f, 0.5f, 0.5f}) && near(o.scale, 0.5f) &&
        near(o.heading, 1.570796f));
  // Cut short anywhere, and with a side that there isn't.
  for (size_t n = 0; n < data.size(); ++n)
    CHECK(throwsFormatError([&] { parseFboScene(ByteView(data).first(n)); }));
  Bytes bad = data;
  bad[34] = 6;
  CHECK(throwsFormatError([&] { parseFboScene(bad); }));

  // The model's own axes, turned a quarter: its x, the viewer's z, is where
  // the scene's y was.
  const glm::vec3 p(fboObjectMatrix(o) * glm::vec4(0, 0, 1, 1));
  CHECK(near(p, fboToViewer({1.75f, 1.f, 0.5f})));

  // The room's mesh: ten sides, their pictures the right way up and round.
  FboRoom room;
  room.scene = s;
  for (const FboCube &c : s.cubes)
    for (const FboWall &w : c.walls)
      room.textures[w.texture] = std::make_shared<Image>(2, 2);
  const Mesh mesh = fboRoomMesh(room);
  CHECK(mesh.triangles.size() == 20);
  const Triangle &north = mesh.triangles[0];
  CHECK(north.uv[0] == Uv(0, 0) && north.uv[1] == Uv(1, 0) &&
        north.uv[2] == Uv(1, 1));
  CHECK(near(mesh.positions[north.v[0]], fboToViewer({0, 1, 1})) &&
        near(mesh.positions[north.v[2]], fboToViewer({1, 1, 0})));

  // Walking: to the box and not through it, nor through the walls.
  Bounds box;
  box.extend({-0.2f, -1.f, -0.2f});
  box.extend({0.2f, 1.f, 0.2f});
  const std::vector<Bounds> bounds(2, box);
  // It is place 0, the globe; the one outside is place 1.
  FboWalk walk(s, bounds);
  CHECK(near(walk.direction(), {1, 0, 0}));
  CHECK(walk.lookedAt() == 0);
  for (int i = 0; i < 300; ++i) walk.walk(1, 0, 0.02f);
  CHECK(walk.eye().x > 1.4f && walk.eye().x < 1.65f); // the box's side
  FboWalk away(s, bounds);
  away.look(3.14159f, 0); // to the west
  CHECK(away.lookedAt() == -1 && away.lookedAt({1, 0, 0}) == 0);
  for (int i = 0; i < 50; ++i) away.walk(1, 1, 0.1f); // into the corner
  CHECK(away.eye().x > 0.1f && away.eye().x < 0.2f && away.eye().y > 0.8f &&
        away.eye().y < 0.9f);
  // Even in one long frame.
  FboWalk far(s, bounds);
  far.look(1.5708f, 0);
  far.walk(1, 0, 10.f);
  CHECK(far.eye().y > 0.5f && far.eye().y < 0.9f);
  // What the wall hides can't be clicked.
  FboScene hidden = s;
  hidden.objects[0].clickable = false;
  CHECK(FboWalk(hidden, bounds).lookedAt() == -1);
  // A near miss counts, up to 4 degrees.
  Bounds small;
  small.extend(glm::vec3(-0.01f));
  small.extend(glm::vec3(0.01f));
  FboWalk miss(s, std::vector<Bounds>(2, small));
  miss.look(0, -0.1f); // the box is 0.0997 down
  CHECK(miss.lookedAt() == 0);
  miss.look(0.05f, 0);
  CHECK(miss.lookedAt() == 0);
  miss.look(0.05f, 0);
  CHECK(miss.lookedAt() == -1);
}

void testCustomFbo() {
  // A floor of 4 x 4 units around the origin with a wall across it at y = 1,
  // from the floor up, a sill to step over at y = -1, and three anchors: an
  // airplane on a table, the exit sign at the wall and a globe of its own.
  constexpr float kQuarter = 1.5707963f;
  FboRoom room;
  room.scene.start = {0, 0, kFboEye};
  const auto quad = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d) {
    room.scene.solid.push_back({a, b, c});
    room.scene.solid.push_back({a, c, d});
  };
  quad({-2, -2, 0}, {2, -2, 0}, {2, 2, 0}, {-2, 2, 0});
  quad({-2, 1, 0}, {2, 1, 0}, {2, 1, 1}, {-2, 1, 1});
  quad({-2, -1, 0}, {2, -1, 0}, {2, -1, 0.04f}, {-2, -1, 0.04f});
  for (const glm::vec3 &p : {glm::vec3(-2, 0, -2), {2, 0, 2}})
    room.painted.addVertex(p);
  CHECK(std::string(fboPlaceName(4)) == "extra" && !*fboPlaceName(13));
  room.anchors[4].position = {1, 0, 0.3f};
  room.anchors[4].heading = kQuarter; // the nose to the west
  room.anchors[4].scale = 2;
  room.anchors[9].position = {0, 1, 0.8f};
  room.anchors[9].heading = 2 * kQuarter; // to the south
  room.anchors[0].position = {-1, 0, 0};
  for (const glm::vec3 &p : {glm::vec3(0), {0, 1, 0}, {1, 0, 0}})
    room.anchors[0].mesh.addVertex(p);
  room.anchors[0].mesh.triangles.push_back({{0, 1, 2}, {}, -1, {}});

  // Without the game only the one of its own is there.
  furnishFbo(room, nullptr);
  CHECK(room.scene.objects.size() == kFboPlaces);
  for (size_t i = 0; i < kFboPlaces; ++i)
    CHECK(room.scene.objects[i].missing == (i != 0));

  FboScene usual;
  usual.objects.resize(kFboPlaces);
  usual.objects[4].model = 0x44;
  usual.objects[4].scale = 0.5f;
  usual.objects[9].model = 0x99;
  furnishFbo(room, &usual);
  const FboObject &plane = room.scene.objects[4], &sign = room.scene.objects[9];
  CHECK(!plane.missing && plane.model == 0x44 && near(plane.scale, 1.f));
  CHECK(room.scene.objects[1].missing && room.scene.objects[0].model == 0);

  std::vector<Bounds> bounds(kFboPlaces);
  bounds[4].extend({-0.1f, -0.2f, -0.1f});
  bounds[4].extend({0.1f, 0.1f, 0.1f});
  bounds[9].extend({-0.1f, -0.1f, -0.2f}); // the viewer's axes
  bounds[9].extend({0.1f, 0.1f, 0.2f});
  bounds[0] = room.anchors[0].mesh.bounds();
  placeOnAnchors(room, bounds);
  CHECK(near(plane.position, {1, 0, 0.5f})); // it stands on the table
  // The sign's back is just before the wall, its middle at the anchor's height.
  float back = -9, front = 9;
  for (const float x : {-0.1f, 0.1f})
    for (const float z : {-0.2f, 0.2f}) {
      // The viewer's x is north.
      const float y = (fboObjectMatrix(sign) * glm::vec4(x, 0, z, 1)).x;
      back = std::max(back, y);
      front = std::min(front, y);
    }
  CHECK(back < 1.f && back > 0.99f && front < 0.85f);
  CHECK(near(sign.position.z, 0.8f));

  // One walks up to the wall, over the sill, and sees no further than the wall.
  FboWalk walk(room.scene, bounds);
  CHECK(walk.lookedAt({1, 0, 0}) == 4 ||
        walk.lookedAt(glm::normalize(glm::vec3(1, 0, 0.5f - kFboEye))) == 4);
  for (int i = 0; i < 300; ++i) walk.walk(1, 0, 0.02f);
  CHECK(walk.eye().y > 0.8f && walk.eye().y < 0.95f);
  FboWalk south(room.scene, bounds);
  south.look(2 * kQuarter, 0);
  for (int i = 0; i < 100; ++i) south.walk(1, 0, 0.02f);
  CHECK(south.eye().y < -1.05f);
  room.scene.objects[4].position = {0, 1.5f, kFboEye}; // behind the wall
  CHECK(FboWalk(room.scene, bounds).lookedAt() != 4);

  // In an area that is level at 50 m: its floor is 3 m over the ground, and
  // its north looks to the east.
  TerrainArea area;
  area.columns = area.rows = 1;
  area.tileSize = TerrainOptions::kGameTileSize;
  TileSource tile;
  tile.heights.assign(size_t(kTileSamples) * kTileSamples, 50.f);
  tile.photo = [](int) { return nullptr; };
  area.addTile(tile, 1, 0.f);
  const FboPlace place{{300, -200}, {1, 0}, 3.f};
  const glm::mat4 m = fboInArea(room, area, place);
  const glm::vec3 middle(m * glm::vec4(fboToViewer({0, 0, 0}), 1));
  const glm::vec3 want = gameToArea(area, {300, -200, 0});
  CHECK(near(middle.x, want.x) && near(middle.z, want.z));
  CHECK(std::abs(middle.y - 53) < 0.01f);
  const glm::vec3 north(m * glm::vec4(fboToViewer({0, 1, 0}), 0));
  CHECK(glm::distance(north, gameDirection({kFboUnit, 0, 0})) < 0.001f);

  // One of the game's looks where its windows are.
  FboScene cubes;
  cubes.cubes.push_back({0, 0, 0, {{FboWall::East, true, 1}}});
  CHECK(near(fboFront(cubes), -kQuarter));
}

// SUPER.DMO's kind of recording: 64 bytes a slot, no controls.
void testOldRecording() {
  Writer w;
  const auto fix = [&](float v) { w.u32(uint32_t(int32_t(v * 65536))); };
  w.u32(2);
  w.u32(3); // the area
  for (int i = 0; i < 50; ++i) {
    fix(0.25f * float(i));
    for (float p : {100.f + float(i), -50.f, 700.f}) fix(p);
    for (float a : {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f}) fix(a);
    for (float v : {4.f, 0.f, 0.f}) fix(v);
  }
  w.u32(49); // the first status record
  w.u32(47); // the last sample
  CHECK(w.b.size() == 8 + 3208);
  const Recording r = Recording::parse(w.b, "SUPER.DMO");
  CHECK(!r.complete && r.area == 3 && r.width == 0);
  CHECK(r.samples.size() == 48 && r.status.size() == 1);
  CHECK(near(r.samples[2].position, {102, -50, 700}));
  CHECK(near(r.samples[2].velocity, {4, 0, 0}) && near(r.endTime(), 11.75f));
  w.b.pop_back();
  CHECK(throwsFormatError([&] { Recording::parse(w.b, "SUPER.DMO"); }));
}

// Two letters, 'A' two pixels wide and 'B' three.
Bytes smallFont(bool coloured) {
  Writer w;
  w.u16(coloured ? 0xcccc : 0);
  w.b.resize(36);
  w.u16('A');
  w.u16('B');
  w.b.resize(72);
  w.u32(84);
  w.u32(90);
  w.u16(coloured ? 5 : 1); // bytes a row
  w.u16(2);
  for (int at : {0, 2, 5}) w.u16(uint16_t(at));
  if (coloured)
    for (int v : {1, 0, 2, 2, 2, 0, 1, 0, 0, 2}) w.u8(uint8_t(v));
  else
    for (int v : {0b10111000, 0b01001000}) w.u8(uint8_t(v));
  return w.b;
}

void testFonts() {
  Palette palette{};
  palette[1] = {200, 0, 0, 255};
  palette[2] = {0, 100, 0, 255};
  for (const bool coloured : {false, true}) {
    const LgFont f = decodeFont(smallFont(coloured));
    CHECK(f.first == 'A' && f.last == 'B' && f.height == 2);
    CHECK(f.width('A') == 2 && f.width('B') == 3 && f.width('C') == 0);
    const Image sheet = fontSheet(f, palette);
    CHECK(sheet.pixel(0, 0)[0] == (coloured ? 200 : 255));
    CHECK(sheet.pixel(1, 0)[3] == 0 && sheet.pixel(1, 1)[3] == 255);
    // B is in the second cell, each 3 + 2 wide.
    CHECK(sheet.pixel(5, 0)[1] == (coloured ? 100 : 255));
    CHECK(sheet.pixel(5, 1)[3] == 0 && sheet.pixel(7, 1)[3] == 255);
  }
  Bytes bad = smallFont(true);
  bad.pop_back();
  CHECK(throwsFormatError([&] { decodeFont(bad); }));
  bad = smallFont(true);
  bad[86] = 200; // B starts outside
  CHECK(throwsFormatError([&] { decodeFont(bad); }));

  Writer w; // a letter of one line, from corner to corner
  for (int v : {2, 1, 77}) w.u8(uint8_t(v));
  w.u32(0);
  w.u32(0);
  for (uint32_t v : {0u, 0u, 0x3f800000u, 0x3f800000u}) w.u32(v);
  w.u8(0);
  w.u8(1);
  const auto letters = decodeStrokeFont(w.b);
  CHECK(letters.size() == 1 && letters[0].lines.size() == 1);
  CHECK(strokeSheet(letters).pixel(20, 20)[3] == 255);
  w.b.back() = 2; // no such point
  CHECK(throwsFormatError([&] { decodeStrokeFont(w.b); }));
}

// A resource file of plain and compound resources.
struct TestResource {
  uint16_t id;
  uint8_t flags, type;
  Bytes data;
};
Bytes resourceFile(const std::vector<TestResource> &resources) {
  Writer w;
  for (const char c : std::string("LG Res File v2\r\n")) w.u8(uint8_t(c));
  w.b.resize(128);
  for (const TestResource &r : resources) {
    w.b.insert(w.b.end(), r.data.begin(), r.data.end());
    w.b.resize((w.b.size() + 3) / 4 * 4);
  }
  const auto dir = uint32_t(w.b.size());
  for (int i = 0; i < 4; ++i) w.b[size_t(124 + i)] = uint8_t(dir >> (8 * i));
  w.u16(uint16_t(resources.size()));
  w.u32(128);
  for (const TestResource &r : resources) {
    const auto size = uint32_t(r.data.size());
    w.u16(r.id);
    for (int i = 0; i < 3; ++i) w.u8(uint8_t(size >> (8 * i)));
    w.u8(r.flags);
    for (int i = 0; i < 3; ++i) w.u8(uint8_t(size >> (8 * i)));
    w.u8(r.type);
  }
  return w.b;
}

Bytes onePixel(uint8_t index) { // a bitmap of 1 x 1
  Writer w;
  w.u32(0);
  w.u8(2);
  w.u8(0);
  for (int v : {0, 1, 1, 1, 0}) w.u16(uint16_t(v));
  w.u8(index);
  return w.b;
}

void testContents() {
  const auto palette = [](uint8_t red) {
    Bytes b(768, 0);
    b[3 * 7] = red; // colour 7
    return b;
  };
  Writer words;
  words.u16(2);
  for (uint32_t at : {14u, 17u, 20u}) words.u32(at);
  for (const char c : {'H', 'i', '\0', 'y', 'o', '\0'}) words.u8(uint8_t(c));
  const ResourceContents c(ResFile::fromBytes(
      resourceFile({
          {0x20, 0, 0, palette(20)}, // one before two pictures, one after
          {0x21, 0, 0, onePixel(7)},
          {0x22, 0, 0, onePixel(7)},
          {0x23, 0, 0, palette(23)},
          {0x30, 0, 0, onePixel(7)}, // two pictures, then theirs
          {0x31, 0, 0, onePixel(7)},
          {0x32, 0, 0, palette(32)},
          {0x33, 0, 0, palette(33)},
          {0x40, 2, 1, words.b},
          {0x41, 0, 0, Bytes{1, 2, 3}},
          {0x42, 0, 3, Bytes{1, 2, 3}}, // no font
      }),
      "TEST.RES"));
  const auto &all = c.contents();
  CHECK(all.size() == 11);
  const auto red = [&](size_t at) { return int(c.picture(at).rgba[0]); };
  CHECK(red(1) == 20 && red(2) == 23);
  CHECK(red(4) == 32 && red(5) == 33);
  CHECK(all[0].kind == ContentKind::Palette && c.picture(0).width == 256);
  CHECK(all[8].kind == ContentKind::Strings &&
        c.text(8) == (std::vector<std::string>{"Hi", "yo"}));
  CHECK(all[9].kind == ContentKind::Unknown && c.text(9).size() == 1);
  CHECK(all[10].kind == ContentKind::Unknown && !all[10].note.empty());
  CHECK(throwsFormatError([&] { c.picture(8); }));
  CHECK(throwsFormatError([&] { c.sound(0); }));
  CHECK(throwsFormatError([&] { c.picture(99); }));

  const auto info = [](const char *name, const Bytes &head) {
    return fileInfo(name, head).kind;
  };
  CHECK(info("/HD/RECORD/REC3.11", {1, 0, 0}) == FileKind::Recording);
  CHECK(info("/HD/RECORD/SUPER.DMO", {2, 0, 0}) == FileKind::Recording);
  CHECK(info("/README.FU", {'H', 'i', '\r', '\n'}) == FileKind::Text);
  CHECK(info("/A.EXE", {'M', 'Z', 0}) == FileKind::Known);
  CHECK(info("/A.B", {0, 1, 2}) == FileKind::Unknown);
  CHECK(textLines(Bytes{'a', '\r', '\n', '\n', 'b', 0x1a, 'c'}) ==
        (std::vector<std::string>{"a", "", "b"}));
}

// Everything on the CD is of a known kind and can be read, the pictures and
// fonts to the last one.
void testAllContents(const GameFiles &files) {
  int resources = 0, pictures = 0;
  for (const std::string &path : files.paths()) {
    const Bytes head = files.head(path, 512);
    const FileInfo info = fileInfo(path, head);
    if (info.kind == FileKind::Unknown) {
      std::fprintf(stderr, "%s: of no known kind\n", path.c_str());
      ++failures;
    }
    if (info.kind != FileKind::Resources) continue;
    std::optional<ResourceContents> c;
    try {
      c.emplace(ResFile::fromBytes(files.read(path), path));
    } catch (const FormatError &) {
      // The German speech on the Windows 95 edition's CD is cut short.
      CHECK(path.find("GERPILE") != std::string::npos &&
            path.find("AUDINSTR") != std::string::npos);
      continue;
    }
    for (size_t i = 0; i < c->contents().size(); ++i) {
      const Content &what = c->contents()[i];
      ++resources;
      try {
        if (what.kind == ContentKind::Unknown) throw FormatError("unknown");
        const bool picture = what.kind == ContentKind::Picture;
        if (picture || what.kind == ContentKind::Palette ||
            what.kind == ContentKind::Font)
          for (int k = 0; k < (picture ? what.items : 1); ++k, ++pictures)
            CHECK(!c->picture(i, k).rgba.empty());
        if (what.kind == ContentKind::Strings ||
            what.kind == ContentKind::Rectangles)
          CHECK(!c->text(i).empty());
      } catch (const FormatError &e) {
        std::fprintf(stderr, "%s %04x: %s\n", path.c_str(), what.id, e.what());
        ++failures;
      }
    }
  }
  std::printf("  %d resources, %d pictures\n", resources, pictures);
}

// The demo pilot's log on the disc, drawn over the page.
void testGameLogbook(const GameFiles &files) {
  const auto path = files.find("LOGS", "PILOT017.LOG");
  CHECK(path.has_value());
  if (!path) return;
  const auto flights = gameLogbook(files.read(*path));
  CHECK(!flights.empty());
  for (const LogEntry &e : flights)
    CHECK(e.date.size() == 10 && !e.aircraft.empty() && !e.ident.empty() &&
          !e.remarks.empty() && e.minutes >= 0);
  const LogbookPages pages(files);
  const Image empty = pages.picture({}, 0), full = pages.picture(flights, 0);
  CHECK(empty.width == 640 && empty.height == 480);
  CHECK(full.rgba != empty.rgba);
  const auto turns = [&](size_t entries, int page) {
    int n = 0;
    for (const LayoutButton &b :
         pages.page(std::vector<LogEntry>(entries), page).buttons)
      n += b.action.kind == LayoutAction::Kind::Turn;
    return n;
  };
  CHECK(turns(10, 0) == 0 && turns(30, 0) == 1 && turns(30, 1) == 2 &&
        turns(30, 2) == 1);
}

// Optional: the real game, if FU_DATA is set.
void testGameData() {
  const char *data = std::getenv("FU_DATA");
  if (!data || !*data) {
    std::printf("FU_DATA not set: skipping the game-data checks\n");
    return;
  }
  GameFiles files(data);
  testAllContents(files);
  testGameLogbook(files);
  ModelLibrary lib(files.openRes("MODELRES.RES"));
  CHECK(lib.models().size() == 46);
  CHECK(lib.colorTable().size() == 28);
  size_t triangles = 0;
  for (const auto &info : lib.models()) {
    try {
      const Mesh m = lib.load(info.id);
      CHECK(!m.triangles.empty() || !m.lines.empty());
      triangles += m.triangles.size();
    } catch (const std::exception &e) {
      std::fprintf(stderr, "model 0x%04x: %s\n", info.id, e.what());
      ++failures;
    }
  }
  const int expected[5] = {504, 604, 762, 585, 525}; // the five aircraft
  for (Aircraft a : kAllAircraft)
    CHECK(lib.load(aircraftModel(a)).triangles.size() ==
          size_t(expected[aircraftIndex(a)]));
  // The pieces they break into make up the whole.
  const size_t pieces[5] = {19, 19, 18, 19, 13};
  for (Aircraft a : kAllAircraft) {
    const auto parts = lib.parts(a);
    CHECK(parts.size() == pieces[aircraftIndex(a)]);
    glm::vec3 low(1e9f), high(-1e9f);
    for (const ModelPart &p : parts) {
      CHECK(!p.name.empty() && !p.mesh.triangles.empty());
      low = glm::min(low, p.center - p.halfSize);
      high = glm::max(high, p.center + p.halfSize);
      for (const Triangle &t : p.mesh.triangles)
        CHECK((t.color != Rgba{255, 0, 255}));
    }
    const Bounds whole = lib.load(aircraftModel(a)).bounds();
    CHECK(near(high.y - low.y, whole.max.x - whole.min.x, 0.3f));
    CHECK(near(high.x - low.x, whole.max.z - whole.min.z, 1.f));
  }
  // The Windows 95 edition's CD has everything the DOS one's has, and five more
  // sceneries.
  const bool windows = files.find(sceneryFileName("6")).has_value();
  const int sceneries = windows ? kSceneryCount : kDosSceneryCount;
  std::printf("  the CD of the %s edition\n", windows ? "Windows 95" : "DOS");
  const float heightUnits[kSceneryCount] = {2.f,  1.75f, 1.25f, 1.5f, 1.f,  1.f,
                                            1.6f, 1.6f,  1.6f,  1.6f, 1.75f};
  // Field elevations as stored (Springfield's 51 is the game's bug; the real
  // airport is at 577 ft), and the reference ground read from the game's
  // memory at Sugarloaf (362.25 m) and Springfield (279.0 m).
  // The five that came later have none.
  const int elevations[kSceneryCount] = {1720, 885, 4827, 51, 1263, 394};
  const float referenceGround[kSceneryCount] = {-1, 362.25f, -1, 279.f};
  for (int s = 0; s < sceneries; ++s) {
    Scenery sc(files.openRes(sceneryFileName(std::to_string(s))));
    const std::string smallFile = sc.shortName().substr(0, 5) + "SM.RES";
    Scenery small(files.openRes(smallFile));
    CHECK(sc.location() == s && small.location() == s);
    const auto info = sc.airfield(), smallInfo = small.airfield();
    CHECK(info && smallInfo);
    if (info && smallInfo) {
      CHECK(info->thermals.size() >= 3); // the game picks three
      for (const ThermalPlace &t : info->thermals)
        CHECK(t.core >= (s < kDosSceneryCount ? 15 : 7) && t.core <= 100 &&
              t.strength >= 3 && t.strength <= 10);
      CHECK(info->elevationFeet == elevations[s] &&
            smallInfo->elevationFeet == elevations[s]);
      // The SM file's start positions are in its own 3x3 grid, around the
      // airfield tile.
      const int col = sc.airfieldTile() % sc.columns(),
                row = sc.airfieldTile() / sc.columns();
      for (size_t k = 0; k < AirfieldInfo::kStarts; ++k) {
        const StartPosition &p = info->starts[k], &q = smallInfo->starts[k];
        CHECK(near(std::hypot(p.headingX, p.headingY), 1.f));
        CHECK(near(p.x - q.x, (col - 1) * 768.f) &&
              near(p.y - q.y, -(row - 1) * 768.f));
      }
    }
    const TerrainArea big = sc.area(), copy = small.area();
    CHECK(big.altimeter && copy.altimeter);
    if (big.altimeter && copy.altimeter) {
      // Both start positions lie on the same flat runway, in both files.
      const StartPosition &p = info->starts[1];
      const glm::vec3 q = gameToArea(big, {p.x, p.y, 0.f});
      const auto other = big.heightAt(q.x, q.z);
      CHECK(other && near(*other, big.altimeter->referenceGround));
      CHECK(near(copy.altimeter->referenceGround,
                 big.altimeter->referenceGround));
      if (referenceGround[s] > 0)
        CHECK(near(big.altimeter->referenceGround, referenceGround[s]));
      std::printf("  %s: field %d ft, runway ground at %.2f m\n",
                  sc.shortName().c_str(), big.altimeter->fieldElevationFeet,
                  big.altimeter->referenceGround);
    }
    CHECK(sc.index() == s && near(sc.heightUnit(), heightUnits[s]));
    CHECK(sc.tileCount() == sc.columns() * sc.rows());
    CHECK(sc.airfieldTile() == sceneryLocation(s).airfieldTile);
    CHECK(sc.area().airfieldTile == sc.airfieldTile());
    CHECK(small.airfieldTile() == 4);
    CHECK(sc.displayName() ==
          sceneryDisplayName(sc.name()) + " (" + sc.shortName() + ")");
    CHECK(sc.tileMesh(0).triangles.size() == 8192);
    // Row-by-row layout: every tile's heights continue exactly into its right
    // and lower neighbours.
    int mismatches = 0;
    std::vector<IndexedImage> h;
    for (int t = 0; t < sc.tileCount(); ++t) h.push_back(sc.heightmap(t));
    for (int t = 0; t < sc.tileCount(); ++t) {
      for (int k = 0; k < 65; ++k) {
        if ((t + 1) % sc.columns() != 0 &&
            h[t].pixels[k * 65 + 64] != h[t + 1].pixels[k * 65])
          ++mismatches;
        if (t + sc.columns() < sc.tileCount() &&
            h[t].pixels[64 * 65 + k] != h[t + sc.columns()].pixels[k])
          ++mismatches;
      }
    }
    CHECK(mismatches == 0);
  }

  // Moving parts: each aircraft's control surfaces deflect the way the
  // recordings fly (elevator > 0 pitches up, aileron > 0 rolls left, rudder >
  // 0 yaws left): trailing edges up, left up / right down, and to the left.
  // The cockpit models (0x1a95 + i) have the same parts.
  const int partCounts[5] = {6, 8, 7, 8, 11};
  const int parameterCounts[5] = {4, 4, 6, 4, 10};
  for (int model = 0; model < 10; ++model) {
    const int i = model % 5;
    const Aircraft a = *aircraftFromIndex(i);
    const RiggedModel m =
        lib.loadRigged(model < 5 ? aircraftModel(a) : cockpitModel(a));
    CHECK(static_cast<int>(m.rig.joints.size()) == partCounts[i] &&
          m.rig.parameterCount == parameterCounts[i] &&
          m.rig.vertexJoint.size() == m.mesh.positions.size());
    for (int control = 0; control < 3; ++control) {
      float c[3] = {0, 0, 0};
      c[control] = 0.3f;
      const auto params = aircraftParameters(a, c, 127.f);
      const auto posed = m.rig.posed(m.mesh.positions, params);
      for (size_t j = 0; j < m.rig.joints.size(); ++j) {
        const ModelJoint &joint = m.rig.joints[j];
        if (joint.slides ||
            joint.parameter >= static_cast<int>(params.size()) ||
            params[joint.parameter] == 0.f)
          continue;
        int edge = -1; // the part's trailing edge: its rearmost vertex
        for (size_t i = 0; i < posed.size(); ++i)
          if (m.rig.vertexJoint[i] == static_cast<int>(j) &&
              (edge < 0 || m.mesh.positions[i].z > m.mesh.positions[edge].z))
            edge = static_cast<int>(i);
        if (edge < 0) continue;
        const glm::vec3 from = m.mesh.positions[edge], to = posed[edge];
        if (control == 0) CHECK(to.y > from.y + 0.01f);
        if (control == 1) // left wing (x < 0) up, right wing down
          CHECK(from.x < 0 ? to.y > from.y + 0.01f : to.y < from.y - 0.01f);
        if (control == 2) CHECK(to.x < from.x - 0.01f);
      }
    }
  }

  // Cockpit models: the origin is the pilot's eye. Lined up by the rudder
  // hinge, it lies inside the exterior model, in the forward half for the
  // Grob (front seat) and behind the exterior's origin for the others.
  for (Aircraft a : kAllAircraft) {
    const RiggedModel outside = lib.loadRigged(aircraftModel(a)),
                      inside = lib.loadRigged(cockpitModel(a));
    const auto eye = eyeOffset(outside.rig, inside.rig);
    CHECK(eye.has_value());
    if (!eye) continue;
    const Bounds b = outside.mesh.bounds();
    CHECK(eye->x > b.min.x && eye->x < b.max.x && eye->y > b.min.y &&
          eye->y < b.max.y && eye->z > b.min.z && eye->z < b.max.z);
    CHECK(std::abs(eye->x) < 0.1f); // on the centre line
    CHECK(isGlider(a) ? eye->z < -1.f
                      : eye->z > -0.1f); // viewer z: toward tail
    // Callbacks: 0 at the propeller hub, ahead; the glider's 1, its slip
    // string, taped in front of the pilot, which only it has.
    for (const ModelCallback &c : outside.rig.callbacks)
      CHECK(c.index == (isGlider(a) ? 1 : 0) && c.position.z < b.min.z + 1.f);
    CHECK(inside.rig.callbacks.size() == 1);
    const auto slip =
        yawString(a, outside.mesh, outside.rig, inside.mesh, inside.rig, *eye);
    CHECK(slip.has_value() == isGlider(a));
    if (slip) {
      // At the tape, about 0.68 m ahead of the eye's origin; under it the
      // exterior's canopy, a few centimetres off.
      CHECK(near(slip->anchor, {0.01f, 0.38f, -0.681f}, 0.01f));
      float h = 0;
      glm::vec3 n{0.f};
      CHECK(slip->surface(slip->anchor.x, slip->anchor.z, h, n) &&
            std::abs(h - slip->anchor.y) < 0.06f);
      const auto points = slip->lay({0, 0, 1}, 5);
      CHECK(points.back().z > slip->anchor.z + 0.1f &&
            points.back().y > slip->anchor.y); // up the canopy
    }
    // Its instrument panel: a 256 x 256 texture of its own.
    const CockpitPanel &panel = cockpitPanel(a);
    char name[16];
    std::snprintf(name, sizeof name, "tex%04x", panel.texture);
    int panels = 0;
    for (const Material &m : inside.mesh.materials)
      if (m.name == name && m.texture && m.texture->width == 256 &&
          m.texture->height == 256)
        ++panels;
    CHECK(panels == 1);
    // Above the origin: the panel's top (0.19-0.35 m) plus 15 cm.
    const float height = cockpitEyeHeight(inside.mesh);
    CHECK(height > 0.3f && height < 0.55f);
    std::printf("  %s: cockpit origin at (%.2f, %.2f, %.2f) m in the "
                "exterior model, eye %.2f m above it\n",
                aircraftName(a), eye->x, eye->y, eye->z, height);
  }

  // Recordings: everything in RECORD decodes, and each tow
  // plane starts parked on its area's runway: on the ground of the mesh.
  int recordings = 0;
  for (const std::string &path : files.list("RECORD")) {
    const bool super = path.find("SUPER.DMO") != std::string::npos ||
                       path.find("super.dmo") != std::string::npos;
    const Recording r = Recording::parse(files.read(path), path);
    CHECK(r.complete == !super && r.area < sceneries);
    if (!super) {
      const Recording again = Recording::parse(r.write(), path);
      CHECK(again.samples.size() == r.samples.size());
      for (size_t i = 0; i < again.samples.size(); ++i) {
        const RecordingSample &a = r.samples[i], &b = again.samples[i];
        CHECK(a.time == b.time && a.position == b.position &&
              a.velocity == b.velocity && a.controls == b.controls &&
              a.rpm == b.rpm);
      }
    }
    if (super) {
      CHECK(r.samples.size() == 96 && near(r.endTime(), 27.07f, 0.01f));
      // The velocities are those of the positions.
      for (size_t i = 1; i < r.samples.size(); ++i) {
        const RecordingSample &a = r.samples[i - 1], &b = r.samples[i];
        CHECK(near((b.position - a.position) / (b.time - a.time),
                   (a.velocity + b.velocity) / 2.f, 4.f));
      }
    }
    ++recordings;
  }
  // 37 demos, 11 saved flights, and PLANE.TOW and one a scenery to tow.
  const int kept = 37 + 11 + 1 + sceneries + 1; // and SUPER.DMO
  CHECK(recordings == kept);
  int hoops = 0;
  for (const std::string &path : files.list("GENPILE"))
    if (path.size() > 4 && (path.substr(path.size() - 4) == ".REC" ||
                            path.substr(path.size() - 4) == ".rec")) {
      const Recording r = Recording::parse(files.read(path), path);
      CHECK(r.onAirfieldTiles());
      ++hoops;
    }
  CHECK(hoops == 48);
  // recordingPaths: all of them, plus the five SUPER flights in GENPILE, which
  // the Windows 95 edition's CD does without.
  int supers = 0, listed = 0;
  for (const std::string &path : recordingPaths(files)) {
    ++listed;
    if (path.find("SUPER.") == std::string::npos &&
        path.find("super.") == std::string::npos)
      continue;
    const Recording r = Recording::parse(files.read(path), path);
    if (!r.complete) continue; // SUPER.DMO
    CHECK(r.area < 6 && !isGlider(r.aircraft) && r.samples.size() > 300);
    ++supers;
  }
  CHECK(supers == 0 || (supers == 5 && !windows)); // the first DOS CD's
  CHECK(listed == kept + 48 + supers);
  for (int s = 0; s < sceneries; ++s) {
    const std::string name = "TOWPLANE." + std::to_string(s);
    const Recording r = Recording::parse(files.read(*files.find(name)), name);
    CHECK(r.area == s);
    TerrainOptions o;
    o.lodCount = 1;
    o.skirts = false;
    const TerrainArea a =
        Scenery(files.openRes(sceneryFileName(std::to_string(s)))).area(o);
    CHECK(r.matches(a));
    // Mostly cruising: the median load is about 1 g.
    std::vector<float> loads;
    for (const auto &smp : r.samples) loads.push_back(smp.load);
    std::nth_element(loads.begin(), loads.begin() + loads.size() / 2,
                     loads.end());
    const float median = loads[loads.size() / 2] / kGameGravity;
    CHECK(median > 0.9f && median < 1.1f);
    const glm::vec3 p = gameToArea(a, r.samples.front().position);
    const auto ground = a.heightAt(p.x, p.z);
    CHECK(ground && std::abs(p.y - *ground) < 2.f);
    if (ground)
      std::printf("  %s: %.1f m above the mesh at the start\n", name.c_str(),
                  p.y - *ground);
  }
  // Hoop courses: each lies along its ghost, and the best score is the
  // ghost's.
  int courses = 0;
  size_t hoopCount = 0;
  std::vector<float> misses;
  for (const auto &path : files.list("GENPILE")) {
    const int number = HoopCourse::numberFromName(path);
    if (number < 0 || path.find(".DAT") == std::string::npos) continue;
    HoopCourse c = HoopCourse::parse(files.read(path), number);
    const std::string ghostName = path.substr(0, path.size() - 4) + "G.REC";
    Recording g = Recording::parse(files.read(ghostName), ghostName);
    g.unwrap();
    CHECK(!c.hoops.empty() && c.scores[0].aircraft == g.aircraft);
    c.alignTo(g.samples.front().position);
    for (const Hoop &h : c.hoops) {
      float best = 1e9f;
      for (const auto &smp : g.samples) {
        best = std::min(best, glm::distance(smp.position, h.position));
      }
      misses.push_back(best);
    }
    hoopCount += c.hoops.size();
    ++courses;
  }
  CHECK(courses == 48 && hoopCount == 922);
  if (!misses.empty()) {
    std::sort(misses.begin(), misses.end());
    const float median = misses[misses.size() / 2],
                p90 = misses[misses.size() * 9 / 10];
    CHECK(median < 15.f && p90 < 30.f);
    std::printf("  %d hoop courses, %zu hoops: ghost passes %.1f m from the "
                "centre (median), %.1f m (90%%)\n",
                courses, hoopCount, median, p90);
  }

  std::printf("game data: %zu models, %zu triangles, %d sceneries, %d "
              "recordings\n",
              lib.models().size(), triangles, sceneries, recordings);

  // Sound effects: 55 VOC files, 8-bit, about 22 kHz; four in stereo. Every
  // one has a name, but for 0x4c4 and 0x4c5.
  {
    SoundLibrary sounds(files.openRes(SoundLibrary::kFile));
    CHECK(sounds.ids().size() == 55 && sounds.ids().front() == 0x4b0 &&
          sounds.ids().back() == 0x4e6);
    int stereo = 0, unnamed = 0;
    float seconds = 0;
    for (uint16_t id : sounds.ids()) {
      const auto s = sounds.sound(id);
      CHECK(s->frames() > 0 && (s->rate == 22222 || s->rate == 11111 ||
                                std::abs(s->rate - 22050) <= 5));
      stereo += s->channels == 2;
      unnamed += soundName(id).empty();
      seconds += s->seconds();
    }
    CHECK(stereo == 4 && unnamed == 2);
    CHECK(sounds.sound(kWindSound)->channels == 2);
    CHECK(sounds.sound(0x4c3)->samples == sounds.sound(0x4c7)->samples);
    CHECK(sounds.sound(0x4b0).get() == sounds.sound(0x4b0).get()); // cached
    CHECK(throwsFormatError([&] { sounds.sound(0x4af); }));
    std::printf("  %zu sounds, %.0f s, %d in stereo\n", sounds.ids().size(),
                seconds, stereo);
  }

  // The text, in each language: the lesson names and lines, accents and all.
  for (const InstructorLanguage &l : kInstructorLanguages) {
    const auto path = files.find(l.folder, StringLibrary::kFile);
    CHECK(path.has_value());
    if (!path) continue;
    StringLibrary strings(ResFile::fromBytes(files.read(*path), *path));
    CHECK(strings.table(kLessonNames).size() == 35);
    size_t lines = 0;
    for (uint16_t id = kFirstLessonLines; id <= kLastLessonLines; ++id)
      lines += strings.table(id).size();
    CHECK(lines == 1467 && strings.get(kLessonNames, 99).empty() &&
          strings.get(0x1234, 0).empty());
    CHECK(throwsFormatError([&] { strings.table(0x1234); }));
    if (std::string(l.folder) == "ENGPILE") {
      CHECK(strings.get(kLessonNames, 0) == "level" &&
            strings.get(kFundamentalsDemo, 0) ==
                "Hi, and welcome to the world of Flight Unlimited.");
    }
    if (std::string(l.folder) == "FRNPILE") {
      bool accents = false;
      for (const auto &line : strings.table(kFirstLessonLines))
        accents |= line.find("\xc3\xa9") != std::string::npos; // é
      CHECK(accents);
    }
    std::printf("  strings (%s): %zu tables\n", l.name, strings.ids().size());
  }

  // Which clip speaks which line: from FLIGHT.EXE's lesson tables, checked
  // against what was heard.
  if (const auto exe = files.find(InstructorScript::kFile)) {
    const Bytes code = files.read(*exe);
    const InstructorScript script = InstructorScript::fromExe(code);
    auto is = [&](uint16_t clip, uint16_t table, uint16_t line) {
      const auto c = script.clip(clip);
      return c.text && c.text->table == table && c.text->line == line;
    };
    CHECK(is(0x1e49, 0x239, 0)); // the inverted lesson's demo narration
    CHECK(is(0x1db9, 0x239, 4) &&
          is(0x1dbc, 0x239, 7)); // intro, "welcome back"
    CHECK(is(0x22ee, 0x236, 33) && is(0x22ef, 0x237, 41) &&
          is(0x22f0, 0x239, 46)); // lesson endings
    CHECK(is(0x2353, 0x255, 46));
    CHECK(is(0x1e66, 0x256, 0) && is(0x1e30, 0x238, 0)); // the two demos
    CHECK(is(0x23a6, 0x25d, 34) && !script.clip(0x23a6).byEar);
    CHECK(is(0x1fa5, 0x257, 0) && is(0x1fa8, 0x257, 3) &&
          script.clip(0x1fa5).byEar && !script.clip(0x1fa9).text);
    CHECK(is(0x2397, 0x25d, 19) && is(0x2399, 0x25d, 21) &&
          script.clip(0x2399).byEar); // the holidays, then the prompts
    CHECK(is(0x239a, 0x25d, 0x1a) && is(0x239e, 0x25d, 0x1e) &&
          is(0x23a1, 0x25d, 0x21) && is(0x23a2, 0x25d, 0x16) &&
          is(0x23a5, 0x25d, 0x19) && !script.clip(0x239a).byEar);
    // What the lessons' "say" segments speak.
    auto says = [&](int lesson, int line, int run, uint16_t clip,
                    uint16_t table, uint16_t text) {
      const auto s = script.say(lesson, line, run);
      return s && s->clip == clip && s->text == TextLine{table, text};
    };
    CHECK(says(0, 1, 0, 0x1fad, 0x236, 0xf) &&
          says(0, 1, 1, 0x1faf, 0x236, 0x11) &&
          says(0, 0, 2, 0x1fb0, 0x236, 0x12));
    CHECK(says(3, 0, 2, 0x1e30, 0x238, 0) && says(34, 0, 2, 0x1e66, 0x256, 0));
    CHECK((script.debrief(6, 5) == TextLine{0x258, 0x1b} &&
           script.debrief(0, 0) == TextLine{0x258, 2} &&
           script.debrief(6, LessonGrade::kAltitude) == TextLine{0x258, 1} &&
           !script.debrief(34, 0)));
    CHECK(!script.say(3, 0, 0) && !script.say(2, 0, 2) &&
          !script.say(35, 0, 0) && !script.say(0, 0, 3));
    CHECK(!script.clip(0x1db0).text && !script.clip(0x1db0).note.empty());
    CHECK(!script.clip(0x1e2f).text && !script.clip(0x1e2f).note.empty());
    CHECK(script.clipOf({0x239, 5}) == 0x1dba && !script.clipOf({0x239, 999}));
    // Each clip at most one line and back.
    for (const auto &[clip, line] : script.lines())
      CHECK(script.clipOf(line) == clip);
    std::printf("  instructor script: %zu clips with a line\n",
                script.lines().size());
    Bytes other = code;
    other.pop_back();
    CHECK(throwsFormatError([&] { InstructorScript::fromExe(other); }));
    // The tips before a try.
    CHECK(script.tips(0, 0) == 4 && script.tips(0, 1) == 3 &&
          script.tips(6, 0) == 4 && script.tips(9, 0) == 5 &&
          script.tips(2, 0) == 0 && script.tips(35, 0) == 0);
    const auto tip = script.tip(6, 1, 0);
    CHECK(tip && tip->clip == 0x1ec3 && tip->text == (TextLine{0x23b, 7}));
    CHECK(!script.tip(6, 4, 0));
    // What a lesson opens with, as the hammerhead's dump has the tables.
    const auto opens = [](const auto &s, uint16_t clip, TextLine line) {
      return s && s->clip == clip && s->text == line;
    };
    CHECK(opens(script.welcome(24, 0), 0x1e09, {0x24d, 2}) &&
          opens(script.welcome(24, 3), 0x1e0c, {0x24d, 5}) &&
          !script.welcome(24, 4));
    CHECK(opens(script.demoLine(24), 0x1e5d, {0x24d, 0}));
    CHECK(script.turnLines(24) == 1 && script.turnLines(5) == 3 &&
          opens(script.turnLine(5, 2), 0x1e86, {0x23a, 3}) &&
          !script.turnLine(5, 3));
    for (int none : {2, 3, 32, 34, 35})
      CHECK(!script.welcome(none, 0) && !script.demoLine(none) &&
            script.turnLines(none) == 0);
  }

  // The lessons' scripts: 35 of them, every type in range, the demos framed
  // by StartDemo/EndDemo, and 219 lines said.
  {
    const LessonLibrary lessons(files.openRes(LessonLibrary::kFile));
    CHECK(lessons.lessons().size() == 35);
    int say = 0, segments = 0;
    for (const LessonScript &l : lessons.lessons()) {
      CHECK(!l.segments.empty() && l.segments.size() <= 64 &&
            l.minAltitude >= 100);
      for (const LessonSegment &g : l.segments) {
        CHECK(g.type <= 53 && g.score >= -1);
        say += g.type == uint8_t(SegmentType::Say);
        ++segments;
      }
    }
    CHECK(say == 219 && segments == 947);
    const LessonScript &level = lessons.lessons()[0];
    CHECK(level.segments.size() == 12 && level.minAltitude == 500 &&
          level.segments[0].type == uint8_t(SegmentType::Climb) &&
          level.segments[1].demoOnly() && level.segments[3].line() == 1 &&
          level.segments[5].type == uint8_t(SegmentType::FlyLevel) &&
          level.segments[5].seconds() == 1.0 && level.segments[5].score == 0 &&
          level.segments[5].weightValue() == 2.0);
    for (int demo : {3, 34}) {
      const auto &g = lessons.lessons()[demo].segments;
      CHECK(g.front().type == uint8_t(SegmentType::StartDemo) ||
            g[1].type == uint8_t(SegmentType::StartDemo));
      CHECK(g.back().type == uint8_t(SegmentType::EndDemo));
    }
    CHECK(lessons.lessons()[6].segments[4].type ==
              uint8_t(SegmentType::DiveForSpeed) &&
          lessons.lessons()[6].segments[4].param == 160);
    CHECK(segmentName(47) == "say a line" && segmentName(200) == "segment 200");
    // The demos' scripts, followed along their recordings, against the
    // times the game's script changed steps (DOSBox breakpoints at 0x546A8,
    // the demo's time found by matching the replay's velocity).
    {
      // The game's lesson analyzer, as the game runs it on its demos.
      using fuinstructor::LessonEvent;
      using Status = fuinstructor::LessonProgress::Status;
      struct Followed {
        std::vector<LessonEvent> events;
        fuinstructor::LessonProgress end;
        bool ended() const { return end.status == Status::Ended; }
        bool stopped() const { return end.status == Status::Unsupported; }
      };
      auto follow = [&](int lesson, const char *demo) {
        const auto path = files.find("RECORD", demo);
        CHECK(path.has_value());
        const Recording r = Recording::parse(files.read(*path), *path);
        fuinstructor::Fu1995Analyzer analyzer;
        fuinstructor::LessonSetup setup;
        setup.lesson = lesson;
        setup.script =
            std::make_shared<LessonScript>(lessons.lessons()[lesson]);
        setup.aircraft = r.aircraft;
        setup.flyer = fuinstructor::LessonSetup::Flyer::Instructor;
        Followed f;
        f.events = fuinstructor::analyzeRecording(analyzer, setup, r.samples);
        f.end = analyzer.progress();
        return f;
      };
      auto stepAt = [](const Followed &f, int step, float when, float within) {
        for (const LessonEvent &e : f.events)
          if (e.kind == LessonEvent::Kind::Step && e.step == step)
            return std::abs(e.time - when) < within;
        return false;
      };
      auto at = [&](const Followed &f, int step, float when) {
        return stepAt(f, step, when, 0.1f);
      };
      const Followed loop = follow(6, "DEMO.06");
      CHECK(loop.ended() && !loop.stopped());
      CHECK(at(loop, 7, 1.29f) && at(loop, 10, 9.85f) && at(loop, 17, 18.76f) &&
            at(loop, 18, 20.13f) && at(loop, 21, 22.62f));
      CHECK(std::abs(loop.events.back().time - 26.72f) < 0.1f);
      const Followed roll = follow(9, "DEMO.09");
      CHECK(roll.ended() && !roll.stopped());
      CHECK(at(roll, 5, 4.91f) && at(roll, 8, 8.98f) && at(roll, 11, 9.58f) &&
            at(roll, 12, 9.99f) && at(roll, 14, 10.38f) &&
            at(roll, 17, 11.20f) && at(roll, 18, 11.59f) &&
            at(roll, 19, 12.01f));
      // The lines: the loop's demo says its run's lines 0, 0, 2, 3, 4, 5.
      std::vector<int> lines;
      for (const LessonEvent &e : loop.events)
        if (e.kind == LessonEvent::Kind::Say) {
          CHECK(e.run == 2); // the demonstration's
          lines.push_back(e.line);
        }
      CHECK((lines == std::vector<int>{0, 0, 2, 3, 4, 5}));
      // The hammerhead (vertical line, pivot, down line) and the half Cuban
      // (45-degree line with a half roll), within 0.3 s.
      auto near = [&](const Followed &f, int step, float when) {
        return stepAt(f, step, when, 0.3f);
      };
      const Followed hammer = follow(24, "DEMO.24");
      CHECK(hammer.ended());
      CHECK(near(hammer, 8, 5.49f) && near(hammer, 11, 8.33f) &&
            near(hammer, 12, 15.62f) && near(hammer, 14, 21.08f) &&
            near(hammer, 16, 24.36f) && near(hammer, 18, 26.21f) &&
            near(hammer, 20, 30.56f));
      const Followed cuban = follow(19, "DEMO.19");
      CHECK(cuban.ended());
      CHECK(near(cuban, 11, 12.89f) && near(cuban, 14, 20.81f) &&
            near(cuban, 16, 21.60f) && near(cuban, 20, 23.95f) &&
            near(cuban, 23, 26.22f) && near(cuban, 26, 30.23f));
      // The landing demo starts on Sedona's runway (the game moves it down by
      // the area's highest ground less 627.72 m); the others stay put.
      {
        const auto path = files.find("RECORD", "DEMO.03");
        const Recording r = Recording::parse(files.read(*path), *path);
        const Scenery sedona(files.openRes(sceneryFileName("2")));
        CHECK(sedona.highestGround() == 532.f);
        const float dz = replayHeightOffset("DEMO.03", 532.f);
        CHECK(std::abs(r.samples.front().position.z + dz - 481.4f) < 0.5f);
        CHECK(replayHeightOffset("DEMO.06", 532.f) == 0.f);
      }
      // The split-S (a roll to inverted, then the half loop down) is followed
      // to its end. No step times were taken from the game for this one.
      const Followed split = follow(8, "DEMO.08");
      CHECK(split.ended());
      if (!split.ended())
        std::printf("  split-S: status %d at step %d\n", int(split.end.status),
                    split.end.step);
    }
    // A loop flown in DOSBox: the penalties its checks recorded (from a memory
    // dump at the debrief), 515 m low and 1 degree left. The game said "Score
    // 4.0" and "The final quarter of the loop had some problems."
    {
      std::vector<double> p(23, 0.0);
      p[6] = 10.762, p[11] = 13.762, p[13] = 10.69, p[15] = 35.3,
      p[16] = 21.621, p[17] = 33.628 + 4.4, p[18] = 45 + 2.289, p[20] = 45,
      p[21] = 12;
      const LessonGrade g = gradeLesson(lessons.lessons()[6], p, 0, -515, 1);
      CHECK(g.score == 40 && g.debrief == 5 && g.exit == 48 &&
            std::abs(g.items[5] - 8.585) < 0.01);
      // Another, 39 m low and 2 degrees right ("Score 6.3"): here the climb
      // and the dive (no score item, weight 1) count too, and the debrief
      // step's own penalty doesn't.
      std::vector<double> q(23, 0.0);
      q[0] = 11.826 + 3.255, q[4] = 22.336 + 28.843 + 11.235,
      q[6] = 26.082 + 5.375 + 3.239, q[10] = 5.167, q[11] = 1.926,
      q[13] = 8.911, q[15] = 14.826, q[16] = 11.133, q[17] = 41.228,
      q[18] = 23.778, q[20] = 23.65, q[21] = 20.208, q[22] = 12.437;
      const LessonGrade g2 = gradeLesson(lessons.lessons()[6], q, 0, -39, -2);
      CHECK(g2.score == 63 && g2.debrief == 4 &&
            std::abs(g2.items[4] - 4.871) < 0.01);
      // A split-S (lesson 8, debrief type 45: the heading alone counts), 9
      // degrees left: "Score 6.4".
      std::vector<double> r(23, 0.0);
      r[4] = 1.789, r[7] = 1.471, r[9] = 0.692, r[10] = 1.067 + 5.467 + 7.133,
      r[11] = 13.444 + 3.778 + 6.222, r[12] = 16.574 + 6.889 + 0.445,
      r[14] = 6.296, r[15] = 2.885 + 1.346, r[16] = 9.25 + 1.821,
      r[18] = 16.033 + 3.367, r[19] = 15.5 + 1.923,
      r[21] = 12.322 + 6.816 + 0.276, r[22] = 15.268 + 3.61;
      const LessonGrade g3 = gradeLesson(lessons.lessons()[8], r, 0, -9999, 9);
      CHECK(g3.score == 64 && g3.exit == 64 && g3.debrief == 0);
      // Four more loops flown in DOSBox (2026-12-20, Decathlon): the
      // penalties and exits from dumps at the debrief, and what the game
      // showed. Altitudes show as metres x 3.28, truncated.
      struct Flown {
        std::vector<std::pair<int, double>> penalties;
        double altitude, heading;
        int score, debrief;
        double item;
      };
      const Flown flown[] = {
          // "Score 3.6", 324 ft low, 6 degrees left.
          {{{6, 15.875},
            {10, 15.2},
            {11, 2.688},
            {13, 34.348},
            {15, 36.722},
            {16, 15.254 + 1.571},
            {17, 44.192 + 8.523},
            {18, 45 + 7.5},
            {20, 42.405},
            {21, 12.982 + 1.473},
            {22, 1.364 + 3.159}},
           -99,
           6,
           36,
           5,
           8.828},
          // "Score 6.6", 167 ft low, 1 degree left.
          {{{4, 12.635},
            {6, 32.534},
            {11, 0.381},
            {13, 5.931},
            {15, 17.125},
            {16, 7.488 + 1.209},
            {17, 37.826 + 4},
            {18, 28 + 1.333},
            {20, 19.947},
            {21, 19.48 + 1.041},
            {22, 6.727}},
           -51,
           1,
           66,
           4,
           4.7},
          // 137 ft low, 1 degree left: the dump holds 64 (6.4).
          {{{4, 31.491},
            {6, 25.443},
            {10, 4},
            {11, 5.333},
            {13, 13.575},
            {15, 23.976 + 2.829},
            {16, 14.694 + 2.633},
            {17, 7.9 + 0.133},
            {18, 31.4 + 1.514},
            {20, 30.526 + 1.263},
            {21, 17.217},
            {22, 10.445}},
           -42,
           1,
           64,
           5,
           6.019},
          // "Score 5.8", 206 ft low, 8 degrees left; step 21 uses all three
          // tables.
          {{{6, 19.231},
            {10, 2.222},
            {11, 3.968},
            {13, 13.312 + 2.393},
            {15, 15.477 + 5.341},
            {16, 10.446 + 5.277},
            {17, 29.488 + 4.049},
            {18, 20.6 + 5.4},
            {20, 25.208 + 7},
            {21, 21.069 + 0.025 + 0.187},
            {22, 0.977 + 3.814}},
           -63,
           8,
           58,
           5,
           5.415},
      };
      for (const Flown &f : flown) {
        std::vector<double> p(23, 0.0);
        for (const auto &[step, v] : f.penalties) p[step] = v;
        const LessonGrade g =
            gradeLesson(lessons.lessons()[6], p, 0, f.altitude, f.heading);
        CHECK(g.score == f.score && g.debrief == f.debrief &&
              std::abs(g.items[f.debrief] - f.item) < 0.002);
      }
      // Perfect but far off the entry altitude: the exit is the debrief.
      const LessonGrade h = gradeLesson(lessons.lessons()[6], {}, 0, 300, 3);
      CHECK(h.score == 86 && h.debrief == LessonGrade::kAltitude);
    }
    std::printf("  lessons: %d segments, %d lines said\n", segments, say);
  }

  // The lessons' briefings (GRSCHOOL.RES): a 640 x 480 movie a lesson in each
  // language; the English ones add a step a frame, the others show the whole
  // board at once.
  {
    const int expect[] = {234, 48, 47};
    int language = 0;
    for (const InstructorLanguage &l : kInstructorLanguages) {
      const auto path = files.find(l.folder, BriefingLibrary::kFile);
      CHECK(path.has_value());
      if (!path) continue;
      const BriefingLibrary lib(ResFile::fromBytes(files.read(*path), *path));
      int frames = 0;
      for (int lesson = 0; lesson < BriefingLibrary::kLessons; ++lesson) {
        CHECK(lib.has(lesson));
        const Movie m = lib.briefing(lesson);
        CHECK(m.width == 640 && m.height == 480 && !m.frames.empty());
        frames += static_cast<int>(m.frames.size());
      }
      CHECK(frames == expect[language]);
      std::printf("  briefings, %s: %d frames\n", l.name, frames);
      ++language;
    }
    const auto path = files.find("ENGPILE", BriefingLibrary::kFile);
    const BriefingLibrary lib(ResFile::fromBytes(files.read(*path), *path));
    const Movie level = lib.briefing(0);
    CHECK(level.frames.size() == 5 && lib.briefing(20).frames.size() == 12);
    auto rgb = [&](const MovieFrame &f, int x, int y) {
      return level.palette[f.image.pixels[static_cast<size_t>(y) * 640 + x]];
    };
    // The first frame is the whole board: wood at the edge, white inside.
    const Rgba wood = rgb(level.frames[0], 8, 240),
               board = rgb(level.frames[0], 320, 300);
    CHECK(wood.r > wood.b + 30 && wood.r < 200);
    CHECK(board.r > 180 && board.g > 180 && board.b > 180);
    // Each step draws on top of the one before: a part of the picture changes.
    for (size_t i = 1; i < level.frames.size(); ++i) {
      const auto &a = level.frames[i - 1].image.pixels,
                 &b = level.frames[i].image.pixels;
      size_t changed = 0;
      for (size_t p = 0; p < a.size(); ++p) changed += a[p] != b[p];
      CHECK(changed > 1000 && changed < a.size() / 4);
    }
    CHECK(level.frames[1].time > 1.7f && level.frames[1].time < 1.72f);
    // The second boards: the two-point roll's from frame 6, the spin's from 1.
    CHECK(lib.pageStarts(0).empty());
    CHECK((lib.pageStarts(5) == std::vector<int>{6}));
    CHECK((lib.pageStarts(14) == std::vector<int>{1}));
    // A movie that is only sound has no picture.
    bool threw = false;
    try {
      decodeMovie(Bytes(0x400, 0));
    } catch (const FormatError &) {
      threw = true;
    }
    CHECK(threw);
  }

  // The first pictures (SCRNRES.RES), in each language.
  for (const InstructorLanguage &l : kInstructorLanguages) {
    const auto path = files.find(l.folder, kScreensFile);
    CHECK(path.has_value());
    if (!path) continue;
    const ResFile screens = ResFile::fromBytes(files.read(*path));
    for (FirstScreen which : {FirstScreen::Logo, FirstScreen::Title}) {
      const Image img = firstPicture(screens, which);
      CHECK(img.width == 640 && img.height == 480);
    }
    // The Windows 95 CD's French and German files are numbered as the DOS one's.
    const bool more = windows && &l == &kInstructorLanguages[0];
    for (const Aircraft a : kAllAircraft)
      CHECK(airplanePhoto(screens, a, more).width == 640);
    for (int area = 0; area < (more ? kSceneryCount : kDosSceneryCount); ++area)
      CHECK(greetingsPicture(screens, area).width == 640);
    for (int lesson = 0; lesson < 35; ++lesson)
      CHECK(lessonNotes(screens, lesson, more).width == 640);
  }

  // The FBO's rooms: whatever can be clicked in the list's first places is
  // what the menu takes it for, and the player starts inside.
  {
    const ModelLibrary models(files.openRes("MODELRES.RES"));
    for (int area = 0; area < sceneries; ++area) {
      const FboRoom room = loadFboRoom(files, area);
      const auto &objects = room.scene.objects;
      CHECK(room.outside && room.outside->width == 800);
      CHECK(objects.size() >= 14 && !room.textures.empty());
      if (objects.size() < 14) continue;
      constexpr uint16_t kFirst[] = {0x1abc, 0x1abd, 0x1abf, 0x1ab9, 0x1aa4,
                                     0x1aa5, 0x1aa6, 0x1aa7, 0x1aa8, 0x1abe,
                                     0x1aba, 0x1ab8, 0x1abb};
      for (size_t i = 0; i < std::size(kFirst); ++i)
        CHECK(objects[i].model == kFirst[i]);
      for (size_t i = 0; i < objects.size(); ++i) {
        CHECK(!objects[i].clickable ||
              fboAction(i).kind != FboAction::Kind::None);
        CHECK(!models.load(objects[i].model).triangles.empty());
      }
      const glm::vec3 at = room.scene.start;
      CHECK(std::any_of(room.scene.cubes.begin(), room.scene.cubes.end(),
                        [&](const FboCube &c) {
                          return at.x > c.x && at.x < c.x + 1 && at.y > c.y &&
                                 at.y < c.y + 1;
                        }));
    }
    const auto path = files.find("ENGPILE", StringLibrary::kFile);
    CHECK(path && StringLibrary(ResFile::fromBytes(files.read(*path)))
                          .get(kFboLabels, 0) == "Click to Travel Elsewhere");
    std::printf("  FBO: %d rooms\n", sceneries);

    // Its sounds, and the arcade cabinet's fight.
    const SoundLibrary outside(files.openRes(kFboSounds));
    for (int id = kFboFirstSound; id <= kFboLastSound; ++id)
      CHECK(outside.sound(static_cast<uint16_t>(id))->frames() > 0);
    ArcadeFight fight(arcadeMoves(files.read(*files.find("FLIGHT.EXE"))),
                      arcadePictures(files), [] { return 0; });
    Image screen;
    fight.step();
    fight.draw(screen);
    CHECK(screen.width == 64 && screen.height == 64);
  }

  // The selection screens (PANEL4.RES).
  {
    using Kind = LayoutAction::Kind;
    const ResFile layouts = openLayouts(files);
    const auto count = [](const Layout &l, Kind kind) {
      return std::count_if(
          l.buttons.begin(), l.buttons.end(),
          [&](const auto &b) { return b.action.kind == kind; });
    };
    const auto fits = [](const Layout &l) {
      CHECK(l.picture.width == 640 && l.picture.height == 480);
      for (const LayoutButton &b : l.buttons)
        CHECK(b.left >= 0 && b.left < b.right && b.right <= 640 && b.top >= 0 &&
              b.top < b.bottom && b.bottom <= 480);
    };
    for (Aircraft a : kAllAircraft) {
      const Layout l = aircraftLayout(layouts, a);
      fits(l);
      CHECK(l.buttons.size() == 6 && count(l, Kind::Turn) == 2 &&
            count(l, Kind::Aircraft) == 3 && count(l, Kind::Leave) == 1);
    }
    std::vector<int> areas;
    for (int i = 0; i < kMapLayouts; ++i) {
      const Layout l = mapLayout(layouts, i);
      fits(l);
      CHECK(count(l, Kind::Leave) == 1 && count(l, Kind::Open) == 1);
      for (const LayoutButton &b : l.buttons) {
        CHECK(b.up.width > 0 && b.down.width > 0);
        if (b.action.kind != Kind::Area) continue;
        CHECK(b.chosen.width > 0 && mapOfArea(b.action.value) == i);
        areas.push_back(b.action.value);
      }
    }
    std::sort(areas.begin(), areas.end());
    CHECK(areas.size() == size_t(sceneries));
    for (int s = 0; s < static_cast<int>(areas.size()); ++s)
      CHECK(areas[s] == s);
    // The boards with the lessons: every one is reached from the first.
    std::vector<int> lessons;
    std::set<int> linked{lessonLayoutId(0)};
    for (int i = 0; i < kLessonLayouts; ++i) {
      const Layout l = readLayout(layouts, lessonLayoutId(i));
      fits(l);
      CHECK(count(l, Kind::Leave) == 1);
      std::printf("  lesson board %d:", i + 1);
      for (const LayoutButton &b : l.buttons) {
        const int value = b.action.value;
        if (b.action.kind == Kind::Lesson) {
          lessons.push_back(value);
          std::printf(" lesson %d", value);
        } else if (b.action.kind == Kind::Open) {
          linked.insert(value);
          std::printf(" to 0x%x", value);
        } else {
          std::printf(" kind %d (%d)", static_cast<int>(b.action.kind), value);
        }
      }
      std::printf("\n");
    }
    const LessonMarks marks = lessonMarks(layouts, lessonLayoutId(0));
    CHECK(marks.tick.width == 14 && marks.tick.height == 12);
    CHECK(marks.star.width == 15 && marks.star.height == 16);
    for (int i = 0; i < kLessonLayouts; ++i)
      CHECK(linked.count(lessonLayoutId(i)) == 1);
    CHECK(linked.size() == size_t(kLessonLayouts)); // and nothing else
    std::printf("  selection screens: %zu lessons\n", lessons.size());
    std::sort(lessons.begin(), lessons.end());
    CHECK(!lessons.empty() && lessons.front() >= 0 && lessons.back() <= 34);
    CHECK(std::adjacent_find(lessons.begin(), lessons.end()) == lessons.end());
  }

  // The instructor: 1,571 clips in each language, the same ids, mostly at
  // 11127 Hz. The header's length matches the decoded one.
  for (const InstructorLanguage &l : kInstructorLanguages) {
    const auto path = files.find(l.folder, kInstructorFile);
    CHECK(path.has_value());
    if (!path) continue;
    const Bytes speech = files.read(*path);
    // The German speech is cut short on the Windows 95 edition's CD, without
    // the list of its clips, which is at the end.
    if (windows && speech.size() < readU32(speech, 0x7c)) {
      CHECK(std::string(l.folder) == "GERPILE");
      std::printf("  instructor (%s): cut short on the CD\n", l.name);
      continue;
    }
    SoundLibrary voice(ResFile::fromBytes(speech, *path));
    CHECK(voice.ids().size() == 1571 && voice.ids().front() == 0x1db0 &&
          voice.ids().back() == 0x23d2);
    float seconds = 0;
    for (uint16_t id : voice.ids()) seconds += voice.seconds(id);
    for (uint16_t id : {0x1db0, 0x1db3, 0x23d2}) {
      const auto s = voice.sound(id);
      CHECK(s->rate == 11127 && s->channels == 1 &&
            std::abs(s->seconds() - voice.seconds(id)) < 0.05f);
    }
    std::printf("  instructor (%s): %zu clips, %.0f min\n", l.name,
                voice.ids().size(), seconds / 60);
  }
}

} // namespace
} // namespace fu

int main() {
  using namespace fu;
  testBitmap();
  testModel();
  testParts();
  testScenery();
  testArea();
  testAreaFromHeights();
  testAirfield();
  testHoops();
  testFbo();
  testCustomFbo();
  testFboTidy();
  testArcade();
  testCockpitPanels();
  testYawString();
  testRecording();
  testVoc();
  testStrings();
  testMovi();
  testOldRecording();
  testFonts();
  testContents();
  testGameData();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all format tests passed\n");
  return 0;
}
