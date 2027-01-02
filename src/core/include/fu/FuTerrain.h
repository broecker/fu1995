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
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "fu/LgImage.h"
#include "fu/Mesh.h"
#include "fu/ResFile.h"

namespace fu {

struct TerrainOptions {
  // Metres per tile edge: 256 texels of 3 m, as in FLIGHT.EXE.
  static constexpr float kGameTileSize = 768.f;
  float tileSize = kGameTileSize;
  // Metres per height step; 0 = the game's: the area's height unit (s
  // texels) at this tile size.
  float heightScale = 0.f;
  int lod = 0; // single tiles: 0 = 65x65 samples, 1 = 33x33 ... 6 = 2x2
  // Areas: detail levels per tile, each halving the resolution (65x65 down to
  // 5x5 samples).
  int lodCount = 5;
  bool skirts = true; // areas: hang strips below tile edges to hide cracks
                      // between neighbours drawn at different levels
};

// One tile of an area: what its meshes are made from, not the meshes, which
// take some 50 times the memory (TerrainArea::tileMesh() makes one).
struct TerrainTile {
  std::string name; // "CAT00LG tile 3"
  int index = 0, column = 0, row = 0;
  Bounds bounds;              // all levels, skirts included
  std::vector<float> heights; // kTileSamples squared, as in TileSource
  float skirtDepth = 0;       // 0: no skirts
  // The detail levels, from full detail down: each one's photo, if there is
  // one, and its average colour.
  std::vector<Material> levels;
};

// A tile's heights are 65x65 samples, the edge rows shared with the
// neighbours; its detail levels go down to 2x2.
inline constexpr int kTileSamples = 65, kTileLods = 7;

// What a tile's meshes are made from, whatever file it comes from.
struct TileSource {
  std::string areaName; // for the names of the meshes
  int index = 0;
  std::vector<float>
      heights; // kTileSamples squared, in metres, north row first
  // The photo for a detail level, 0 the finest; null for none.
  std::function<std::shared_ptr<Image>(int lod)> photo;
};

// The part of a detail level's mesh that is the same for every tile: the
// vertices' texture coordinates, and three vertices for each triangle,
// counter-clockwise seen from the front.
struct TileGrid {
  std::vector<Uv> uvs;
  std::vector<uint32_t> triangles;
};
TileGrid tileGrid(int lod, bool skirts);
// How many triangles that is.
size_t tileTriangleCount(int lod, bool skirts);
// The part that differs, in the same order: where the vertices are, for a tile
// centred on `offset` (skirts as in buildTileMesh).
std::vector<glm::vec3> tilePositions(const std::vector<float> &heights, int lod,
                                     float tileSize, glm::vec3 offset,
                                     float skirtDepth);
// One detail level of a tile centred on `offset`, draped with its photo.
// `skirtDepth` > 0 hangs strips of that depth below its edges.
Mesh buildTileMesh(const TileSource &tile, int lod, float tileSize,
                   glm::vec3 offset, float skirtDepth);
// The largest gap between a tile's full-detail edge and the same edge at the
// first `lodCount` levels, in the unit of the heights: the crack a neighbour
// at another level could leave there.
float tileEdgeGap(const std::vector<float> &heights, int lodCount);

// Where an aircraft starts on the runway (scenery resource 0x0807, the first
// two 24-byte records): tile column and row, texel x and y in the tile, and a
// 16.16 heading. In game metres: x east of the file's west edge, y north (so
// negative), as the recordings use them.
struct StartPosition {
  float x = 0, y = 0;
  float headingX = 0, headingY = 0; // unit vector
};

// Where a thermal can stand (the other ten records of 0x0807): the place as
// above, then the size and the strength of its lift (docs/WEATHER.md).
struct ThermalPlace {
  float x = 0, y = 0; // game metres
  float core = 0;     // m; the lift reaches five times as far
  float strength = 0; // m/s, in the middle
};

// Scenery resource 0x0807: the start positions, the thermals' places and the airfield's elevation
// above sea level, which sets the altimeter (FLIGHT.EXE 0x60F79).
struct AirfieldInfo {
  static constexpr size_t kStarts = 2;
  StartPosition starts[kStarts]; // the taxiway's, then the runway's
  static constexpr size_t kThermals = 10;
  std::vector<ThermalPlace> thermals; // those inside the area
  int elevationFeet = 0;              // +0x124, as stored
};

// The game's altimeter (0x4FC98 with the reference set at 0x60F79): feet =
// (z - referenceGround) * 3.28 + fieldElevationFeet, where referenceGround is
// the terrain height under the first start position. So on the runway it
// reads the field elevation.
struct Altimeter {
  static constexpr float kFeetPerMetre = 3.28f; // the game's 0x347AE
  int fieldElevationFeet = 0;
  float referenceGround = 0; // game metres
  // What the altimeter shows at game height z (metres).
  float feet(float z) const {
    return (z - referenceGround) * kFeetPerMetre + fieldElevationFeet;
  }
  // Feet it shows less than the height over z = 0 (0x19E04C).
  float offset() const {
    return referenceGround * kFeetPerMetre - fieldElevationFeet;
  }
  // The same height above sea level in metres.
  float metres(float z) const { return feet(z) / kFeetPerMetre; }
};

// A whole scenery area, laid out in world space: x east, z south, y up, centred
// on the middle of the grid.
struct TerrainArea {
  std::string name;
  int index = -1;    // 0..10 for CATnnLG, else -1
  int location = -1; // 0..10 for CATnnLG and CATnnSM, else -1
  int columns = 0, rows = 0;
  float tileSize = 0;
  float heightUnit = 1;  // the header's s: texels per height step
  float heightStep = 0;  // metres per height step in this mesh
  int airfieldTile = -1; // the tile with the runway, if known
  std::vector<TerrainTile> tiles;
  // The game's altimeter for this area, if the file describes its airfield.
  std::optional<Altimeter> altimeter;

