#include "fu/Mesh.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

#include <glm/common.hpp>
#include <glm/geometric.hpp>

namespace fu {

// -----------------------------------------------------------------------------
// Mesh

float Bounds::radius() const { return 0.5f * glm::distance(min, max); }

void Bounds::extend(const glm::vec3 &p) {
  min = glm::min(min, p);
  max = glm::max(max, p);
}

void Bounds::extend(const Bounds &b) {
  if (!b.valid()) return;
  extend(b.min);
  extend(b.max);
}

void appendMesh(Mesh &dst, const Mesh &src) {
  const uint32_t base = static_cast<uint32_t>(dst.positions.size());
  const int32_t materialBase = static_cast<int32_t>(dst.materials.size());
  const bool colors = dst.vertexColors.size() == dst.positions.size() &&
                      src.vertexColors.size() == src.positions.size() &&
                      (base == 0 || !dst.vertexColors.empty());
  if (!colors) dst.vertexColors.clear();
  dst.positions.insert(dst.positions.end(), src.positions.begin(),
                       src.positions.end());
  if (colors)
    dst.vertexColors.insert(dst.vertexColors.end(), src.vertexColors.begin(),
                            src.vertexColors.end());
  dst.materials.insert(dst.materials.end(), src.materials.begin(),
                       src.materials.end());
  for (Triangle t : src.triangles) {
    for (auto &v : t.v) v += base;
    if (t.material >= 0) t.material += materialBase;
    dst.triangles.push_back(t);
  }
  for (Line l : src.lines) {
    for (auto &v : l.v) v += base;
    dst.lines.push_back(l);
  }
}

bool Mesh::textured() const {
  for (const auto &m : materials)
    if (m.texture) return true;
  return false;
}

uint32_t Mesh::addVertex(const glm::vec3 &p) {
  positions.push_back(p);
  return static_cast<uint32_t>(positions.size() - 1);
}

void Mesh::addPolygon(std::span<const uint32_t> idx, Rgba color) {
  for (size_t i = 2; i < idx.size(); ++i)
    triangles.push_back({{idx[0], idx[i - 1], idx[i]}, color});
}

void Mesh::addQuad(uint32_t a, uint32_t b, uint32_t c, uint32_t d, Rgba color) {
  const uint32_t q[4] = {a, b, c, d};
  addPolygon(q, color);
}

size_t Mesh::memoryBytes() const {
  return positions.capacity() * sizeof(glm::vec3) +
         vertexColors.capacity() * sizeof(Rgba) +
         triangles.capacity() * sizeof(Triangle) +
         lines.capacity() * sizeof(Line) +
         materials.capacity() * sizeof(Material);
}

Bounds Mesh::bounds() const {
  Bounds b;
  for (const auto &p : positions) b.extend(p);
  return b;
}

// -----------------------------------------------------------------------------
// Images

namespace {

uint32_t crc32(const uint8_t *data, size_t n, uint32_t crc = 0) {
  static uint32_t table[256];
  static bool init = false;
  if (!init) {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
    init = true;
  }
  crc = ~crc;
  for (size_t i = 0; i < n; ++i)
    crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

void putBE32(std::vector<uint8_t> &v, uint32_t x) {
  v.push_back(x >> 24);
  v.push_back(x >> 16);
  v.push_back(x >> 8);
  v.push_back(x);
}

void pngChunk(std::ofstream &f, const char type[4],
              const std::vector<uint8_t> &data) {
  std::vector<uint8_t> buf;
  putBE32(buf, static_cast<uint32_t>(data.size()));
  buf.insert(buf.end(), type, type + 4);
  buf.insert(buf.end(), data.begin(), data.end());
  putBE32(buf, crc32(buf.data() + 4, buf.size() - 4));
  f.write(reinterpret_cast<const char *>(buf.data()),
          static_cast<std::streamsize>(buf.size()));
}

} // namespace

void writePng(const Image &img, const std::string &path) {
  std::ofstream f(path, std::ios::binary);
  if (!f) throw std::runtime_error("cannot write " + path);
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  f.write(reinterpret_cast<const char *>(sig), 8);

  std::vector<uint8_t> ihdr;
  putBE32(ihdr, img.width);
  putBE32(ihdr, img.height);
  ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0}); // 8-bit RGBA
  pngChunk(f, "IHDR", ihdr);

