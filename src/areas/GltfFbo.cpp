// A custom area's FBO: fbo.glb or fbo.gltf, read with tinygltf. What the
// file's author has to know is in docs/CUSTOM_FBO.md.

#include "fu/CustomAreas.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "AreaFiles.h"
#include "Stb.h"

// Its files come from the area's zip, its pictures are read with our stb_image.
#define TINYGLTF_IMPLEMENTATION
#define TINYGLTF_NO_FS
#define TINYGLTF_NO_STB_IMAGE
#define TINYGLTF_NO_STB_IMAGE_WRITE
#define TINYGLTF_NO_EXTERNAL_IMAGE_WRITE
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include <tiny_gltf.h>
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

namespace fu::areas {
namespace {

constexpr size_t kMostTriangles = 100000;
constexpr int kLargestPicture = 4096;
constexpr int kDeepest = 64; // nodes in nodes
constexpr const char *kUnlit = "KHR_materials_unlit";

// glTF's axes (x to the right, y up, z towards the viewer; its north is -z) to
// the viewer's in fu/FuFbo.h, and metres to units.
const glm::mat4 kToViewer =
    glm::scale(glm::mat4(1.f), glm::vec3(1 / kFboUnit)) *
    glm::mat4{{0, 0, 1, 0}, {0, 1, 0, 0}, {-1, 0, 0, 0}, {0, 0, 0, 1}};
glm::vec3 toScene(const glm::vec3 &viewer) {
  return {viewer.z, viewer.x, viewer.y};
}

// A file that fbo.gltf names has to be in the area too.
bool insideArea(const std::string &name) {
  return !name.empty() && name[0] != '/' &&
         name.find("..") == std::string::npos &&
         name.find(':') == std::string::npos &&
         name.find('\\') == std::string::npos;
}

bool decodePicture(tinygltf::Image *image, const int index, std::string *error,
                   std::string *, int, int, const unsigned char *bytes,
                   int size, void *) {
  int channels = 0;
  const auto say = [&](const std::string &what) {
    if (error) *error += "picture " + std::to_string(index) + ": " + what;
    return false;
  };
  if (!stbi_info_from_memory(bytes, size, &image->width, &image->height,
                             &channels))
    return say(stbi_failure_reason());
  if (image->width > kLargestPicture || image->height > kLargestPicture)
    return say("larger than " + std::to_string(kLargestPicture) + " pixels");
  const std::unique_ptr<uint8_t, void (*)(void *)> data(
      stbi_load_from_memory(bytes, size, &image->width, &image->height,
                            &channels, 4),
      stbi_image_free);
  if (!data) return say(stbi_failure_reason());
  image->component = 4;
  image->bits = 8;
  image->pixel_type = TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE;
  image->image.assign(data.get(), data.get() + size_t(image->width) *
                                                   size_t(image->height) * 4);
  return true;
}

tinygltf::Model parse(const AreaFiles &files, const std::string &name) {
  tinygltf::TinyGLTF reader;
  reader.SetImageLoader(decodePicture, nullptr);
  tinygltf::FsCallbacks access;
  access.FileExists = [&files](const std::string &file, void *) {
    return insideArea(file) && files.has(file);
  };
  access.ExpandFilePath = [](const std::string &file, void *) { return file; };
  access.ReadWholeFile = [&files](std::vector<unsigned char> *out,
                                  std::string *error, const std::string &file,
                                  void *) {
    try {
      if (!insideArea(file)) throw FormatError(file + " is outside the area");
      *out = files.read(file);
      return true;
    } catch (const std::exception &e) {
      if (error) *error += e.what();
      return false;
    }
  };
  access.WriteWholeFile = [](std::string *, const std::string &,
                             const std::vector<unsigned char> &,
                             void *) { return false; };
  access.GetFileSizeInBytes = [&files](size_t *size, std::string *error,
                                       const std::string &file, void *) {
    try {
      if (!insideArea(file)) throw FormatError(file + " is outside the area");
      *size = files.read(file).size();
      return true;
    } catch (const std::exception &e) {
      if (error) *error += e.what();
      return false;
    }
  };
  access.user_data = nullptr;
  reader.SetFsCallbacks(access);

  const Bytes data = files.read(name);
  tinygltf::Model model;
  std::string error, warning;
  const auto size = static_cast<unsigned int>(data.size());
  const bool binary = size >= 4 && std::memcmp(data.data(), "glTF", 4) == 0;
  const bool read =
      binary ? reader.LoadBinaryFromMemory(&model, &error, &warning,
                                           data.data(), size)
             : reader.LoadASCIIFromString(
                   &model, &error, &warning,
                   reinterpret_cast<const char *>(data.data()), size, "");
  if (!read) {
    while (!error.empty() && std::isspace(uint8_t(error.back())))
      error.pop_back();
    throw FormatError(error.empty() ? "not a glTF file" : error);
  }
  for (const std::string &needed : model.extensionsRequired)
    if (needed != kUnlit)
      throw FormatError("it needs the glTF extension " + needed +
                        ", which this program doesn't have; export it "
                        "without (compression, for one)");
  return model;
}

// An item of one of the model's lists.
template <class T>
const T &at(const std::vector<T> &list, int index, const char *what) {
  if (index < 0 || size_t(index) >= list.size())
    throw FormatError(std::string("a ") + what + " that isn't there");
  return list[size_t(index)];
}

// The numbers of an accessor, `width` of them for each item, normalized ones
// from 0 to 1.
struct Numbers {
  size_t count = 0;
  int width = 0;
  std::vector<float> values;
  glm::vec3 xyz(size_t i) const {
    const float *p = &values[i * size_t(width)];
    return {p[0], p[1], p[2]};
  }
};

// Where an accessor's items are, checked to be inside their buffer.
struct Items {
  const unsigned char *data = nullptr;
  size_t count = 0, step = 0;
  int type = 0, width = 0;
  bool normalized = false;
};
Items items(const tinygltf::Model &m, int index) {
  const tinygltf::Accessor &a = at(m.accessors, index, "list of numbers");
  if (a.sparse.isSparse || a.bufferView < 0)
    throw FormatError("sparse numbers, which this program can't read");
  const tinygltf::BufferView &v = at(m.bufferViews, a.bufferView, "list");
  const tinygltf::Buffer &b = at(m.buffers, v.buffer, "buffer");
  Items i;
  i.type = a.componentType;
  i.width = tinygltf::GetNumComponentsInType(uint32_t(a.type));
  i.normalized = a.normalized;
  const int size = tinygltf::GetComponentSizeInBytes(uint32_t(a.componentType));
  if (i.width <= 0 || size <= 0)
    throw FormatError("numbers of an unknown kind");
  const size_t item = size_t(i.width) * size_t(size);
  i.step = v.byteStride ? v.byteStride : item;
  i.count = a.count;
  const size_t all = b.data.size();
  const auto cut = [] { return FormatError("its buffer is cut short"); };
  if (v.byteOffset > all || a.byteOffset > all - v.byteOffset) throw cut();
  const size_t start = v.byteOffset + a.byteOffset;
  if (i.count > 0 &&
      (item > all - start || (i.count - 1) > (all - start - item) / i.step))
    throw cut();
  i.data = b.data.data() + start;
  return i;
}

template <class T> T number(const unsigned char *from) {
  T value;
  std::memcpy(&value, from, sizeof value);
  return value;
}

Numbers floats(const tinygltf::Model &m, int index, int leastWidth) {
  const Items from = items(m, index);
  if (from.width < leastWidth)
    throw FormatError("a list has too few numbers for each corner");
  Numbers out{from.count, from.width, {}};
  out.values.reserve(from.count * size_t(from.width));
  for (size_t i = 0; i < from.count; ++i)
    for (int k = 0; k < from.width; ++k) {
      const unsigned char *p = from.data + i * from.step;
      float value = 0;
      if (from.type == TINYGLTF_COMPONENT_TYPE_FLOAT)
        value = number<float>(p + 4 * k);
      else if (from.type == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE &&
               from.normalized)
        value = p[k] / 255.f;
      else if (from.type == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT &&
               from.normalized)
        value = number<uint16_t>(p + 2 * k) / 65535.f;
      else
        throw FormatError("corners in a form this program can't read");
      if (!std::isfinite(value)) throw FormatError("a corner is nowhere");
      out.values.push_back(value);
    }
  return out;
}

std::vector<uint32_t> indices(const tinygltf::Model &m, int index) {
  const Items from = items(m, index);
  std::vector<uint32_t> out;
  out.reserve(from.count);
  for (size_t i = 0; i < from.count; ++i) {
    const unsigned char *p = from.data + i * from.step;
    switch (from.type) {
    case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
      out.push_back(*p);
      break;
    case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
      out.push_back(number<uint16_t>(p));
      break;
    case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
      out.push_back(number<uint32_t>(p));
      break;
    default:
      throw FormatError("triangles in a form this program can't read");
    }
  }
  return out;
}

// glTF's factors and vertex colours are linear light, pictures and our colours
// are not.
float encoded(double linear) {
  return std::pow(float(std::clamp(linear, 0.0, 1.0)), 1 / 2.2f);
}
uint8_t byte(float v) {
  return static_cast<uint8_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255));
}

