// Custom areas: the made-up one in fixtures/areas (make_area.py), whole,
// unpacked and damaged.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>

#include <glm/glm.hpp>

#include "fu/CustomAreas.h"
#include "fu/FindGame.h"
#include "fu/FuRecording.h"

using namespace fu;
namespace fs = std::filesystem;

namespace {

int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,    \
                   #cond);                                                     \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

const fs::path kAreas = fs::path(FUVIEW_FIXTURE_DIR) / "areas";

// What it throws, or nothing.
std::string error(const std::function<void()> &f) {
  try {
    f();
  } catch (const FormatError &e) {
    return e.what();
  }
  return "";
}
bool contains(const std::string &s, const std::string &part) {
  return s.find(part) != std::string::npos;
}

// An empty folder that goes away again.
struct Folder {
  fs::path path = fs::temp_directory_path() / "fuview_area_tests";
  Folder() {
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~Folder() { fs::remove_all(path); }
};

const ConfigValues kConf = parseConfig("format = 1\n"
                                       "name = Boulder\n"
                                       "columns = 39\n"
                                       "rows = 18\n"
                                       "photo.pixels = 256\n"
                                       "height.base = 1500\n"
                                       "height.step = 0.1\n");
ConfigValues with(ConfigValues v, const std::string &key,
                  const std::string &value) {
  v[key] = value;
  return v;
}

void testInfo() {
  const areas::AreaInfo a = areas::parseAreaInfo(kConf);
  CHECK(a.name == "Boulder" && a.displayName() == "Boulder");
  CHECK(a.columns == 39 && a.rows == 18 && a.photoPixels == 256);
  CHECK(!a.airfield && !a.position && a.credit.empty());

  const auto refused = [](const std::string &key, const std::string &value) {
    return contains(
        error([&] { areas::parseAreaInfo(with(kConf, key, value)); }), key);
  };
  CHECK(refused("format", "2"));
  CHECK(refused("name", ""));
  CHECK(refused("columns", "0"));
  CHECK(refused("columns", "1.5"));
  CHECK(refused("rows", "1000000"));
  CHECK(refused("photo.pixels", "100"));
  CHECK(refused("height.base", "high"));
  CHECK(refused("height.base", "1 2"));
  CHECK(refused("height.step", "0"));
  CHECK(refused("airfield", "105 40"));
  CHECK(refused("sun", "150"));
  CHECK(refused("sun", "400 30"));
  CHECK(refused("sun", "150 0"));
  CHECK(refused("map.offset", "5"));
  CHECK(refused("map.offset", "5 -500"));
  // Start positions come in a pair, inside the area, with the elevation.
  ConfigValues field = with(kConf, "start.taxiway", "24691 -3107 2 0");
  CHECK(contains(error([&] { areas::parseAreaInfo(field); }), "elevation"));
  field["elevation.feet"] = "5288";
  CHECK(contains(error([&] { areas::parseAreaInfo(field); }), "start.runway"));
  field["start.runway"] = "25939 3107 -1 0"; // north of it
  CHECK(contains(error([&] { areas::parseAreaInfo(field); }), "outside"));
  field["start.runway"] = "25939 -3107 -1 0";
  const areas::AreaInfo b = areas::parseAreaInfo(field);
  CHECK(b.airfield && b.airfield->elevationFeet == 5288);
  CHECK(b.airfield->starts[0].headingX == 1); // a unit vector
  // The FBO: 40 m beside the taxiway if that is far enough from the runway,
  // here 100 m from the runway, to its left, as nothing says which side.
  const FboPlace beside = areas::fboPlace(b);
  CHECK(!b.fbo && glm::distance(beside.position, {24691, -3207}) < 0.01f);
  CHECK(glm::distance(beside.front, {0, 1}) < 1e-5f && beside.height == 0);
  field["start.taxiway"] = "24691 -3187 2 0"; // 80 m south
  CHECK(glm::distance(areas::fboPlace(areas::parseAreaInfo(field)).position,
                      {24691, -3227}) < 0.01f);
  // Or where it says, or in the middle.
  CHECK(refused("fbo", "100 -100 1"));
  CHECK(refused("fbo", "100 100 1 0"));
  CHECK(refused("fbo", "100 -100 0 0"));
  CHECK(refused("fbo.height", "3"));
  field["fbo"] = "200 -300 0 -5";
  field["fbo.height"] = "3.5";
  CHECK(areas::fboPlace(areas::parseAreaInfo(field)) ==
        (FboPlace{{200, -300}, {0, -1}, 3.5f}));
  field["fbo.height"] = "-1";
  CHECK(contains(error([&] { areas::parseAreaInfo(field); }), "fbo.height"));
  CHECK(areas::fboPlace(a).position == glm::vec2(39 * 384, -18 * 384));
}

void testLoad(const areas::AreaInfo &info) {
  CHECK(info.id == "madeup" && info.displayName() == "Madeup, Nowhere");
  CHECK(info.credit == "nobody; made up" && info.season == "summer");
  CHECK(info.position && info.position->x == 40);
  CHECK(info.mapOffset == glm::ivec2(5, -10));
  const auto sign = areas::readMapPicture(info);
  CHECK(sign && sign->width == 32 && sign->height == 24);
  CHECK(sign->pixel(0, 0)[3] == 0 && sign->pixel(16, 12)[3] == 255);
  CHECK(sign->pixel(16, 12)[1] == 160);
  const LoadedArea a = areas::loadArea(info);
  // The lake, 768 m to 1152 m east and 192 m to 384 m south.
  CHECK(a.lakes.at(770, -200) && a.lakes.at(1150, -380));
  CHECK(!a.lakes.at(766, -200) && !a.lakes.at(1154, -380));
  CHECK(!a.lakes.at(900, -190) && !a.lakes.at(900, -386));
  CHECK(!a.lakes.at(-1, -200) && !a.lakes.at(900, 1) && !a.lakes.at(9000, -9));
  CHECK(!WaterMask().at(0, 0));
  CHECK(a.sunDirection); // in the east, 30 degrees up
  CHECK(glm::dot(*a.sunDirection, glm::vec3(0.8660254f, 0.5f, 0)) > 0.99999f);
  const TerrainArea &t = *a.terrain;
  CHECK(t.name == "Madeup, Nowhere" && t.columns == 2 && t.rows == 1);
  CHECK(t.tiles.size() == 2 && t.lodCount() == 5);
  CHECK(t.index == -1 && t.location == -1 && t.airfieldTile == 1);
  CHECK(t.gameHeightScale() == 1);
  // 1500 + 0.1 * 1000 at the west edge, 0.5 m more every 12 m.
  const auto near = [](std::optional<float> h, float want) {
    return h && std::abs(*h - want) < 0.01f;
  };
  CHECK(near(t.heightAt(-768, -300), 1600.f));
  CHECK(near(t.heightAt(0, -300), 1632.f));
  CHECK(near(t.heightAt(767.99f, -300), 1664.f));
  CHECK(near(t.heightAt(100, 0), 1620.f));
  CHECK(a.highestGround == 1664);
  // By tile: the west one's east edge is halfway up; outside is the nearest.
  CHECK(near(t.highestAround(-100, 0, 0), 1632.f));
  CHECK(near(t.highestAround(100, 0, 0), 1664.f));
  CHECK(near(t.highestAround(-100, 0, 1), 1664.f));
  CHECK(near(t.highestAround(-9000, 9000, 0), 1632.f));
  // A demo over it that would fly into the slope is lifted over it.
  {
    Recording demo;
    demo.name = "DEMO.99";
    demo.samples.resize(2);
    demo.samples[1].position.x = 1400;
    const Recording placed =
        placedDemo(demo, t, false, 1000, 100, {10, -300, 0});
    CHECK(near(placed.samples[1].position.z, 1600 + 1410 * 0.5f / 12 + 100));
  }
  // It reads the field's elevation on the taxiway.
  CHECK(a.airfield && t.altimeter);
  CHECK(std::abs(t.altimeter->feet(1620.f) - 5000) < 0.1f);
  // Red in the west and blue in the east, at every level.
  for (int lod = 0; lod < 5; ++lod) {
    const Image &west = *t.tiles[0].levels[lod].texture,
                &east = *t.tiles[1].levels[lod].texture;
    CHECK(west.width == 64 >> lod && west.height == 64 >> lod);
    CHECK(west.pixel(1, 1)[0] > 180 && west.pixel(1, 1)[2] < 60);
    CHECK(east.pixel(1, 1)[0] < 60 && east.pixel(1, 1)[2] > 180);
  }
}

void testFind() {
  std::vector<std::string> problems;
  const auto all = areas::findAreas({kAreas}, &problems);
  CHECK(all.size() == 1 && problems.empty());
  const auto one = areas::findArea({kAreas}, "MadeUp");
  CHECK(one.has_value());
  if (one) testLoad(*one);
  CHECK(!areas::findArea({kAreas}, "sedona"));
  CHECK(areas::findAreas({kAreas / "nowhere"}, &problems).empty());
  CHECK(problems.empty());
}

// In several folders, beside other files, and through links.
void testFolders() {
  const Folder folder;
  const fs::path here = folder.path / "here", usual = folder.path / "usual";
  fs::create_directories(here / "a folder");
  fs::create_directories(usual);
  const fs::path zip = kAreas / "madeup.zip";
  std::vector<std::string> problems;
  const auto ids = [&] {
    problems.clear();
    std::string out;
    for (const auto &a : areas::findAreas({here, usual}, &problems))
      out += a.id + " ";
    return out;
  };

  // Another zip file, here an empty one, is none of ours.
  Bytes empty(22);
  std::copy_n("PK\5\6", 4, empty.begin());
  writeFile((here / "other.zip").string(), empty);
  CHECK(ids() == "" && problems.empty());
  CHECK(!areas::findArea({here}, "other"));

  // The first folder's goes, unless it can't be read.
  fs::copy_file(zip, usual / "madeup.zip");
  CHECK(ids() == "madeup " && problems.empty());
  fs::copy_file(zip, here / "MadeUp.zip");
  CHECK(ids() == "MadeUp " && problems.size() == 1);
  CHECK(areas::findArea({here, usual}, "madeup")->path == here / "MadeUp.zip");
  writeFile((here / "MadeUp.zip").string(), Bytes{1, 2, 3});
  CHECK(ids() == "madeup " && problems.size() == 1);
  CHECK(areas::findArea({here, usual}, "madeup")->path == usual / "madeup.zip");
  fs::remove(here / "MadeUp.zip");

#ifndef _WIN32
  // A link to the one in the other folder: the same area, once.
  fs::create_symlink("../usual/madeup.zip", here / "madeup.zip");
  CHECK(ids() == "madeup " && problems.empty());
  const auto linked = areas::findArea({here}, "madeup");
  CHECK(linked && areas::loadArea(*linked).terrain->tiles.size() == 2);
  fs::remove(here / "madeup.zip");
  fs::remove(usual / "madeup.zip");
  // One without the ending, one to a folder, and one to nothing.
  fs::create_symlink(zip, here / "link");
  CHECK(ids() == "link " && problems.empty());
  fs::remove(here / "link");
  fs::create_directory_symlink(FUVIEW_UNPACKED_AREA, here / "unpacked");
  CHECK(ids() == "unpacked " && problems.empty());
  fs::create_symlink("nowhere.zip", here / "broken.zip");
  CHECK(ids() == "unpacked " && problems.size() == 1);
  CHECK(contains(problems.at(0), "broken.zip"));
#endif
}

void testListing() {
  const Folder folder;
  const fs::path zip = kAreas / "madeup.zip";
  std::vector<std::string> problems;
  const auto list = [&] {
    problems.clear();
    const auto found = areas::findAreas({folder.path}, &problems);
    return areas::listing({folder.path}, found, problems);
  };
  CHECK(contains(list(), folder.path.string()) && contains(list(), "none"));
  const fs::path one = folder.path / "one.zip", two = folder.path / "two.zip";
  fs::copy_file(zip, one);
  CHECK(contains(list(), "Madeup, Nowhere: " + one.string() + "\n"));
  CHECK(!contains(list(), "warning"));
  fs::copy_file(zip, two);
  CHECK(contains(list(), "warning: 2 areas are called \"Madeup, Nowhere\": "));
  CHECK(contains(list(), two.string()));
  writeFile(two.string(), Bytes{1, 2, 3});
  CHECK(contains(list(), "left out: " + two.string()));
  CHECK(!contains(list(), "2 areas"));
#ifndef _WIN32
  fs::remove(two);
  fs::rename(one, folder.path / "real.zip");
  fs::create_symlink("real.zip", one);
  CHECK(contains(list(), one.string() + " -> " +
                             fs::canonical(folder.path / "real.zip").string()));
#endif
}

// Where they are looked for.
void testAreaFolders() {
  const Folder folder;
  CHECK(areas::areaFolders("x") == std::vector<fs::path>{"x"});
  const fs::path before = fs::current_path();
  fs::current_path(folder.path);
  const auto all = areas::areaFolders();
  fs::current_path(before);
  CHECK(all.size() >= 2 && fs::equivalent(all.at(0), folder.path));
  const auto own = programFolders();
  CHECK(!own.empty() && std::count(all.begin(), all.end(), own.back()) == 1);
  // Started in the program's own folder: once.
  fs::current_path(own.back());
  CHECK(areas::areaFolders().size() == all.size() - 1);
  fs::current_path(before);
}

void testDamaged() {
  const Folder folder;
  const Bytes good = readFile((kAreas / "madeup.zip").string());
  const fs::path file = folder.path / "madeup.zip";
  std::vector<std::string> problems;

  // Cut short: not even in the list.
  writeFile(file.string(), ByteView(good).first(good.size() - 30));
  CHECK(areas::findAreas({folder.path}, &problems).empty());
  CHECK(problems.size() == 1 && contains(problems[0], "madeup.zip"));
  CHECK(contains(error([&] { areas::findArea({folder.path}, "madeup"); }),
                 "not a zip file"));
  writeFile(file.string(), Bytes{});
  CHECK(!error([&] { areas::findArea({folder.path}, "madeup"); }).empty());

  // Whichever byte is wrong, it says so or loads as before.
  for (size_t i = 0; i < good.size(); i += 7) {
    Bytes bad = good;
    bad[i] ^= 0x55;
    writeFile(file.string(), bad);
    error([&] {
      if (const auto a = areas::findArea({folder.path}, "madeup")) {
        CHECK(areas::loadArea(*a).terrain->tiles.size() == 2);
        if (const auto sign = areas::readMapPicture(*a))
          CHECK(sign->width == 32);
      }
    });
  }
}

void testFolder() {
  // Without the zip: a photo of the wrong size, and none.
  const Folder folder;
  const fs::path area = folder.path / "mine";
  fs::create_directories(area);
  std::ofstream(area / "area.conf") << "format = 1\nname = Mine\ncolumns = 1\n"
                                       "rows = 1\nphoto.pixels = 32\n"
                                       "height.base = 0\nheight.step = 1\n";
  const auto mine = areas::findArea({folder.path}, "mine");
  CHECK(mine && mine->name == "Mine");
  if (!mine) return;
  CHECK(contains(error([&] { areas::loadArea(*mine); }), "no heights.png"));
  // The loading picture: none, one, not a picture.
  CHECK(!areas::readLoadingPicture(*mine));
  Image greetings(80, 60);
  greetings.pixel(79, 59)[1] = 200;
  writePng(greetings, (area / "loading.png").string());
  const auto shown = areas::readLoadingPicture(*mine);
  CHECK(shown && shown->width == 80 && shown->height == 60);
  CHECK(shown && shown->pixel(79, 59)[1] == 200);
  writePng(Image(4097, 1), (area / "loading.png").string());
  CHECK(contains(error([&] { areas::readLoadingPicture(*mine); }), "larger"));
  writeFile((area / "loading.png").string(), Bytes{1, 2, 3});
  CHECK(contains(error([&] { areas::readLoadingPicture(*mine); }),
                 "loading.png"));
  writePng(Image(65, 65), (area / "heights.png").string());
  CHECK(contains(error([&] { areas::loadArea(*mine); }), "16-bit"));
}

// A tow plane's flight, in the area unpacked: one that fits, and others.
void testTowplane() {
  const Folder folder;
  const fs::path area = folder.path / "madeup";
  fs::copy(FUVIEW_UNPACKED_AREA, area);
  const auto load = [&](const std::function<void(Recording &)> &change) {
    Recording r;
    r.aircraft = Aircraft::Decathlon;
    r.area = Recording::kOtherArea;
    r.width = 12;
    r.depth = 6;
    for (int i = 0; i < 60; ++i) { // 30 m ahead of the glider, then west
      RecordingSample s;
      s.time = static_cast<float>(i);
      s.position = {1170 - 20 * i, -384, 1};
      s.axes = {glm::vec3(0, 1, 0), glm::vec3(-1, 0, 0), glm::vec3(0, 0, 1)};
      r.samples.push_back(s);
    }
    const LoadedArea bare = [&] {
      fs::remove(area / "towplane.rec");
      return areas::loadArea(areas::findArea({folder.path}, "madeup").value());
    }();
    CHECK(!bare.towplane);
    const glm::vec3 p = gameToArea(*bare.terrain, r.samples[0].position);
    for (RecordingSample &s : r.samples)
      s.position.z += bare.terrain->heightAt(p.x, p.z).value_or(-1e4f);
    change(r);
    writeFile((area / "towplane.rec").string(), r.write());
    return areas::loadArea(areas::findArea({folder.path}, "madeup").value());
  };
  const LoadedArea good = load([](Recording &) {});
  CHECK(good.towplane && good.towplane->name == "madeup-towplane.rec");
  CHECK(good.towplane && good.towplane->isNamedAfter("madeup"));
  CHECK(good.towplane && good.towplane->samples.size() == 60);
  const auto refused = [&](const std::string &why,
                           const std::function<void(Recording &)> &change) {
    return contains(error([&] { load(change); }), why);
  };
  CHECK(refused("other terrain", [](Recording &r) { r.area = 2; }));
  CHECK(refused("other terrain", [](Recording &r) { r.width = 18; }));
  CHECK(
      refused("the glider", [](Recording &r) { r.aircraft = Aircraft::Grob; }));
  CHECK(refused("130 m from", [](Recording &r) {
    for (RecordingSample &s : r.samples) s.position.x -= 100;
  }));
  CHECK(refused("51 m over the ground", [](Recording &r) {
    for (RecordingSample &s : r.samples) s.position.z += 50;
  }));
  writeFile((area / "towplane.rec").string(), Bytes{1, 2, 3});
  const auto info = areas::findArea({folder.path}, "madeup");
  CHECK(info && info->towplane);
  CHECK(contains(error([&] { areas::readTowplane(*info); }), "towplane.rec"));
}

// The plain room of make_fbo.py: 8 x 6 m, a window to the north, a table.
void testFbo() {
  const Folder folder;
  areas::AreaInfo info;
  info.path = folder.path;
  info.name = "Mine";
  CHECK(!areas::loadFbo(info));
  const Bytes good =
      readFile((fs::path(FUVIEW_FIXTURE_DIR) / "fbo.glb").string());
  const fs::path file = folder.path / "fbo.glb";
  writeFile(file.string(), good);
  const auto room = areas::loadFbo(info);
  CHECK(room.has_value());
  if (!room) return;
  const auto near = [](const glm::vec3 &a, const glm::vec3 &b) {
    return glm::distance(a, b) < 1e-3f;
  };
  // 1.5 m east and south, looking 20 degrees west of north; in units.
  CHECK(near(room->scene.start, {1.5f / kFboUnit, -1.5f / kFboUnit, kFboEye}));
  CHECK(std::abs(room->scene.heading - glm::radians(20.f)) < 1e-4f);
  CHECK(room->anchors.size() == kFboPlaces && room->scene.cubes.empty());
  const FboAnchor &lessons = room->anchors.at(2); // on the west wall
  CHECK(near(lessons.position,
             {-4 / kFboUnit, -1.5f / kFboUnit, 1.6f / kFboUnit}));
  CHECK(std::abs(lessons.heading + glm::radians(90.f)) < 1e-4f); // to the east
  CHECK(std::abs(lessons.scale - 1) < 1e-4f && !room->ownModel(2));
  // Floor 1, ceiling and walls 6, the pane 1, the table 5 squares; the pane is
  // solid, but not to be seen.
  CHECK(room->scene.solid.size() == 2 * 13);
  CHECK(room->painted.triangles.size() + room->lit.triangles.size() == 2 * 12);
  bool repeats = false;
  for (const Mesh *m : {&room->painted, &room->lit})
    for (const Material &k : m->materials) repeats |= k.texture && k.repeats;
  CHECK(repeats);
  CHECK(near(fboExtent(*room).middle, glm::vec3(0)));

  // Whichever byte is wrong, it says so or loads.
  for (size_t i = 0; i < good.size(); i += 3) {
    Bytes bad = good;
    bad[i] ^= 0x15;
    writeFile(file.string(), bad);
    error([&] { areas::loadFbo(info); });
  }
  for (size_t n = 0; n < good.size(); n += 97) {
    writeFile(file.string(), ByteView(good).first(n));
    CHECK(contains(error([&] { areas::loadFbo(info); }), "fbo.glb"));
  }
}

// fbo.gltf with its numbers in a file beside it: one triangle, 2.7 m long
// sides, and `nodes` and `more` as given.
void testGltf() {
  const Folder folder;
  areas::AreaInfo info;
  info.path = folder.path;
  const float corners[] = {0, 0, 0, 2.7f, 0, 0, 0, 0, -2.7f};
  const auto *raw = reinterpret_cast<const uint8_t *>(corners);
  writeFile((folder.path / "room.bin").string(), ByteView(raw, sizeof corners));
  const auto load = [&](const std::string &nodes, const std::string &more = "",
                        const std::string &uri = "room.bin",
                        const std::string &accessor = "") {
    std::ofstream(folder.path / "fbo.gltf")
        << R"({"asset": {"version": "2.0"}, "buffers": [{"uri": ")" << uri
        << R"(", "byteLength": 36}], "bufferViews": [{"buffer": 0,
              "byteLength": 36}], "accessors": [{"componentType": 5126,
              "type": "VEC3", "count": 3, "bufferView": 0)"
        << accessor << R"(}], "meshes": [{"primitives": [{"attributes":
              {"POSITION": 0}, "material": 0}]}], "materials": [{
              "extensions": {"KHR_materials_unlit": {}}}],
              "extensionsUsed": ["KHR_materials_unlit"], "nodes": [)"
        << nodes << "]" << more << "}";
    return areas::loadFbo(info);
  };
  const auto refused = [&](const std::string &why, const auto &...with) {
    return contains(error([&] { load(with...); }), why);
  };
  const std::string floor = R"({"name": "floor", "mesh": 0},)",
                    start = R"({"name": "fbo_start"})";

  const auto room = load(floor + start);
  CHECK(room && room->painted.triangles.size() == 1);
  CHECK(room->lit.triangles.empty() && room->scene.solid.size() == 1);
  // North is -z: the viewer's x.
  CHECK(room->painted.positions.size() == 3);
  CHECK(glm::distance(room->painted.positions[1], {0, 0, 1}) < 1e-5f);
  CHECK(glm::distance(room->painted.positions[2], {1, 0, 0}) < 1e-5f);

  // An object of its own, twice as large, in the anchor's axes; the invisible
  // mesh is all that is solid then. Blender's ".001" doesn't count.
  const auto own =
      load(floor + start +
           R"(,{"name": "FBO_Exit.001", "translation": [0, 0, -5.4],
           "scale": [2, 2, 2], "children": [3]}, {"name": "sign", "mesh": 0},
          {"name": "fbo_solid", "children": [5, 6]}, {"mesh": 0}, {"mesh": 0})");
  CHECK(own && own->ownModel(9) && !own->ownModel(8));
  CHECK(own->painted.triangles.size() == 1 && own->scene.solid.size() == 2);
  if (own && own->ownModel(9)) {
    const FboAnchor &exit = own->anchors.at(9);
    CHECK(!exit.lit && std::abs(exit.scale - 2) < 1e-4f);
    CHECK(glm::distance(exit.position, {0, 2, 0}) < 1e-4f);
    CHECK(glm::distance(exit.mesh.positions[1], {0, 0, 2}) < 1e-4f);
  }

  CHECK(refused("fbo_start", floor + R"({"name": "start"})"));
  CHECK(refused("walls or floor", start));
  CHECK(refused("two nodes called fbo_map",
                floor + start + R"(,{"name": "fbo_map"},
                                    {"name": "fbo_map.001"})"));
  CHECK(refused("isn't there", start + R"(,{"mesh": 7})"));
  CHECK(refused("two places", floor + start + R"(,{"children": [2, 2]})",
                R"(, "scenes": [{"nodes": [0, 1, 2]}], "scene": 0)"));
  CHECK(
      refused("2700 m", start + R"(,{"mesh": 0, "translation": [1e4, 0, 0]})"));
  CHECK(refused("KHR_draco_mesh_compression", floor + start,
                R"(, "extensionsRequired": ["KHR_draco_mesh_compression"])"));
  CHECK(refused("fbo.gltf", floor + start, "", "../room.bin"));
  CHECK(refused("fbo.gltf", floor + start, "", "none.bin"));
  CHECK(refused("cut short", floor + start, "", "room.bin",
                R"(, "byteOffset": 12)"));
}

} // namespace

int main() {
  testInfo();
  testFind();
  testFolders();
  testListing();
  testAreaFolders();
  testDamaged();
  testTowplane();
  testFolder();
  testFbo();
  testGltf();
  if (failures) {
    std::fprintf(stderr, "%d area test(s) failed\n", failures);
    return 1;
  }
  std::printf("all area tests passed\n");
  return 0;
}