  // Game metres per unit of y (1 at the game's scale).
  float gameHeightScale() const {
    return heightStep != 0 && heightUnit > 0 ? 3.f * heightUnit / heightStep
                                             : 1.f;
  }

  // Adds the next tile, row by row from the north-west, with its first `lods`
  // detail levels. The grid and tileSize must be set.
  void addTile(const TileSource &source, int lods, float skirtDepth);
  // A tile of this area at one of its detail levels, in place.
  Mesh tileMesh(const TerrainTile &tile, int lod) const;

  Bounds bounds() const;
  size_t lodCount() const {
    return tiles.empty() ? 0 : tiles.front().levels.size();
  }
  // Ground height at (x, z) from the full-detail tiles; nullopt outside the
  // area.
  std::optional<float> heightAt(float x, float z) const;
  // Sets the altimeter so that it reads the field's elevation at its first
  // start position, as the game does. Not where there is no ground.
  void setAltimeter(const AirfieldInfo &field);

  // Beyond its edges the game continues an area mirrored, so the ground
  // seems endless: the neighbouring copies are reflected, and the edge rows
  // of heights line up with themselves. Cells are numbered on that endless
  // grid; 0 <= column < columns and 0 <= row < rows is the area itself.
  struct MirrorCell {
    int tile = -1;                     // the area's tile drawn in the cell
    bool flipX = false, flipZ = false; // reflected east-west / north-south
    glm::vec3 center{0.f};             // of the cell, at y = 0
  };
  MirrorCell mirrorCell(int column, int row) const;
  glm::vec3 cellCenter(int column, int row) const;
  // The cell containing (x, z), as {column, row}.
  std::pair<int, int> cellAt(float x, float z) const;
  // Ground height at (x, z) anywhere on the mirrored grid.
  std::optional<float> heightAtMirrored(float x, float z) const;
  // The highest ground (y) in the square of tiles that reaches `around` tiles
  // to each side of the one with (x, z), as far as the area goes. A point
  // outside counts as on the nearest tile. 0 where there are no heights.
  float highestAround(float x, float z, int around) const;
  // Metres between the full-detail heights.
  float sampleSpacing() const;
  // Unit normal of the ground at (x, z) on the mirrored grid, from the heights
  // `spacing` metres to each side. Tiles agree along the edge they share, and
  // so do an area and its reflection. Straight up where there are no heights.
  glm::vec3 normalAt(float x, float z, float spacing) const;
};

// Detail level for a tile seen from `eye`: 0 while the eye is within `distance`
// of the tile's box, one level coarser each time the distance doubles, at most
// lodCount - 1.
int selectLod(const Bounds &tile, const glm::vec3 &eye, float distance,
              int lodCount);

// The scenery areas, in file order (CAT00 ... CAT10), as named on the game's
// "Greetings from..." screens and postcards. The first six are on every CD, the
// others only on the Windows 95 edition's.
struct SceneryLocation {
  const char *name;    // "Sedona"
  const char *region;  // "Arizona"; empty where the name is the region
  const char *airport; // the real airfield the area is built around
  int airfieldTile;    // its tile in the LG file (tile 4 of the SM file)
};
inline constexpr int kSceneryCount = 11, kDosSceneryCount = 6;
const SceneryLocation &sceneryLocation(int index); // throws out_of_range
// The name alone; "?" for an area nobody knows (a damaged recording's).
const char *sceneryName(int index);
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
  static constexpr uint16_t kAirfield = 0x0807; // AirfieldInfo
  static constexpr uint16_t kFirstTile = 0x0908;
  static constexpr uint16_t kTileStride = 19;
  static constexpr int kLods = kTileLods, kMips = 9;
  static constexpr int kMaxAreaLods = 6; // 65, 33, 17, 9, 5, 3 samples