struct Surface {
  Material material;
  glm::vec3 color{1.f}; // encoded; without a picture
  bool lit = true;
  bool hole = false; // all of it can be looked through
  int uvSet = 0;
};

Surface surface(const tinygltf::Model &m, int index) {
  Surface s;
  if (index < 0) return s; // glTF's default is white
  const tinygltf::Material &from = at(m.materials, index, "material");
  s.material.name = from.name;
  s.lit = !from.extensions.count(kUnlit);
  const auto &pbr = from.pbrMetallicRoughness;
  float opacity = 1;
  if (pbr.baseColorFactor.size() == 4) {
    for (int k = 0; k < 3; ++k) s.color[k] = encoded(pbr.baseColorFactor[k]);
    opacity = float(pbr.baseColorFactor[3]);
  }
  // There is no half transparent: a window's pane is a hole.
  const bool holes = from.alphaMode == "MASK" || from.alphaMode == "BLEND";
  const float cutoff =
      from.alphaMode == "MASK" ? float(from.alphaCutoff) : 0.5f;
  s.material.color = {byte(s.color.r), byte(s.color.g), byte(s.color.b)};
  if (pbr.baseColorTexture.index < 0) {
    s.hole = holes && opacity < cutoff;
    return s;
  }
  const tinygltf::Texture &t =
      at(m.textures, pbr.baseColorTexture.index, "texture");
  const tinygltf::Image &image = at(m.images, t.source, "picture");
  if (image.width <= 0 || image.height <= 0 ||
      image.image.size() != size_t(image.width) * size_t(image.height) * 4)
    throw FormatError("a picture is missing");
  auto picture = std::make_shared<Image>(image.width, image.height);
  for (size_t i = 0; i < picture->rgba.size(); i += 4) {
    for (int k = 0; k < 3; ++k)
      picture->rgba[i + size_t(k)] =
          byte(image.image[i + size_t(k)] / 255.f * s.color[k]);
    picture->rgba[i + 3] =
        holes && image.image[i + 3] / 255.f * opacity < cutoff ? 0 : 255;
  }
  s.material.texture = std::move(picture);
  s.material.repeats =
      t.sampler < 0 || at(m.samplers, t.sampler, "sampler").wrapS !=
                           TINYGLTF_TEXTURE_WRAP_CLAMP_TO_EDGE;
  s.uvSet = pbr.baseColorTexture.texCoord;
  return s;
}

