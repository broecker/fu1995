#pragma once
// Flight Unlimited scenery (CDROM/CATS/CATnnLG.RES): per-tile heightmaps and aerial-photo
// textures. Each tile has 19 consecutive resource ids starting at 0x0908 + 19 * tile:
//   +0        app6: one 32-bit value (meaning unknown)
//   +1 .. +7  heightmap LODs 65x65 ... 2x2: compound (bitmap header, 8-bit heights)
//   +8 .. +16 texture mips 256x256 ... 1x1: raw 8-bit indices into the palette at 0x0800
//
// Not yet known: how tiles are arranged in the world, and the units of tile size and
// height. TerrainOptions makes both adjustable; the defaults are guesses.

#include <cstdint>
#include <string>

#include "fuview/LgImage.h"
#include "fuview/Mesh.h"
#include "fuview/ResFile.h"

namespace fu93::fuview {

struct TerrainOptions {
    float tileSize = 2048.f;   // metres per tile edge (guess)
    float heightScale = 4.f;   // metres per height unit (guess)
    int lod = 0;               // 0 = 65x65 samples ... 6 = 2x2
    int textureMip = 0;        // 0 = 256x256 ... 8 = 1x1
};

// "3" -> "CAT03LG.RES", "cat03sm" -> "CAT03SM.RES", "CAT03LG.RES" unchanged.
std::string sceneryFileName(const std::string &arg);

class Scenery {
public:
    static constexpr uint16_t kPalette = 0x0800;
    static constexpr uint16_t kHeader = 0x0808;
    static constexpr uint16_t kFirstTile = 0x0908;
    static constexpr uint16_t kTileStride = 19;
    static constexpr int kLods = 7, kMips = 9;

    explicit Scenery(ResFile res); // throws FormatError

    const std::string &name() const { return res_.name(); }
    int columns() const { return columns_; }
    int rows() const { return rows_; }
    int tileCount() const { return tiles_; }
    const Palette &palette() const { return palette_; }

    IndexedImage heightmap(int tile, int lod = 0) const;
    IndexedImage texture(int tile, int mip = 0) const;
    // Grid mesh of the tile centred on the origin (x east, z south, y up), draped with its
    // photo texture.
    Mesh tileMesh(int tile, const TerrainOptions &options = {}) const;

private:
    const ResEntry &entry(int tile, int offset) const;

    ResFile res_;
    Palette palette_{};
    int columns_ = 0, rows_ = 0, tiles_ = 0;
};

} // namespace fu93::fuview