  // Raw scanlines (filter 0), stored in uncompressed deflate blocks: no zlib
  // needed.
  std::vector<uint8_t> raw;
  const size_t stride = static_cast<size_t>(img.width) * 4;
  raw.reserve((stride + 1) * img.height);
  for (int y = 0; y < img.height; ++y) {
    raw.push_back(0);
    raw.insert(raw.end(), img.rgba.begin() + y * stride,
               img.rgba.begin() + (y + 1) * stride);
  }
  std::vector<uint8_t> z = {0x78, 0x01};
  for (size_t pos = 0; pos < raw.size() || pos == 0;) {
    size_t len = std::min<size_t>(65535, raw.size() - pos);
    bool last = pos + len >= raw.size();
    z.push_back(last ? 1 : 0);
    z.push_back(len & 0xFF);
    z.push_back(len >> 8);
    z.push_back(~len & 0xFF);
    z.push_back((~len >> 8) & 0xFF);
    z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + len);
    pos += len;
    if (last) break;
  }
  uint32_t a = 1, b = 0;
  for (uint8_t c : raw) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }
  putBE32(z, (b << 16) | a);
  pngChunk(f, "IDAT", z);
  pngChunk(f, "IEND", {});
}

void writePpm(const Image &img, const std::string &path) {
  std::ofstream f(path, std::ios::binary);
  if (!f) throw std::runtime_error("cannot write " + path);
  f << "P6\n" << img.width << " " << img.height << "\n255\n";
  for (size_t i = 0; i < img.rgba.size(); i += 4)
    f.write(reinterpret_cast<const char *>(&img.rgba[i]), 3);
}

void writeImage(const Image &img, const std::string &path) {
  std::string ext = path.size() > 4 ? path.substr(path.size() - 4) : "";
  std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
  if (ext == ".ppm")
    writePpm(img, path);
  else
    writePng(img, path);
}

// -----------------------------------------------------------------------------
// Demo content (placeholders, not game data)

namespace {

// Eight corners: bottom face 0-3, top face 4-7, both counter-clockwise seen
// from above.
void addHexahedron(Mesh &m, const std::array<glm::vec3, 8> &c, Rgba color,
                   Rgba topColor) {
  uint32_t i[8];
  for (int k = 0; k < 8; ++k) i[k] = m.addVertex(c[k]);
  m.addQuad(i[3], i[2], i[1], i[0], color);    // bottom
  m.addQuad(i[4], i[5], i[6], i[7], topColor); // top
  for (int k = 0; k < 4; ++k) {
    int n = (k + 1) % 4;
    m.addQuad(i[k], i[n], i[n + 4], i[k + 4], color);
  }
}

void addBox(Mesh &m, glm::vec3 lo, glm::vec3 hi, Rgba color) {
  addHexahedron(m,
                {{{lo.x, lo.y, lo.z},
                  {hi.x, lo.y, lo.z},
                  {hi.x, lo.y, hi.z},
                  {lo.x, lo.y, hi.z},
                  {lo.x, hi.y, lo.z},
                  {hi.x, hi.y, lo.z},
                  {hi.x, hi.y, hi.z},
                  {lo.x, hi.y, hi.z}}},
                color, color);
}

// A tapered flying surface lying in the XZ plane, from x0 (root) to x1 (tip).
void addSurface(Mesh &m, float x0, float x1, float y, float rootLead,
                float rootTrail, float tipLead, float tipTrail, float thick,
                Rgba color, Rgba topColor) {
  const float t = thick / 2;
  addHexahedron(m,
                {{{x0, y - t, rootTrail},
                  {x1, y - t, tipTrail},
                  {x1, y - t, tipLead},
                  {x0, y - t, rootLead},
                  {x0, y + t, rootTrail},
                  {x1, y + t, tipTrail},
                  {x1, y + t, tipLead},
                  {x0, y + t, rootLead}}},
                color, topColor);
}

} // namespace