glm::mat4 local(const tinygltf::Node &n) {
  if (n.matrix.size() == 16) return glm::mat4(glm::make_mat4(n.matrix.data()));
  glm::mat4 m(1.f);
  if (n.translation.size() == 3)
    m = glm::translate(m, glm::vec3(glm::make_vec3(n.translation.data())));
  if (n.rotation.size() == 4)
    m *= glm::mat4_cast(glm::quat(float(n.rotation[3]), float(n.rotation[0]),
                                  float(n.rotation[1]), float(n.rotation[2])));
  if (n.scale.size() == 3)
    m = glm::scale(m, glm::vec3(glm::make_vec3(n.scale.data())));
  return m;
}

// "fbo_Exit.001", as Blender names a copy, is "exit"; empty: not one of ours.
std::string anchorName(const std::string &node) {
  constexpr const char *kPrefix = "fbo_";
  std::string name;
  for (const char c : node)
    name += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (name.rfind(kPrefix, 0) != 0) return {};
  name.erase(0, std::strlen(kPrefix));
  if (const size_t dot = name.find('.'); dot != std::string::npos)
    name.erase(dot);
  return name;
}

class Reader {
public:
  explicit Reader(const tinygltf::Model &m) : m_(m) {}

  FboRoom read() {
    std::vector<int> roots;
    if (!m_.scenes.empty()) {
      roots = at(m_.scenes, std::max(m_.defaultScene, 0), "scene").nodes;
    } else { // all that is in no other
      std::vector<bool> child(m_.nodes.size());
      for (const tinygltf::Node &n : m_.nodes)
        for (const int c : n.children)
          if (c >= 0 && size_t(c) < child.size()) child[size_t(c)] = true;
      for (size_t i = 0; i < child.size(); ++i)
        if (!child[i]) roots.push_back(int(i));
    }
    for (const int n : roots) node(n, kToViewer, Part::Room, nullptr, 0);
    if (!started_)
      throw FormatError("no node called fbo_start, where one walks in");
    if (room_.painted.triangles.empty() && room_.lit.triangles.empty())
      throw FormatError("no walls or floor");
    if (hasSolid_) room_.scene.solid = std::move(solid_);
    return std::move(room_);
  }

private:
  enum class Part { Room, Object, Solid };

