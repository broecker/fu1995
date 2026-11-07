#include "SceneRenderer.h"

#include <algorithm>
#include <set>
#include <utility>

#include <Depthbuffer.h>
#include <Framebuffer.h>
#include <Frustum.h>
#include <Viewport.h>

namespace fu93::fuview {

gfx1993::Fragment SurfaceShader::shadeSingle(const gfx1993::ShadingGeometry &in) {
    const glm::vec4 base = (texture ? texture->getTexel(in.texcoord, gfx1993::Texture::CLAMP) : in.color) *
                           glm::vec4(tint, 1.f);
    if (!lighting) return gfx1993::Fragment{glm::vec4(glm::vec3(base), 1.f)};
    const float diffuse = std::abs(glm::dot(in.surfaceNormal, lightDirection));
    const float light = ambient + (1.f - ambient) * diffuse;
    return gfx1993::Fragment{glm::vec4(glm::clamp(glm::vec3(base) * light, 0.f, 1.f), 1.f)};
}

SceneRenderer::SceneRenderer(int width, int height)
    : width_(width), height_(height) {
    config_.viewport = std::make_shared<gfx1993::Viewport>(0, 0, width, height);
    config_.framebuffer = std::make_shared<gfx1993::Framebuffer>(width, height);
    config_.depthbuffer = std::make_shared<gfx1993::Depthbuffer>(width, height);
    transform_ = std::make_shared<gfx1993::DefaultVertexTransform>();
    transform_->modelMatrix = glm::mat4(1.f);
    surface_ = std::make_shared<SurfaceShader>();
    unlit_ = std::make_shared<gfx1993::InputColorShader>();
    edgeColor_ = std::make_shared<gfx1993::SingleColorShader>(glm::vec4(0.05f, 0.05f, 0.08f, 1.f));
}

std::shared_ptr<gfx1993::Texture> SceneRenderer::toTexture(const std::shared_ptr<Image> &image) {
    if (!image || image->width <= 0 || image->height <= 0) return nullptr;
    auto &slot = textures_[image.get()];
    if (!slot) {
        std::vector<glm::vec4> texels(static_cast<size_t>(image->width) * image->height);
        for (size_t i = 0; i < texels.size(); ++i)
            texels[i] = glm::vec4(image->rgba[i * 4], image->rgba[i * 4 + 1], image->rgba[i * 4 + 2], 255.f) / 255.f;
        slot = gfx1993::Texture::fromVec4s(image->width, image->height, texels);
    }
    return slot;
}

void SceneRenderer::clear() {
    vertices_.clear();
    groups_.clear();
    edges_.clear();
    lineVertices_.clear();
    lines_.clear();
    textures_.clear(); // keyed by address: only valid for the current mesh's images
    meshTriangles_ = 0;
    terrain_.reset();
    tiles_.clear();
    stats_ = {};
}

void SceneRenderer::setTerrain(std::shared_ptr<const TerrainArea> area) {
    clear();
    terrain_ = std::move(area);
    if (!terrain_) return;
    for (const auto &tile : terrain_->tiles) {
        TerrainTileBuffers buffers;
        buffers.bounds = tile.bounds;
        buffers.box.min = {tile.bounds.min.x, tile.bounds.min.y, tile.bounds.min.z};
        buffers.box.max = {tile.bounds.max.x, tile.bounds.max.y, tile.bounds.max.z};
        for (const Mesh &mesh : tile.lods) {
            // Terrain uvs are per vertex, so the grid's vertices can be shared (a quarter of
            // the vertices to transform compared with one copy per triangle corner).
            TileLevel level;
            const Material *material = mesh.materials.empty() ? nullptr : &mesh.materials.front();
            const Rgba c = material ? material->color : Rgba{};
            level.vertices.reserve(mesh.positions.size());
            for (const Vec3 &p : mesh.positions)
                level.vertices.emplace_back(glm::vec4(p.x, p.y, p.z, 1.f), glm::vec3(0.f),
                                            glm::vec4(c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f), glm::vec2(0.f));
            std::set<std::pair<uint32_t, uint32_t>> seen;
            for (const auto &t : mesh.triangles) {
                for (int k = 0; k < 3; ++k) {
                    level.vertices[t.v[k]].texcoord = {t.uv[k][0], t.uv[k][1]};
                    level.triangles.push_back(t.v[k]);
                    const uint32_t a = t.v[k], b = t.v[(k + 1) % 3];
                    if (seen.insert({std::min(a, b), std::max(a, b)}).second) {
                        level.edges.push_back(a);
                        level.edges.push_back(b);
                    }
                }
            }
            if (material) level.image = material->texture;
            buffers.levels.push_back(std::move(level));
        }
        tiles_.push_back(std::move(buffers));
    }
}

void SceneRenderer::setMesh(const Mesh &mesh) {
    clear();
    vertices_.reserve(mesh.triangles.size() * 3);
    meshTriangles_ = mesh.triangles.size();
    const bool perVertexColor = mesh.vertexColors.size() == mesh.positions.size();
    std::set<std::pair<uint32_t, uint32_t>> seen;
    auto rgba = [](Rgba c) { return glm::vec4(c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f); };

    // Group 0: untextured; then one group per textured material.
    groups_.resize(1);
    std::vector<int> groupOfMaterial(mesh.materials.size(), 0);
    for (size_t m = 0; m < mesh.materials.size(); ++m) {
        if (auto tex = toTexture(mesh.materials[m].texture)) {
            groupOfMaterial[m] = static_cast<int>(groups_.size());
            groups_.push_back({tex, {}});
        }
    }

    // Unshared vertices per triangle so each face keeps its own flat colour and uvs.
    for (const auto &t : mesh.triangles) {
        const bool validMaterial = t.material >= 0 && static_cast<size_t>(t.material) < mesh.materials.size();
        DrawGroup &group = groups_[validMaterial ? groupOfMaterial[t.material] : 0];
        for (int k = 0; k < 3; ++k) {
            const uint32_t src = t.v[k];
            const Vec3 &p = mesh.positions.at(src);
            const Rgba c = perVertexColor ? mesh.vertexColors[src] : t.color;
            gfx1993::Vertex v(glm::vec4(p.x, p.y, p.z, 1.f), glm::vec3(0.f), rgba(c), glm::vec2(t.uv[k][0], t.uv[k][1]));
            group.indices.push_back(static_cast<unsigned int>(vertices_.size()));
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

    for (const auto &l : mesh.lines) {
        for (uint32_t src : l.v) {
            const Vec3 &p = mesh.positions.at(src);
            lines_.push_back(static_cast<unsigned int>(lineVertices_.size()));
            lineVertices_.emplace_back(glm::vec4(p.x, p.y, p.z, 1.f), rgba(l.color));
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
    surface_->lightDirection = options.lightDirection;
    surface_->lighting = options.lighting;

    stats_ = {};
    if (terrain_) {
        drawTerrain(camera, view, projection, options);
    } else {
        stats_.triangles = meshTriangles_;
        drawMesh(options);
    }
}

void SceneRenderer::drawTerrain(const OrbitCamera &camera, const glm::mat4 &view, const glm::mat4 &projection,
                                const RenderOptions &options) {
    const gfx1993::Frustum frustum(projection, view);
    const glm::vec3 e = camera.eye();
    const Vec3 eye{e.x, e.y, e.z};
    const int lodCount = static_cast<int>(terrain_->lodCount());
    const float distance = options.lodDistance * terrain_->tileSize;
    for (auto &tile : tiles_) {
        if (options.culling && frustum.testIntersection(tile.box) == gfx1993::Frustum::OUTSIDE) {
            ++stats_.tilesCulled;
            continue;
        }
        const int lod = selectLod(tile.bounds, eye, distance, lodCount);
        TileLevel &level = tile.levels[lod];
        ++stats_.tilesDrawn;
        ++stats_.tilesPerLod[lod];
        stats_.triangles += level.triangles.size() / 3;

        if (!options.wireframe || options.lighting) {
            static const glm::vec3 kLodTints[Scenery::kMaxAreaLods] = {
                {1.f, 1.f, 1.f}, {0.55f, 0.7f, 1.3f}, {1.35f, 0.6f, 0.55f}, {1.3f, 1.2f, 0.45f}};
            if (options.textures && !level.texture) level.texture = toTexture(level.image);
            surface_->texture = options.textures ? level.texture : nullptr;
            surface_->tint = options.showLods ? kLodTints[lod] : glm::vec3(1.f);
            config_.fragmentShader = surface_;
            rasterizer_.drawTriangles(config_, level.vertices, level.triangles);
            surface_->texture = nullptr;
            surface_->tint = glm::vec3(1.f);
        }
        if (options.wireframe) {
            config_.fragmentShader = options.lighting ? std::static_pointer_cast<gfx1993::FragmentShader>(edgeColor_)
                                                      : std::static_pointer_cast<gfx1993::FragmentShader>(unlit_);
            rasterizer_.drawLines(config_, level.vertices, level.edges);
        }
    }
}

void SceneRenderer::drawMesh(const RenderOptions &options) {
    if (!options.wireframe || options.lighting) {
        config_.fragmentShader = surface_;
        for (const auto &g : groups_) {
            if (g.indices.empty()) continue;
            surface_->texture = options.textures ? g.texture : nullptr;
            rasterizer_.drawTriangles(config_, vertices_, g.indices);
        }
        surface_->texture = nullptr;
    }
    if (!lines_.empty()) {
        config_.fragmentShader = unlit_;
        rasterizer_.drawLines(config_, lineVertices_, lines_);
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
