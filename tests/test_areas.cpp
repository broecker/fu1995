// Custom areas: the made-up one in fixtures/areas (make_area.py), whole,
// unpacked and damaged.

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>

#include <glm/glm.hpp>

#include "fu/CustomAreas.h"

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
  const auto all = areas::findAreas(kAreas, &problems);
  CHECK(all.size() == 1 && problems.empty());
  const auto one = areas::findArea(kAreas, "MadeUp");
  CHECK(one.has_value());
  if (one) testLoad(*one);
  CHECK(!areas::findArea(kAreas, "sedona"));
  CHECK(areas::findAreas(kAreas / "nowhere", &problems).empty());
  CHECK(problems.empty());
}

void testDamaged() {
  const Folder folder;
  const Bytes good = readFile((kAreas / "madeup.zip").string());
  const fs::path file = folder.path / "madeup.zip";
  std::vector<std::string> problems;

  // Cut short: not even in the list.
  writeFile(file.string(), ByteView(good).first(good.size() - 30));
  CHECK(areas::findAreas(folder.path, &problems).empty());
  CHECK(problems.size() == 1 && contains(problems[0], "madeup.zip"));
  CHECK(contains(error([&] { areas::findArea(folder.path, "madeup"); }),
                 "not a zip file"));
  writeFile(file.string(), Bytes{});
  CHECK(!error([&] { areas::findArea(folder.path, "madeup"); }).empty());

  // Whichever byte is wrong, it says so or loads as before.
  for (size_t i = 0; i < good.size(); i += 7) {
    Bytes bad = good;
    bad[i] ^= 0x55;
    writeFile(file.string(), bad);
    error([&] {
      if (const auto a = areas::findArea(folder.path, "madeup")) {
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
  const auto mine = areas::findArea(folder.path, "mine");
  CHECK(mine && mine->name == "Mine");
  if (!mine) return;
  CHECK(contains(error([&] { areas::loadArea(*mine); }), "no heights.png"));
  writePng(Image(65, 65), (area / "heights.png").string());
  CHECK(contains(error([&] { areas::loadArea(*mine); }), "16-bit"));
}

} // namespace

int main() {
  testInfo();
  testFind();
  testDamaged();
  testFolder();
  if (failures) {
    std::fprintf(stderr, "%d area test(s) failed\n", failures);
    return 1;
  }
  std::printf("all area tests passed\n");
  return 0;
}
