#pragma once
// Flight Unlimited 3D models (CDROM/GENPILE/MODELRES.RES).
//
// A model is a header followed by a program for Looking Glass's 3D interpreter
// (interp.asm r1.38, the version in FLIGHT.EXE). The decoder follows every branch of that
// program once and collects all polygons, so the result is the whole model regardless of
// view direction. See docs/FORMATS.md for the layout and the opcode table.
//
// The input is untrusted: every read is bounds-checked, every instruction is visited at most
// once, nesting is limited, and malformed programs throw FormatError.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "fuview/Binary.h"
#include "fuview/Mesh.h"
#include "fuview/ResFile.h"

namespace fu93::fuview {

struct ModelHeader {
    std::string name;
    uint16_t polygons = 0;
    uint16_t points = 0;
    size_t programStart = 0;
};

// Parses the fixed model header; throws FormatError if the data isn't an interpreter model.
ModelHeader parseModelHeader(ByteView data);

// Decodes one model. `vcolors` is the shared colour table; `textures[i]` is the material
// for texture index i of this model's texture list (tmap polygons with an index outside the
// list get a magenta placeholder).
//
// Flight Unlimited's model axes are x toward the tail, y toward the right wing, z up, in
// metres. The mesh is Y-up with the nose toward -Z and the right wing toward +X (checked
// against the registration lettering, which reads correctly on both sides of the fin).
Mesh decodeModel(ByteView data, std::span<const Rgba> vcolors, std::span<const Material> textures);

struct ModelInfo {
    uint16_t id = 0;
    std::string name;
    uint16_t polygons = 0;
    uint16_t points = 0;
};

class ModelLibrary {
public:
    static constexpr uint16_t kFirstModel = 0x1a90;
    static constexpr uint16_t kLastModel = 0x1ac2;
    static constexpr uint16_t kAircraftCount = 5; // 0x1a90..0x1a94
    static constexpr uint16_t kTextureLists = 0x1af4; // + (model - kFirstModel)
    static constexpr uint16_t kColorTable = 0x1ac7;
    static constexpr uint16_t kPaletteOffset = 200;  // palette of texture t is resource t + 200

    explicit ModelLibrary(ResFile res); // MODELRES.RES

    // Models with a valid interpreter header, in resource order.
    const std::vector<ModelInfo> &models() const { return models_; }
    // Model by resource id ("0x1a92", "6802") or by name ("pitts", case-insensitive).
    std::optional<uint16_t> lookup(const std::string &idOrName) const;
    const std::vector<Rgba> &colorTable() const { return vcolors_; }

    Mesh load(uint16_t id) const;

private:
    std::vector<Material> textureMaterials(uint16_t modelId) const;
    std::shared_ptr<Image> texture(uint32_t textureId) const;

    ResFile res_;
    std::vector<Rgba> vcolors_;
    std::vector<ModelInfo> models_;
    mutable std::map<uint32_t, std::shared_ptr<Image>> textureCache_;
};

} // namespace fu93::fuview