  explicit Scenery(ResFile res); // throws FormatError

  const std::string &name() const { return res_.name(); }
  std::string shortName() const; // "CAT00LG"
  // "Denali, Alaska (CAT00LG)", or just the short name if unknown.
  std::string displayName() const;
  // The tile with the runway, or -1 if not known for this file.
  int airfieldTile() const;
  // 0..10 for CATnnLG, else -1 (SM files cover only the airfield).
  int index() const;
  // 0..10 for CATnnLG and CATnnSM, else -1.
  int location() const;
  // The highest ground in game metres, whole, as the game keeps it for the
  // area it flies ([[0x1AA17C] + 0x13C]): the lessons climb above it, and the
  // landing demo is replayed by it (replayHeightOffset).
  float highestGround() const;
  // The start positions and field elevation, in this file's own grid; nullopt
  // if the file has no resource 0x0807.
  std::optional<AirfieldInfo> airfield() const;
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
  // The tile's heights in units of `unit` metres per step, and its photos. It
  // reads from this object, so it must not outlive it.
  TileSource tileSource(int tile, float unit) const;

  ResFile res_;
  Palette palette_{};
  int columns_ = 0, rows_ = 0, tiles_ = 0;
  float heightUnit_ = 1.f;
};

// An area ready to fly over, whatever file it comes from.
// Where an area has lakes.
struct WaterMask {
  int width = 0, height = 0; // cells, the north row first; 0: not known
  float cell = 0;            // game metres
  std::vector<bool> water;
  // At a point in game metres; false outside the area.
  bool at(double x, double y) const {
    const double column = x / cell, row = -y / cell;
    return column >= 0 && row >= 0 && column < width && row < height &&
           water[size_t(row) * size_t(width) + size_t(column)];
  }
};

class Recording; // FuRecording.h

struct LoadedArea {
  std::shared_ptr<const TerrainArea> terrain;
  std::optional<AirfieldInfo> airfield; // where to start, if it is known
  float highestGround = 0; // game metres, whole (Scenery::highestGround)
  bool custom = false;     // not one of the game's
  // Towards the sun in the photos, in world space (a unit vector); nothing: the
  // game's sun.
  std::optional<glm::vec3> sunDirection;
  WaterMask lakes; // custom areas only
  // The flight of its tow plane, if it brings one; custom areas only: the
  // game's are in RECORD (TOWPLANE.n).
  std::shared_ptr<const Recording> towplane = nullptr;
};
LoadedArea loadArea(const Scenery &scenery);

} // namespace fu
