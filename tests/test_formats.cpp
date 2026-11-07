// Tests for the Flight Unlimited decoders (bitmaps, models, scenery) on
// synthetic data built here, so they run without the game. If FU_DATA points at
// the game (folder or CD image), every model and the first tile of every
// scenery file are decoded as well.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "fuview/FuModel.h"
#include "fuview/FuTerrain.h"
#include "fuview/GameData.h"
#include "fuview/LgImage.h"

namespace fu93::fuview {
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
bool near(const Vec3 &a, Vec3 b) {
  return near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z);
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
Bytes buildModel(size_t *jnormAt = nullptr) {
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
  w.u16(40);
  w.u16(0); // sub-object at x = 10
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

// Heights are i + 2j + tile, or with `continuous` a ramp over the whole area so
// that neighbouring tiles share their edges as in the game.
Bytes scenery(int columns, int rows, bool continuous = false) {
  ResBuilder rb;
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
    CHECK(t3.lods[lod].positions.size() == n * n + 4 * n);
    CHECK(t3.lods[lod].triangles.size() == 2 * (n - 1) * (n - 1) + 8 * (n - 1));
  }
  CHECK(near(t3.lods[0].positions[0], {0.f, (64 + 64) / 2.f, 0.f}));
  CHECK(near(t3.lods[0].positions[64 * 65 + 64],
             {640.f, (128 + 128) / 2.f, 640.f}));
  const Bounds b = a.bounds();
  CHECK(near(b.min.x, -640.f) && near(b.max.x, 640.f) &&
        near(b.min.z, -640.f) && near(b.max.z, 640.f));
  CHECK(b.min.y < 0.f); // skirts hang below the lowest point (height 0)

  // Neighbours meet exactly at every level (coarser levels subsample the full
  // heights).
  for (int lod = 0; lod < 3; ++lod) {
    const int n = 64 / (1 << lod) + 1;
    bool same = true;
    for (int j = 0; j < n; ++j) {
      const Vec3 &l =
          a.tiles[0].lods[lod].positions[static_cast<size_t>(j) * n + (n - 1)];
      const Vec3 &r =
          a.tiles[1].lods[lod].positions[static_cast<size_t>(j) * n];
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
  CHECK(sc.area(o).tiles[0].lods[0].triangles.size() == 2 * 64 * 64);

  // Level selection: full detail inside the distance, one level coarser per
  // doubling.
  Bounds box;
  box.extend(Vec3{0, 0, 0});
  box.extend(Vec3{10, 10, 10});
  CHECK(selectLod(box, {5, 5, 5}, 10.f, 3) == 0);
  CHECK(selectLod(box, {10 + 9.f, 5, 5}, 10.f, 3) == 0);
  CHECK(selectLod(box, {10 + 15.f, 5, 5}, 10.f, 3) == 1);
  CHECK(selectLod(box, {10 + 25.f, 5, 5}, 10.f, 3) == 2);
  CHECK(selectLod(box, {10 + 500.f, 5, 5}, 10.f, 3) ==
        2); // clamped to the coarsest
  CHECK(selectLod(box, {10 + 500.f, 5, 5}, 10.f, 1) == 0);

  // appendMesh remaps vertices and materials.
  Mesh merged;
  appendMesh(merged, a.tiles[0].lods[2]);
  appendMesh(merged, a.tiles[1].lods[2]);
  const Mesh &second = a.tiles[1].lods[2];
  CHECK(merged.positions.size() == 2 * second.positions.size() &&
        merged.materials.size() == 2);
  const Triangle &last = merged.triangles.back();
  CHECK(last.material == 1 &&
        last.v[0] == second.triangles.back().v[0] + second.positions.size());
}

// Optional: the real game, if FU_DATA is set.
void testGameData() {
  const char *data = std::getenv("FU_DATA");
  if (!data || !*data) {
    std::printf("FU_DATA not set: skipping the game-data checks\n");
    return;
  }
  GameFiles files(data);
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
  for (int k = 0; k < 5; ++k)
    CHECK(lib.load(static_cast<uint16_t>(ModelLibrary::kFirstModel + k))
              .triangles.size() == size_t(expected[k]));
  for (int s = 0; s < 6; ++s) {
    Scenery sc(files.openRes(sceneryFileName(std::to_string(s))));
    CHECK(sc.tileCount() == sc.columns() * sc.rows());
    CHECK(sc.airfieldTile() == sceneryLocation(s).airfieldTile);
    CHECK(sc.area().airfieldTile == sc.airfieldTile());
    CHECK(Scenery(files.openRes("CAT0" + std::to_string(s) + "SM.RES"))
              .airfieldTile() == 4);
    CHECK(sc.displayName() == std::string(sceneryLocation(s).name) + ", " +
                                  sceneryLocation(s).region + " (" +
                                  sc.shortName() + ")");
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
  std::printf("game data: %zu models, %zu triangles, 6 sceneries\n",
              lib.models().size(), triangles);
}

} // namespace
} // namespace fu93::fuview

int main() {
  using namespace fu93::fuview;
  testBitmap();
  testModel();
  testScenery();
  testArea();
  testGameData();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all format tests passed\n");
  return 0;
}