  void node(int index, const glm::mat4 &parent, Part part, FboAnchor *anchor,
            int depth) {
    if (depth > kDeepest) throw FormatError("its nodes are too deep");
    const tinygltf::Node &n = at(m_.nodes, index, "node");
    if (!seen_.insert(index).second)
      throw FormatError("a node is in two places");
    const glm::mat4 place = parent * local(n);
    if (const std::string name = anchorName(n.name);
        !name.empty() && part == Part::Room) {
      if (name == "solid") {
        part = Part::Solid;
        hasSolid_ = true;
      } else if (name == "start") {
        room_.scene.start =
            toScene(glm::vec3(place[3])) + glm::vec3(0, 0, kFboEye);
        room_.scene.heading = heading(place);
        started_ = true;
      } else {
        size_t which = 0;
        while (which < kFboPlaces && name != fboPlaceName(which)) ++which;
        if (which == kFboPlaces)
          std::fprintf(stderr, "the FBO's node %s: there is no \"%s\"\n",
                       n.name.c_str(), name.c_str());
        else {
          const auto [it, added] = room_.anchors.try_emplace(which);
          if (!added) throw FormatError("two nodes called fbo_" + name);
          anchor = &it->second;
          part = Part::Object;
          anchor->position = toScene(glm::vec3(place[3]));
          anchor->heading = heading(place);
          // The columns are in units, as kToViewer makes them.
          anchor->scale =
              std::cbrt(std::abs(glm::determinant(glm::mat3(place)))) *
              kFboUnit;
          if (!(anchor->scale > 0)) throw FormatError(n.name + " has no size");
          anchor->lit = false;
        }
      }
    }
    if (n.mesh >= 0) mesh(at(m_.meshes, n.mesh, "mesh"), place, part, anchor);
    for (const int c : n.children) node(c, place, part, anchor, depth + 1);
  }

  // Where the node's own north, -z, points on the floor.
  static float heading(const glm::mat4 &place) {
    const glm::vec3 to = toScene(-glm::vec3(place[2]));
    return glm::length(glm::vec2(to)) > 1e-6f ? std::atan2(-to.x, to.y) : 0.f;
  }

  const Surface &surfaceOf(int material) {
    const auto it = surfaces_.find(material);
    if (it != surfaces_.end()) return it->second;
    return surfaces_.emplace(material, surface(m_, material)).first->second;
  }

