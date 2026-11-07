#include "fuview/FuTerrain.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>

namespace fu93::fuview {

std::string sceneryFileName(const std::string &arg) {
    if (!arg.empty() && std::all_of(arg.begin(), arg.end(), [](unsigned char c) { return std::isdigit(c); }) &&
        arg.size() <= 2) {
        char name[16];
        std::snprintf(name, sizeof name, "CAT%02dLG.RES", std::stoi(arg));
        return name;
    }
    std::string s = arg;
    for (auto &c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (s.size() < 4 || s.substr(s.size() - 4) != ".RES") s += ".RES";
    return s;
}

Scenery::Scenery(ResFile res) : res_(std::move(res)) {
    const ResEntry *pal = res_.find(kPalette), *hdr = res_.find(kHeader);
    if (!pal || !hdr) throw FormatError(res_.name() + ": not a scenery file (no palette or header)");
    palette_ = decodePalette(res_.load(*pal));
    const Bytes h = res_.load(*hdr);
    columns_ = readI32(h, 0);
    rows_ = readI32(h, 4);
    if (columns_ <= 0 || rows_ <= 0 || columns_ * rows_ > 4096) throw FormatError(res_.name() + ": bad tile grid");
    // Count the tiles actually present (expected: columns * rows).
    while (tiles_ < columns_ * rows_ && res_.find(static_cast<uint16_t>(kFirstTile + kTileStride * tiles_ + 1)))
        ++tiles_;
    if (tiles_ == 0) throw FormatError(res_.name() + ": no terrain tiles");
}

const ResEntry &Scenery::entry(int tile, int offset) const {
    if (tile < 0 || tile >= tiles_) throw FormatError("tile " + std::to_string(tile) + " out of range");
    const ResEntry *e = res_.find(static_cast<uint16_t>(kFirstTile + kTileStride * tile + offset));
    if (!e) throw FormatError("tile " + std::to_string(tile) + ": missing resource");
    return *e;
}

IndexedImage Scenery::heightmap(int tile, int lod) const {
    if (lod < 0 || lod >= kLods) throw FormatError("bad heightmap LOD");
    const auto items = res_.items(entry(tile, 1 + lod));
    if (items.size() != 2) throw FormatError("tile " + std::to_string(tile) + ": unexpected heightmap layout");
    Bytes bm = items[0];
    bm.insert(bm.end(), items[1].begin(), items[1].end());
    return decodeLgBitmap(bm);
}

IndexedImage Scenery::texture(int tile, int mip) const {
    if (mip < 0 || mip >= kMips) throw FormatError("bad texture mip level");
    const Bytes px = res_.load(entry(tile, 8 + mip));
    const int side = 256 >> mip;
    if (px.size() != static_cast<size_t>(side) * side) throw FormatError("tile " + std::to_string(tile) + ": bad texture size");
    return {side, side, px};
}

Mesh Scenery::tileMesh(int tile, const TerrainOptions &o) const {
    const IndexedImage h = heightmap(tile, o.lod);
    auto tex = std::make_shared<Image>(toRgba(texture(tile, o.textureMip), palette_));

    Mesh mesh;
    std::string stem = name();
    if (const auto slash = stem.find_last_of("/\\"); slash != std::string::npos) stem = stem.substr(slash + 1);
    if (const auto dot = stem.rfind('.'); dot != std::string::npos) stem = stem.substr(0, dot);
    mesh.name = stem + " tile " + std::to_string(tile);
    Material m;
    m.name = "tile" + std::to_string(tile);
    m.texture = tex;
    m.color = averageColor(*tex);
    mesh.materials.push_back(m);

    const int n = h.width; // square: 65, 33, ...
    const float step = o.tileSize / static_cast<float>(n - 1);
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i)
            mesh.addVertex({(i - (n - 1) * 0.5f) * step, h.pixels[static_cast<size_t>(j) * n + i] * o.heightScale,
                            (j - (n - 1) * 0.5f) * step});
    auto uv = [&](int i, int j) { return Uv{static_cast<float>(i) / (n - 1), static_cast<float>(j) / (n - 1)}; };
    for (int j = 0; j + 1 < n; ++j) {
        for (int i = 0; i + 1 < n; ++i) {
            const uint32_t a = j * n + i, b = a + 1, c = a + n + 1, d = a + n;
            Triangle t1{{a, d, c}, m.color, 0, {uv(i, j), uv(i, j + 1), uv(i + 1, j + 1)}};
            Triangle t2{{a, c, b}, m.color, 0, {uv(i, j), uv(i + 1, j + 1), uv(i + 1, j)}};
            mesh.triangles.push_back(t1);
            mesh.triangles.push_back(t2);
        }
    }
    return mesh;
}

} // namespace fu93::fuview
