#pragma once
// Flight Unlimited scenery (CDROM/CATS/CATnnLG.RES): per-tile heightmaps and
// aerial-photo textures. Each tile has 19 consecutive resource ids starting at
// 0x0908 + 19 * tile:
//   +0        app6: one 32-bit value (256 marks the airfield's row of tiles
//             in most areas)
//   +1 .. +7  heightmap LODs 65x65 ... 2x2: compound (bitmap header, 8-bit
//             heights)
//   +8 .. +16 texture mips 256x256 ... 1x1: raw 8-bit indices into the
//             palette at 0x0800
//
// Tiles are stored row by row: tile t is at column t % columns, row t / columns
// of the grid given in the header (0x0808). Neighbouring tiles share their edge
// row of heights exactly, so the full-resolution tiles join without cracks.
//
// The coarser heightmaps in the file were filtered tile by tile and no longer
// meet at the edges, so fuview builds its own coarser levels by subsampling the
// 65x65 heights; those meet exactly between tiles at the same level.
//
// Scale, from the game itself (docs/FORMATS.md): a texel is 3 m, so a tile is
// 768 m, and a height step is s texels, where s is the header's fifth value
// (1.0 ... 2.0 per area). TerrainOptions can override both.

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "fuview/LgImage.h"
#include "fuview/Mesh.h"
#include "fuview/ResFile.h"

namespace fu93::fuview {

struct TerrainOptions {
  // Metres per tile edge: 256 texels of 3 m, as in FLIGHT.EXE.
  static constexpr float kGameTileSize = 768.f;
  float tileSize = kGameTileSize;
  // Metres per height step; 0 = the game's: the area's height unit (s
  // texels) at this tile size.
  float heightScale = 0.f;
  int lod = 0; // single tiles: 0 = 65x65 samples, 1 = 33x33 ... 6 = 2x2
  int lodCount =
      4; // areas: detail levels per tile, each halving the resolution
  bool skirts = true; // areas: hang strips below tile edges to hide cracks
                      // between neighbours drawn at different levels
};

// One tile of an area, with its meshes from full detail (lods[0]) down.
struct TerrainTile {
  int index = 0, column = 0, row = 0;
  Bounds bounds; // all levels, skirts included
  std::vector<Mesh> lods;
};

// A whole scenery area, laid out in world space: x east, z south, y up, centred
// on the middle of the grid.
struct TerrainArea {
  std::string name;
  int index = -1; // 0..5 for CATnnLG, else -1
  int columns = 0, rows = 0;
  float tileSize = 0;
  float heightUnit = 1;  // the header's s: texels per height step
  float heightStep = 0;  // metres per height step in this mesh
  int airfieldTile = -1; // the tile with the runway, if known
  std::vector<TerrainTile> tiles;

  Bounds bounds() const;
  size_t lodCount() const {
    return tiles.empty() ? 0 : tiles.front().lods.size();
  }
  // Ground height at (x, z) from the full-detail tiles; nullopt outside the
  // area.
  std::optional<float> heightAt(float x, float z) const;

  // Beyond its edges the game continues an area mirrored, so the ground
  // seems endless: the neighbouring copies are reflected, and the edge rows
  // of heights line up with themselves. Cells are numbered on that endless
  // grid; 0 <= column < columns and 0 <= row < rows is the area itself.
  struct MirrorCell {
    int tile = -1;                     // the area's tile drawn in the cell
    bool flipX = false, flipZ = false; // reflected east-west / north-south
    Vec3 center;                       // of the cell, at y = 0
  };
  MirrorCell mirrorCell(int column, int row) const;
  Vec3 cellCenter(int column, int row) const;
  // The cell containing (x, z), as {column, row}.
  std::pair<int, int> cellAt(float x, float z) const;
  // Ground height at (x, z) anywhere on the mirrored grid.
  std::optional<float> heightAtMirrored(float x, float z) const;
};

// Detail level for a tile seen from `eye`: 0 while the eye is within `distance`
// of the tile's box, one level coarser each time the distance doubles, at most
// lodCount - 1.
int selectLod(const Bounds &tile, const Vec3 &eye, float distance,
              int lodCount);

// The six scenery areas, in file order (CAT00 ... CAT05), as named on the
// game's "Greetings from..." screens and postcards.
struct SceneryLocation {
  const char *name;    // "Sedona"
  const char *region;  // "Arizona"
  const char *airport; // the real airfield the area is built around
  int airfieldTile;    // its tile in the LG file (tile 4 of the SM file)
};
inline constexpr int kSceneryCount = 6;
const SceneryLocation &sceneryLocation(int index); // throws out_of_range
// "Sedona, Arizona" for CAT02LG.RES / CAT02SM.RES; empty if unknown.
std::string sceneryDisplayName(const std::string &fileName);

// "3" -> "CAT03LG.RES", "cat03sm" -> "CAT03SM.RES", "CAT03LG.RES" unchanged,
// and a location name (case-insensitive, spaces optional): "sedona",
// "skybryce" -> that area's LG file.
std::string sceneryFileName(const std::string &arg);

class Scenery {
public:
  static constexpr uint16_t kPalette = 0x0800;
  static constexpr uint16_t kHeader = 0x0808;
  static constexpr uint16_t kFirstTile = 0x0908;
  static constexpr uint16_t kTileStride = 19;
  static constexpr int kLods = 7, kMips = 9;
  static constexpr int kMaxAreaLods = 6; // 65, 33, 17, 9, 5, 3 samples

  explicit Scenery(ResFile res); // throws FormatError

  const std::string &name() const { return res_.name(); }
  std::string shortName() const; // "CAT00LG"
  // "Denali, Alaska (CAT00LG)", or just the short name if unknown.
  std::string displayName() const;
  // The tile with the runway, or -1 if not known for this file.
  int airfieldTile() const;
  // 0..5 for CATnnLG, else -1 (SM files cover only the airfield).
  int index() const;
  int columns() const { return columns_; }
  int rows() const { return rows_; }
  int tileCount() const { return tiles_; }
  // The header's fifth value (16.16): height steps are this many texels
  // tall. 1.0 (Sky Bryce, Dinan) to 2.0 (Denali).
  float heightUnit() const { return heightUnit_; }
  // Metres per height step for these options (TerrainOptions::heightScale,
  // or heightUnit texels at the options' tile size).
  float heightStep(const TerrainOptions &o) const;
  const Palette &palette() const { return palette_; }

  // As stored in the file.
  IndexedImage heightmap(int tile, int lod = 0) const;
  IndexedImage texture(int tile, int mip = 0) const;

  // One tile centred on the origin (x east, z south, y up), draped with its
  // photo, at options.lod (heights subsampled from the full-resolution map,
  // texture mip to match).
  Mesh tileMesh(int tile, const TerrainOptions &options = {}) const;
  // All tiles in place, each at options.lodCount levels.
  TerrainArea area(const TerrainOptions &options = {}) const;

private:
  const ResEntry &entry(int tile, int offset) const;
  Mesh buildTile(int tile, const IndexedImage &heights, int lod,
                 const TerrainOptions &o, Vec3 offset, float skirtDepth) const;

  ResFile res_;
  Palette palette_{};
  int columns_ = 0, rows_ = 0, tiles_ = 0;
  float heightUnit_ = 1.f;
};

} // namespace fu93::fuview