  void mesh(const tinygltf::Mesh &from, const glm::mat4 &place, Part part,
            FboAnchor *anchor) {
    for (const tinygltf::Primitive &p : from.primitives) {
      if (p.mode != TINYGLTF_MODE_TRIANGLES &&
          p.mode != TINYGLTF_MODE_TRIANGLE_STRIP &&
          p.mode != TINYGLTF_MODE_TRIANGLE_FAN)
        continue; // lines and points
      const auto attribute = [&](const std::string &name) {
        const auto it = p.attributes.find(name);
        return it == p.attributes.end() ? -1 : it->second;
      };
      if (attribute("POSITION") < 0) continue;
      const Numbers corners = floats(m_, attribute("POSITION"), 3);
      std::vector<uint32_t> order;
      if (p.indices >= 0)
        order = indices(m_, p.indices);
      else
        for (size_t i = 0; i < corners.count; ++i) order.push_back(uint32_t(i));
      for (const uint32_t i : order)
        if (i >= corners.count)
          throw FormatError("a triangle has a corner that isn't there");
      std::vector<std::array<uint32_t, 3>> triangles;
      if (p.mode == TINYGLTF_MODE_TRIANGLES)
        for (size_t i = 0; i + 2 < order.size(); i += 3)
          triangles.push_back({order[i], order[i + 1], order[i + 2]});
      else
        for (size_t i = 0; i + 2 < order.size(); ++i)
          triangles.push_back(
              {order[p.mode == TINYGLTF_MODE_TRIANGLE_FAN ? 0 : i],
               order[i + 1], order[i + 2]});
      if ((count_ += triangles.size()) > kMostTriangles)
        throw FormatError("more than " + std::to_string(kMostTriangles) +
                          " triangles");

      std::vector<glm::vec3> at;
      at.reserve(corners.count);
      for (size_t i = 0; i < corners.count; ++i) {
        at.push_back(glm::vec3(place * glm::vec4(corners.xyz(i), 1.f)));
        constexpr float kFar = 1000; // units
        for (int k = 0; k < 3; ++k)
          if (!(std::abs(at.back()[k]) < kFar))
            throw FormatError("something is more than " +
                              std::to_string(int(kFar * kFboUnit)) + " m away");
      }
      // An object has a box of its own instead.
      const auto block = [&](std::vector<std::array<glm::vec3, 3>> &into) {
        for (const auto &t : triangles)
          into.push_back(
              {toScene(at[t[0]]), toScene(at[t[1]]), toScene(at[t[2]])});
      };
      if (part == Part::Solid) {
        block(solid_);
        continue; // not to be seen
      }
      if (part == Part::Room) block(room_.scene.solid);
      const Surface &s = surfaceOf(p.material);
      if (s.hole) continue;

      if (part == Part::Object) { // as it is before it is turned and placed
        const glm::mat4 back = glm::inverse(glm::rotate(
            glm::translate(glm::mat4(1.f), fboToViewer(anchor->position)),
            anchor->heading, glm::vec3(0, 1, 0)));
        for (glm::vec3 &c : at) c = glm::vec3(back * glm::vec4(c, 1.f));
        anchor->lit |= s.lit;
      }
      Mesh &into = part == Part::Object ? anchor->mesh
                   : s.lit              ? room_.lit
                                        : room_.painted;
      add(into, p, s, at, triangles,
          attribute("TEXCOORD_" + std::to_string(s.uvSet)),
          attribute("COLOR_0"));
    }
  }

  void add(Mesh &into, const tinygltf::Primitive &p, const Surface &s,
           const std::vector<glm::vec3> &at,
           const std::vector<std::array<uint32_t, 3>> &triangles, int uvs,
           int colors) {
    // One material for all that have it, or each would be a draw call.
    int &material =
        materials_.try_emplace({&into, p.material}, -1).first->second;
    if (material < 0) {
      material = int(into.materials.size());
      into.materials.push_back(s.material);
    }
    const auto first = uint32_t(into.positions.size());
    into.positions.insert(into.positions.end(), at.begin(), at.end());
    const bool picture = s.material.texture != nullptr;
    Numbers uv, color;
    if (picture && uvs >= 0) uv = floats(m_, uvs, 2);
    if (!picture && colors >= 0) color = floats(m_, colors, 3);
    if ((uv.width && uv.count < at.size()) ||
        (color.width && color.count < at.size()))
      throw FormatError("a list is shorter than its corners");
    for (const auto &t : triangles) {
      Triangle out;
      glm::vec3 c = s.color;
      if (color.width) { // one colour for a triangle, their average
        glm::vec3 sum(0.f);
        for (const uint32_t i : t) sum += color.xyz(i);
        for (int k = 0; k < 3; ++k) c[k] *= encoded(sum[k] / 3);
      }
      for (size_t k = 0; k < 3; ++k) {
        out.v[k] = first + t[k];
        if (uv.width)
          out.uv[k] = {uv.values[t[k] * size_t(uv.width)],
                       uv.values[t[k] * size_t(uv.width) + 1]};
      }
      out.color = {byte(c.r), byte(c.g), byte(c.b)};
      out.material = material;
      into.triangles.push_back(out);
    }
  }

  const tinygltf::Model &m_;
  FboRoom room_;
  std::vector<std::array<glm::vec3, 3>> solid_;
  std::map<int, Surface> surfaces_;
  std::map<std::pair<const Mesh *, int>, int> materials_;
  std::set<int> seen_; // the nodes
  size_t count_ = 0;
  bool started_ = false, hasSolid_ = false;
};

} // namespace

std::optional<FboRoom> loadFbo(const AreaInfo &info) {
  try {
    const AreaFiles files(info.path);
    for (const char *name : {"fbo.glb", "fbo.gltf"}) {
      if (!files.has(name)) continue;
      try {
        FboRoom room = Reader(parse(files, name)).read();
        room.painted.name = room.lit.name = info.displayName() + "'s FBO";
        return room;
      } catch (const std::exception &e) {
        throw FormatError(std::string(name) + ": " + e.what());
      }
    }
    return std::nullopt;
  } catch (const std::exception &e) {
    throw FormatError(info.path.string() + ": " + e.what());
  }
}

} // namespace fu::areas
