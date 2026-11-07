#pragma once
// Draws a fu93::fuview::Mesh, or a whole terrain area with per-tile detail levels and
// view-frustum culling, with gfx1993's software rasterizer.

#include <array>
#include <map>
#include <memory>
#include <vector>

#include <BoundingVolumes.h>
#include <Geometry.h>
#include <Rasterizer.h>
#include <RenderConfig.h>
#include <Shader.h>
#include <Texture.h>

#include "OrbitCamera.h"
#include "fuview/FuTerrain.h"
#include "fuview/Mesh.h"

namespace fu93::fuview {

struct RenderOptions {
    bool lighting = true;
    bool textures = true;
    bool wireframe = false;
    bool sky = true;
    // Terrain areas: full detail within lodDistance tile sizes of the eye, one level coarser
    // each time the distance doubles; tiles outside the view frustum are skipped.
    float lodDistance = 1.f;
    bool culling = true;
    bool showLods = false; // tint terrain tiles by level: full, blue, red, yellow
    glm::vec3 lightDirection = glm::normalize(glm::vec3(-0.4f, 0.8f, 0.45f)); // towards the light
};

// Surface colour (the texel if a texture is set, else the vertex colour), optionally lit by
// flat Lambert shading from the triangle's surface normal. Two-sided, because decoded game
// meshes may not have consistent winding. Textures use nearest-texel lookup, as in 1995.
class SurfaceShader : public gfx1993::FragmentShader {
public:
    gfx1993::Fragment shadeSingle(const gfx1993::ShadingGeometry &in) override;
    std::shared_ptr<gfx1993::Texture> texture;
    bool lighting = true;
    glm::vec3 lightDirection{0, 1, 0};
    float ambient = 0.42f;
    glm::vec3 tint{1.f};
};

// What the last render() drew (terrain counts are 0 for plain meshes).
struct FrameStats {
    size_t triangles = 0;
    int tilesDrawn = 0, tilesCulled = 0;
    std::array<int, Scenery::kMaxAreaLods> tilesPerLod{};
};

class SceneRenderer {
public:
    SceneRenderer(int width, int height);

    void setMesh(const Mesh &mesh);
    void setTerrain(std::shared_ptr<const TerrainArea> area);
    void render(const OrbitCamera &camera, const RenderOptions &options);
    Image image() const;

    int width() const { return width_; }
    int height() const { return height_; }
    size_t triangleCount() const { return stats_.triangles; }
    const FrameStats &stats() const { return stats_; }

private:
    // Triangles that share a texture (or have none) are drawn in one call.
    struct DrawGroup {
        std::shared_ptr<gfx1993::Texture> texture;
        gfx1993::IndexList indices;
    };

    // One detail level of a terrain tile: shared vertices, built once.
    struct TileLevel {
        gfx1993::VertexList vertices;
        gfx1993::IndexList triangles, edges;
        std::shared_ptr<Image> image;
        std::shared_ptr<gfx1993::Texture> texture; // made on first use
    };
    struct TerrainTileBuffers {
        Bounds bounds;
        gfx1993::AABB box;
        std::vector<TileLevel> levels;
    };

    void clear();
    void drawSky(const glm::mat4 &view, const glm::mat4 &projection);
    void drawMesh(const RenderOptions &options);
    void drawTerrain(const OrbitCamera &camera, const glm::mat4 &view, const glm::mat4 &projection,
                     const RenderOptions &options);
    std::shared_ptr<gfx1993::Texture> toTexture(const std::shared_ptr<Image> &image);

    int width_, height_;
    gfx1993::Rasterizer rasterizer_;
    gfx1993::RenderConfig config_;
    std::shared_ptr<gfx1993::DefaultVertexTransform> transform_;
    std::shared_ptr<SurfaceShader> surface_;
    std::shared_ptr<gfx1993::InputColorShader> unlit_;
    std::shared_ptr<gfx1993::SingleColorShader> edgeColor_;

    gfx1993::VertexList vertices_;          // three unshared vertices per triangle
    std::vector<DrawGroup> groups_;
    gfx1993::IndexList edges_;              // wireframe overlay, into vertices_
    gfx1993::VertexList lineVertices_;      // the mesh's own line primitives
    gfx1993::IndexList lines_;
    size_t meshTriangles_ = 0;
    std::map<const Image *, std::shared_ptr<gfx1993::Texture>> textures_;

    std::shared_ptr<const TerrainArea> terrain_;
    std::vector<TerrainTileBuffers> tiles_;
    FrameStats stats_;
};

} // namespace fu93::fuview
