#include "fu/FuTerrain.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>

namespace fu {

namespace {

constexpr SceneryLocation kLocations[kSceneryCount] = {
    {"Denali", "Alaska", "McKinley National Park Airport", 68},
    {"Sugarloaf", "Maine", "Sugarloaf Regional Airport", 27},
    {"Sedona", "Arizona", "Sedona Airport", 26},
    {"Springfield", "Vermont", "Hartness State Airport", 19},
    {"Sky Bryce", "Virginia", "Sky Bryce Airport", 22},
    {"Dinan", "France", "Dinan-Trelivan Airfield", 28},
    // The Windows 95 edition's. The airfields aren't identified: these are
    // the names the game has for them.
    {"Front Royal", "Virginia", "(the game's ROY)", 22},
    {"Glacier", "Alaska", "(the game's GLC)", 28},
    {"New Hampshire", "", "(the game's SCR)", 21},
    {"Bordeaux", "France", "(not named)", 20},
    {"California", "", "(the game's DKW)", 17},
};

// Lower case without spaces or dashes: "Sky Bryce" -> "skybryce".
std::string squashed(const std::string &s) {
  std::string out;
  for (unsigned char c : s)
    if (std::isalnum(c)) out.push_back(static_cast<char>(std::tolower(c)));
  return out;
}

} // namespace

const SceneryLocation &sceneryLocation(int index) {
  if (index < 0 || index >= kSceneryCount)
    throw std::out_of_range("no scenery area " + std::to_string(index));
  return kLocations[index];
}

const char *sceneryName(int index) {
  return index >= 0 && index < kSceneryCount ? kLocations[index].name : "?";
}

std::string sceneryDisplayName(const std::string &fileName) {
  std::string base = fileName;
  if (const auto slash = base.find_last_of("/\\"); slash != std::string::npos)
    base = base.substr(slash + 1);
  if (base.size() < 5 || squashed(base.substr(0, 3)) != "cat" ||
      !std::isdigit(static_cast<unsigned char>(base[3])) ||
      !std::isdigit(static_cast<unsigned char>(base[4])))
    return {};
  const int index = (base[3] - '0') * 10 + (base[4] - '0');
  if (index >= kSceneryCount) return {};
  const SceneryLocation &l = kLocations[index];
  return *l.region ? std::string(l.name) + ", " + l.region : l.name;
}

std::string sceneryFileName(const std::string &arg) {
  for (int i = 0; i < kSceneryCount; ++i)
    if (!arg.empty() && squashed(arg) == squashed(kLocations[i].name))
      return sceneryFileName(std::to_string(i));
  if (!arg.empty() &&
      std::all_of(arg.begin(), arg.end(),
                  [](unsigned char c) { return std::isdigit(c); }) &&
      arg.size() <= 2) {
    char name[16];
    std::snprintf(name, sizeof name, "CAT%02dLG.RES", std::stoi(arg));
    return name;
  }
  std::string s = arg;
  for (auto &c : s)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  if (s.size() < 4 || s.substr(s.size() - 4) != ".RES") s += ".RES";
  return s;
}

Scenery::Scenery(ResFile res) : res_(std::move(res)) {
  const ResEntry *pal = res_.find(kPalette), *hdr = res_.find(kHeader);
  if (!pal || !hdr)
    throw FormatError(res_.name() +
                      ": not a scenery file (no palette or header)");
  palette_ = decodePalette(res_.load(*pal));
  const Bytes h = res_.load(*hdr);
  columns_ = readI32(h, 0);
  rows_ = readI32(h, 4);
  if (h.size() >= 20) {
    const float s = readI32(h, 16) / 65536.f;
    if (s > 0.f && s < 64.f) heightUnit_ = s;
  }
  if (columns_ <= 0 || rows_ <= 0 || columns_ * rows_ > 4096)
    throw FormatError(res_.name() + ": bad tile grid");
  // Count the tiles actually present (expected: columns * rows).
  while (
      tiles_ < columns_ * rows_ &&
      res_.find(static_cast<uint16_t>(kFirstTile + kTileStride * tiles_ + 1)))
    ++tiles_;
  if (tiles_ == 0) throw FormatError(res_.name() + ": no terrain tiles");
}

const ResEntry &Scenery::entry(int tile, int offset) const {
  if (tile < 0 || tile >= tiles_)
    throw FormatError("tile " + std::to_string(tile) + " out of range");
  const ResEntry *e = res_.find(
      static_cast<uint16_t>(kFirstTile + kTileStride * tile + offset));
  if (!e)
    throw FormatError("tile " + std::to_string(tile) + ": missing resource");
  return *e;
}

IndexedImage Scenery::heightmap(int tile, int lod) const {
  if (lod < 0 || lod >= kLods) throw FormatError("bad heightmap LOD");
  const auto items = res_.items(entry(tile, 1 + lod));
  if (items.size() != 2)
    throw FormatError("tile " + std::to_string(tile) +
                      ": unexpected heightmap layout");
  Bytes bm = items[0];
  bm.insert(bm.end(), items[1].begin(), items[1].end());
  return decodeLgBitmap(bm);
}

IndexedImage Scenery::texture(int tile, int mip) const {
  if (mip < 0 || mip >= kMips) throw FormatError("bad texture mip level");
  const Bytes px = res_.load(entry(tile, 8 + mip));
  const int side = 256 >> mip;
  if (px.size() != static_cast<size_t>(side) * side)
    throw FormatError("tile " + std::to_string(tile) + ": bad texture size");
  return {side, side, px};
}

std::string Scenery::displayName() const {
  const std::string location = sceneryDisplayName(name());
  return location.empty() ? shortName() : location + " (" + shortName() + ")";
}

float Scenery::highestGround() const {
  int highest = 0;
  for (int t = 0; t < tiles_; ++t)
    for (const auto p : heightmap(t, 0).pixels)
      highest = std::max<int>(highest, p);
  // A height step is 3 * heightUnit game metres.
  return std::floor(highest * 3.f * heightUnit_);
}

int Scenery::airfieldTile() const {
  const std::string stem = shortName();
  for (int i = 0; i < kSceneryCount; ++i) {
    char lg[16], sm[16];
    std::snprintf(lg, sizeof lg, "CAT%02dLG", i);
    std::snprintf(sm, sizeof sm, "CAT%02dSM", i);
    if (squashed(stem) == squashed(lg))
      return kLocations[i].airfieldTile < tiles_ ? kLocations[i].airfieldTile
                                                 : -1;
    if (squashed(stem) == squashed(sm)) return tiles_ == 9 ? 4 : -1;
  }
  return -1;
}

std::string Scenery::shortName() const {
  std::string stem = name();
  if (const auto slash = stem.find_last_of("/\\"); slash != std::string::npos)
    stem = stem.substr(slash + 1);
  if (const auto dot = stem.rfind('.'); dot != std::string::npos)
    stem = stem.substr(0, dot);
  return stem;
}

namespace {

void checkHeights(const std::vector<float> &heights) {
  if (heights.size() != static_cast<size_t>(kTileSamples) * kTileSamples)
    throw std::invalid_argument("a terrain tile needs 65x65 heights");
}

float height(const std::vector<float> &h, int i, int j) {
  return h[static_cast<size_t>(j) * kTileSamples + i];
}

} // namespace

float tileEdgeGap(const std::vector<float> &h, int lodCount) {
  checkHeights(h);
  float worst = 0;
  for (int lod = 1; lod < lodCount; ++lod) {
    const int s = 1 << lod;
    for (int edge = 0; edge < 4; ++edge) {
      auto at = [&](int k) {
        switch (edge) {
        case 0:
          return height(h, k, 0);
        case 1:
          return height(h, k, kTileSamples - 1);
        case 2:
          return height(h, 0, k);
        default:
          return height(h, kTileSamples - 1, k);
        }
      };
      for (int k = 0; k < kTileSamples; ++k) {
        const int a = (k / s) * s, b = std::min(a + s, kTileSamples - 1);
        const float t =
            b == a ? 0.f
                   : static_cast<float>(k - a) / static_cast<float>(b - a);
        const float coarse = at(a) + (at(b) - at(a)) * t;
        worst = std::max(worst, std::abs(at(k) - coarse));
      }
    }
  }
  return worst;
}

namespace {

// Samples along a tile's edge at a detail level.
int levelSamples(int lod) {
  return ((kTileSamples - 1) >> std::clamp(lod, 0, kTileLods - 1)) + 1;
}

// The k-th sample along an edge: north, south, west, east.
std::pair<int, int> edgeSample(int edge, int k, int n) {
  switch (edge) {
  case 0:
    return {k, 0};
  case 1:
    return {k, n - 1};
  case 2:
    return {0, k};
  default:
    return {n - 1, k};
  }
}

Material photoMaterial(const TileSource &tile, int lod) {
  Material m;
  m.name = "tile" + std::to_string(tile.index);
  m.texture = tile.photo(lod);
  if (m.texture) m.color = averageColor(*m.texture);
  return m;
}

std::string tileName(const TileSource &tile) {
  return tile.areaName + " tile " + std::to_string(tile.index);
}

Mesh assembleTile(const std::string &name, const Material &material,
                  std::vector<glm::vec3> positions, int lod, bool skirts) {
  Mesh mesh;
  mesh.name = name + (lod ? " LOD" + std::to_string(lod) : "");
  mesh.materials.push_back(material);
  mesh.positions = std::move(positions);
  const TileGrid grid = tileGrid(lod, skirts);
  mesh.triangles.reserve(grid.triangles.size() / 3);
  for (size_t i = 0; i < grid.triangles.size(); i += 3) {
    const uint32_t *v = &grid.triangles[i];
    mesh.triangles.push_back(
        {{v[0], v[1], v[2]},
         material.color,
         0,
         {grid.uvs[v[0]], grid.uvs[v[1]], grid.uvs[v[2]]}});
  }
  return mesh;
}

} // namespace

size_t tileTriangleCount(int lod, bool skirts) {
  const size_t squares = levelSamples(lod) - 1;
  return 2 * squares * squares + (skirts ? 4 * 2 * squares : 0);
}

TileGrid tileGrid(int lod, bool skirts) {
  const int n = levelSamples(lod);
  TileGrid grid;
  grid.uvs.reserve(static_cast<size_t>(n) * (n + (skirts ? 4 : 0)));
  grid.triangles.reserve(3 * tileTriangleCount(lod, skirts));
  const auto uv = [&](int i, int j) {
    return Uv{static_cast<float>(i) / (n - 1), static_cast<float>(j) / (n - 1)};
  };
  const auto at = [&](int i, int j) {
    return static_cast<uint32_t>(j * n + i);
  };
  const auto add = [&](uint32_t a, uint32_t b, uint32_t c) {
    grid.triangles.insert(grid.triangles.end(), {a, b, c});
  };
  for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i) grid.uvs.push_back(uv(i, j));
  for (int j = 0; j + 1 < n; ++j) {
    for (int i = 0; i + 1 < n; ++i) {
      add(at(i, j), at(i, j + 1), at(i + 1, j + 1));
      add(at(i, j), at(i + 1, j + 1), at(i + 1, j));
    }
  }
  if (!skirts) return grid;

