#include "SceneRenderer.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include <Depthbuffer.h>
#include <Framebuffer.h>
#include <Frustum.h>
#include <TiledRasterizer.h>
#include <Viewport.h>

namespace fu {

namespace {
const glm::vec4 kBackground(0.55f, 0.65f, 0.80f, 1.f); // without the sky
const glm::vec3 kHorizon(0.78f, 0.84f, 0.90f);         // the sky's, and haze
} // namespace

gfx1993::Fragment
SurfaceShader::shadeSingle(const gfx1993::ShadingGeometry &in) {
  glm::vec4 base = in.color;
  if (texture) {
    glm::vec4 texel;
    if (filtered) {
      // Bilinear: the four texels around the sample point.
      const glm::vec2 size(texture->getWidth(), texture->getHeight());
      const glm::vec2 t = glm::clamp(in.texcoord, 0.f, 1.f) * size - 0.5f;
      const glm::ivec2 i(glm::floor(t));
      const glm::vec2 f = t - glm::floor(t);
      auto at = [&](int dx, int dy) {
        return texture->getTexel(i + glm::ivec2(dx, dy),
                                 gfx1993::Texture::CLAMP);
      };
      texel = glm::mix(glm::mix(at(0, 0), at(1, 0), f.x),
                       glm::mix(at(0, 1), at(1, 1), f.x), f.y);
    } else {
      texel = texture->getTexel(in.texcoord, repeats ? gfx1993::Texture::REPEAT
                                                     : gfx1993::Texture::CLAMP);
    }
    if (cutout && texel.a == 0.f)
      return gfx1993::Fragment{glm::vec4(0.f), true};
    base = modulate ? texel * in.color : texel;
    // Nothing to blend in (a puff's empty corners): skip the blend.
    if (modulate && base.a < 1.f / 255.f)
      return gfx1993::Fragment{glm::vec4(0.f), true};
  }
  base *= glm::vec4(tint, 1.f);
  glm::vec3 c(base);
  float light = 1.f;
  if (lighting) {
    // The blended normal isn't made unit length again, so its product with the
    // light is the vertices' blended: Gouraud shading.
    const glm::vec3 &normal = smooth ? in.normal : in.surfaceNormal;
    const float diffuse = std::abs(glm::dot(normal, lightDirection));
    light = ambient + (1.f - ambient) * diffuse;
  }
  if (shadowOnSelf[0]) {
    // Either side of a triangle may be its front: the one to look at is.
    const float toLight = glm::dot(in.surfaceNormal, lightDirection);
    float lit = 0.f;
    if (toLight * glm::dot(in.surfaceNormal, eye - in.position) > 0.f) {
      const glm::vec3 n = toLight > 0 ? in.surfaceNormal : -in.surfaceNormal;
      const ShadowMap *map = shadowOnSelf[0];
      if (shadowOnSelf[1] && !map->covers(in.position)) map = shadowOnSelf[1];
      lit = map->lightOnSelf(in.position, n);
    }
    light = glm::mix(ambient, light, lit);
  } else if (shadowOnGround &&
             (!shadowOnLevel || std::abs(in.surfaceNormal.y) > 0.5f)) {
    light = glm::mix(ambient, light, shadowOnGround->lightOnOther(in.position));
  }
  if (light != 1.f) c = glm::clamp(c * light, 0.f, 1.f);
  if (hazeEnd > 0.f) {
    const float d =
        glm::length(glm::vec2(in.position.x, in.position.z) - hazeCenter);
    c = glm::mix(c, hazeColor,
                 glm::clamp((d - hazeStart) / (hazeEnd - hazeStart), 0.f, 1.f));
  }
  // Alpha only shows where blending is on (the smoke).
  return gfx1993::Fragment{glm::vec4(c, base.a)};
}

void PlacedVertexTransform::beginDraw() {
  DefaultVertexTransform::beginDraw();
  viewProjection_ = projectionMatrix * viewMatrix;
}

gfx1993::VertexOut
PlacedVertexTransform::transformSingle(const gfx1993::Vertex &in) {
  gfx1993::VertexOut out = DefaultVertexTransform::transformSingle(in);
  out.clipPosition = viewProjection_ * glm::vec4(out.worldPosition, 1.f);
  return out;
}

void SceneRenderer::resize(int width, int height) {
  width_ = width;
  height_ = height;
  config_.viewport = std::make_shared<gfx1993::Viewport>(0, 0, width, height);
  config_.framebuffer = std::make_shared<gfx1993::Framebuffer>(width, height);
  config_.depthbuffer = std::make_shared<gfx1993::Depthbuffer>(width, height);
}

SceneRenderer::SceneRenderer(int width, int height) {
  resize(width, height);
  transform_ = std::make_shared<PlacedVertexTransform>();
  transform_->modelMatrix = glm::mat4(1.f);
  surface_ = std::make_shared<SurfaceShader>();
  unlit_ = std::make_shared<gfx1993::InputColorShader>();
  edgeColor_ = std::make_shared<gfx1993::SingleColorShader>(
      glm::vec4(0.05f, 0.05f, 0.08f, 1.f));
  trackDone_s_ = std::make_shared<gfx1993::SingleColorShader>(
      glm::vec4(1.f, 0.85f, 0.1f, 1.f)); // flown: amber
  trackTodo_s_ = std::make_shared<gfx1993::SingleColorShader>(
      glm::vec4(0.95f, 0.95f, 1.f, 1.f)); // to come: white
}

std::shared_ptr<gfx1993::Texture>
SceneRenderer::toTexture(const std::shared_ptr<Image> &image) {
  if (!image || image->width <= 0 || image->height <= 0) return nullptr;
  auto &slot = textures_[image.get()];
  if (!slot) // the image's own pixels, which the texture keeps alive
    slot = gfx1993::Texture::fromBytes(
        image->width, image->height,
        std::shared_ptr<const uint8_t>(image, image->rgba.data()));
  return slot;
}

void SceneRenderer::clear() {
  mesh_ = {};
  hasMesh_ = false;
  models_.clear();
  textures_
      .clear(); // keyed by address: only valid for the current mesh's images
  terrain_.reset();
  tiles_.clear();
  grids_.clear();
  inPlace_.clear();
  window_.clear();
  windowFills_ = 0;
  stats_ = {};
  smoke_ = {};
}

RenderMemory SceneRenderer::memory() const {
  const auto bytes = [](const auto &list) {
    return list.capacity() * sizeof(list[0]);
  };
  RenderMemory out;
  out.terrain = bytes(tiles_) + bytes(inPlace_) + bytes(window_);
  for (const std::vector<TileLevel> &tile : tiles_) {
    out.terrain += bytes(tile);
    for (const TileLevel &l : tile) out.terrain += bytes(l.vertices);
  }
  for (const auto &[key, g] : grids_)
    out.terrain +=
        bytes(g.uvs) + bytes(g.triangles) + bytes(g.edges) + bytes(g.reversed);
  std::vector<const MeshBuffers *> meshes{&mesh_,  &actor_,  &props_,
                                          &smoke_, &marker_, &outside_};
  for (const PlacedModel &m : models_) meshes.push_back(&m.mesh);
  for (const MeshBuffers *m : meshes) {
    out.models += bytes(m->vertices) + bytes(m->groups) + bytes(m->edges) +
                  bytes(m->lineVertices) + bytes(m->lines) + bytes(m->source) +
                  bytes(m->lineSource);
    for (const DrawGroup &g : m->groups) out.models += bytes(g.indices);
  }
  out.models +=
      bytes(trackVertices_) + bytes(trackDoneIdx_) + bytes(trackTodoIdx_);

  // gfx1993's depth buffer also has a count (unsigned short) for each pixel.
  out.picture = static_cast<size_t>(width_) * height_ *
                    (sizeof(glm::vec4) + sizeof(float) + sizeof(short)) +
                actorShadow_.memoryBytes() + nearShadow_.memoryBytes() +
                outsideShadow_.memoryBytes() + modelShadow_.memoryBytes();
  return out;
}

void SceneRenderer::setTerrain(std::shared_ptr<const TerrainArea> area) {
  clear();
  terrain_ = std::move(area);
  if (!terrain_) return;
  tiles_.reserve(terrain_->tiles.size());
  for (const TerrainTile &tile : terrain_->tiles) {
    TerrainInstance in;
    in.tile = static_cast<int>(tiles_.size());
    in.bounds = tile.bounds;
    in.box.min = tile.bounds.min;
    in.box.max = tile.bounds.max;
    inPlace_.push_back(in);
    tiles_.emplace_back(tile.levels.size());
  }
}

const SceneRenderer::LevelGrid &SceneRenderer::levelGrid(int lod, bool skirts) {
  const auto [it, added] = grids_.try_emplace({lod, skirts});
  LevelGrid &grid = it->second;
  if (!added) return grid;
  TileGrid tile = tileGrid(lod, skirts);
  grid.uvs = std::move(tile.uvs);
  grid.triangles.assign(tile.triangles.begin(), tile.triangles.end());
  grid.reversed = grid.triangles;
  for (size_t i = 0; i + 2 < grid.reversed.size(); i += 3)
    std::swap(grid.reversed[i + 1], grid.reversed[i + 2]);
  std::set<std::pair<uint32_t, uint32_t>> seen;
  for (size_t i = 0; i < grid.triangles.size(); ++i) {
    const uint32_t a = grid.triangles[i],
                   b = grid.triangles[i % 3 == 2 ? i - 2 : i + 1];
    if (seen.insert({std::min(a, b), std::max(a, b)}).second) {
      grid.edges.push_back(a);
      grid.edges.push_back(b);
    }
  }
  return grid;
}

// Terrain uvs are per vertex, so the grid's vertices can be shared (a quarter
// of the vertices to transform compared with one copy per triangle corner).
void SceneRenderer::makeVertices(const TerrainTile &tile, int lod,
                                 const LevelGrid &grid,
                                 gfx1993::VertexList &out) const {
  const Rgba c = tile.levels[lod].color;
  const glm::vec4 color(c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f);
  // Normals over this level's own spacing, or the coarse levels would pick up
  // bumps they don't have. A skirt has those of the edge it hangs from.
  const float spacing =
      terrain_->sampleSpacing() * static_cast<float>(1 << lod);
  const std::vector<glm::vec3> positions = tilePositions(
      tile.heights, lod, terrain_->tileSize,
      terrain_->cellCenter(tile.column, tile.row), tile.skirtDepth);
  out.reserve(positions.size());
  for (size_t i = 0; i < positions.size(); ++i) {
    const glm::vec3 &p = positions[i];
    out.emplace_back(glm::vec4(p, 1.f), terrain_->normalAt(p.x, p.z, spacing),
                     color, grid.uvs[i]);
  }
}

void SceneRenderer::dropUnusedVertices() {
  for (std::vector<TileLevel> &tile : tiles_)
    for (TileLevel &level : tile)
      if (!level.vertices.empty() &&
          terrainFrame_ - level.lastDrawn > kKeptFrames)
        gfx1993::VertexList().swap(level.vertices); // gives the memory back
}

// Every cell within `radius` of (column, row): which tile, where, and
// whether reflected. The tile's own vertices are reused; the model matrix
// moves them from the tile's place in the area to the cell, mirroring about
// the tile's centre. A reflection along one axis reverses the winding of the
// tile's triangles, one along both is a half turn and keeps it.
void SceneRenderer::fillWindow(int column, int row, int radius) {
  const std::array<int, 3> key{column, row, radius};
  if (!window_.empty() && key == windowKey_) return;
  windowKey_ = key;
  ++windowFills_;
  window_.clear();
  const TerrainArea &a = *terrain_;
  for (int r = row - radius; r <= row + radius; ++r) {
    for (int c = column - radius; c <= column + radius; ++c) {
      const TerrainArea::MirrorCell cell = a.mirrorCell(c, r);
      if (cell.tile < 0 || cell.tile >= static_cast<int>(tiles_.size()))
        continue;
      const TerrainTile &tile = a.tiles[cell.tile];
      const glm::vec3 from = a.cellCenter(tile.column, tile.row),
                      to = cell.center;
      TerrainInstance in;
      in.tile = cell.tile;
      in.mirrored = c < 0 || c >= a.columns || r < 0 || r >= a.rows;
      in.reversed = cell.flipX != cell.flipZ;
      in.model =
          glm::translate(glm::mat4(1.f), glm::vec3(to.x, 0.f, to.z)) *
          glm::scale(glm::mat4(1.f), glm::vec3(cell.flipX ? -1.f : 1.f, 1.f,
                                               cell.flipZ ? -1.f : 1.f)) *
          glm::translate(glm::mat4(1.f), glm::vec3(-from.x, 0.f, -from.z));
      // The box is symmetric about the tile's centre, so it just moves.
      const glm::vec3 shift{to.x - from.x, 0.f, to.z - from.z};
      const Bounds &b = tile.bounds;
      in.bounds.extend(b.min + shift);
      in.bounds.extend(b.max + shift);
      in.box.min = in.bounds.min;
      in.box.max = in.bounds.max;
      window_.push_back(in);
    }
  }
}

void SceneRenderer::buildMesh(const Mesh &mesh, MeshBuffers &out) {
  out = {};
  out.vertices.reserve(mesh.triangles.size() * 3);
  out.triangles = mesh.triangles.size();
  const bool perVertexColor = mesh.vertexColors.size() == mesh.positions.size();
  std::set<std::pair<uint32_t, uint32_t>> seen;
  auto rgba = [](Rgba c) {
    return glm::vec4(c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f);
  };

  // Group 0: untextured; then one group per textured material.
  out.groups.resize(1);
  std::vector<int> groupOfMaterial(mesh.materials.size(), 0);
  for (size_t m = 0; m < mesh.materials.size(); ++m) {
    if (auto tex = toTexture(mesh.materials[m].texture)) {
      groupOfMaterial[m] = static_cast<int>(out.groups.size());
      out.groups.push_back({tex,
                            {},
                            mesh.materials[m].texture.get(),
                            mesh.materials[m].repeats});
    }
  }

  // Unshared vertices per triangle so each face keeps its own flat colour and
  // uvs.
  for (const auto &t : mesh.triangles) {
    const bool validMaterial =
        t.material >= 0 &&
        static_cast<size_t>(t.material) < mesh.materials.size();
    DrawGroup &group =
        out.groups[validMaterial ? groupOfMaterial[t.material] : 0];
    for (int k = 0; k < 3; ++k) {
      const uint32_t src = t.v[k];
      const glm::vec3 &p = mesh.positions.at(src);
      const Rgba c = perVertexColor ? mesh.vertexColors[src] : t.color;
      gfx1993::Vertex v(glm::vec4(p, 1.f), glm::vec3(0.f), rgba(c), t.uv[k]);
      group.indices.push_back(static_cast<unsigned int>(out.vertices.size()));
      out.vertices.push_back(v);
      out.source.push_back(src);
    }
    const unsigned int base =
        static_cast<unsigned int>(out.vertices.size() - 3);
    for (int k = 0; k < 3; ++k) {
      const uint32_t a = t.v[k], b = t.v[(k + 1) % 3];
      if (seen.insert({std::min(a, b), std::max(a, b)}).second) {
        out.edges.push_back(base + k);
        out.edges.push_back(base + (k + 1) % 3);
      }
    }
  }

  for (const auto &l : mesh.lines) {
    for (uint32_t src : l.v) {
      const glm::vec3 &p = mesh.positions.at(src);
      out.lines.push_back(static_cast<unsigned int>(out.lineVertices.size()));
      out.lineVertices.emplace_back(glm::vec4(p, 1.f), rgba(l.color));
      out.lineSource.push_back(src);
    }
  }
}

void SceneRenderer::movePositions(MeshBuffers &m,
                                  std::span<const glm::vec3> positions) {
  auto move = [&](gfx1993::VertexList &vs, const std::vector<uint32_t> &src) {
    for (size_t i = 0; i < vs.size() && i < src.size(); ++i) {
      if (src[i] >= positions.size()) continue;
      const glm::vec3 &p = positions[src[i]];
      vs[i].position = glm::vec4(p, 1.f);
    }
  };
  move(m.vertices, m.source);
  move(m.lineVertices, m.lineSource);
}

void SceneRenderer::setMeshPositions(std::span<const glm::vec3> positions) {
  if (hasMesh_) movePositions(mesh_, positions);
}

void SceneRenderer::setActorPositions(std::span<const glm::vec3> positions) {
  if (hasActor_) movePositions(actor_, positions);
}

void SceneRenderer::setMesh(const Mesh &mesh) {
  clear();
  buildMesh(mesh, mesh_);
  hasMesh_ = true;
}

void SceneRenderer::addModel(const Mesh &mesh, bool lit, ModelShadow shadow) {
  PlacedModel &m = models_.emplace_back();
  buildMesh(mesh, m.mesh);
  m.lit = lit;
  m.shadow = shadow;
}

void SceneRenderer::setModelPositions(size_t index,
                                      std::span<const glm::vec3> positions) {
  movePositions(models_.at(index).mesh, positions);
}

void SceneRenderer::placeModel(size_t index, const glm::mat4 &model,
                               float brightness) {
  models_.at(index).model = model;
  models_[index].brightness = brightness;
}

void SceneRenderer::setActor(const Mesh &mesh) {
  buildMesh(mesh, actor_);
  hasActor_ = true;
}

void SceneRenderer::refreshTexture(const std::shared_ptr<Image> &image) {
  if (!image) return;
  textures_.erase(image.get());
  const auto texture = toTexture(image);
  for (DrawGroup &g : actor_.groups)
    if (g.image == image.get()) g.texture = texture;
  for (PlacedModel &m : models_)
    for (DrawGroup &g : m.mesh.groups)
      if (g.image == image.get()) g.texture = texture;
}

void SceneRenderer::setProps(const Mesh &mesh) {
  props_ = {};
  hasProps_ = !mesh.triangles.empty() || !mesh.lines.empty();
  if (hasProps_) buildMesh(mesh, props_);
}

void SceneRenderer::setActorTransform(const glm::mat4 &model, bool visible) {
  actorModel_ = model;
  actorVisible_ = visible;
}

void SceneRenderer::setTrack(std::vector<glm::vec3> points) {
  trackVertices_.clear();
  for (const auto &p : points)
    trackVertices_.emplace_back(glm::vec4(p, 1.f), glm::vec4(1.f));
  trackDone_ = 0;
}

void SceneRenderer::setMarker(const Mesh &mesh) { buildMesh(mesh, marker_); }

void SceneRenderer::setMarkerTransform(const glm::mat4 &model, bool visible) {
  markerModel_ = model;
  markerVisible_ = visible;
}

void SceneRenderer::drawMarker(const RenderOptions &options) {
  if (!markerVisible_ || marker_.triangles == 0) return;
  transform_->modelMatrix = markerModel_;
  surface_->lighting = false;
  drawMesh(marker_, options);
  surface_->lighting = options.lighting;
  stats_.triangles += marker_.triangles;
  transform_->modelMatrix = scene_;
}

void SceneRenderer::setOutside(const Mesh &mesh) { buildMesh(mesh, outside_); }

void SceneRenderer::setOutsideTransform(const glm::mat4 &model,
                                        std::span<const glm::vec3> positions) {
  outsideModel_ = model;
  movePositions(outside_, positions);
}

// The airplane as the light sees it, for the frame's shadows.
void SceneRenderer::drawShadowMaps(const OrbitCamera &camera,
                                   const RenderOptions &options) {
  selfShadows_ = {};
  groundShadow_ = nullptr;
  if (!hasActor_ || !actorVisible_ || !terrain_) return;
  const bool cockpit = actorInCockpit_ && camera.pose;
  const glm::vec3 light =
      options.sun ? options.sunDirection : options.lightDirection;
  const auto draw = [&](ShadowMap &map, const MeshBuffers &m,
                        const glm::mat4 &model, bool aroundEye) {
    Bounds b;
    for (const gfx1993::Vertex &v : m.vertices) b.extend(glm::vec3(v.position));
    if (!b.valid()) return;
    const float metre = glm::length(glm::vec3(model[0]));
    const glm::vec3 center(model * glm::vec4(b.center(), 1.f));
    const float radius = b.radius() * metre;
    if (aroundEye)
      map.begin(options.shadowMapSize, light, model, camera.eye(),
                1.25f * metre, 2.f * radius);
    else
      map.begin(options.shadowMapSize, light, model, center, radius * 1.02f,
                radius * 1.02f);
    for (const DrawGroup &g : m.groups)
      if (!g.indices.empty()) map.draw(model, m.vertices, g.indices);
  };
  const bool outside = cockpit && outside_.triangles > 0;
  if (options.shadowOnAirplane || (options.shadowOnGround && !outside))
    draw(actorShadow_, actor_, actorModel_, false);
  if (options.shadowOnAirplane) {
    selfShadows_ = {&actorShadow_, nullptr};
    if (cockpit) {
      // Closer to the eye than the texels of the whole are small.
      draw(nearShadow_, actor_, actorModel_, true);
      selfShadows_ = {&nearShadow_, &actorShadow_};
    }
  }
  if (options.shadowOnGround) {
    groundShadow_ = &actorShadow_;
    if (outside) {
      draw(outsideShadow_, outside_, outsideModel_, false);
      groundShadow_ = &outsideShadow_;
    }
  }
}

void SceneRenderer::drawActor(const OrbitCamera &camera,
                              const RenderOptions &options) {
  transform_->modelMatrix = actorModel_;
  if (selfShadows_[0]) {
    // Lit from where the shadows are cast.
    surface_->shadowOnSelf = selfShadows_;
    surface_->eye = camera.eye();
    if (options.sun) surface_->lightDirection = options.sunDirection;
  }
  drawMesh(actor_, options);
  surface_->shadowOnSelf = {};
  surface_->lightDirection = options.lightDirection;
  stats_.triangles += actor_.triangles;
}

void SceneRenderer::clearOverlay() {
  actor_ = {};
  outside_ = {};
  props_ = {};
  hasActor_ = actorVisible_ = hasProps_ = markerVisible_ = false;
  trackVertices_.clear();
  trackDone_ = 0;
  dropLine_.reset();
}

bool SceneRenderer::drawModelShadows() {
  constexpr int kSize = 384;
  Bounds all;
  for (const PlacedModel &m : models_)
    if (m.shadow == ModelShadow::Casts)
      for (const gfx1993::Vertex &v : m.mesh.vertices)
        all.extend(glm::vec3(scene_ * m.model * v.position));
  if (!all.valid()) return false;
  const float radius = all.radius() * 1.02f;
  modelShadow_.begin(kSize, surface_->lightDirection, glm::mat4(1.f),
                     all.center(), radius, radius);
  for (const PlacedModel &m : models_)
    if (m.shadow == ModelShadow::Casts)
      for (const DrawGroup &g : m.mesh.groups)
        if (!g.indices.empty())
          modelShadow_.draw(scene_ * m.model, m.mesh.vertices, g.indices);
  return true;
}

void SceneRenderer::render(const OrbitCamera &camera,
                           const RenderOptions &options) {
  const float aspect = static_cast<float>(width_) / static_cast<float>(height_);
  const glm::mat4 view = camera.view(), projection = camera.projection(aspect);

  if (!rasterizer_ || options.tiled != tiled_) {
    rasterizer_.reset(); // before the next one starts its threads
    if (options.tiled)
      rasterizer_ = std::make_unique<gfx1993::TiledRasterizer>();
    else
      rasterizer_ = std::make_unique<gfx1993::Rasterizer>();
    tiled_ = options.tiled;
  }
  // The sky fills the picture; it needs no other background.
  gfx1993::RenderConfig toClear = config_;
  if (options.sky) toClear.framebuffer = nullptr;
  rasterizer_->clearBuffers(toClear, kBackground);
  // Decoded game meshes may not have consistent winding, so draw both sides
  // (the terrain, whose winding is ours, sets this for itself).
  config_.cullBackFaces = false;

  if (options.sky && !terrain_) drawSky(view, projection, false);

  sun_ = {};
  scene_ = glm::translate(glm::mat4(1.f), -camera.origin);
  transform_->modelMatrix = scene_;
  transform_->viewMatrix = view;
  transform_->projectionMatrix = projection;
  config_.vertexShader = transform_;
  config_.depthWrite = true;
  config_.depthTest = true;
  surface_->lightDirection = options.lightDirection;
  surface_->lighting = options.lighting;

  stats_ = {};
  if (terrain_) {
    drawShadowMaps(camera, options);
    drawTerrain(camera, view, projection, options);
    // Not where the terrain hides them, but before anything that is blended
    // over them.
    if (options.sky) drawSky(view, projection, options.mirror && options.haze);
    if (options.sun) drawSun(view, projection, options.sunDirection);
    drawOverlay(camera, options);
    // Before the buffers are read here, or cleared.
    rasterizer_->flush();
    hideSun();
    if (actorInCockpit_ && hasActor_ && actorVisible_) {
      // Around the eye: its own depth range, in front of everything.
      config_.depthbuffer->clear();
      transform_->projectionMatrix = camera.cockpitProjection(aspect);
      drawActor(camera, options);
      drawMarker(options);
      transform_->projectionMatrix = projection;
      rasterizer_->flush();
      hideSun();
    }
    if (!models_.empty()) {
      config_.depthbuffer->clear();
      transform_->projectionMatrix = camera.cockpitProjection(aspect);
      drawModels(options);
      transform_->projectionMatrix = projection;
      rasterizer_->flush();
      hideSun();
    }
    if (sunPointCount_ > 0)
      sun_.visible =
          static_cast<float>(sunPoints_.size()) / float(sunPointCount_);
    if (options.sun && options.lensFlare) drawLensFlare();
  } else {
    stats_.triangles = mesh_.triangles;
    if (hasMesh_) {
      surface_->cutout = options.cutout;
      drawMesh(mesh_, options);
      surface_->cutout = false;
    }
    drawModels(options);
    rasterizer_->flush();
  }
}

void SceneRenderer::drawModels(const RenderOptions &options) {
  if (models_.empty()) return;
  surface_->cutout = options.cutout;
  if (options.modelLight) surface_->lightDirection = *options.modelLight;
  const bool shadows = drawModelShadows();
  surface_->shadowOnLevel = true;
  for (const PlacedModel &m : models_) {
    transform_->modelMatrix = scene_ * m.model;
    surface_->tint = glm::vec3(m.brightness);
    surface_->lighting = m.lit || (options.lighting && !terrain_);
    surface_->shadowOnGround =
        shadows && m.shadow == ModelShadow::Receives ? &modelShadow_ : nullptr;
    drawMesh(m.mesh, options);
    stats_.triangles += m.mesh.triangles;
  }
  transform_->modelMatrix = scene_;
  surface_->shadowOnGround = nullptr;
  surface_->shadowOnLevel = false;
  surface_->tint = glm::vec3(1.f);
  surface_->lighting = options.lighting;
  surface_->lightDirection = options.lightDirection;
  surface_->cutout = false;
}

void SceneRenderer::drawTerrain(const OrbitCamera &camera,
                                const glm::mat4 &view,
                                const glm::mat4 &projection,
                                const RenderOptions &options) {
  const gfx1993::Frustum frustum(projection, view);
  const glm::vec3 eye = camera.origin + camera.eye(); // in the area
  const int lodCount = static_cast<int>(terrain_->lodCount());
  const float distance = options.lodDistance * terrain_->tileSize;
  const std::vector<TerrainInstance> *instances = &inPlace_;
  if (options.mirror) {
    const glm::vec3 t = camera.target, inArea = camera.origin + t;
    const auto [column, row] = terrain_->cellAt(inArea.x, inArea.z);
    fillWindow(column, row, std::max(options.mirrorRadius, 0));
    instances = &window_;
    if (options.haze) {
      // Gone by the window's inscribed edge, so its corners never show.
      surface_->hazeCenter = {t.x, t.z};
      surface_->hazeEnd = options.mirrorRadius * terrain_->tileSize;
      surface_->hazeStart = surface_->hazeEnd * 0.4f;
      surface_->hazeColor = options.sky ? kHorizon : glm::vec3(kBackground);
    }
    stats_.windowCells = static_cast<int>(window_.size());
    stats_.windowColumn = column;
    stats_.windowRow = row;
    stats_.windowFills = windowFills_;
  }
  // Before any is drawn: the rasterizer reads them until its flush().
  ++terrainFrame_;
  dropUnusedVertices();
  config_.cullBackFaces = options.backfaceCulling;
  surface_->smooth = options.smoothTerrain;
  for (const TerrainInstance &in : *instances) {
    gfx1993::AABB box = in.box;
    box.min -= camera.origin;
    box.max -= camera.origin;
    if (options.culling &&
        frustum.testIntersection(box) == gfx1993::Frustum::OUTSIDE) {
      ++stats_.tilesCulled;
      continue;
    }
    const int lod = selectLod(in.bounds, eye, distance, lodCount);
    const TerrainTile &tile = terrain_->tiles[in.tile];
    TileLevel &level = tiles_[in.tile][lod];
    const LevelGrid &grid = levelGrid(lod, tile.skirtDepth > 0);
    if (level.vertices.empty()) makeVertices(tile, lod, grid, level.vertices);
    level.lastDrawn = terrainFrame_;
    transform_->modelMatrix = scene_ * in.model;
    ++stats_.tilesDrawn;
    ++stats_.tilesPerLod[lod];
    stats_.triangles += grid.triangles.size() / 3;

    if (!options.wireframe || options.lighting) {
      static const glm::vec3 kLodTints[Scenery::kMaxAreaLods] = {
          {1.f, 1.f, 1.f},    {0.55f, 0.7f, 1.3f}, {1.35f, 0.6f, 0.55f},
          {0.6f, 0.9f, 1.2f}, {1.3f, 1.2f, 0.45f}, {0.2f, 1.0f, 1.5f}};
      if (options.textures && !level.texture)
        level.texture = toTexture(tile.levels[lod].texture);
      surface_->texture = options.textures ? level.texture : nullptr;
      surface_->tint = options.showLods ? kLodTints[lod] : glm::vec3(1.f);
      if (options.showMirrors && in.mirrored) surface_->tint *= 0.6f;
      surface_->shadowOnGround =
          groundShadow_ && groundShadow_->reaches(box.min, box.max)
              ? groundShadow_
              : nullptr;
      config_.fragmentShader = surface_;
      rasterizer_->drawTriangles(config_, level.vertices,
                                 in.reversed ? grid.reversed : grid.triangles);
      surface_->texture = nullptr;
      surface_->tint = glm::vec3(1.f);
    }
    if (options.wireframe) {
      config_.fragmentShader =
          options.lighting
              ? std::static_pointer_cast<gfx1993::FragmentShader>(edgeColor_)
              : std::static_pointer_cast<gfx1993::FragmentShader>(unlit_);
      rasterizer_->drawLines(config_, level.vertices, grid.edges);
    }
  }
  config_.cullBackFaces = false;
  transform_->modelMatrix = scene_;
  surface_->hazeEnd = 0.f;
  surface_->smooth = false;
  surface_->shadowOnGround = nullptr;
}

void SceneRenderer::drawMesh(const MeshBuffers &m,
                             const RenderOptions &options) {
  if (!options.wireframe || options.lighting) {
    config_.fragmentShader = surface_;
    for (const auto &g : m.groups) {
      if (g.indices.empty()) continue;
      surface_->texture = options.textures ? g.texture : nullptr;
      surface_->repeats = g.repeats;
      rasterizer_->drawTriangles(config_, m.vertices, g.indices);
    }
    surface_->repeats = false;
    surface_->texture = nullptr;
  }
  if (!m.lines.empty()) {
    config_.fragmentShader = unlit_;
    rasterizer_->drawLines(config_, m.lineVertices, m.lines);
  }
  if (options.wireframe && !m.edges.empty()) {
    config_.fragmentShader =
        options.lighting
            ? std::static_pointer_cast<gfx1993::FragmentShader>(edgeColor_)
            : std::static_pointer_cast<gfx1993::FragmentShader>(unlit_);
    rasterizer_->drawLines(config_, m.vertices, m.edges);
  }
}

// The replayed aircraft and its track, over whatever else is drawn.
void SceneRenderer::drawOverlay(const OrbitCamera &camera,
                                const RenderOptions &options) {
  if (trackVertices_.size() >= 2) {
    const size_t n = trackVertices_.size();
    const size_t done = std::min(trackDone_, n - 1);
    trackDoneIdx_.clear();
    trackTodoIdx_.clear();
    for (size_t i = 0; i + 1 < n; ++i) {
      auto &list = i < done ? trackDoneIdx_ : trackTodoIdx_;
      list.push_back(static_cast<unsigned int>(i));
      list.push_back(static_cast<unsigned int>(i + 1));
    }
    transform_->modelMatrix = scene_;
    if (!trackDoneIdx_.empty()) {
      config_.fragmentShader = trackDone_s_;
      rasterizer_->drawLines(config_, trackVertices_, trackDoneIdx_);
    }
    if (!trackTodoIdx_.empty()) {
      config_.fragmentShader = trackTodo_s_;
      rasterizer_->drawLines(config_, trackVertices_, trackTodoIdx_);
    }
  }
  if (dropLine_) {
    const gfx1993::VertexList v{
        gfx1993::Vertex(glm::vec4(dropLine_->first, 1.f), glm::vec4(1.f)),
        gfx1993::Vertex(glm::vec4(dropLine_->second, 1.f), glm::vec4(1.f))};
    const gfx1993::IndexList idx{0, 1};
    transform_->modelMatrix = scene_;
    config_.fragmentShader = trackTodo_s_;
    rasterizer_->drawLines(config_, v, idx);
  }
  if (hasProps_) {
    transform_->modelMatrix = scene_;
    drawMesh(props_, options);
    stats_.triangles += props_.triangles;
  }
  if (hasActor_ && actorVisible_ && !actorInCockpit_)
    drawActor(camera, options);
  if (!(actorInCockpit_ && hasActor_ && actorVisible_)) drawMarker(options);
  if (hasSmoke_) {
    // All the smoke particles are in world space, sorted back to front.
    // Blended over what is drawn so far, without lighting (the quads have
    // no normals) and without writing depth, so they don't hide each other.
    // The puff texture is tinted by the particles' colours and filtered.
    transform_->modelMatrix = scene_;
    config_.alphaBlending = true;
    config_.depthWrite = false;
    surface_->lighting = false;
    surface_->modulate = surface_->filtered = true;
    // The puffs are the smoke's shape, not decoration: textured even with
    // textures off (plain quads, from smokePuffs off, have no texture).
    RenderOptions smokeOptions = options;
    smokeOptions.textures = true;
    drawMesh(smoke_, smokeOptions);
    surface_->modulate = surface_->filtered = false;
    surface_->lighting = options.lighting;
    config_.depthWrite = true;
    config_.alphaBlending = false;
    stats_.triangles += smoke_.triangles;
  }

  transform_->modelMatrix = scene_;
}

// Whatever is drawn is nearer than the far plane, at 1; elsewhere the depth is
// as it was cleared.
static bool isDrawn(const gfx1993::Depthbuffer &depth, int x, int y) {
  return depth.getDepth(x, y) <= 1.f;
}

// Sky gradient by elevation of the view ray through each pixel, written straight
// into gfx1993's framebuffer where nothing is drawn yet. (A full-screen shader
// pass cost ~5x the whole scene.)
void SceneRenderer::drawSky(const glm::mat4 &view, const glm::mat4 &projection,
                            bool hazyGround) {
  // Per pixel, from the elevation of its view ray, so the horizon follows a
  // rolled or pitched camera. Points on the far plane are linear in screen x,
  // so each row needs only its two ends.
  const glm::mat4 inv = glm::inverse(projection * view);
  const glm::vec3 eye = glm::vec3(glm::inverse(view)[3]);
  const glm::vec3 zenith(0.30f, 0.45f, 0.75f), horizon = kHorizon,
                                               ground(0.36f, 0.40f, 0.36f);
  auto far = [&](float ndcX, float ndcY) {
    const glm::vec4 p = inv * glm::vec4(ndcX, ndcY, 1, 1);
    return glm::vec3(p) / p.w - eye;
  };
  const float halfPixel = 1.f / width_;
  // The view ray through each row's first pixel, and the step to the next.
  struct Row {
    glm::vec3 left, step;
  };
  std::vector<Row> rows(height_);
  for (int y = 0; y < height_; ++y) {
    const float ndcY = 1.f - 2.f * (y + 0.5f) / height_;
    const glm::vec3 left = far(-1.f + halfPixel, ndcY),
                    right = far(1.f - halfPixel, ndcY);
    rows[y] = {left, width_ > 1 ? (right - left) / float(width_ - 1)
                                : glm::vec3(0.f)};
  }
  // By rectangles, which may be drawn after this returns and from several
  // threads: it has to have copies.
  rasterizer_->drawPixels(
      config_, [rows = std::move(rows), zenith, horizon, ground, hazyGround,
                width = width_, framebuffer = config_.framebuffer,
                depthbuffer = config_.depthbuffer](const glm::ivec2 &first,
                                                   const glm::ivec2 &last) {
        // The framebuffer only lends its pixels for reading, and plot() asks for
        // each whether it is inside, which takes longer than all the rest here.
        auto *pixels = const_cast<glm::vec4 *>(framebuffer->getPixels());
        const auto &depth = *depthbuffer;
        for (int y = first.y; y <= last.y; ++y) {
          glm::vec4 *row = pixels + static_cast<size_t>(y) * width;
          const auto &[left, step] = rows[y];
          const auto colour = [&, left = left, step = step](int x) {
            const glm::vec3 dir = left + step * float(x);
            const float e = dir.y / glm::length(dir);
            return e >= 0
                       ? glm::mix(horizon, zenith, std::sqrt(std::min(e, 1.f)))
                   : hazyGround ? horizon
                                : glm::mix(horizon, ground,
                                           std::sqrt(std::min(-e * 4.f, 1.f)));
          };
          // The colour changes smoothly: exact every kSpan pixels, blended between
          // (except across the horizon, where the ground's gradient starts).
          constexpr int kSpan = 8;
          int known = -1; // the pixel that `next` is the colour of
          glm::vec3 next(0.f);
          for (int x0 = first.x / kSpan * kSpan; x0 <= last.x; x0 += kSpan) {
            int from = std::max(x0, first.x),
                to = std::min(x0 + kSpan - 1, last.x);
            while (from <= to && isDrawn(depth, from, y)) ++from;
            if (from > to) continue;
            const int x1 = std::min(x0 + kSpan, width - 1);
            const glm::vec3 c0 = known == x0 ? next : colour(x0),
                            c1 = colour(x1);
            next = c1;
            known = x1;
            const bool crosses =
                (left + step * float(x0)).y * (left + step * float(x1)).y < 0;
            const float part = x1 > x0 ? 1.f / float(x1 - x0) : 0.f;
            if (crosses) {
              for (int x = from; x <= to; ++x)
                if (!isDrawn(depth, x, y)) row[x] = glm::vec4(colour(x), 1.f);
            } else {
              const glm::vec4 a(c0, 1.f), b(c1, 1.f);
              for (int x = from; x <= to; ++x) {
                if (isDrawn(depth, x, y)) continue;
                const float t = float(x - x0) * part;
                row[x] = a * (1.f - t) + b * t;
              }
            }
          }
        }
      });
}

// The sun and its flare, from FLIGHT.EXE (0x7E4A4, 0x7E648; see
// docs/HUMAN_FACTORS.md). The game's sizes are parts of the picture's width
// at a field of view of 90 degrees; they grow as the view zooms in.
void SceneRenderer::drawSun(const glm::mat4 &view, const glm::mat4 &projection,
                            const glm::vec3 &direction) {
  constexpr float kRadius = 0.12f / 2; // of the sun with its halo
  sunPoints_.clear();
  sunPointCount_ = 0;
  const glm::vec3 to = glm::normalize(glm::mat3(view) * direction);
  sun_.cosine = -to.z; // the camera looks along -z
  if (to.z > -0.01f) return;
  sunScale_ = projection[1][1] * height_;
  sunCenter_ = {
      (1.f + projection[0][0] * to.x / -to.z) * 0.5f * width_,
      (1.f - projection[1][1] * to.y / -to.z) * 0.5f * height_,
  };
  // From the game's picture of it: the halo's three steps, then the disc.
  const float r = kRadius * sunScale_;
  rasterizer_->drawPixels(
      config_, [r, center = sunCenter_, framebuffer = config_.framebuffer,
                depthbuffer = config_.depthbuffer](const glm::ivec2 &first,
                                                   const glm::ivec2 &last) {
        const auto ring = [&](float inner, float outer, float alpha) {
          blendRing(*framebuffer, depthbuffer.get(), first, last, center, inner,
                    outer, alpha);
        };
        ring(0.76f * r, 0.98f * r, 0.15f);
        ring(0.71f * r, 0.76f * r, 0.3f);
        ring(0.53f * r, 0.71f * r, 0.4f);
        ring(0.f, 0.53f * r, 1.f);
      });

  constexpr int kGrid = 24;
  for (int j = 0; j < kGrid; ++j)
    for (int i = 0; i < kGrid; ++i) {
      const glm::vec2 at =
          (glm::vec2(i, j) + 0.5f) * (2.f / kGrid) - glm::vec2(1.f);
      if (glm::dot(at, at) > 1.f) continue;
      const glm::ivec2 p(glm::floor(sunCenter_ + at * r));
      if (p.x >= 0 && p.x < width_ && p.y >= 0 && p.y < height_)
        sunPoints_.push_back(p);
    }
  sunPointCount_ = sunPoints_.size();
}

void SceneRenderer::hideSun() {
  std::erase_if(sunPoints_, [this](const glm::ivec2 &p) {
    return isDrawn(*config_.depthbuffer, p.x, p.y);
  });
}

void SceneRenderer::drawLensFlare() {
  // Reflections along the line from the sun through the picture's middle:
  // `along` it (0 the sun, 1 the middle), their radii and how bright.
  struct Reflection {
    float along, inner, outer, alpha;
  };
  static constexpr Reflection kReflections[] = {
      {1.f / 3, 0.f, 0.02f, 0.25f}, {5.f / 3, 0.f, 0.015f, 0.25f},
      {-0.5f, 0.f, 0.008f, 0.625f}, {1.5f, 0.136f, 0.14f, 0.25f},
      {0.8f, 0.04f, 0.07f, 0.25f},
  };
  // From 45 degrees off, growing steeply towards the middle.
  if (sun_.cosine <= 0.7f) return;
  const float strength =
      std::pow((std::min(sun_.cosine, 1.f) - 0.667f) * 3.f, 4.f) * sun_.visible;
  const glm::vec2 middle(width_ * 0.5f, height_ * 0.5f);
  for (const Reflection &r : kReflections)
    blendRing(*config_.framebuffer, nullptr, glm::ivec2(0),
              glm::ivec2(width_, height_) - 1,
              sunCenter_ + (middle - sunCenter_) * r.along, r.inner * sunScale_,
              r.outer * sunScale_, std::min(r.alpha, strength));
}

void SceneRenderer::blendRing(gfx1993::Framebuffer &fb,
                              const gfx1993::Depthbuffer *behind,
                              const glm::ivec2 &first, const glm::ivec2 &last,
                              const glm::vec2 &center, float inner, float outer,
                              float alpha) {
  if (alpha <= 0) return;
  outer = std::max(outer, 0.5f);
  const int x0 = std::max(static_cast<int>(std::floor(center.x - outer)),
                          first.x),
            y0 = std::max(static_cast<int>(std::floor(center.y - outer)),
                          first.y),
            x1 = std::min(static_cast<int>(center.x + outer), last.x),
            y1 = std::min(static_cast<int>(center.y + outer), last.y);
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x) {
      const float d = glm::length(glm::vec2(x, y) + 0.5f - center);
      if (d > outer || d <= inner) continue;
      if (behind && isDrawn(*behind, x, y)) continue;
      fb.plot(x, y, glm::mix(fb.getPixel(x, y), glm::vec4(1.f), alpha));
    }
}