Mesh makeDemoAircraft() {
  Mesh m;
  m.name = "demo aerobatic plane (placeholder)";
  const Rgba white{235, 235, 228}, red{200, 30, 35}, dark{40, 45, 55},
      glass{70, 95, 130}, grey{90, 90, 95};

  // Fuselage: hexagonal cross-sections along +Z (nose forward).
  struct Section {
    float z, w, h, y;
  };
  const Section s[] = {{3.3f, .45f, .45f, 0.f},
                       {2.6f, .9f, .95f, .05f},
                       {.5f, .95f, 1.1f, .1f},
                       {-1.5f, .7f, .8f, .12f},
                       {-3.6f, .16f, .3f, .3f}};
  constexpr int kSides = 6;
  std::vector<std::array<uint32_t, kSides>> rings;
  for (const auto &sec : s) {
    const float px[kSides] = {0, .5f, .5f, 0, -.5f, -.5f},
                py[kSides] = {.5f, .2f, -.25f, -.5f, -.25f, .2f};
    std::array<uint32_t, kSides> r;
    for (int k = 0; k < kSides; ++k)
      r[k] = m.addVertex({px[k] * sec.w, sec.y + py[k] * sec.h, sec.z});
    rings.push_back(r);
  }
  for (size_t i = 0; i + 1 < rings.size(); ++i)
    for (int k = 0; k < kSides; ++k) {
      int n = (k + 1) % kSides;
      Rgba c = (i == 0) ? red : (k == 0 && i == 1 ? red : white);
      m.addQuad(rings[i][k], rings[i][n], rings[i + 1][n], rings[i + 1][k], c);
    }
  const uint32_t nose = m.addVertex({0, 0, 3.75f});
  for (int k = 0; k < kSides; ++k)
    m.triangles.push_back(
        {{rings[0][(k + 1) % kSides], rings[0][k], nose}, dark});
  m.addPolygon(rings.back(), red);

  // Wings, tailplane, fin.
  for (float side : {1.f, -1.f}) {
    addSurface(m, .4f * side, 3.75f * side, -.3f, .95f, -.65f, .4f, -.45f, .14f,
               white, red);
    addSurface(m, .08f * side, 1.35f * side, .3f, -2.9f, -3.6f, -3.15f, -3.55f,
               .07f, white, red);
  }
  addHexahedron(m,
                {{{-.04f, .3f, -3.6f},
                  {.04f, .3f, -3.6f},
                  {.04f, .3f, -2.8f},
                  {-.04f, .3f, -2.8f},
                  {-.04f, 1.45f, -3.65f},
                  {.04f, 1.45f, -3.65f},
                  {.04f, 1.45f, -3.25f},
                  {-.04f, 1.45f, -3.25f}}},
                red, red);

  // Canopy, propeller, landing gear.
  addHexahedron(m,
                {{{-.3f, .6f, -.9f},
                  {.3f, .6f, -.9f},
                  {.3f, .6f, .4f},
                  {-.3f, .6f, .4f},
                  {-.18f, .98f, -.7f},
                  {.18f, .98f, -.7f},
                  {.18f, .9f, .1f},
                  {-.18f, .9f, .1f}}},
                glass, glass);
  addBox(m, {-1.f, -.08f, 3.45f}, {1.f, .08f, 3.52f}, dark);
  for (float side : {1.f, -1.f}) {
    addBox(m, {side * .85f - .05f, -1.05f, .55f},
           {side * .85f + .05f, -.35f, .75f}, white);
    addBox(m, {side * .85f - .09f, -1.3f, .4f},
           {side * .85f + .09f, -.95f, .9f}, grey);
  }
  return m;
}

Mesh makeDemoAircraftModel() {
  Mesh m = makeDemoAircraft();
  for (glm::vec3 &p : m.positions) p = {-p.x, p.y, -p.z};
  return m;
}

Mesh makeDemoTerrain(int cells, float size) {
  Mesh m;
  m.name = "demo terrain (placeholder)";
  const float step = size / cells, half = size / 2;
  auto height = [&](float x, float z) {
    float h = 60 * std::sin(x * .004f) * std::cos(z * .003f) +
              25 * std::sin(x * .011f + z * .007f);
    float r = std::max(std::abs(x) / 160.f,
                       std::abs(z) / 700.f); // flatten around the runway
    return h * std::clamp(r - .6f, 0.f, 1.f);
  };
  for (int j = 0; j <= cells; ++j)
    for (int i = 0; i <= cells; ++i) {
      float x = -half + i * step, z = -half + j * step;
      m.addVertex({x, height(x, z), z});
    }
  for (int j = 0; j < cells; ++j)
    for (int i = 0; i < cells; ++i) {
      uint32_t a = j * (cells + 1) + i, b = a + 1, c = a + cells + 2,
               d = a + cells + 1;
      float cx = -half + (i + .5f) * step, cz = -half + (j + .5f) * step;
      float h = height(cx, cz);
      uint32_t hash = (i * 73856093u) ^ (j * 19349663u);
      int v = static_cast<int>(hash % 23);
      Rgba col =
          h > 35 ? Rgba{uint8_t(120 + v), uint8_t(105 + v), uint8_t(80 + v)}
                 : Rgba{uint8_t(60 + v), uint8_t(105 + v * 2), uint8_t(45 + v)};
      if (std::abs(cx) < 30 && std::abs(cz) < 450) col = {110, 110, 115};
      m.addQuad(d, c, b, a, col);
    }
  return m;
}

} // namespace fu