  // Each edge: a strip from the edge down, textured with the edge texels. The
  // strips face away from the tile (counter-clockwise seen from outside), the
  // side a crack is seen from.
  for (int edge = 0; edge < 4; ++edge) {
    const uint32_t base = static_cast<uint32_t>(grid.uvs.size());
    for (int k = 0; k < n; ++k) {
      const auto [i, j] = edgeSample(edge, k, n);
      grid.uvs.push_back(uv(i, j));
    }
    for (int k = 0; k + 1 < n; ++k) {
      // Along the north and east edges k runs clockwise seen from outside.
      const int k0 = edge == 0 || edge == 3 ? k + 1 : k, k1 = 2 * k + 1 - k0;
      const auto [i0, j0] = edgeSample(edge, k0, n);
      const auto [i1, j1] = edgeSample(edge, k1, n);
      const uint32_t top0 = at(i0, j0), top1 = at(i1, j1), bottom0 = base + k0,
                     bottom1 = base + k1;
      add(top0, bottom0, bottom1);
      add(top0, bottom1, top1);
    }
  }
  return grid;
}

std::vector<glm::vec3> tilePositions(const std::vector<float> &h, int lod,
                                     float tileSize, glm::vec3 offset,
                                     float skirtDepth) {
  checkHeights(h);
  const int n = levelSamples(lod), s = (kTileSamples - 1) / (n - 1);
  const bool skirts = skirtDepth > 0;
  std::vector<glm::vec3> out;
  out.reserve(static_cast<size_t>(n) * (n + (skirts ? 4 : 0)));
  const float step = tileSize / static_cast<float>(n - 1);
  for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i)
      out.push_back({offset.x + (i - (n - 1) * 0.5f) * step,
                     offset.y + height(h, i * s, j * s),
                     offset.z + (j - (n - 1) * 0.5f) * step});
  for (int edge = 0; skirts && edge < 4; ++edge)
    for (int k = 0; k < n; ++k) {
      const auto [i, j] = edgeSample(edge, k, n);
      glm::vec3 p = out[static_cast<size_t>(j) * n + i];
      p.y -= skirtDepth;
      out.push_back(p);
    }
  return out;
}

