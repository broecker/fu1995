#pragma once
// Draws a fu::Mesh, or a whole terrain area with per-tile detail
// levels and view-frustum culling, with gfx1993's software rasterizer; over
// either, optionally a second mesh placed by a matrix (a replayed aircraft)
// and a polyline (its track).

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <BoundingVolumes.h>
#include <Framebuffer.h>
#include <Geometry.h>
#include <Rasterizer.h>
#include <RenderConfig.h>
#include <Shader.h>
#include <Texture.h>

#include "OrbitCamera.h"
#include "ShadowMap.h"
#include "fu/FuTerrain.h"
#include "fu/Mesh.h"

namespace fu {

struct RenderOptions {
  bool lighting = true;
  bool textures = true;
  bool wireframe = false;
  bool sky = true;
  // Terrain areas: full detail within lodDistance tile sizes of the eye, one
  // level coarser each time the distance doubles; tiles outside the view
  // frustum are skipped.
  float lodDistance = 0.9f;
  bool culling = true;
  // Skip terrain triangles that face away from the eye (counter-clockwise is
  // the front, as in OpenGL), so the ground can't be seen from below. Other
  // meshes are always drawn two-sided.
  bool backfaceCulling = true;
  // Light the terrain smoothly (Gouraud): the light at each vertex, blended
  // across the triangles. Off: flat, one shade per triangle.
  bool smoothTerrain = true;
  // The airplane's shadow (terrain areas only), by a shadow map of
  // shadowMapSize texels squared: on the airplane itself, or its cockpit, and
  // on the ground. The light comes from the sun if that is drawn, else from
  // lightDirection.
  bool shadowOnAirplane = true, shadowOnGround = true;
  int shadowMapSize = 512;
  // Draw by tiles of the screen, one thread each (gfx1993's TiledRasterizer
  // instead of its Rasterizer): the same picture, sooner with several cores.
  bool tiled = true;
  bool showLods = false; // tint terrain tiles by level: full, blue, red, yellow
  // Continue the area mirrored beyond its edges, as the game does: a window
  // of mirrorRadius cells on each side of the cell under the orbit point,
  // refilled as that point moves.
  bool mirror = false;
  int mirrorRadius = 10;
  bool showMirrors = false; // darken the mirrored copies
  bool haze = true;         // fade mirrored terrain out before the window ends
  // Smoke as fluffy textured puffs; off: plain blended
  // quads, cheaper.
  bool smokePuffs = true;
  // Leave out the texels of the mesh and its models that have no alpha: the
  // panes of the FBO's windows.
  bool cutout = false;
  glm::vec3 lightDirection =
      glm::normalize(glm::vec3(-0.4f, 0.8f, 0.45f)); // towards the light
  // The light on the models beside the mesh, if it is another one: indoors.
  std::optional<glm::vec3> modelLight;
  // The sun's disc in the sky (terrain areas only), and its reflections in
  // the lens, as the game draws them (docs/HUMAN_FACTORS.md). The flare needs
  // the sun.
  bool sun = false, lensFlare = false;
  // Towards the sun, where the game has it in every area: about north-west,
  // 31 degrees up. Not lightDirection: the light on the models is our own.
  glm::vec3 sunDirection = glm::normalize(glm::vec3(-8.f, 6.f, -6.f));
};

// Where the last render() had the sun.
struct SunView {
  // Of the angle between the line of sight and the sun; -1 without a sun.
  float cosine = -1.f;
  // How much of it shows, 0 ... 1, of what is inside the picture: 0 behind
  // the ground, an aircraft or the cockpit, or out of view.
  float visible = 0.f;
};

// Surface colour (the texel if a texture is set, else the vertex colour),
// optionally lit by Lambert shading: flat, from the triangle's surface normal,
// or smooth, from its vertices' normals.
// Two-sided, because decoded game meshes may not have consistent winding.
// Textures use nearest-texel lookup, as in 1995.
class SurfaceShader : public gfx1993::FragmentShader {
public:
  gfx1993::Fragment shadeSingle(const gfx1993::ShadingGeometry &in) override;
  std::shared_ptr<gfx1993::FragmentShader> snapshot() const override {
    return std::make_shared<SurfaceShader>(*this);
  }
  std::shared_ptr<gfx1993::Texture> texture;
  // Particles: the texel times the vertex colour (instead of the texel alone),
  // sampled bilinearly (instead of the nearest texel).
  bool modulate = false, filtered = false;
  // The texture starts again beyond 0 ... 1 (Material::repeats).
  bool repeats = false;
  // Texels without alpha are holes.
  bool cutout = false;
  bool lighting = true;
  bool smooth = false; // needs vertex normals
  glm::vec3 lightDirection{0, 1, 0};
  float ambient = 0.42f;
  // The airplane's shadows; all null: none. On itself: the first map that
  // covers a point counts, and only the side of a surface that the eye and the
  // light are both on is lit. On the ground: shadowOnGround.
  std::array<const ShadowMap *, 2> shadowOnSelf{};
  const ShadowMap *shadowOnGround = nullptr;
  // Not on what is steeper than 60 degrees: a table's top, not its legs.
  bool shadowOnLevel = false;
  glm::vec3 eye{0.f};
  glm::vec3 tint{1.f};
  // Haze: towards hazeColor between hazeStart and hazeEnd metres (measured
  // across the ground from hazeCenter); off while hazeEnd is 0.
  glm::vec2 hazeCenter{0.f};
  float hazeStart = 0.f, hazeEnd = 0.f;
  glm::vec3 hazeColor{1.f};
};

// Places a vertex, then projects it. DefaultVertexTransform does both with one
// matrix, whose rounding shows when the model's own coordinates are large and
// its place cancels them: a terrain tile seen from OrbitCamera::origin.
class PlacedVertexTransform : public gfx1993::DefaultVertexTransform {
public:
  void beginDraw() override;
  std::shared_ptr<gfx1993::VertexShader> snapshot() const override {
    return std::make_shared<PlacedVertexTransform>(*this);
  }
  gfx1993::VertexOut transformSingle(const gfx1993::Vertex &in) override;

private:
  glm::mat4 viewProjection_{1.f};
};

// What the last render() drew (terrain counts are 0 for plain meshes).
struct FrameStats {
  size_t triangles = 0;
  int tilesDrawn = 0, tilesCulled = 0;
  std::array<int, Scenery::kMaxAreaLods> tilesPerLod{};
  // Mirrored terrain: the window's size and centre cell, and how often it
  // has been refilled since the area was set.
  int windowCells = 0, windowColumn = 0, windowRow = 0, windowFills = 0;
};

// The bytes a SceneRenderer holds, by what they are for. Its own copies only:
// the TerrainArea and the meshes it was given are their owner's, and so are the
// textures, which it reads in place.
struct RenderMemory {
  size_t terrain = 0; // the vertices of the tiles in view, and the indices
  size_t models = 0;  // all other meshes
  size_t picture = 0; // the picture, its depth buffer and the shadow maps
};

class SceneRenderer {
public:
  SceneRenderer(int width, int height);
  // Another size for the picture, from the next render() on.
  void resize(int width, int height);

