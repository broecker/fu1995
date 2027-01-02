// Unit tests for fuview_core. The fixtures in tests/fixtures were produced by
// Looking Glass's original LZW encoder and resource-file writer (see
// tests/fixtures/README.md); the uncompressed inputs are regenerated here with
// the same deterministic generator.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "fu/ConfigFile.h"
#include "fu/FindGame.h"
#include "fu/FuBriefing.h"
#include "fu/FuFlightTrail.h"
#include "fu/FuLayout.h"
#include "fu/FuLessonArrow.h"
#include "fu/FuLessons.h"
#include "fu/FuScreens.h"
#include "fu/FuSmoke.h"
#include "fu/FuStrings.h"
#include "fu/FuThermals.h"
#include "fu/FuWheels.h"
#include "fu/GameData.h"
#include "fu/IsoImage.h"
#include "fu/LeImage.h"
#include "fu/Logbook.h"
#include "fu/LogbookPage.h"
#include "fu/Lzw.h"
#include "fu/MeshIO.h"
#include "fu/PeImage.h"
#include "fu/ResFile.h"

namespace fs = std::filesystem;

namespace fu {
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

std::string fixture(const char *name) {
  return std::string(FUVIEW_FIXTURE_DIR) + "/" + name;
}

// Same LCG as the fixture generator.
struct Lcg {
  uint32_t s;
  uint8_t next() {
    s = s * 1103515245u + 12345u;
    return static_cast<uint8_t>(s >> 16);
  }
};
Bytes genRandom() {
  Lcg g{1};
  Bytes b(60000);
  for (auto &c : b) c = g.next();
  return b;
}
Bytes genRuns() {
  Lcg g{2};
  Bytes b;
  while (b.size() < 100000) {
    uint8_t v = g.next() & 3;
    int len = 1 + g.next() % 200;
    for (int k = 0; k < len && b.size() < 100000; ++k) b.push_back(v);
  }
  return b;
}
Bytes genKwk() {
  Bytes b;
  for (int i = 0; i < 20000; ++i) {
    b.push_back('a');
    b.push_back('b');
  }
  b.insert(b.end(), 40, 'a');
  return b;
}

void testLzw() {
  struct Case {
    const char *file;
    std::function<Bytes()> gen;
  };
  const Case cases[] = {
      {"lzw_random.lzw", genRandom}, // > 16K codes: exercises table flushes
      {"lzw_runs.lzw", genRuns},
      {"lzw_kwk.lzw", genKwk}, // KwKwK special case
      {"lzw_single.lzw", [] { return Bytes{'Z'}; }}};
  for (const auto &c : cases) {
    Bytes compressed = readFile(fixture(c.file));
    Bytes expected = c.gen();
    CHECK(lzwExpand(compressed, expected.size()) == expected);
    CHECK(lzwExpand(compressed) == expected); // run to the end code
  }
  // Truncated input must throw, not read out of bounds.
  Bytes truncated = readFile(fixture("lzw_runs.lzw"));
  truncated.resize(truncated.size() / 2);
  bool threw = false;
  try {
    lzwExpand(truncated, 100000);
  } catch (const FormatError &) {
    threw = true;
  }
  CHECK(threw);
}

void testResFileFromLgWriter() {
  ResFile rf = ResFile::open(fixture("lgwriter.res"));
  CHECK(rf.entries().size() == 3);
  const ResEntry *s = rf.find(0x0100), *img = rf.find(0x0101),
                 *app = rf.find(0x0102);
  CHECK(s && img && app);
  if (!s || !img || !app) return;
  CHECK(resTypeName(s->type) == "string" && !s->compressed() && s->size == 23);
  Bytes str = rf.load(*s);
  CHECK(str.size() == 23 &&
        std::memcmp(str.data(), "hello flight unlimited", 23) == 0);
  CHECK(img->compressed() && resTypeName(img->type) == "image");
  CHECK(rf.load(*img) == genRuns());
  CHECK(resTypeName(app->type) == "app3");
  Bytes rnd = genRandom();
  CHECK(rf.load(*app) ==
        Bytes(rnd.begin() + 5,
              rnd.begin() + 5 + 999)); // follows the unaligned one
}

// Builds a resource file around one compound+LZW resource whose data part was
// compressed by LG's encoder (the System Shock port lacks compound writing, so
// the container is made here following the layout
// ResRetrieve()/ResDecodeRefTable() read).
void testCompound() {
  Bytes rnd = genRandom(), runs = genRuns();
  std::vector<Bytes> items = {{'a', 'b', 'c'},
                              {'d', 'e', 'f', 'g', 'h'},
                              Bytes(rnd.begin(), rnd.begin() + 1000),
                              {},
                              Bytes(runs.begin(), runs.begin() + 300)};
  Bytes compressed = readFile(fixture("compound_data.lzw"));

  auto le16 = [](Bytes &b, uint16_t v) {
    b.push_back(v & 0xFF);
    b.push_back(v >> 8);
  };
  auto le32 = [](Bytes &b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back((v >> (8 * i)) & 0xFF);
  };

  Bytes table;
  le16(table, static_cast<uint16_t>(items.size()));
  uint32_t off = 2 + 4 * (items.size() + 1);
  for (const auto &it : items) {
    le32(table, off);
    off += static_cast<uint32_t>(it.size());
  }
  le32(table, off);
  const uint32_t fullSize = off;

  Bytes file(128, 0);
  std::memcpy(file.data(), "LG Res File v2\r\n", 16);
  std::memcpy(file.data() + 16, "fuview test\x1a", 12);
  file.insert(file.end(), table.begin(), table.end());
  file.insert(file.end(), compressed.begin(), compressed.end());
  const uint32_t diskSize =
      static_cast<uint32_t>(table.size() + compressed.size());
  while (file.size() % 4) file.push_back(0);
  const uint32_t dirOffset = static_cast<uint32_t>(file.size());
  for (int i = 0; i < 4; ++i) file[124 + i] = (dirOffset >> (8 * i)) & 0xFF;
  le16(file, 1);
  le32(file, 128);
  le16(file, 0x0f00);
  le32(file, fullSize | (uint32_t(kResFlagLzw | kResFlagCompound) << 24));
  le32(file, diskSize | (uint32_t(15) << 24)); // RTYPE_OBJ3D

  ResFile rf = ResFile::fromBytes(file, "compound");
  CHECK(rf.comment() == "fuview test");
  CHECK(rf.entries().size() == 1);
  const auto &e = rf.entries()[0];
  CHECK(e.compound() && e.compressed() && resTypeName(e.type) == "obj3d");
  CHECK(rf.itemCount(e) == items.size());
  CHECK(rf.items(e) == items);
}

void testRejectsGarbage() {
  bool threw = false;
  try {
    ResFile::fromBytes(Bytes(300, 0x41));
  } catch (const FormatError &) {
    threw = true;
  }
  CHECK(threw);
  // Directory offset pointing past the end.
  Bytes bad = readFile(fixture("lgwriter.res"));
  bad[124] = 0xFF;
  bad[125] = 0xFF;
  bad[126] = 0x0F;
  threw = false;
  try {
    ResFile::fromBytes(bad);
  } catch (const FormatError &) {
    threw = true;
  }
  CHECK(threw);
}

void testMeshRoundTrip() {
  Mesh m = makeDemoAircraft();
  const fs::path dir = fs::temp_directory_path() / "fuview_test";
  fs::create_directories(dir);
  for (const char *name : {"plane.ply", "plane.obj"}) {
    const std::string path = (dir / name).string();
    if (std::strstr(name, ".ply"))
      writePly(m, path);
    else
      writeObj(m, path);
    Mesh r = readMesh(path);
    CHECK(r.positions.size() == m.positions.size());
    CHECK(r.triangles.size() == m.triangles.size());
    bool same = r.triangles.size() == m.triangles.size();
    for (size_t i = 0; same && i < m.positions.size(); ++i)
      same = std::abs(r.positions[i].x - m.positions[i].x) < 1e-4f &&
             std::abs(r.positions[i].z - m.positions[i].z) < 1e-4f;
    CHECK(same);
    // OBJ groups faces by material (reordering them), so compare (corners,
    // colour) multisets.
    auto canonical = [](const Mesh &mesh) {
      std::vector<std::string> out;
      for (const auto &t : mesh.triangles) {
        char buf[256];
        std::string s;
        for (uint32_t v : t.v) {
          const glm::vec3 &p = mesh.positions[v];
          std::snprintf(buf, sizeof buf, "(%.5f,%.5f,%.5f)", p.x, p.y, p.z);
          s += buf;
        }
        std::snprintf(buf, sizeof buf, "#%02x%02x%02x", t.color.r, t.color.g,
                      t.color.b);
        out.push_back(s + buf);
      }
      std::sort(out.begin(), out.end());
      return out;
    };
    CHECK(canonical(r) == canonical(m));
    if (std::strstr(name, ".ply")) {
      for (size_t i = 0; i < m.triangles.size(); ++i) {
        CHECK(r.triangles[i].v == m.triangles[i].v);
        CHECK(r.triangles[i].color == m.triangles[i].color);
      }
    }
  }
  Image img(3, 2);
  img.pixel(2, 1)[0] = 255;
  writePng(img, (dir / "img.png").string());
  Bytes png = readFile((dir / "img.png").string());
  CHECK(png.size() > 50 && png[1] == 'P' && png[2] == 'N' && png[3] == 'G');
}

// The debrief's grade in the game's 16.16 arithmetic (checked against the
// game's own routines on 62,000 random grades, research/oracle/gradetest).
// A made-up lesson: one scored step, then the debrief.
void testGrade() {
  auto lesson = [](int debrief) {
    LessonScript ls;
    LessonSegment level;
    level.type = 7;
    level.score = 0;
    level.weight = 0x10000;
    LessonSegment end;
    end.type = uint8_t(debrief);
    ls.segments = {level, end};
    return ls;
  };
  // 46 m low costs 9 points, not 9.2: the game divides whole metres by 5.
  // With a penalty of 1.8756 that is 93, where exact arithmetic gives 92.98.
  const std::vector<double> p = {1.8756};
  LessonGrade g = gradeLesson(lesson(42), p, 0, -46, 1);
  CHECK(g.score == 93 && g.debrief == 0 && g.exit == 89);
  CHECK(std::abs(g.items[0] - 1.8756) < 1e-4);
  // A flawless maneuver far off the entry's altitude: the debrief is the
  // altitude; 300 m counts as 250.
  g = gradeLesson(lesson(42), {}, 0, 300, 3);
  CHECK(g.score == 86 && g.debrief == LessonGrade::kAltitude);
  // Debrief type 45 judges the heading alone, four points a degree.
  g = gradeLesson(lesson(45), {}, 0, -400, 9);
  CHECK(g.exit == 64 && g.score == 91 && g.debrief == LessonGrade::kHeading);
  // Extra points off come off the maneuver, which stops at 0.
  g = gradeLesson(lesson(42), std::vector<double>{40}, 10, 0, 0);
  CHECK(g.maneuver == 0 && g.score == 25);
}

// The arrow points against the errors: where to go, not where it is.
// The drawn wheels are lifted out of the ground, by as much as each is in it.
void testDrawnWheels() {
  // Viewer axes: x right, y up, z towards the tail. The first two are the
  // propeller's, lower than the wheels.
  const std::vector<glm::vec3> model{
      {0.5f, -1.9f, -2.4f}, {-0.5f, -1.9f, -2.4f}, {0, 0, 0},
      {1.2f, -1.7f, -0.4f}, {-1.2f, -1.7f, -0.4f}, {0, -0.8f, 5.4f},
      {4.9f, 0.5f, 0},      {-4.9f, 0.5f, 0}};
  const DrawnWheels wheels{model};
  const auto ground = [](double, double) { return 100.f; };
  const auto height = [&](size_t i, const glm::dvec3 &p, const glm::mat3 &a) {
    const glm::vec3 &v = model[i];
    return p.z + (a * glm::vec3(v.x, -v.z, v.y)).z - 100;
  };
  // Nose up as it stands, heading west, all three wheels in the ground.
  const float up = 0.12f, c = std::cos(up), s = std::sin(up);
  const glm::mat3 stands(glm::vec3(0, 1, 0), glm::vec3(-c, 0, s),
                         glm::vec3(s, 0, c));
  glm::dvec3 p(1000, 2000, 101.33);
  glm::mat3 a = stands;
  CHECK(height(3, p, a) < -0.25 && height(5, p, a) < -0.05);
  wheels.stand(p, a, ground);
  for (const size_t i : {3, 4, 5}) CHECK(std::abs(height(i, p, a)) < 0.02);
  CHECK(p.x == 1000 && p.y == 2000);
  CHECK(std::abs(glm::determinant(a) - 1) < 1e-4f);
  // One wheel in: that one is lifted.
  p.z = 101.7, a = stands;
  a[0] = glm::normalize(glm::vec3(0, 1, -0.2f)), a[2] = glm::cross(a[0], a[1]);
  CHECK(height(3, p, a) < -0.1 && height(4, p, a) > 0.1);
  wheels.stand(p, a, ground);
  CHECK(std::abs(height(3, p, a)) < 0.03);
  // Above the ground nothing moves; without wheels neither.
  p.z = 102.5, a = stands;
  wheels.stand(p, a, ground);
  CHECK(p.z == 102.5 && a == stands);
  p.z = 100;
  DrawnWheels().stand(p, a, ground);
  CHECK(p.z == 100 && a == stands);
}

void testFlightTrail() {
  FlightTrail trail;
  CHECK(trail.crumbs().empty());
  // North at 50 m/s for 20 s, the last 5 of them badly.
  for (int i = 0; i <= 2000; ++i)
    trail.add({1000, i * 0.5, 200}, i * 0.01, i <= 1500);
  auto crumbs = trail.crumbs();
  CHECK(crumbs.size() == size_t(FlightTrail::kCrumbs) + 1);
  CHECK(crumbs.front().offset == glm::vec3(0.f) && !crumbs.front().good);
  CHECK(crumbs.back().good);
  CHECK(std::abs(crumbs.back().offset.y + 745.f) < 6.f); // 14.9 s ago
  CHECK(crumbs.back().offset.x == 0.f && crumbs.back().offset.z == 0.f);
  CHECK(!crumbs[45].good && crumbs[55].good);

  // Seen from the east, north is to the right: the airplane at the cube's
  // right end, half way up, the trail to its left.
  const auto is = [](const uint8_t *p, int r, int g, int b) {
    return p[0] == r && p[1] == g && p[2] == b && p[3] == 255;
  };
  const Image img = trailPicture(crumbs, glm::mat3(1.f), 0.f);
  CHECK(img.width == kTrailWidth && img.height == kTrailHeight);
  int red = 0, green = 0, white = 0, left = img.width, right = 0;
  int top = img.height, bottom = 0;
  for (int y = 0; y < img.height; ++y)
    for (int x = 0; x < img.width; ++x) {
      const uint8_t *p = img.pixel(x, y);
      red += p[0] && !p[1];
      green += p[1] && !p[0];
      if (!is(p, 255, 255, 255)) continue;
      ++white;
      left = std::min(left, x), right = std::max(right, x);
      top = std::min(top, y), bottom = std::max(bottom, y);
    }
  CHECK(red > 30 && green > 5 && white > 200);
  // The near edges: 150 m at 458 - 150 m, by the focal length of 100.
  CHECK(std::abs((right - left) - 97) <= 2);
  CHECK(std::abs((bottom - top) - 97) <= 2);
  CHECK(std::abs(right + left - 118) <= 2 && std::abs(top + bottom - 200) <= 2);
  // 200 m back: 4 s, still red; it is left of the cube's middle.
  CHECK(img.pixel(59 - 11, 100)[0] > 0);
  CHECK(img.pixel(59 + 40, 100)[0] == 0);
  // From the west it is the other way round.
  const Image back = trailPicture(crumbs, glm::mat3(1.f), 3.14159265f);
  CHECK(back.pixel(59 + 11, 100)[0] > 0 && back.pixel(59 - 40, 100)[0] == 0);

  // A flight that starts over has a new trail, and so has a cleared one.
  trail.add({0, 0, 0}, 1.0, true);
  CHECK(trail.crumbs().size() == 2);
  // After a long step one crumb, not all those missed.
  trail.add({0, 90, 0}, 9.0, true);
  trail.add({0, 91, 0}, 9.01, true);
  CHECK(trail.crumbs().size() == 3);
  trail.clear();
  CHECK(trail.crumbs().empty());
  // Nothing flown: black.
  const Image none = trailPicture({}, glm::mat3(1.f), 0.f);
  CHECK(is(none.pixel(59, 100), 0, 0, 0));
}

void testLessonArrow() {
  const glm::vec3 nose(0, 0, -1), right(1, 0, 0);
  CHECK(lessonArrowTurn(0, 0, 0) == glm::mat3(1.f));
  CHECK((lessonArrowTurn(20, 0, 0) * nose).y < -0.3f); // too high: down
  CHECK((lessonArrowTurn(0, 0, 20) * nose).x < -0.3f); // too far right: left
  // Rolled too far right: the right side up.
  CHECK((lessonArrowTurn(0, 20, 0) * right).y > 0.3f);

  // From behind: the end of the shaft in blue at the back, the head's green
  // side on its left and the red one on its right.
  const Mesh m = lessonArrow();
  const Bounds b = m.bounds();
  CHECK(b.max.z == 0.f && b.min.z == -1.5625f);
  CHECK(b.max.x - b.min.x == 1.5f && b.max.y - b.min.y == 0.5f);
  const float middle = b.center().x;
  int back = 0;
  for (const Triangle &t : m.triangles) {
    const glm::vec3 c =
        (m.positions[t.v[0]] + m.positions[t.v[1]] + m.positions[t.v[2]]) / 3.f;
    if (t.color.r) CHECK(c.x > middle);
    if (t.color.g) CHECK(c.x < middle);
    if (c.z == 0.f) {
      ++back;
      CHECK(t.color.b > 0 && t.color.r == 0 && t.color.g == 0);
    }
  }
  CHECK(back == 1);

  using S = StickSymbol;
  CHECK(stickSymbols(7, -7, 7).empty());
  CHECK((stickSymbols(8, 8, 8) ==
         std::vector<S>{S::Push, S::Left, S::LeftPedal}));
  CHECK((stickSymbols(-8, -8, -8) ==
         std::vector<S>{S::Pull, S::Right, S::RightPedal}));
}

// A made-up resource laid out as the game's 0x48F: 24 pictures of 2 x 1, the
// second pixel transparent, and one palette of two colours from index 5.
void testStickPictures() {
  constexpr int kCount = 24, kItem = 28 + 2;
  Bytes r;
  const auto u16 = [&](int v) {
    r.push_back(uint8_t(v));
    r.push_back(uint8_t(v >> 8));
  };
  const auto u32 = [&](int v) { u16(v & 0xffff), u16(v >> 16); };
  const int start = 2 + 4 * (kCount + 1), palette = start + kCount * kItem;
  u16(kCount);
  for (int i = 0; i <= kCount; ++i) u32(start + i * kItem);
  for (int i = 0; i < kCount; ++i) {
    u32(0), u16(2), u16(1), u16(2), u16(1), u16(2), u16(0);
    u32(0), u32(0), u32(i == 0 ? palette : 0);
    r.push_back(i < 18 ? 5 : 6);
    r.push_back(0);
  }
  u16(5), u16(2);
  for (int c : {10, 20, 30, 40, 50, 60}) r.push_back(uint8_t(c));
  const auto small = stickPictures(r, 0), large = stickPictures(r, 3);
  for (int i = 0; i < kStickSymbols; ++i) {
    CHECK(small[i].width == 2 && small[i].height == 1);
    CHECK(small[i].rgba == (Bytes{10, 20, 30, 255, 0, 0, 0, 0}));
    CHECK(large[i].rgba == (Bytes{40, 50, 60, 255, 0, 0, 0, 0}));
  }
  r.resize(r.size() - 1);
  bool threw = false;
  try {
    stickPictures(r);
  } catch (const FormatError &) {
    threw = true;
  }
  CHECK(threw);
}

// A made-up resource laid out as the game's notepads: one picture, 2 x 2 in
// rows of 3, and a palette of two colours from index 5.
void testScreenPicture() {
  Bytes r;
  const auto u16 = [&](int v) {
    r.push_back(uint8_t(v));
    r.push_back(uint8_t(v >> 8));
  };
  const auto u32 = [&](int v) { u16(v & 0xffff), u16(v >> 16); };
  u16(1), u32(10), u32(10 + 28 + 5 + 10);
  u32(0), u16(2), u16(0), u16(2), u16(2), u16(3), u16(0);
  u32(0), u32(0), u32(10 + 28 + 5);
  for (int v : {5, 6, 0, 6, 0}) r.push_back(uint8_t(v));
  u16(5), u16(2);
  for (int c : {10, 20, 30, 40, 50, 60}) r.push_back(uint8_t(c));
  const Image pad = screenPicture(r);
  CHECK(pad.width == 2 && pad.height == 2);
  CHECK(pad.rgba == (Bytes{10, 20, 30, 255, 40, 50, 60, 255, 40, 50, 60, 255, 0,
                           0, 0, 255}));
  for (size_t size : {r.size() - 1, size_t(30), size_t(1)}) {
    bool threw = false;
    try {
      screenPicture(ByteView(r).first(size));
    } catch (const FormatError &) {
      threw = true;
    }
    CHECK(threw);
  }
}

// A layout of its own making: a screen of 4 x 2 and its buttons.
void testLayout() {
  const auto u16 = [](Bytes &r, int v) {
    r.push_back(uint8_t(v));
    r.push_back(uint8_t(v >> 8));
  };
  const auto u32 = [&](Bytes &r, int v) {
    u16(r, v & 0xffff), u16(r, v >> 16);
  };
  const auto bitmap = [&](int w, int h, int palette, int colour) {
    Bytes r;
    u32(r, 0), u16(r, 2), u16(r, 0), u16(r, w), u16(r, h), u16(r, w);
    u16(r, 0), u32(r, 0), u32(r, 0), u32(r, palette);
    r.insert(r.end(), size_t(w * h), uint8_t(colour));
    return r;
  };
  const auto compound = [&](const std::vector<Bytes> &items) {
    Bytes r;
    u16(r, int(items.size()));
    size_t at = 2 + 4 * (items.size() + 1);
    for (const Bytes &i : items) u32(r, int(at)), at += i.size();
    u32(r, int(at));
    for (const Bytes &i : items) r.insert(r.end(), i.begin(), i.end());
    return r;
  };
  const auto place = [&](int x0, int y0, int x1, int y1) {
    Bytes r;
    for (int v : {x0, y0, x1, y1, 0, 0, 0, 0}) u16(r, v);
    return r;
  };
  Bytes screen = compound({bitmap(4, 2, 10 + 28 + 8, 1)});
  u16(screen, 1), u16(screen, 2);
  for (int c : {10, 20, 30, 40, 50, 60}) screen.push_back(uint8_t(c));
  const Bytes actions{2, 2, 0, 2, 2, 2, 0, 6, 0xff, 1, 0, 0};
  // The file: the aircraft's magazine, for the Pitts.
  const std::vector<std::pair<int, std::pair<Bytes, bool>>> all = {
      {0x480, {screen, true}},
      {0x484,
       {compound({bitmap(1, 1, 0, 2), Bytes(5), bitmap(1, 2, 0, 2)}), true}},
      {0x486,
       {compound({place(0, 0, 2, 1), place(2, 0, 4, 1), place(0, 1, 4, 2)}),
        true}},
      {0x488, {actions, false}},
  };
  Bytes file(128, 0);
  const char magic[] = "LG Res File v2\r\n\x1a";
  std::copy(magic, magic + 17, file.begin());
  Bytes directory;
  u16(directory, int(all.size())), u32(directory, 128);
  for (const auto &[id, r] : all) {
    const int size = int(r.first.size());
    u16(directory, id), u16(directory, size), directory.push_back(0);
    directory.push_back(r.second ? 2 : 0);
    u16(directory, size), directory.push_back(0), directory.push_back(2);
    file.insert(file.end(), r.first.begin(), r.first.end());
    while (file.size() % 4) file.push_back(0);
  }
  for (int i = 0; i < 4; ++i) file[124 + i] = uint8_t(file.size() >> 8 * i);
  file.insert(file.end(), directory.begin(), directory.end());

  // Runs: 2 of a colour, 1 as it is, 1 skipped, then the long forms.
  Palette palette;
  palette.fill({7, 7, 7, 255});
  palette[5] = {50, 51, 52, 255};
  Bytes runs = bitmap(4, 2, 0, 0);
  runs.resize(28);
  runs[4] = 4;
  for (int b : {0, 2, 5, 1, 9, 0x81, 0x80, 1, 0xc0, 5, 0x80, 1, 0, 0x80, 0, 0})
    runs.push_back(uint8_t(b));
  const Image ran = screenBitmap(runs, palette);
  CHECK(ran.width == 4 && ran.height == 2);
  const int alpha[8] = {255, 255, 255, 0, 255, 0, 0, 0};
  for (int i = 0; i < 8; ++i) CHECK(ran.rgba[4 * i + 3] == alpha[i]);
  CHECK(ran.rgba[4] == 50 && ran.rgba[8] == 7 && ran.rgba[16] == 50);
  runs.resize(31); // cut off: the rest is see-through
  const Image cut = screenBitmap(runs, palette);
  CHECK(cut.rgba[4 + 3] == 255 && cut.rgba[8 + 3] == 0);
  runs[4] = 9;
  bool unknown = false;
  try {
    screenBitmap(runs, palette);
  } catch (const FormatError &) {
    unknown = true;
  }
  CHECK(unknown);

  using Kind = LayoutAction::Kind;
  using Start = LayoutAction::Start;
  const ResFile res = ResFile::fromBytes(file, "panel4");
  const Layout l = aircraftLayout(res, Aircraft::Pitts);
  CHECK(l.picture.width == 4 && l.picture.height == 2);
  CHECK(l.picture.rgba[0] == 10 && l.picture.rgba[2] == 30);
  CHECK(l.buttons.size() == 3);
  if (l.buttons.size() == 3) {
    CHECK(l.buttons[1].left == 2 && l.buttons[1].bottom == 1);
    CHECK(l.buttons[0].up.width == 1 && l.buttons[0].up.rgba[0] == 40);
    CHECK(l.buttons[1].up.width == 0); // unreadable
    CHECK(l.buttons[2].up.height == 2 && l.buttons[2].down.width == 0);
    CHECK(l.buttons[0].action.kind == Kind::Aircraft &&
          l.buttons[0].action.start == Start::Air);
    CHECK(l.buttons[1].action.start == Start::Runway);
    CHECK(l.buttons[2].action.kind == Kind::Turn &&
          l.buttons[2].action.value == -1);
  }
  bool threw = false;
  try {
    aircraftLayout(res, Aircraft::Extra);
  } catch (const std::runtime_error &) {
    threw = true;
  }
  CHECK(threw);

  CHECK(layoutAction({2, 2, 4, 10}).start == Start::Taxiway);
  CHECK(layoutAction({0xff, 1, 1, 0}).value == 1);
  CHECK(layoutAction({2, 1, 14, 0}).kind == Kind::Lesson &&
        layoutAction({2, 1, 14, 0}).value == 14);
  CHECK(layoutAction({1, 0x44, 4, 0}).kind == Kind::Open &&
        layoutAction({1, 0x44, 4, 0}).value == lessonLayoutId(2));
  CHECK(layoutAction({2, 0, 5, 0}).kind == Kind::Area &&
        layoutAction({2, 0, 5, 0}).value == 5);
  CHECK(layoutAction({0, 0, 0, 0}).kind == Kind::Leave);
  CHECK(layoutAction({3, 0, 0, 0}).kind == Kind::None);
}

void testMapPlaces() {
  // Cities, and where they are in the maps' pictures.
  const auto near = [](double latitude, double longitude, int map, float x,
                       float y) {
    const auto p = placeOnMap(latitude, longitude);
    return p && p->map == map && std::hypot(p->x - x, p->y - y) < 5;
  };
  CHECK(near(41.88, -87.63, 0, 414.5f, 133));             // Chicago
  CHECK(near(29.95, -90.07, 0, 394.5f, 292.5f));          // New Orleans
  CHECK(near(52.52, 13.4, 1, 458.3f, 166));               // Berlin
  CHECK(near(45.76, 4.84, 1, 320, 331.7f));               // Lyon
  CHECK(!placeOnMap(-33.9, 151.2) && !placeOnMap(90, 0)); // Sydney, the pole
  CHECK(!placeOnMap(63, -151)); // Denali: on Alaska's own map
}

void testBriefingPlayer() {
  Movie m;
  for (int i = 0; i < 5; ++i) m.frames.push_back({float(i) * 2, {}});
  BriefingPlayer b(m, {0, 3, 9}); // a second board from the fourth step
  CHECK(b.steps() == 5 && b.boards() == 2 && b.board() == 0 && b.step() == 0);
  b.update(1.9f);
  CHECK(b.step() == 0);
  b.update(0.2f);
  CHECK(b.step() == 1);
  b.update(100); // the board fills, and stays
  CHECK(b.step() == 2 && b.waits() && !b.atEnd());
  b.next();
  CHECK(b.step() == 3 && b.board() == 1 && !b.waits());
  b.update(1.9f); // at its pace again
  CHECK(b.step() == 3);
  b.update(0.2f);
  CHECK(b.step() == 4 && b.atEnd() && !b.waits());
  b.next();
  CHECK(b.step() == 4);
  b.back(); // to be looked at
  b.update(100);
  CHECK(b.step() == 3);
  b.next();
  CHECK(b.step() == 4);
  bool threw = false;
  try {
    BriefingPlayer empty{Movie{}};
  } catch (const FormatError &) {
    threw = true;
  }
  CHECK(threw);
}

// A trail with its particles, as a program has them.
struct Smoke {
  ParticleSystem particles;
  SmokeTrail trail;
  void update(float dt, std::span<const glm::vec3> emitters, bool emitting,
              float power = 0.f, const glm::vec3 &air = glm::vec3(0.f)) {
    particles.update(dt);
    trail.update(particles, dt, emitters, emitting, power, air);
  }
};

void testSmoke() {
  // The glider has no engine; the others go from idle to full power.
  CHECK(exhaustPower(Aircraft::Grob, 2700.f) == 0.f);
  CHECK(exhaustPower(Aircraft::Extra, 600.f) == 0.f);
  CHECK(exhaustPower(Aircraft::Extra, 2700.f) == 1.f);
  CHECK(exhaustPower(Aircraft::Extra, 5000.f) == 1.f);

  // Two emitters, as on the glider's wing tips: one particle each.
  const glm::vec3 tips[] = {{-5, 0, 0}, {5, 0, 0}};
  Smoke smoke;
  smoke.update(0.05f, tips, true);
  Mesh m = smoke.particles.mesh(glm::vec3(0, 0, -50));
  CHECK(m.positions.size() == 8 && m.triangles.size() == 4);
  // Each starts near its emitter, not on it exactly.
  for (size_t q = 0; q < 2; ++q) {
    glm::vec3 c(0.f);
    for (size_t v = 0; v < 4; ++v) c += m.positions[q * 4 + v] / 4.f;
    const float near =
        std::min(glm::distance(c, tips[0]), glm::distance(c, tips[1]));
    CHECK(near < 1.5f); // within the jitter (plus the 1 m push back)
  }

  // Paused: nothing ages or is emitted.
  smoke.update(0.f, tips, true);
  m = smoke.particles.mesh(glm::vec3(0, 0, -50));
  CHECK(m.positions.size() == 8);

  // Sorted back to front (by centre; a corner is within 3 m of it).
  for (int i = 0; i < 100; ++i) smoke.update(0.02f, tips, true);
  m = smoke.particles.mesh(glm::vec3(0, 0, -50));
  for (size_t t = 2; t < m.triangles.size(); t += 2) {
    const glm::vec3 eye(0, 0, -50);
    CHECK(glm::distance(m.positions[m.triangles[t - 2].v[0]], eye) >=
          glm::distance(m.positions[m.triangles[t].v[0]], eye) - 3.f);
  }

  // All gone after their lifetime, once emission stops.
  for (int i = 0; i < 100; ++i) smoke.update(0.1f, tips, false);
  CHECK(smoke.particles.empty());

  // Full power: darker fresh smoke than at idle.
  const glm::vec3 nose[] = {{0, 0, 0}};
  Smoke idle, full;
  idle.update(0.2f, nose, true, 0.f);
  full.update(0.2f, nose, true, 1.f);
  idle.update(0.2f, nose, false, 0.f);
  full.update(0.2f, nose, false, 1.f);
  const Rgba a = idle.particles.mesh(glm::vec3(0, 0, -50)).triangles[0].color;
  const Rgba b = full.particles.mesh(glm::vec3(0, 0, -50)).triangles[0].color;
  CHECK(b.r < a.r && b.g < a.g && b.b < a.b);
  CHECK(b.a > a.a); // and denser

  // Spawned along the path, however long the frame: 10 m in one update
  // lays particles all the way, not one at the end.
  Smoke moving;
  glm::vec3 at[] = {{0, 0, 0}};
  moving.update(0.01f, at, true);
  at[0].x = 10;
  moving.update(0.1f, at, true);
  m = moving.particles.mesh(glm::vec3(5, 0, -50));
  const size_t laid = m.triangles.size() / 2;
  CHECK(laid >= 8 && laid <= 12);
  float minX = 1e9f, maxX = -1e9f;
  for (const glm::vec3 &p : m.positions) {
    minX = std::min(minX, p.x);
    maxX = std::max(maxX, p.x);
  }
  CHECK(minX < 1.f && maxX > 9.f);
  // A jump (a replay looping) lays no trail across it.
  at[0].x = 5000;
  moving.update(0.01f, at, true);
  CHECK(moving.particles.mesh(glm::vec3(5, 0, -50)).triangles.size() / 2 ==
        laid + 1);

  // Without puffs: the same particles as plain, smaller, untextured quads.
  m = moving.particles.mesh(glm::vec3(5, 0, -50));
  const Mesh plain =
      moving.particles.mesh(glm::vec3(5, 0, -50), glm::vec3(0, 1, 0), false);
  CHECK(plain.materials.empty() &&
        plain.triangles.size() == m.triangles.size());
  CHECK(plain.triangles[0].material == -1);
  CHECK(glm::distance(plain.positions[0], plain.positions[2]) <
        glm::distance(m.positions[0], m.positions[2]));

  // The puffs: textured from the shared atlas, empty at the cell corners,
  // dense in the middle.
  CHECK(m.materials.size() == 1 && m.materials[0].texture == puffTexture());
  const Image &puffs = *puffTexture();
  CHECK(puffs.width == puffs.height && puffs.width % 2 == 0);
  const int cell = puffs.width / 2;
  for (int k = 0; k < 4; ++k) {
    const int x0 = (k % 2) * cell, y0 = (k / 2) * cell;
    CHECK(puffs.pixel(x0, y0)[3] == 0);
    CHECK(puffs.pixel(x0 + cell - 1, y0 + cell - 1)[3] == 0);
    CHECK(puffs.pixel(x0 + cell / 2, y0 + cell / 2)[3] > 128);
  }

  // It drifts with the air, once that has taken it along.
  Smoke drifting;
  drifting.update(0.01f, nose, true, 0.f, {0, 2, 0});
  for (int i = 0; i < 100; ++i) drifting.update(0.05f, nose, false);
  const glm::vec3 gone = drifting.particles.particles()[0].position;
  CHECK(gone.y > 7.f && gone.y < 10.f && std::abs(gone.x) < 1.f);
}

void testThermalPlumes() {
  ParticleSystem system;
  ThermalPlumes plumes;
  const ThermalPlumes::Source two[] = {{{0, 100, 0}, {5, 0, 0}},
                                       {{9000, 0, 0}, {0, 0, 0}}};
  // Paused: nothing.
  plumes.update(system, 0.f, two);
  CHECK(system.empty());
  size_t most = 0;
  for (int i = 0; i < 6000; ++i) {
    system.update(1 / 60.f);
    plumes.update(system, 1 / 60.f, two);
    most = std::max(most, system.count(ThermalPlumes::kKind, 0));
  }
  // About 0.7 a second for 20 to 22 seconds, and never more than 20.
  CHECK(most > 10 && most <= ThermalPlumes::kMost);
  for (const Particle &p : system.particles()) {
    const float rise = p.position.y - (p.source ? 0.f : 100.f);
    // 105 m/s, less and less.
    CHECK(rise <= 105.f * p.age + 0.1f && rise > 85.f * p.age - 0.1f);
    CHECK(p.age < p.life && p.life >= 20.f && p.life < 22.5f);
    // The wind takes them along a little.
    if (!p.source) CHECK(p.position.x >= 0 && p.position.x < 5 * p.age);
  }
  // Wide at the top, but never over the whole screen.
  const Particle *old = &system.particles()[0];
  for (const Particle &p : system.particles())
    if (p.age > old->age) old = &p;
  ParticleSystem one;
  one.add(*old);
  const auto width = [&](float away, bool puffs) {
    const Mesh m = one.mesh(old->position + glm::vec3(away, 0, 0),
                            glm::vec3(0, 1, 0), puffs);
    CHECK(m.materials.size() == 1 && m.triangles.size() == 2);
    CHECK(m.materials[0].texture == discTexture()); // whatever the smoke
    return glm::distance(m.positions[0], m.positions[3]);
  };
  CHECK(width(5000, false) > 80 && width(5000, false) < 101);
  CHECK(width(10, false) < 7);
  CHECK(width(5000, true) == width(5000, false));
  // Not from far away, and with smoke each has its own texture.
  CHECK(one.mesh(old->position + glm::vec3(10001, 0, 0)).triangles.empty());
  one.add({.kind = &SmokeTrail::kKind, .position = old->position, .age = 1});
  const Mesh both = one.mesh(old->position + glm::vec3(5000, 0, 0));
  CHECK(both.materials.size() == 2 && both.triangles.size() == 4);
  for (const Triangle &t : both.triangles)
    CHECK(both.materials[size_t(t.material)].texture ==
          (t.uv[2] == Uv(1, 1) || t.uv[1] == Uv(1, 1) ? discTexture()
                                                      : puffTexture()));

  // A reflection changes places, with its puffs.
  const size_t there = system.count(ThermalPlumes::kKind, 1);
  ThermalPlumes::Source moved[] = {two[0], two[1]};
  moved[1].position.x -= 18000;
  plumes.update(system, 0.f, moved);
  CHECK(system.count(ThermalPlumes::kKind, 1) == there);
  for (const Particle &p : system.particles())
    CHECK((p.source == 1) == (p.position.x < -8000));
  // Switched off: gone at once; smoke stays.
  system.add({.kind = &SmokeTrail::kKind});
  plumes.update(system, 0.f, {});
  CHECK(system.particles().size() == 1);
}

// A made-up DOS/4GW program: a bound extender in front (its own MZ header),
// two objects of which the second is mostly not in the file, and fixups
// between them.
void testLeImage() {
  Bytes f;
  const auto put = [&](size_t at, uint32_t v, int bytes = 4) {
    if (f.size() < at + bytes) f.resize(at + bytes);
    for (int b = 0; b < bytes; ++b) f[at + b] = uint8_t(v >> (8 * b));
  };
  const size_t stub = 0x200, le = stub + 0x80, page = 0x100;
  put(0, 0x5a4d, 2); // the extender; its 0x3c points at nothing
  put(stub, 0x5a4d, 2);
  put(stub + 0x3c, 0x80);
  put(le, 0x454c, 2);
  put(le + 8, 2, 2);
  put(le + 10, 1, 2);
  put(le + 0x14, 3); // pages
  put(le + 0x28, page);
  put(le + 0x40, 0xb0); // object table
  put(le + 0x44, 2);
  put(le + 0x48, 0xe0);  // page table
  put(le + 0x68, 0xf0);  // fixup pages
  put(le + 0x6c, 0x100); // fixup records
  put(le + 0x80, 0x400); // data pages, from the inner stub
  const auto object = [&](int i, uint32_t size, uint32_t base,
                          uint32_t firstPage, uint32_t pages) {
    const size_t at = le + 0xb0 + 24 * i;
    put(at, size), put(at + 4, base), put(at + 12, firstPage);
    put(at + 16, pages);
  };
  object(0, 0x180, 0x10000, 1, 2);
  object(1, 0x1000, 0x20000, 3, 1);
  for (int i = 0; i < 3; ++i) put(le + 0xe0 + 4 * i + 2, i + 1, 1);
  // Page 1: a 32-bit offset (object 2, 0x34) at 0x10; a list of two (object
  // 2, 32-bit 0x12345) at 0x20 and across the end of the page; a selector.
  // Page 2: the same address again, from the page before; a relative one.
  size_t r = le + 0x100;
  const auto bytes = [&](std::initializer_list<int> v) {
    for (const int b : v) put(r++, uint32_t(b), 1);
  };
  put(le + 0xf0, 0);
  bytes({0x07, 0x00, 0x10, 0x00, 2, 0x34, 0x00});
  bytes({0x27, 0x10, 2, 2, 0x45, 0x23, 0x01, 0x00, 0x20, 0x00, 0xfe, 0x00});
  bytes({0x02, 0x00, 0x30, 0x00, 1});
  put(le + 0xf4, uint32_t(r - le - 0x100));
  bytes({0x07, 0x10, 0xfe, 0xff, 2, 0x45, 0x23, 0x01, 0x00});
  bytes({0x08, 0x00, 0x10, 0x00, 1, 0x00, 0x00});
  put(le + 0xf8, uint32_t(r - le - 0x100));
  put(le + 0xfc, uint32_t(r - le - 0x100));
  const size_t data = stub + 0x400;
  put(data + 0x30, 0xabcd, 2);
  put(data + 2 * page + 4, 0x11223344);

  const LeImage image(f);
  CHECK(readU32(image.at(0x10010, 4), 0) == 0x20034);
  CHECK(readU32(image.at(0x10020, 4), 0) == 0x32345);
  CHECK(readU32(image.at(0x100fe, 4), 0) == 0x32345);
  CHECK(readU16(image.at(0x10030, 2), 0) == 0xabcd); // left as it was
  CHECK(readU32(image.at(0x10110, 4), 0) == uint32_t(0x10000 - 0x10114));
  CHECK(readU32(image.at(0x20004, 4), 0) == 0x11223344);
  CHECK(readU32(image.at(0x20ffc, 4), 0) == 0); // not in the file
  const auto throws = [](auto &&run) {
    try {
      run();
    } catch (const FormatError &) {
      return true;
    }
    return false;
  };
  CHECK(throws([&] { image.at(0x20ffd, 4); }));
  CHECK(throws([&] { image.at(0x30000, 1); }));
  CHECK(throws([] { LeImage(Bytes(1000, 0)); }));
  // Cut short in the fixups.
  CHECK(throws([&] { LeImage(ByteView(f).first(le + 0x108)); }));
}

// A made-up Windows program: a section with code and one that is only reserved.
void testPeImage() {
  Bytes f(0x500);
  const auto put = [&](size_t at, uint32_t v, int bytes = 4) {
    for (int b = 0; b < bytes; ++b) f[at + b] = uint8_t(v >> (8 * b));
  };
  const size_t pe = 0x80, optional = pe + 24, sections = optional + 0xe0;
  put(0, 0x5a4d, 2);
  put(0x3c, pe);
  put(pe, 0x4550);
  put(pe + 4, 0x14c, 2);
  put(pe + 6, 2, 2);
  put(pe + 20, 0xe0, 2);
  put(optional, 0x10b, 2);
  put(optional + 28, 0x400000);
  put(sections + 12, 0x10000); // its size in memory left 0, as Watcom does
  put(sections + 16, 0x100);
  put(sections + 20, 0x400);
  put(sections + 40 + 8, 0x1000);
  put(sections + 40 + 12, 0x20000);
  put(0x4fc, 0x11223344);

  const PeImage image(f);
  CHECK(readU32(image.at(0x4100fc, 4), 0) == 0x11223344);
  const auto throws = [](auto &&run) {
    try {
      run();
    } catch (const FormatError &) {
      return true;
    }
    return false;
  };
  CHECK(throws([&] { image.at(0x4100fd, 4); }));
  CHECK(throws([&] { image.at(0x40ffff, 1); }));
  CHECK(throws([&] { image.at(0x420000, 1); }));
  CHECK(throws([] { PeImage(Bytes(1000, 0)); }));
  CHECK(throws([&] { PeImage(ByteView(f).first(0x4ff)); }));
  CHECK(throws([&] { PeImage(ByteView(f).first(0x90)); }));
  put(pe + 4, 0x8664, 2);
  CHECK(throws([&] { PeImage image64(f); }));
}

void testConfigFile() {
  namespace fs = std::filesystem;
  const fs::path folder = fs::temp_directory_path() / "fuview_config_test";
  fs::remove_all(folder);
  const fs::path file = folder / "deeper" / "settings.conf";
  CHECK(readConfig(file).empty());
  updateConfig(file, {{"sound", "no"}, {"view", "chase"}}); // makes them
  CHECK((readConfig(file) == ConfigValues{{"sound", "no"}, {"view", "chase"}}));

  // What it doesn't know stays, notes too.
  std::ofstream(file) << "# mine\n  sound=no \r\nnonsense\nother = a = b\n";
  updateConfig(file, {{"sound", "yes"}, {"volume", "0.5"}});
  std::string text;
  { // closed again: Windows doesn't delete an open file
    std::ifstream in(file);
    text.assign(std::istreambuf_iterator<char>(in), {});
  }
  CHECK(text == "# mine\nsound = yes\nnonsense\nother = a = b\n"
                "volume = 0.5\n");
  CHECK(readConfig(file).at("other") == "a = b");
  CHECK(!fs::exists(folder / "deeper" / "settings.conf.new"));
  bool refused = false; // a file is no folder
  try {
    updateConfig(file / "below", {{"a", "b"}});
  } catch (const std::exception &) {
    refused = true;
  }
  CHECK(refused);
#ifndef _WIN32
  const fs::path link = folder / "link.conf";
  fs::create_symlink(file, link);
  updateConfig(link, {{"volume", "1"}});
  CHECK(fs::is_symlink(link) && readConfig(file).at("volume") == "1");

  setenv("XDG_CONFIG_HOME", folder.c_str(), 1);
  CHECK(configFolder() == folder / "fu1995");
  setenv("XDG_CONFIG_HOME", "not/absolute", 1);
  setenv("HOME", "/home/someone", 1);
  CHECK(configFolder() == fs::path("/home/someone/.config/fu1995"));
  unsetenv("HOME");
  CHECK(!configFolder());
#else
  for (const auto &own : {configFolder(), dataFolder()})
    CHECK(own && own->filename() == "fu1995" &&
          fs::is_directory(own->parent_path()));
  CHECK(configFolder() != dataFolder());
#endif
  fs::remove_all(folder);
}

// How many sectors a file takes on a CD.
size_t cdSectors(const Bytes &contents) {
  return (contents.size() + 2047) / 2048;
}

// A CD image with these files in its root folder.
void writeIso(const fs::path &file,
              const std::vector<std::pair<std::string, Bytes>> &files) {
  constexpr size_t kSector = 2048, kRoot = 17;
  size_t sectors = kRoot + 1;
  for (const auto &[name, contents] : files) sectors += cdSectors(contents);
  Bytes iso(sectors * kSector);
  auto put32 = [&](size_t at, size_t v) {
    for (int i = 0; i < 4; ++i) iso[at + i] = static_cast<uint8_t>(v >> 8 * i);
  };
  const size_t volume = 16 * kSector;
  iso[volume] = 1;
  std::memcpy(&iso[volume + 1], "CD001", 5);
  iso[volume + 129] = kSector >> 8;
  put32(volume + 156 + 2, kRoot);
  put32(volume + 156 + 10, kSector);
  size_t record = kRoot * kSector, sector = kRoot + 1;
  for (const auto &[name, contents] : files) {
    const size_t length = (33 + name.size() + 1) & ~size_t{1};
    iso[record] = static_cast<uint8_t>(length);
    put32(record + 2, sector);
    put32(record + 10, contents.size());
    iso[record + 32] = static_cast<uint8_t>(name.size());
    std::memcpy(&iso[record + 33], name.data(), name.size());
    std::copy(contents.begin(), contents.end(), iso.begin() + sector * kSector);
    sector += cdSectors(contents);
    record += length;
  }
  std::ofstream(file, std::ios::binary)
      .write(reinterpret_cast<const char *>(iso.data()), iso.size());
}

// The same with everything that is in a sector, as in a .bin.
void writeBin(const fs::path &file, const fs::path &iso, uint8_t mode) {
  const Bytes data = readFile(iso.string());
  std::ofstream out(file, std::ios::binary);
  for (size_t at = 0; at < data.size(); at += 2048) {
    Bytes sector(2352, 0xee); // around the data nothing that should be read
    std::fill_n(sector.begin(), 12, uint8_t{0xff});
    sector[0] = sector[11] = 0;
    sector[15] = mode;
    std::copy_n(data.begin() + at, 2048,
                sector.begin() + (mode == 1 ? 16 : 24));
    out.write(reinterpret_cast<const char *>(sector.data()), sector.size());
  }
}

void testRawImages() {
  const fs::path folder = fs::temp_directory_path() / "fuview_bin_test";
  fs::remove_all(folder);
  fs::create_directories(folder);
  // Longer than is read at once, ending inside a sector.
  Bytes large(150 * 2048 + 77);
  for (size_t i = 0; i < large.size(); ++i)
    large[i] = uint8_t(i * 7 + i / 2048);
  writeIso(folder / "cd.iso",
           {{"SMALL.TXT;1", Bytes{'h', 'i'}}, {"LARGE.RES;1", large}});
  const auto same = [&](const fs::path &file) {
    if (!IsoImage::looksLikeIso(file.string())) return false;
    const GameFiles files(file.string());
    return files.fileCount() == 2 &&
           files.read("/SMALL.TXT") == Bytes{'h', 'i'} &&
           files.read("/LARGE.RES") == large;
  };
  CHECK(same(folder / "cd.iso"));
  for (const uint8_t mode : {1, 2}) {
    writeBin(folder / "Cd One.BIN", folder / "cd.iso", mode);
    CHECK(same(folder / "Cd One.BIN"));
  }

  // A sheet names it, on Windows and with its folder there; or in other case.
  const auto cue = [&](const std::string &text) {
    std::ofstream(folder / "cd.cue", std::ios::binary) << text;
    return folder / "cd.cue";
  };
  CHECK(same(cue("FILE \"Cd One.BIN\" BINARY\n  TRACK 01 MODE1/2352\n")));
  CHECK(same(cue("\xEF\xBB\xBF"
                 "file \"C:\\Discs\\cd one.bin\" binary\r\n"
                 "  track 01 mode2/2352\r\n    INDEX 01 00:00:00\r\n")));
  CHECK(same(cue("REM first music\nFILE music.wav WAVE\n  TRACK 01 AUDIO\n"
                 "FILE cd.iso BINARY\n  TRACK 02 MODE1/2048\n")));
  const auto refused = [](const fs::path &file) {
    try {
      const GameFiles files(file.string());
    } catch (const std::runtime_error &) {
      return true;
    }
    return false;
  };
  CHECK(refused(cue("FILE \"gone.bin\" BINARY\n  TRACK 01 MODE1/2352\n")));
  CHECK(refused(cue("FILE \"cd.iso\" BINARY\n  TRACK 01 AUDIO\n")));
  CHECK(refused(cue("nothing")));

  // Music where a file should be, and one cut short.
  const fs::path bin = folder / "Cd One.BIN";
  {
    std::fstream f(bin, std::ios::binary | std::ios::in | std::ios::out);
    f.seekp(100 * 2352);
    f.write("music, music", 12);
  }
  const auto unreadable = [&] {
    try {
      const IsoImage image(bin.string());
      image.read(*image.find("LARGE.RES"));
    } catch (const FormatError &) {
      return true;
    }
    return false;
  };
  CHECK(unreadable());
  writeBin(bin, folder / "cd.iso", 1);
  CHECK(!unreadable());
  fs::resize_file(bin, 160 * 2352);
  CHECK(unreadable());
  fs::remove_all(folder);
}

void testFindGame() {
  const fs::path folder = fs::temp_directory_path() / "fuview_find_test";
  fs::remove_all(folder);
  CHECK(!findGameImage({folder}));          // no such folder
  fs::create_directories(folder / "d.iso"); // a folder, whatever its name
  auto exe = [](const char *kind) {
    Bytes b(256);
    b[0x3c] = 0x80;
    std::memcpy(&b[0x80], kind, 2);
    return b;
  };
  const Bytes scenery(16);
  auto found = [&] {
    const auto image = findGameImage({folder});
    return image ? fs::path(image->path).filename().string() +
                       (image->windows95 ? " 95" : " DOS")
                 : "";
  };

  // Not the game: another disc, no disc, one cut short, another name.
  writeIso(folder / "a.iso", {{"README.TXT;1", scenery}});
  std::ofstream(folder / "b.iso") << "nothing";
  writeIso(folder / "c.iso",
           {{"CAT00LG.RES;1", scenery}, {"FLIGHT.EXE;1", exe("PE")}});
  fs::resize_file(folder / "c.iso", 19 * 2048);
  writeIso(folder / "e.img",
           {{"CAT00LG.RES;1", scenery}, {"FLIGHT.EXE;1", exe("PE")}});
  CHECK(found() == "");

  writeIso(folder / "g.iso",
           {{"CAT00LG.RES;1", scenery}, {"FLIGHT.EXE;1", exe("LE")}});
  writeIso(folder / "f.iso",
           {{"CAT00LG.RES;1", scenery}, {"FLIGHT.EXE;1", exe("LE")}});
  CHECK(found() == "f.iso DOS");
  writeIso(folder / "z.ISO",
           {{"CAT00LG.RES;1", scenery}, {"FLIGHT.EXE;1", exe("PE")}});
  CHECK(found() == "z.ISO 95"); // before the others

  // The Windows 95 disc's goes first from a later folder too.
  fs::create_directories(folder / "95");
  fs::rename(folder / "z.ISO", folder / "95" / "z.ISO");
  CHECK(found() == "f.iso DOS");
  CHECK(findGameImage({folder, folder / "95"})->windows95);
  // As a .bin.
  writeBin(folder / "e.Bin", folder / "95" / "z.ISO", 1);
  CHECK(found() == "e.Bin 95");
  fs::remove(folder / "e.Bin");
#ifndef _WIN32
  // Links to it, one without the ending, and one to nothing.
  fs::create_symlink("nowhere.iso", folder / "a-link.iso");
  fs::create_symlink("95/z.ISO", folder / "link");
  CHECK(found() == "link 95");
#endif

  const auto own = programFolders();
  CHECK(!own.empty() && fs::is_directory(own.at(0)));
#ifndef _WIN32
  // In an AppImage: where that file is, and the link it was started through.
  // Inherited from another one: not.
  const fs::path image = folder / "95" / "flight.AppImage";
  const fs::path link = folder / "flight";
  std::ofstream(image) << "an AppImage";
  fs::create_symlink(image, link);
  setenv("APPIMAGE", image.c_str(), 1);
  setenv("APPDIR", own.back().parent_path().c_str(), 1);
  setenv("ARGV0", image.c_str(), 1);
  CHECK((programFolders() == std::vector{folder / "95"}));
  setenv("ARGV0", link.c_str(), 1);
  CHECK((programFolders() == std::vector{folder, folder / "95"}));
  setenv("ARGV0", "/some/other", 1);
  CHECK((programFolders() == std::vector{folder / "95"}));
  setenv("APPDIR", (own.back() / "elsewhere").c_str(), 1);
  CHECK(programFolders() == own);
  for (const char *name : {"APPIMAGE", "APPDIR", "ARGV0"}) unsetenv(name);
#endif
  fs::remove_all(folder);
}

void testLogbook() {
  const auto throws = [](const std::string &text) {
    try {
      parseLogbook(text);
    } catch (const FormatError &) {
      return true;
    }
    return false;
  };
  const fs::path folder = fs::temp_directory_path() / "fu1995_logbook_test";
  const fs::path file = folder / "deeper" / "logbook.csv";
  fs::remove_all(folder);
  CHECK(readLogbook(file).empty()); // none yet
  const LogEntry first{"2027-01-02",
                       "8KCAB",
                       "8944F",
                       "SEZ (AZ)",
                       "Flight lesson. Loop: scored 7.8.",
                       12};
  const LogEntry odd{"2027-01-03",
                     "G103",
                     "123AB",
                     "Samedan",
                     "A \"good\" one, over\nGraub\xc3\xbcnden",
                     61};
  appendLogEntry(file, first);
  appendLogEntry(file, odd);
  CHECK((readLogbook(file) == std::vector<LogEntry>{first, odd}));

  // Edited by hand or in a spreadsheet: other columns, in another order, the
  // last line not ended. What is there stays.
  {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << "minutes,weather,remarks,date\r\n5,\"sun, wind\",mine,2026-12-31";
  }
  appendLogEntry(file, first);
  const auto entries = readLogbook(file);
  CHECK(entries.size() == 2);
  if (entries.size() == 2) {
    CHECK(entries[0] == (LogEntry{"2026-12-31", "", "", "", "mine", 5}));
    CHECK(entries[1].remarks == first.remarks && entries[1].minutes == 12);
  }
  std::ifstream in(file, std::ios::binary);
  const std::string text{std::istreambuf_iterator<char>(in), {}};
  CHECK(text.find("\"sun, wind\",mine") != std::string::npos);
  in.close();
  fs::remove_all(folder);
  CHECK(throws("one,two\n1,2\n"));
  CHECK(parseLogbook("").empty());

  // A file from before lessons were marked gets the columns for it, once.
  fs::create_directories(file.parent_path());
  {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << "date,remarks,mine\r\n2026-12-30,\"old,\nlong\",x\r\n";
  }
  LogEntry graded = first;
  graded.lesson = 6, graded.score = 79;
  appendLogEntry(file, first); // not for other flights
  appendLogEntry(file, graded);
  graded.score = 84;
  appendLogEntry(file, graded);
  {
    std::ifstream again(file, std::ios::binary);
    const std::string all{std::istreambuf_iterator<char>(again), {}};
    CHECK(all.starts_with("date,remarks,mine,lesson,score\r\n2026-12-30,"
                          "\"old,\nlong\",x\r\n"));
    CHECK(all.ends_with(",,6,7.9\n2027-01-02,Flight lesson. Loop: scored 7.8.,"
                        ",6,8.4\n"));
  }
  const auto marked = readLogbook(file);
  CHECK(marked.size() == 4 && bestScore(marked, 6) == 84 &&
        bestScore(marked, 5) == -1);
  fs::remove_all(folder);

  // What the tries are worth, and the marks.
  CHECK(lessonScore({}) == -1);
  CHECK(lessonScore({95}) == 64 && lessonScore({50}) == 50);
  CHECK(lessonScore({95, 95}) == 79 && lessonScore({95, 60}) == 64);
  CHECK(lessonScore({80, 80, 80}) == 80 && lessonScore({90, 90, 79}) == 79);
  CHECK(lessonScore({10, 80, 85, 90}) == 85);      // the last three
  CHECK(lessonScore({80, 85, 90, 0, 0, 0}) == 85); // the best it was
  CHECK(lessonMark(-1) == LessonMark::None &&
        lessonMark(0) == LessonMark::Tick);
  CHECK(lessonMark(79) == LessonMark::Tick &&
        lessonMark(80) == LessonMark::Star);

  // Identifiers: digits, then letters; kept at an airport.
  unsigned n = 7;
  const auto random = [&] { return int((n = n * 1103515245u + 12345u) >> 1); };
  for (int i = 0; i < 50; ++i) {
    const std::string ident = makeIdent(random);
    const size_t digits = ident.find_first_not_of("0123456789");
    CHECK(ident.size() == 5 && (digits == std::string::npos || digits >= 3));
    CHECK(digits == std::string::npos ||
          ident.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ", digits) ==
              std::string::npos);
  }
  CHECK(identFor({first, odd}, "8KCAB", "SEZ (AZ)", random) == "8944F");
  CHECK(identFor({first, odd}, "8KCAB", "Samedan", random) != "8944F");

  // What the remarks say.
  FlightLog log;
  CHECK(!log.end());
  log.begin({first, "Sedona, Arizona", "Loop", false});
  log.fly(30, 5000, false);
  for (const int s : {65, 91}) log.score(s);
  auto e = log.end();
  CHECK(e && e->minutes == 0 && !log.running());
  CHECK(e && e->remarks == "Flight lesson. Loop: average 7.8, best 9.1 in "
                           "2 maneuvers.");
  log.begin({first, "Sedona, Arizona", "", false});
  log.fly(59, 5000, false);
  CHECK(!log.end()); // too short
  log.begin({first, "Sedona, Arizona", "", false});
  log.fly(59, 5000, false);
  log.crashed(true); // but not if it ends like this
  e = log.end();
  CHECK(e && e->minutes == 0 &&
        e->remarks == "Solo flight over Sedona, Arizona. Crashed.");
  log.begin({first, "Sedona, Arizona", "Loop", false});
  log.crashed(true);
  log.crashed(false); // another try
  log.score(70);
  e = log.end();
  CHECK(e && e->remarks == "Flight lesson. Loop: scored 7.0." &&
        e->score == -1); // not one of the game's
  LogEntry landing = first;
  landing.lesson = 3;
  log.begin({landing, "Sedona, Arizona", "Landing", false});
  log.watched();
  e = log.end();
  CHECK(e && e->remarks == "Flight lesson. Landing: watched the instructor." &&
        lessonMark(e->score) == LessonMark::Star);
  log.begin({first, "Sedona, Arizona", "", false});
  log.fly(119, 5000, false); // full minutes only
  e = log.end();
  CHECK(e && e->minutes == 1 && e->ident == "8944F");
  CHECK(e && e->remarks == "Solo flight over Sedona, Arizona.");
  log.begin({odd, "Samedan", "", true});
  log.fly(60, 5600, true);
  log.fly(60, 8204, true);
  log.fly(0.1, 8210, false);
  log.fly(60, 10448, false);
  log.fly(60, 6000, false);
  e = log.end();
  CHECK(e && e->remarks == "Soaring over Samedan. Released at 8,210 ft, "
                           "highest 10,448 ft.");

  CHECK(cp437FromUtf8("Graub\xc3\xbcnden") == "Graub\x81nden");
  CHECK(LogbookPages::count(0) == 1 && LogbookPages::count(10) == 1 &&
        LogbookPages::count(11) == 2);
}

} // namespace
} // namespace fu

int main() {
  using namespace fu;
  testLzw();
  testResFileFromLgWriter();
  testCompound();
  testRejectsGarbage();
  testMeshRoundTrip();
  testSmoke();
  testThermalPlumes();
  testGrade();
  testFlightTrail();
  testDrawnWheels();
  testLessonArrow();
  testStickPictures();
  testScreenPicture();
  testLayout();
  testLeImage();
  testPeImage();
  testMapPlaces();
  testBriefingPlayer();
  testConfigFile();
  testRawImages();
  testFindGame();
  testLogbook();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all core tests passed\n");
  return 0;
}