Mesh buildTileMesh(const TileSource &tile, int lod, float tileSize,
                   glm::vec3 offset, float skirtDepth) {
  lod = std::clamp(lod, 0, kTileLods - 1);
  return assembleTile(
      tileName(tile), photoMaterial(tile, lod),
      tilePositions(tile.heights, lod, tileSize, offset, skirtDepth), lod,
      skirtDepth > 0);
}

void TerrainArea::addTile(const TileSource &source, int lods,
                          float skirtDepth) {
  TerrainTile tile;
  tile.name = tileName(source);
  tile.index = static_cast<int>(tiles.size());
  tile.column = tile.index % columns;
  tile.row = tile.index / columns;
  tile.heights = source.heights;
  tile.skirtDepth = skirtDepth;
  // The coarser levels' vertices are some of the finest's.
  for (const glm::vec3 &p :
       tilePositions(tile.heights, 0, tileSize,
                     cellCenter(tile.column, tile.row), skirtDepth))
    tile.bounds.extend(p);
  for (int lod = 0; lod < lods; ++lod)
    tile.levels.push_back(photoMaterial(source, lod));
  tiles.push_back(std::move(tile));
}

Mesh TerrainArea::tileMesh(const TerrainTile &tile, int lod) const {
  return assembleTile(tile.name, tile.levels.at(static_cast<size_t>(lod)),
                      tilePositions(tile.heights, lod, tileSize,
                                    cellCenter(tile.column, tile.row),
                                    tile.skirtDepth),
                      lod, tile.skirtDepth > 0);
}