  void setMesh(const Mesh &mesh);
  void setTerrain(std::shared_ptr<const TerrainArea> area);
  // More meshes beside setMesh()'s, which removes them: the furniture of a
  // room. Each is drawn where it was placed, its colours times `brightness`.
  // `lit`: also where the options have no lighting. Those that cast a shadow
  // have it on the level faces of those that receive one, from the light above.
  //
  // With a terrain (setTerrain() removes them too) they are a room around the
  // eye, in the terrain's coordinates: drawn after everything outside, with the
  // cockpit's range of depths (OrbitCamera::Pose), over all of it but where
  // `cutout` leaves holes. Only what is `lit` has lighting then.
  enum class ModelShadow { Receives, Casts, None };
  void addModel(const Mesh &mesh, bool lit = false,
                ModelShadow shadow = ModelShadow::Receives);
  void placeModel(size_t index, const glm::mat4 &model, float brightness = 1.f);
  void setModelPositions(size_t index, std::span<const glm::vec3> positions);
  // New positions for the mesh's vertices (same count and order as the Mesh
  // it was set from): animated parts.
  void setMeshPositions(std::span<const glm::vec3> positions);

  // The overlay survives setMesh / setTerrain; clearOverlay() removes it.
  void setActor(const Mesh &mesh); // built once
  // To the camera's coordinates, from its origin, as the marker's and the
  // outside's.
  void setActorTransform(const glm::mat4 &model, bool visible);
  void setActorPositions(std::span<const glm::vec3> positions); // as above
  // Track points in the scene's coordinates, as the area's, the props' and the
  // particles'; the first `done` segments are drawn in the "flown" colour, the
  // rest in the "to come" colour.
  void setTrack(std::vector<glm::vec3> points);
  void setTrackProgress(size_t done) { trackDone_ = done; }
  // A vertical line from a point down to the ground (or none).
  void setDropLine(std::optional<std::pair<glm::vec3, glm::vec3>> line) {
    dropLine_ = line;
  }
  // Smoke and other particles (ParticleSystem::mesh()), blended over the rest.
  void setParticles(const Mesh &particles);

