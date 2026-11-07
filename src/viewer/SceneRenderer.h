#pragma once
// Draws a fu93::fuview::Mesh with gfx1993's software rasterizer.

#include <map>
#include <memory>
#include <vector>

#include <Geometry.h>
#include <Rasterizer.h>
#include <RenderConfig.h>
#include <Shader.h>
#include <Texture.h>

#include "OrbitCamera.h"
#include "fuview/Mesh.h"

namespace fu93::fuview {

struct RenderOptions {
    bool lighting = true;
    bool textures = true;
    bool wireframe = false;
    bool sky = true;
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
};

class SceneRenderer {
public:
    SceneRenderer(int width, int height);

    void setMesh(const Mesh &mesh);
    void render(const OrbitCamera &camera, const RenderOptions &options);
    Image image() const;

    int width() const { return width_; }
    int height() const { return height_; }
    size_t triangleCount() const { return triangleCount_; }

private:
    // Triangles that share a texture (or have none) are drawn in one call.
    struct DrawGroup {
        std::shared_ptr<gfx1993::Texture> texture;
        gfx1993::IndexList indices;
    };

    void drawSky(const glm::mat4 &view, const glm::mat4 &projection);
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
    size_t triangleCount_ = 0;
    std::map<const Image *, std::shared_ptr<gfx1993::Texture>> textures_;
};

} // namespace fu93::fuview