TileSource Scenery::tileSource(int tile, float unit) const {
  const IndexedImage h = heightmap(tile, 0);
  if (h.width != kTileSamples || h.height != kTileSamples)
    throw FormatError("tile " + std::to_string(tile) +
                      ": heightmap is not 65x65");
  TileSource source;
  source.areaName = shortName();
  source.index = tile;
  source.heights.reserve(h.pixels.size());
  for (const uint8_t p : h.pixels) source.heights.push_back(p * unit);
  source.photo = [this, tile](int lod) {
    return std::make_shared<Image>(
        toRgba(texture(tile, std::min(lod, kMips - 1)), palette_));
  };
  return source;
}

Mesh Scenery::tileMesh(int tile, const TerrainOptions &o) const {
  return buildTileMesh(tileSource(tile, heightStep(o)), o.lod, o.tileSize,
                       {0, 0, 0}, 0.f);
}

TerrainArea Scenery::area(const TerrainOptions &o) const {
  TerrainArea a;
  a.name = displayName();
  a.airfieldTile = airfieldTile();
  a.columns = columns_;
  a.rows = rows_;
  a.index = index();
  a.tileSize = o.tileSize;
  a.location = location();
  a.heightUnit = heightUnit_;
  a.heightStep = heightStep(o);
  const int lods = std::clamp(o.lodCount, 1, kMaxAreaLods);
  for (int t = 0; t < tiles_; ++t) {
    // Deep enough to cover the largest crack in whole height steps, plus a
    // little so it never shows as a slit.
    const float skirt =
        o.skirts && lods > 1
            ? std::ceil(tileEdgeGap(tileSource(t, 1).heights, lods)) *
                      std::abs(a.heightStep) +
                  o.tileSize / 256.f
            : 0.f;
    a.addTile(tileSource(t, a.heightStep), lods, skirt);
  }
  if (const auto info = airfield()) a.setAltimeter(*info);
  return a;
}

LoadedArea loadArea(const Scenery &scenery) {
  return {std::make_shared<const TerrainArea>(scenery.area()),
          scenery.airfield(),
          scenery.highestGround(),
          false,
          {},
          {}};
}