  // Draws the actor in its own pass after everything else, with the depth
  // buffer cleared and the camera's cockpit projection: for a model around a
  // first-person camera (OrbitCamera::pose).
  void setActorInCockpit(bool cockpit) { actorInCockpit_ = cockpit; }
  // Makes the actor's and the models' texture from `image` again after its pixels changed
  // (the needles painted into a cockpit panel).
  void refreshTexture(const std::shared_ptr<Image> &image);
  // Static geometry in world space beside the actor (the hoops of a course);
  // an empty mesh removes it.
  void setProps(const Mesh &mesh);
  void clearOverlay();
  // A marker in flat colours, unlit, that things nearer than it hide (the
  // lesson's arrow). With the actor in the cockpit it is drawn in its pass.
  void setMarker(const Mesh &mesh); // built once
  void setMarkerTransform(const glm::mat4 &model, bool visible);
  // The window of mirrored terrain is centred on the camera's target.
  void render(const OrbitCamera &camera, const RenderOptions &options);
  Image image() const;
  // The same into a picture that is used again every frame. `filter`, if any,
  // then changes the pixels from `first` to `last` (both included): it is
  // called for rectangles, from several threads at once when drawing by tiles.
  using PictureFilter = std::function<void(
      Image &picture, const glm::ivec2 &first, const glm::ivec2 &last)>;
  void image(Image &into, const PictureFilter &filter = {}) const;

  int width() const { return width_; }
  int height() const { return height_; }
  size_t triangleCount() const { return stats_.triangles; }
  const FrameStats &stats() const { return stats_; }
  // Adds it up: for once in a while rather than every frame.
  RenderMemory memory() const;
  const SunView &sun() const { return sun_; }

  // What casts the shadow on the ground while the actor is a cockpit: the
  // airplane from outside. Without it, or without positions for the frame, the
  // cockpit does.
  void setOutside(const Mesh &mesh);
  void setOutsideTransform(const glm::mat4 &model,
                           std::span<const glm::vec3> positions);

private:
  // Triangles that share a texture (or have none) are drawn in one call.
  struct DrawGroup {
    std::shared_ptr<gfx1993::Texture> texture;
    gfx1993::IndexList indices;
    const Image *image = nullptr; // the texture's source
    bool repeats = false;
  };
  // A mesh ready to draw: unshared vertices per triangle (flat colours and
  // uvs), its line primitives, and a wireframe overlay.
  struct MeshBuffers {
    gfx1993::VertexList vertices;
    std::vector<DrawGroup> groups;
    gfx1993::IndexList edges;
    gfx1993::VertexList lineVertices;
    gfx1993::IndexList lines;
    size_t triangles = 0;
    // The mesh position each vertex came from, to move them later.
    std::vector<uint32_t> source, lineSource;
  };

  // What all tiles share at one detail level.
  struct LevelGrid {
    std::vector<Uv> uvs; // of the vertices
    gfx1993::IndexList triangles, edges;
    // The same triangles in the opposite winding, for copies reflected along
    // one axis: the reflection turns them back to counter-clockwise.
    gfx1993::IndexList reversed;
  };
  // One detail level of one tile. The vertices are made when it is drawn and
  // dropped once it hasn't been for kKeptFrames.
  struct TileLevel {
    gfx1993::VertexList vertices;
    int lastDrawn = 0;                         // the frame
    std::shared_ptr<gfx1993::Texture> texture; // made on first use
  };
  // Long enough to look around without making them again.
  static constexpr int kKeptFrames = 600;

  // A tile drawn somewhere: in place, or as a copy in a mirrored cell.
  struct TerrainInstance {
    int tile = 0;
    bool mirrored = false; // outside the area
    bool reversed = false; // reflected along one axis: the winding flips
    glm::mat4 model{1.f};
    Bounds bounds;
    gfx1993::AABB box;
  };

