#include "SceneRenderer.h"

#include <algorithm>
#include <set>
#include <utility>

#include <Depthbuffer.h>
#include <Framebuffer.h>
#include <Viewport.h>

namespace fu93::fuview {

gfx1993::Fragment FlatLitShader::shadeSingle(const gfx1993::ShadingGeometry &in) {
    const float diffuse = std::abs(glm::dot(in.surfaceNormal, lightDirection));
    const float light = ambient + (1.f - ambient) * diffuse;
    const glm::vec3 c = glm::clamp(glm::vec3(in.color) * light, 0.f, 1.f);
    return gfx1993::Fragment{glm::vec4(c, 1.f)};
}

SceneRenderer::SceneRenderer(int width, int height)
    : width_(width), height_(height) {
    config_.viewport = std::make_shared<gfx1993::Viewport>(0, 0, width, height);
    config_.framebuffer = std::make_shared<gfx1993::Framebuffer>(width, height);
    config_.depthbuffer = std::make_shared<gfx1993::Depthbuffer>(width, height);
    transform_ = std::make_shared<gfx1993::DefaultVertexTransform>();
    transform_->modelMatrix = glm::mat4(1.f);
    lit_ = std::make_shared<FlatLitShader>();
    unlit_ = std::make_shared<gfx1993::InputColorShader>();
    edgeColor_ = std::make_shared<gfx1993::SingleColorShader>(glm::vec4(0.05f, 0.05f, 0.08f, 1.f));
}

void SceneRenderer::setMesh(const Mesh &mesh) {
    vertices_.clear();
    triangles_.clear();
    edges_.clear();
    vertices_.reserve(mesh.triangles.size() * 3);
    const bool perVertexColor = mesh.vertexColors.size() == mesh.positions.size();
    std::set<std::pair<uint32_t, uint32_t>> seen;

    // Unshared vertices per triangle so each face keeps its own flat colour.
    for (const auto &t : mesh.triangles) {
        for (int k = 0; k < 3; ++k) {
            const uint32_t src = t.v[k];
            const Vec3 &p = mesh.positions[src];
            const Rgba c = perVertexColor ? mesh.vertexColors[src] : t.color;
            gfx1993::Vertex v(glm::vec4(p.x, p.y, p.z, 1.f), glm::vec4(c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f));
            triangles_.push_back(static_cast<unsigned int>(vertices_.size()));
            vertices_.push_back(v);
        }
        const unsigned int base = static_cast<unsigned int>(vertices_.size() - 3);
        for (int k = 0; k < 3; ++k) {
            const uint32_t a = t.v[k], b = t.v[(k + 1) % 3];
            if (seen.insert({std::min(a, b), std::max(a, b)}).second) {
                edges_.push_back(base + k);
                edges_.push_back(base + (k + 1) % 3);
            }
        }
    }
}

void SceneRenderer::render(const OrbitCamera &camera, const RenderOptions &options) {
    const float aspect = static_cast<float>(width_) / static_cast<float>(height_);
    const glm::mat4 view = camera.view(), projection = camera.projection(aspect);

    config_.clearBuffers(glm::vec4(0.55f, 0.65f, 0.80f, 1.f));
    // Decoded game meshes may not have consistent winding, so draw both sides.
    config_.cullBackFaces = false;

    if (options.sky) drawSky(view, projection);

    transform_->viewMatrix = view;
    transform_->projectionMatrix = projection;
    config_.vertexShader = transform_;
    config_.depthWrite = true;
    config_.depthTest = true;

    if (!options.wireframe || options.lighting) {
        lit_->lightDirection = options.lightDirection;
        config_.fragmentShader = options.lighting ? std::static_pointer_cast<gfx1993::FragmentShader>(lit_)
                                                  : std::static_pointer_cast<gfx1993::FragmentShader>(unlit_);
        if (!triangles_.empty()) rasterizer_.drawTriangles(config_, vertices_, triangles_);
    }
    if (options.wireframe && !edges_.empty()) {
        config_.fragmentShader = options.lighting ? std::static_pointer_cast<gfx1993::FragmentShader>(edgeColor_)
                                                  : std::static_pointer_cast<gfx1993::FragmentShader>(unlit_);
        rasterizer_.drawLines(config_, vertices_, edges_);
    }
}

// Sky gradient by elevation of the view ray through each row: one colour per row, written
// straight into gfx1993's framebuffer. (The orbit camera never rolls, so rows are level;
// this replaces a full-screen shader pass that cost ~5x the whole scene.)
void SceneRenderer::drawSky(const glm::mat4 &view, const glm::mat4 &projection) {
    const glm::mat4 inv = glm::inverse(projection * view);
    const glm::vec3 zenith(0.30f, 0.45f, 0.75f), horizon(0.78f, 0.84f, 0.90f), ground(0.36f, 0.40f, 0.36f);
    auto &fb = *config_.framebuffer;
    for (int y = 0; y < height_; ++y) {
        const float ndcY = 1.f - 2.f * (y + 0.5f) / height_;
        glm::vec4 a = inv * glm::vec4(0, ndcY, -1, 1), b = inv * glm::vec4(0, ndcY, 1, 1);
        const glm::vec3 dir = glm::normalize(glm::vec3(b) / b.w - glm::vec3(a) / a.w);
        const float e = dir.y;
        const glm::vec3 c = e >= 0 ? glm::mix(horizon, zenith, std::sqrt(std::min(e, 1.f)))
                                   : glm::mix(horizon, ground, std::sqrt(std::min(-e * 4.f, 1.f)));
        const glm::vec4 c4(c, 1.f);
        for (int x = 0; x < width_; ++x) fb.plot(x, y, c4);
    }
}

Image SceneRenderer::image() const {
    Image img(width_, height_);
    const glm::vec4 *px = config_.framebuffer->getPixels();
    for (size_t i = 0; i < static_cast<size_t>(width_) * height_; ++i) {
        const glm::vec4 c = glm::clamp(px[i], 0.f, 1.f);
        img.rgba[i * 4 + 0] = static_cast<uint8_t>(c.r * 255.f + 0.5f);
        img.rgba[i * 4 + 1] = static_cast<uint8_t>(c.g * 255.f + 0.5f);
        img.rgba[i * 4 + 2] = static_cast<uint8_t>(c.b * 255.f + 0.5f);
        img.rgba[i * 4 + 3] = 255;
    }
    return img;
}

} // namespace fu93::fuview