void TerrainArea::setAltimeter(const AirfieldInfo &field) {
  // The ground under the first start position, as the game measures it.
  const StartPosition &p = field.starts[0];
  const float k = tileSize / TerrainOptions::kGameTileSize;
  if (const auto h = heightAt(p.x * k - columns * tileSize * 0.5f,
                              -p.y * k - rows * tileSize * 0.5f))
    altimeter = Altimeter{field.elevationFeet, *h * gameHeightScale()};
}

std::optional<AirfieldInfo> Scenery::airfield() const {
  const ResEntry *e = res_.find(kAirfield);
  if (!e) return std::nullopt;
  const Bytes d = res_.load(*e);
  if (d.size() < 0x128) return std::nullopt;
  AirfieldInfo info;
  const float tile = TerrainOptions::kGameTileSize, texel = tile / 256.f;
  for (size_t i = 0; i < AirfieldInfo::kStarts; ++i) {
    const size_t r = 24 * i;
    StartPosition &p = info.starts[i];
    p.x = readI32(d, r) * tile + readI32(d, r + 8) * texel;
    p.y = -(readI32(d, r + 4) * tile + readI32(d, r + 12) * texel);
    p.headingX = readI32(d, r + 16) / 65536.f;
    p.headingY = readI32(d, r + 20) / 65536.f;
  }
  for (size_t i = 0; i < AirfieldInfo::kThermals; ++i) {
    const size_t r = 24 * (AirfieldInfo::kStarts + i);
    const int column = readI32(d, r), row = readI32(d, r + 4);
    // The game's check (0x7F5F7).
    if (column < 0 || column > columns_ || row < 0 || row > rows_) continue;
    info.thermals.push_back({column * tile + readI32(d, r + 8) * texel,
                             -(row * tile + readI32(d, r + 12) * texel),
                             readI32(d, r + 16) / 65536.f,
                             readI32(d, r + 20) / 65536.f});
  }
  info.elevationFeet = readI32(d, 0x124);
  return info;
}

float Scenery::heightStep(const TerrainOptions &o) const {
  return o.heightScale != 0.f ? o.heightScale
                              : heightUnit_ * o.tileSize / 256.f;
}

int Scenery::index() const {
  // Only the LG files: an SM file is a 3x3 excerpt with other coordinates.
  const std::string stem = squashed(shortName());
  for (int i = 0; i < kSceneryCount; ++i) {
    char lg[16];
    std::snprintf(lg, sizeof lg, "CAT%02dLG", i);
    if (stem == squashed(lg)) return i;
  }
  return -1;
}

int Scenery::location() const {
  const std::string stem = squashed(shortName());
  for (int i = 0; i < kSceneryCount; ++i) {
    char lg[16], sm[16];
    std::snprintf(lg, sizeof lg, "CAT%02dLG", i);
    std::snprintf(sm, sizeof sm, "CAT%02dSM", i);
    if (stem == squashed(lg) || stem == squashed(sm)) return i;
  }
  return -1;
}

Bounds TerrainArea::bounds() const {
  Bounds b;
  for (const auto &t : tiles) b.extend(t.bounds);
  return b;
}

std::optional<float> TerrainArea::heightAt(float x, float z) const {
  if (tiles.empty() || tileSize <= 0) return std::nullopt;
  const float fx = (x + columns * tileSize * 0.5f) / tileSize,
              fz = (z + rows * tileSize * 0.5f) / tileSize;
  const int col = static_cast<int>(std::floor(fx)),
            row = static_cast<int>(std::floor(fz));
  if (col < 0 || col >= columns || row < 0 || row >= rows) return std::nullopt;
  const size_t index = static_cast<size_t>(row) * columns + col;
  if (index >= tiles.size()) return std::nullopt;
  const std::vector<float> &heights = tiles[index].heights;
  if (heights.size() < static_cast<size_t>(kTileSamples) * kTileSamples)
    return std::nullopt;
  const float u = std::clamp(fx - col, 0.f, 1.f) * (kTileSamples - 1),
              v = std::clamp(fz - row, 0.f, 1.f) * (kTileSamples - 1);
  const int i = std::min(static_cast<int>(u), kTileSamples - 2),
            j = std::min(static_cast<int>(v), kTileSamples - 2);
  const float tu = u - i, tv = v - j;
  auto h = [&](int a, int b) { return height(heights, a, b); };
  // The plane of one of the square's two triangles, as the game takes it
  // (0x9EF60): they meet along the line from (i + 1, j) to (i, j + 1).
  const float right = h(i + 1, j), below = h(i, j + 1);
  if (tu + tv < 1) {
    const float corner = h(i, j);
    return corner + (right - corner) * tu + (below - corner) * tv;
  }
  const float corner = h(i + 1, j + 1);
  return corner + (below - corner) * (1 - tu) + (right - corner) * (1 - tv);
}