  void clear();
  void fillWindow(int column, int row, int radius);
  const LevelGrid &levelGrid(int lod, bool skirts);
  void makeVertices(const TerrainTile &tile, int lod, const LevelGrid &grid,
                    gfx1993::VertexList &out) const;
  void dropUnusedVertices();
  // The sky wherever nothing is drawn yet. hazyGround: below the horizon stays
  // the horizon's colour (endless, hazed terrain) instead of darkening towards
  // the ground.
  void drawSky(const glm::mat4 &view, const glm::mat4 &projection,
               bool hazyGround);
  // The sun over the sky, not over what is drawn already.
  void drawSun(const glm::mat4 &view, const glm::mat4 &projection,
               const glm::vec3 &direction);
  // Drops the points of the sun that something was drawn over.
  void hideSun();
  void drawLensFlare();
  // Blends white into a ring of pixels, `inner` 0 for a disc, as far as they
  // are between `first` and `last` (both included) and, with `behind`, nothing
  // is drawn there.
  static void blendRing(gfx1993::Framebuffer &fb,
                        const gfx1993::Depthbuffer *behind,
                        const glm::ivec2 &first, const glm::ivec2 &last,
                        const glm::vec2 &center, float inner, float outer,
                        float alpha);
  void buildMesh(const Mesh &mesh, MeshBuffers &out);
  static void movePositions(MeshBuffers &m,
                            std::span<const glm::vec3> positions);
  void drawMesh(const MeshBuffers &m, const RenderOptions &options);
  void drawOverlay(const OrbitCamera &camera, const RenderOptions &options);
  void drawShadowMaps(const OrbitCamera &camera, const RenderOptions &options);
  void drawModels(const RenderOptions &options);
  // False if no model casts one.
  bool drawModelShadows();
  void drawActor(const OrbitCamera &camera, const RenderOptions &options);
  void drawMarker(const RenderOptions &options);
  void drawTerrain(const OrbitCamera &camera, const glm::mat4 &view,
                   const glm::mat4 &projection, const RenderOptions &options);
  std::shared_ptr<gfx1993::Texture>
  toTexture(const std::shared_ptr<Image> &image);

  int width_, height_;
  // A TiledRasterizer if tiled_; made by render().
  std::unique_ptr<gfx1993::Rasterizer> rasterizer_;
  bool tiled_ = false;
  gfx1993::RenderConfig config_;
  std::shared_ptr<PlacedVertexTransform> transform_;
  glm::mat4 scene_{1.f}; // from the scene's to the camera's coordinates
  std::shared_ptr<SurfaceShader> surface_;
  std::shared_ptr<gfx1993::InputColorShader> unlit_;
  std::shared_ptr<gfx1993::SingleColorShader> edgeColor_;

  MeshBuffers mesh_;
  bool hasMesh_ = false;
  struct PlacedModel {
    MeshBuffers mesh;
    glm::mat4 model{1.f};
    float brightness = 1.f;
    bool lit = false;
    ModelShadow shadow = ModelShadow::Receives;
  };
  std::vector<PlacedModel> models_;
  ShadowMap modelShadow_;
  std::map<const Image *, std::shared_ptr<gfx1993::Texture>> textures_;

  MeshBuffers actor_, props_, particles_, marker_;
  bool hasActor_ = false, actorVisible_ = false, hasProps_ = false;
  bool hasParticles_ = false;
  bool actorInCockpit_ = false;
  bool markerVisible_ = false;
  glm::mat4 actorModel_{1.f}, markerModel_{1.f};
  MeshBuffers outside_;
  glm::mat4 outsideModel_{1.f};
  // Of the actor, of the part of a cockpit around the eye, and of outside_.
  ShadowMap actorShadow_, nearShadow_, outsideShadow_;
  // Those of this frame.
  std::array<const ShadowMap *, 2> selfShadows_{};
  const ShadowMap *groundShadow_ = nullptr;
  gfx1993::VertexList trackVertices_;
  gfx1993::IndexList trackDoneIdx_, trackTodoIdx_;
  size_t trackDone_ = 0;
  std::optional<std::pair<glm::vec3, glm::vec3>> dropLine_;
  std::shared_ptr<gfx1993::SingleColorShader> trackDone_s_, trackTodo_s_;

  std::shared_ptr<const TerrainArea> terrain_;
  std::vector<std::vector<TileLevel>> tiles_; // the area's, level by level
  std::map<std::pair<int, bool>, LevelGrid> grids_; // by level and skirts
  int terrainFrame_ = 0;
  std::vector<TerrainInstance> inPlace_; // the area itself
  std::vector<TerrainInstance> window_;  // the mirrored window
  std::array<int, 3> windowKey_{};       // column, row, radius it was made for
  int windowFills_ = 0;
  FrameStats stats_;

  SunView sun_;
  glm::vec2 sunCenter_{0.f}; // pixels
  float sunScale_ = 0.f;     // pixels per unit of the game's sizes
  // Pixels spread over the sun, those nothing hides yet, and how many there
  // were inside the picture.
  std::vector<glm::ivec2> sunPoints_;
  size_t sunPointCount_ = 0;
};

} // namespace fu
