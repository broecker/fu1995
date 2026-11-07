#pragma once
// Draws a fu93::fuview::Mesh with gfx1993's software rasterizer.

#include <memory>

#include <Geometry.h>
#include <Rasterizer.h>
#include <RenderConfig.h>
#include <Shader.h>

#include "OrbitCamera.h"
#include "fuview/Mesh.h"

namespace fu93::fuview {

struct RenderOptions {
    bool lighting = true;
    bool wireframe = false;
    bool sky = true;
    glm::vec3 lightDirection = glm::normalize(glm::vec3(-0.4f, 0.8f, 0.45f)); // towards the light
};

// Flat Lambert shading from the triangle's surface normal; two-sided, because decoded game
// meshes may not have consistent winding.
class FlatLitShader : public gfx1993::FragmentShader {
public:
    gfx1993::Fragment shadeSingle(const gfx1993::ShadingGeometry &in) override;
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
    size_t triangleCount() const { return triangles_.size() / 3; }

private:
    void drawSky(const glm::mat4 &view, const glm::mat4 &projection);

    int width_, height_;
    gfx1993::Rasterizer rasterizer_;
    gfx1993::RenderConfig config_;
    std::shared_ptr<gfx1993::DefaultVertexTransform> transform_;
    std::shared_ptr<FlatLitShader> lit_;
    std::shared_ptr<gfx1993::InputColorShader> unlit_;
    std::shared_ptr<gfx1993::SingleColorShader> edgeColor_;

    gfx1993::VertexList vertices_;
    gfx1993::IndexList triangles_;
    gfx1993::IndexList edges_;
};

} // namespace fu93::fuview