void SceneRenderer::setSmoke(const std::optional<Mesh> smoke) {
  if (!smoke.has_value()) {
    hasSmoke_ = false;
    return;
  }

  hasSmoke_ = true;
  buildMesh(*smoke, smoke_);
}

Image SceneRenderer::image() const {
  Image img;
  image(img);
  return img;
}

void SceneRenderer::image(Image &into, const PictureFilter &filter) const {
  if (into.width != width_ || into.height != height_)
    into = Image(width_, height_);
  const auto convert = [&into, &filter, width = width_,
                        from = config_.framebuffer->getPixels()](
                           const glm::ivec2 &first, const glm::ivec2 &last) {
    for (int y = first.y; y <= last.y; ++y) {
      const float *px = &from[static_cast<size_t>(y) * width + first.x].x;
      uint8_t *out = into.pixel(first.x, y);
      const int n = 4 * (last.x - first.x + 1);
      // Clamped into a block of its own first: the compiler vectorizes the two
      // short loops, which is three times as fast as one.
      constexpr int kBlock = 256;
      float clamped[kBlock];
      for (int at = 0; at < n; at += kBlock) {
        const int count = std::min(kBlock, n - at);
        for (int i = 0; i < count; ++i) {
          const float c = px[at + i], positive = c > 0.f ? c : 0.f;
          clamped[i] = positive < 1.f ? positive : 1.f;
        }
        for (int i = 0; i < count; ++i)
          out[at + i] =
              static_cast<uint8_t>(static_cast<int>(clamped[i] * 255.f + 0.5f));
      }
      for (int i = 3; i < n; i += 4) out[i] = 255; // alpha
    }
    if (filter) filter(into, first, last);
  };
  if (!rasterizer_) { // nothing was rendered yet
    convert({0, 0}, {width_ - 1, height_ - 1});
    return;
  }
  rasterizer_->drawPixels(config_, convert);
  rasterizer_->flush(); // `into` and `filter` are the caller's
}

} // namespace fu