namespace {
// Index into 0..n-1 of cell i on a line of copies alternately reflected:
// ... 1 0 | 0 1 ... n-1 | n-1 ... 1 0 | 0 1 ...
int mirrorIndex(int i, int n, bool &flipped) {
  const int m = ((i % (2 * n)) + 2 * n) % (2 * n);
  flipped = m >= n;
  return flipped ? 2 * n - 1 - m : m;
}

// The same for a coordinate u along an extent of length w starting at 0.
float mirrorCoordinate(float u, float w) {
  float m = std::fmod(u, 2.f * w);
  if (m < 0) m += 2.f * w;
  if (m > w) m = 2.f * w - m;
  return std::min(m, std::nextafter(w, 0.f)); // the far edge's last cell
}
} // namespace

glm::vec3 TerrainArea::cellCenter(int column, int row) const {
  return {(column - (columns - 1) * 0.5f) * tileSize, 0.f,
          (row - (rows - 1) * 0.5f) * tileSize};
}

std::pair<int, int> TerrainArea::cellAt(float x, float z) const {
  if (tileSize <= 0) return {0, 0};
  return {
      static_cast<int>(std::floor((x + columns * tileSize * 0.5f) / tileSize)),
      static_cast<int>(std::floor((z + rows * tileSize * 0.5f) / tileSize))};
}

TerrainArea::MirrorCell TerrainArea::mirrorCell(int column, int row) const {
  MirrorCell c;
  c.center = cellCenter(column, row);
  if (columns <= 0 || rows <= 0) return c;
  const int col = mirrorIndex(column, columns, c.flipX);
  const int r = mirrorIndex(row, rows, c.flipZ);
  c.tile = r * columns + col;
  return c;
}

std::optional<float> TerrainArea::heightAtMirrored(float x, float z) const {
  if (columns <= 0 || rows <= 0 || tileSize <= 0) return std::nullopt;
  const float w = columns * tileSize, d = rows * tileSize;
  return heightAt(mirrorCoordinate(x + w * 0.5f, w) - w * 0.5f,
                  mirrorCoordinate(z + d * 0.5f, d) - d * 0.5f);
}

float TerrainArea::highestAround(float x, float z, int around) const {
  if (columns <= 0 || rows <= 0) return 0;
  auto [column, row] = cellAt(x, z);
  column = std::clamp(column, 0, columns - 1);
  row = std::clamp(row, 0, rows - 1);
  std::optional<float> highest;
  for (const TerrainTile &t : tiles) {
    if (std::abs(t.column - column) > around || std::abs(t.row - row) > around)
      continue;
    for (const float h : t.heights) highest = std::max(highest.value_or(h), h);
  }
  return highest.value_or(0.f);
}

float TerrainArea::sampleSpacing() const {
  return tileSize / (kTileSamples - 1);
}

glm::vec3 TerrainArea::normalAt(float x, float z, float spacing) const {
  const auto west = heightAtMirrored(x - spacing, z),
             east = heightAtMirrored(x + spacing, z),
             north = heightAtMirrored(x, z - spacing),
             south = heightAtMirrored(x, z + spacing);
  if (spacing <= 0 || !west || !east || !north || !south) return {0, 1, 0};
  return glm::normalize(
      glm::vec3(*west - *east, 2.f * spacing, *north - *south));
}

int selectLod(const Bounds &b, const glm::vec3 &eye, float distance,
              int lodCount) {
  if (lodCount <= 1 || distance <= 0) return 0;
  // To the nearest point of the box.
  const float d = glm::distance(eye, glm::clamp(eye, b.min, b.max));
  if (d < distance) return 0;
  const int level = 1 + static_cast<int>(std::floor(std::log2(d / distance)));
  return std::min(level, lodCount - 1);
}

} // namespace fu
