#include "fu/FuFbo.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <set>
#include <stdexcept>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "fu/FuRecording.h"
#include "fu/LgImage.h"

namespace fu {
namespace {

constexpr uint16_t kScene = 0x14, kPalette = 0x9b;
constexpr const char *kOutsideFile = "TERR4.RES";
constexpr uint16_t kFirstOutside = 0x283c; // + 2 * area; its palette is next
constexpr int kMaxCubes = 64, kMaxObjects = 20;
constexpr int kLastObject = 3; // the kind that ends the list
constexpr size_t kObjectBytes = 31;

float readFix(ByteView d, size_t at) {
  return static_cast<float>(readI32(d, at)) / 65536.f;
}
glm::vec3 readFixes(ByteView d, size_t at) {
  return {readFix(d, at), readFix(d, at + 4), readFix(d, at + 8)};
}
float readAngle(ByteView d, size_t at) {
  return static_cast<float>(readU16(d, at)) / 65536.f * 2.f *
         std::numbers::pi_v<float>;
}

Bytes resource(const ResFile &file, uint16_t id) {
  const ResEntry *e = file.find(id);
  if (!e)
    throw std::runtime_error(file.name() + ": no resource " +
                             std::to_string(id));
  return file.load(*e);
}

// The corners of a side of the cube at the origin as its picture has them: top
// left, top right, bottom right, bottom left, seen from inside.
std::array<glm::vec3, 4> corners(FboWall::Side side) {
  const auto upright = [](glm::vec2 left, glm::vec2 right) {
    return std::array<glm::vec3, 4>{
        glm::vec3(left, 1), {right, 1}, {right, 0}, {left, 0}};
  };
  switch (side) {
  case FboWall::North:
    return upright({0, 1}, {1, 1});
  case FboWall::South:
    return upright({1, 0}, {0, 0});
  case FboWall::East:
    return upright({1, 1}, {1, 0});
  case FboWall::West:
    return upright({0, 0}, {0, 1});
  case FboWall::Ceiling:
    return {{{1, 1, 1}, {0, 1, 1}, {0, 0, 1}, {1, 0, 1}}};
  case FboWall::Floor:
    break;
  }
  return {{{0, 1, 0}, {1, 1, 0}, {1, 0, 0}, {0, 0, 0}}};
}

// A quad with a whole picture, or a part of its width, on it.
void addPicture(Mesh &m, const std::array<glm::vec3, 4> &at, int material,
                float left = 0, float right = 1) {
  const auto first = static_cast<uint32_t>(m.positions.size());
  for (const glm::vec3 &p : at) m.addVertex(fboToViewer(p));
  const Rgba color = m.materials[size_t(material)].color;
  const Uv uv[4] = {{left, 0}, {right, 0}, {right, 1}, {left, 1}};
  for (const auto &[a, b, c] : {std::array{0, 1, 2}, std::array{0, 2, 3}})
    m.triangles.push_back({{first + a, first + b, first + c},
                           color,
                           material,
                           {uv[a], uv[b], uv[c]}});
}

int addMaterial(Mesh &m, std::string name, std::shared_ptr<Image> picture) {
  const Rgba color = averageColor(*picture);
  m.materials.push_back({std::move(name), color, std::move(picture)});
  return static_cast<int>(m.materials.size()) - 1;
}

// The view outside: the picture on a wide cylinder around the room, a pixel as
// high as it is wide. Above and below it goes on in the colour of its edges.
void addOutside(Mesh &m, const std::shared_ptr<Image> &picture,
                const glm::vec2 &middle) {
  constexpr float kRadius = 60, kEye = 0.6f;
  constexpr int kSides = 64;
  constexpr float kTurn = 2 * std::numbers::pi_v<float>;
  const int material = addMaterial(m, "outside", picture);
  const float half =
      kRadius * kTurn / float(picture->width) * float(picture->height) / 2;
  const auto rim = [&](int i, float z) {
    const float a = kTurn * float(i) / kSides; // clockwise
    return glm::vec3(middle + kRadius * glm::vec2(std::sin(a), std::cos(a)), z);
  };
  const auto edge = [&](int row) {
    Image line(picture->width, 1);
    std::copy_n(picture->pixel(0, row), size_t(picture->width) * 4,
                line.pixel(0, 0));
    return averageColor(line);
  };
  const float top = kEye + half, bottom = kEye - half;
  const Rgba above = edge(0), below = edge(picture->height - 1);
  for (int i = 0; i < kSides; ++i) {
    addPicture(
        m, {rim(i, top), rim(i + 1, top), rim(i + 1, bottom), rim(i, bottom)},
        material, float(i) / kSides, float(i + 1) / kSides);
    for (const auto &[z, color] : {std::pair(top, above), {bottom, below}}) {
      const std::array<uint32_t, 3> cap{
          m.addVertex(fboToViewer({middle, z})),
          m.addVertex(fboToViewer(rim(i, z))),
          m.addVertex(fboToViewer(rim(i + 1, z)))};
      m.addPolygon(cap, color);
    }
  }
}

} // namespace

FboScene parseFboScene(ByteView d) {
  FboScene s;
  s.start = readFixes(d, 0);
  s.heading = readAngle(d, 16); // the last of three
  const int cubes = readU16(d, 18);
  size_t at = 20;
  if (cubes == 0 || cubes > kMaxCubes)
    throw FormatError("an FBO of " + std::to_string(cubes) + " cubes");
  for (int i = 0; i < cubes; ++i) {
    FboCube c;
    c.x = readI32(d, at);
    c.y = readI32(d, at + 4);
    c.z = readI32(d, at + 8);
    constexpr int kFar = 1000;
    for (const int v : {c.x, c.y, c.z})
      if (v < -kFar || v > kFar) throw FormatError("an FBO's cube is far off");
    const int walls = readU16(d, at + 12);
    at += 14;
    for (int w = 0; w < walls; ++w, at += 6) {
      const int side = readU16(d, at);
      if (side > FboWall::Floor)
        throw FormatError("an FBO's wall on side " + std::to_string(side));
      c.walls.push_back({static_cast<FboWall::Side>(side),
                         readU16(d, at + 2) != 0, readU16(d, at + 4)});
    }
    if (readU16(d, at) != 0) throw FormatError("objects in an FBO's cube");
    at += 2;
    s.cubes.push_back(std::move(c));
  }
  at += 8; // a size for objects that no room has
  for (int i = 0; i < kMaxObjects; ++i, at += kObjectBytes) {
    if (readU16(d, at) == kLastObject) break;
    const ByteView o = subspan(d, at, kObjectBytes);
    FboObject object;
    object.group = o[2];
    object.model = static_cast<uint16_t>(readU32(o, 3));
    // The byte at 7 is the action, but the game goes by the place.
    object.position = readFixes(o, 8);
    object.heading = readAngle(o, 20);
    object.lit = o[22] != 0;
    object.clickable = o[25] != 0;
    object.turns = o[26] != 0;
    object.scale = readFix(o, 27);
    if (object.scale <= 0) object.scale = 1;
    s.objects.push_back(object);
  }
  return s;
}

FboAction fboAction(size_t place) {
  using Kind = FboAction::Kind;
  switch (place) {
  case 0:
    return {Kind::Map};
  case 1:
    return {Kind::Hoops};
  case 2:
    return {Kind::Lessons};
  case 3:
    return {Kind::Logbook};
  case 4:
  case 5:
  case 6:
  case 7:
  case 8:
    return {Kind::Aircraft, kAllAircraft[place - 4]};
  case 9:
  case 13: // Dinan has a second exit
    return {Kind::Quit};
  case 10:
    return {Kind::Options};
  case 11:
    return {Kind::Drink};
  case 12:
    return {Kind::Credits};
  default:
    return {};
  }
}

std::string fboFileName(int area) {
  char name[32];
  std::snprintf(name, sizeof name, "FBO%02oRES.RES",
                static_cast<unsigned>(area));
  return name;
}

FboRoom loadFboRoom(const GameFiles &files, int area) {
  const ResFile file = files.openRes(fboFileName(area));
  FboRoom room;
  room.scene = parseFboScene(resource(file, kScene));
  const Palette palette = decodePalette(resource(file, kPalette));
  for (const FboCube &c : room.scene.cubes)
    for (const FboWall &w : c.walls) {
      // On both kinds of wall, it has the holes.
      std::shared_ptr<Image> &picture = room.textures[w.texture];
      if (picture && !w.seeThrough) continue;
      const IndexedImage indexed = decodeLgBitmap(resource(file, w.texture));
      picture = std::make_shared<Image>(toRgba(indexed, palette));
      if (!w.seeThrough) continue;
      for (size_t i = 0; i < indexed.pixels.size(); ++i)
        if (indexed.pixels[i] == 0) picture->rgba[4 * i + 3] = 0;
    }
  if (files.find(kOutsideFile)) {
    const ResFile outside = files.openRes(kOutsideFile);
    const auto id = static_cast<uint16_t>(kFirstOutside + 2 * area);
    if (outside.find(id))
      room.outside = std::make_shared<Image>(
          toRgba(decodeLgBitmap(resource(outside, id)),
                 decodePalette(resource(outside, uint16_t(id + 1)))));
  }
  return room;
}

const Mesh *FboRoom::ownModel(size_t place) const {
  const auto it = anchors.find(place);
  return it == anchors.end() || it->second.mesh.triangles.empty()
             ? nullptr
             : &it->second.mesh;
}

Mesh fboRoomMesh(const FboRoom &room, bool outside) {
  if (room.scene.cubes.empty()) return room.painted;
  Mesh m;
  m.name = "FBO";
  std::map<uint16_t, int> materials;
  glm::vec2 middle(0.f);
  for (const FboCube &c : room.scene.cubes) {
    middle += glm::vec2(c.x, c.y) + 0.5f;
    for (const FboWall &w : c.walls) {
      const auto [it, added] = materials.try_emplace(w.texture);
      if (added)
        it->second = addMaterial(m, "wall " + std::to_string(w.texture),
                                 room.textures.at(w.texture));
      auto at = corners(w.side);
      for (glm::vec3 &p : at) p += glm::vec3(c.x, c.y, c.z);
      addPicture(m, at, it->second);
    }
  }
  if (outside && room.outside)
    addOutside(m, room.outside, middle / float(room.scene.cubes.size()));
  return m;
}

void tidyFboScene(FboScene &s, int area, std::span<const Bounds> bounds) {
  constexpr size_t kMachine = 11;
  if (s.objects.size() > kMachine &&
      fboAction(kMachine).kind == FboAction::Kind::Drink) {
    FboObject &machine = s.objects[kMachine];
    constexpr float kPi = std::numbers::pi_v<float>;
    if (area == 2) { // out of the wall behind the table, to the free corner
      machine.position.x = 2.845f;
      machine.position.y = 0.31f;
      machine.heading = kPi / 2;
    } else if (area == 3) { // its front was level with the wall
      machine.position.y = 1.845f;
    }
    machine.clickable = true;
  }

  // The airplanes, on what is under them.
  constexpr float kNear = 0.1f;
  const size_t count = std::min(s.objects.size(), bounds.size());
  for (size_t i = 0; i < count; ++i) {
    if (fboAction(i).kind != FboAction::Kind::Aircraft || !bounds[i].valid())
      continue;
    FboObject &plane = s.objects[i];
    const float bottom = plane.position.z + bounds[i].min.y * plane.scale;
    for (size_t j = 0; j < count; ++j) {
      if (fboAction(j).kind == FboAction::Kind::Aircraft || !bounds[j].valid())
        continue;
      const FboObject &table = s.objects[j];
      const float top = table.position.z + bounds[j].max.y * table.scale;
      const glm::vec3 on(glm::inverse(fboObjectMatrix(table)) *
                         glm::vec4(fboToViewer(plane.position), 1.f));
      if (std::abs(top - bottom) > kNear || on.x < bounds[j].min.x ||
          on.x > bounds[j].max.x || on.z < bounds[j].min.z ||
          on.z > bounds[j].max.z)
        continue;
      plane.position.z += top - bottom;
      break;
    }
  }
}

const char *fboPlaceName(size_t place) {
  static constexpr const char *kNames[kFboPlaces] = {
      "map",    "hoops", "lessons", "logbook", "extra", "decathlon", "pitts",
      "sukhoi", "grob",  "exit",    "options", "drink", "credits"};
  return place < kFboPlaces ? kNames[place] : "";
}

namespace {

// From a model's heading to where its front points, as the game's rooms have
// them along their walls. An airplane's front is its nose.
float modelFront(size_t place) {
  constexpr float kQuarter = std::numbers::pi_v<float> / 2;
  switch (fboAction(place).kind) {
  case FboAction::Kind::Hoops:
  case FboAction::Kind::Logbook:
    return 2 * kQuarter;
  case FboAction::Kind::Lessons:
  case FboAction::Kind::Aircraft:
    return kQuarter;
  case FboAction::Kind::Quit:
    return -kQuarter;
  default:
    return 0;
  }
}

// The others stand.
bool hangs(size_t place) {
  switch (fboAction(place).kind) {
  case FboAction::Kind::Hoops:
  case FboAction::Kind::Lessons:
  case FboAction::Kind::Logbook:
  case FboAction::Kind::Quit:
  case FboAction::Kind::Options:
    return true;
  default:
    return false;
  }
}

glm::vec2 ahead(float heading) {
  return {-std::sin(heading), std::cos(heading)};
}

} // namespace

void furnishFbo(FboRoom &room, const FboScene *usual) {
  room.scene.objects.assign(kFboPlaces, {});
  for (size_t i = 0; i < kFboPlaces; ++i) {
    FboObject &o = room.scene.objects[i];
    const auto it = room.anchors.find(i);
    const bool own =
        it != room.anchors.end() && !it->second.mesh.triangles.empty();
    const bool theirs = usual && i < usual->objects.size();
    if (it == room.anchors.end() || (!own && !theirs)) {
      o.missing = true;
      continue;
    }
    if (theirs) o = usual->objects[i];
    const FboAnchor &a = it->second;
    o.position = a.position;
    o.heading = a.heading;
    if (own) {
      o.model = 0;
      o.scale = 1;
      o.lit = a.lit;
      o.turns = fboAction(i).kind == FboAction::Kind::Aircraft ||
                fboAction(i).kind == FboAction::Kind::Map;
    } else {
      o.heading -= modelFront(i);
      o.scale *= a.scale;
    }
    o.clickable = true;
  }
}

void placeOnAnchors(FboRoom &room, std::span<const Bounds> bounds) {
  for (const auto &[place, anchor] : room.anchors) {
    if (place >= room.scene.objects.size() || place >= bounds.size() ||
        !bounds[place].valid() || !anchor.mesh.triangles.empty())
      continue;
    FboObject &o = room.scene.objects[place];
    if (o.missing) continue;
    const Bounds &b = bounds[place];
    if (!hangs(place)) {
      o.position.z = anchor.position.z - b.min.y * o.scale;
      continue;
    }
    // Its back, just before the wall.
    constexpr float kGap = 0.002f;
    const glm::vec2 front = ahead(anchor.heading);
    const glm::mat4 turned = fboObjectMatrix(o);
    const glm::vec3 at = fboToViewer(o.position),
                    out = fboToViewer(glm::vec3(front, 0.f));
    float back = 0;
    for (int k = 0; k < 8; ++k) {
      const glm::vec3 corner(k & 1 ? b.max.x : b.min.x,
                             k & 2 ? b.max.y : b.min.y,
                             k & 4 ? b.max.z : b.min.z);
      back = std::min(
          back, glm::dot(glm::vec3(turned * glm::vec4(corner, 1.f)) - at, out));
    }
    o.position += glm::vec3(front * (kGap - back), 0.f);
  }
}

float fboFront(const FboScene &scene) {
  std::array<int, 4> seen{};
  for (const FboCube &c : scene.cubes)
    for (const FboWall &w : c.walls)
      if (w.seeThrough && w.side <= FboWall::West) ++seen[w.side];
  constexpr float kPi = std::numbers::pi_v<float>;
  switch (std::max_element(seen.begin(), seen.end()) - seen.begin()) {
  case FboWall::South:
    return kPi;
  case FboWall::East:
    return -kPi / 2;
  case FboWall::West:
    return kPi / 2;
  default:
    return 0;
  }
}

FboExtent fboExtent(const FboRoom &room) {
  Bounds b; // in the scene's axes
  for (const FboCube &c : room.scene.cubes) {
    b.extend(glm::vec3(c.x, c.y, c.z));
    b.extend(glm::vec3(c.x + 1, c.y + 1, c.z + 1));
  }
  for (const Mesh *m : {&room.painted, &room.lit})
    for (const glm::vec3 &p : m->positions) b.extend(glm::vec3(p.z, p.x, p.y));
  if (!b.valid()) return {};
  FboExtent e;
  if (!room.scene.cubes.empty()) // the floor is at 0
    e.middle = {b.center().x, b.center().y, 0.f};
  else
    e.middle.z = room.scene.start.z - kFboEye;
  e.radius = b.radius();
  return e;
}

glm::mat4 fboInArea(const FboRoom &room, const TerrainArea &area,
                    const FboPlace &place) {
  const FboExtent extent = fboExtent(room);
  const float metre = area.tileSize / TerrainOptions::kGameTileSize;
  // The scene's north and east, so that its front points where it should.
  const float turn =
      std::atan2(-place.front.x, place.front.y) - fboFront(room.scene);
  const glm::vec2 north = ahead(turn), east(north.y, -north.x);

  glm::vec3 at = gameToArea(area, glm::vec3(place.position, 0.f));
  // Not of a whole field for a large model with its surroundings.
  constexpr int kSteps = 4;
  const float reach = std::min(extent.radius * kFboUnit, 15.f) * metre;
  float ground = 0;
  bool found = false;
  for (int j = -kSteps; j <= kSteps; ++j)
    for (int i = -kSteps; i <= kSteps; ++i)
      if (const auto h =
              area.heightAtMirrored(at.x + reach * float(i) / kSteps,
                                    at.z + reach * float(j) / kSteps)) {
        ground = found ? std::max(ground, *h) : *h;
        found = true;
      }
  at.y = ground + place.height * metre;

  const float unit = kFboUnit * metre;
  glm::mat4 m(1.f); // the viewer's axes are north, up and east
  m[0] = glm::vec4(gameDirection(glm::vec3(north, 0.f)) * unit, 0.f);
  m[1] = glm::vec4(0.f, unit, 0.f, 0.f);
  m[2] = glm::vec4(gameDirection(glm::vec3(east, 0.f)) * unit, 0.f);
  m[3] = glm::vec4(at, 1.f);
  return m * glm::translate(glm::mat4(1.f), -fboToViewer(extent.middle));
}

void removeDoubles(Mesh &m) {
  using Corners = std::array<std::array<float, 3>, 3>;
  const auto corners = [&](const Triangle &t) {
    Corners c;
    for (size_t k = 0; k < 3; ++k) {
      const glm::vec3 &p = m.positions.at(t.v[k]);
      c[k] = {p.x, p.y, p.z};
    }
    std::sort(c.begin(), c.end());
    return c;
  };
  const auto hasPicture = [](const Triangle &t) {
    const Uv a = t.uv[1] - t.uv[0], b = t.uv[2] - t.uv[0];
    return t.material >= 0 && std::abs(a.x * b.y - a.y * b.x) > 1e-6f;
  };
  std::set<Corners> proper;
  for (const Triangle &t : m.triangles)
    if (hasPicture(t)) proper.insert(corners(t));
  std::erase_if(m.triangles, [&](const Triangle &t) {
    return t.material >= 0 && !hasPicture(t) && proper.count(corners(t));
  });
}

glm::mat4 fboObjectMatrix(const FboObject &o, float turned) {
  const glm::mat4 at = glm::translate(glm::mat4(1.f), fboToViewer(o.position));
  return glm::scale(glm::rotate(at, o.heading + turned, glm::vec3(0, 1, 0)),
                    glm::vec3(o.scale));
}

} // namespace fu
