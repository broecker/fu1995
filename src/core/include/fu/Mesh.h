#pragma once
// Renderer-independent mesh and image types shared by the decoders, exporters
// and viewer.

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace fu {

struct Rgba {
  uint8_t r = 255, g = 255, b = 255, a = 255;
  bool operator==(const Rgba &) const = default;
};

struct Image {
  int width = 0, height = 0;
  std::vector<uint8_t> rgba; // width * height * 4, row 0 at the top

  Image() = default;
  Image(int w, int h)
      : width(w), height(h), rgba(static_cast<size_t>(w) * h * 4, 0) {}
  uint8_t *pixel(int x, int y) {
    return &rgba[(static_cast<size_t>(y) * width + x) * 4];
  }
  const uint8_t *pixel(int x, int y) const {
    return &rgba[(static_cast<size_t>(y) * width + x) * 4];
  }
};

void writePng(const Image &img, const std::string &path);
void writePpm(const Image &img, const std::string &path);
// Writes PNG or PPM depending on the file extension.
void writeImage(const Image &img, const std::string &path);

using Uv = glm::vec2; // texture coordinates, (0,0) = top-left texel

// A surface: a flat colour, or a texture (whose average colour is stored in
// `color` so exporters and untextured views still look right).
struct Material {
  std::string name;
  Rgba color{200, 200, 200};
  std::shared_ptr<Image> texture;
  // Beyond 0 ... 1 the texture starts again; the game's end in their edges.
  bool repeats = false;
};

struct Triangle {
  std::array<uint32_t, 3> v{};
  Rgba color;
  int32_t material = -1;  // index into Mesh::materials, or -1 for `color` only
  std::array<Uv, 3> uv{}; // per corner; used when the material has a texture
};

struct Line {
  std::array<uint32_t, 2> v{};
  Rgba color;
};

struct Bounds {
  glm::vec3 min{1e30f, 1e30f, 1e30f}, max{-1e30f, -1e30f, -1e30f};
  bool valid() const { return min.x <= max.x; }
  glm::vec3 center() const { return (min + max) * 0.5f; }
  float radius() const;
  void extend(const glm::vec3 &p);
  void extend(const Bounds &b);
};

struct Mesh {
  std::string name;
  std::vector<glm::vec3> positions;
  std::vector<Rgba> vertexColors; // optional: empty, or one per position
  std::vector<Triangle> triangles;
  std::vector<Line> lines; // wireframe-only models use these
  std::vector<Material> materials;

  bool textured() const;
  uint32_t addVertex(const glm::vec3 &p);
  // Adds a convex polygon (fan-triangulated) with a flat colour.
  void addPolygon(std::span<const uint32_t> indices, Rgba color);
  void addQuad(uint32_t a, uint32_t b, uint32_t c, uint32_t d, Rgba color);
  Bounds bounds() const;
  // Of its arrays, in bytes; the textures, which meshes may share, not counted.
  size_t memoryBytes() const;
};

// Appends src to dst (vertices, triangles, lines and materials, with indices
// remapped).
void appendMesh(Mesh &dst, const Mesh &src);

// Clearly-labelled placeholder content so the viewer can be exercised without
// game data.
Mesh makeDemoAircraft();
// The same in the axes of the game's models, which fly towards -z.
Mesh makeDemoAircraftModel();
Mesh makeDemoTerrain(int cells = 48, float size = 2000.f);

} // namespace fu
