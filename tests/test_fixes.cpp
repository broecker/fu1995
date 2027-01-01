// Tests for the optional fixes library (FUVIEW_WITH_FIXES).

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>

#include "fu/GameFixes.h"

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

void testCatalogue() {
  std::set<std::string> ids;
  for (const auto &b : fixes::knownBugs()) {
    CHECK(b.id && *b.id && b.title && *b.title && b.details && *b.details);
    CHECK(ids.insert(b.id).second); // unique
    CHECK(fixes::findBug(b.id) == &b);
  }
  CHECK(ids.size() >= 4);
  CHECK(fixes::findBug("no-such-bug") == nullptr);
  const fixes::GameBug *spring = fixes::findBug("springfield-elevation");
  CHECK(spring && spring->fix);
}

void testElevation() {
  CHECK(fixes::fieldElevationFeet(3, 51) == 577);
  CHECK(fixes::fieldElevationFeet(3, 600) == 600); // only the known bad value
  for (int loc : {-1, 0, 1, 2, 4, 5})
    CHECK(fixes::fieldElevationFeet(loc, 51) == 51);

  TerrainArea a;
  CHECK(!fixes::altimeter(a));
  CHECK(fixes::apply(a) == 0);
  a.location = 3;
  a.altimeter = Altimeter{51, 279.f};
  const auto fixed = fixes::altimeter(a);
  CHECK(fixed && fixed->fieldElevationFeet == 577 &&
        fixed->referenceGround == 279.f);
  CHECK(a.altimeter->fieldElevationFeet == 51); // the area is left alone
  CHECK(fixes::apply(a) == 1 && a.altimeter->fieldElevationFeet == 577);
  CHECK(fixes::apply(a) == 0); // already fixed

  a.location = 1;
  a.altimeter = Altimeter{885, 362.25f};
  CHECK(fixes::apply(a) == 0 && a.altimeter->fieldElevationFeet == 885);
}

// With the game (FU_DATA): only the Windows 95 disc's first six are others.
void testGreetings(const char *data) {
  const GameFiles files(data);
  const bool windows95 = files.find(sceneryFileName("6")).has_value();
  const ResFile usual = files.openRes(kScreensFile);
  for (int area = 0; area < (windows95 ? kSceneryCount : kDosSceneryCount);
       ++area) {
    const Image fixed = fixes::greetingsPicture(files, area);
    CHECK(fixed.width == 640 && fixed.height == 480);
    CHECK((fixed.rgba != greetingsPicture(usual, area).rgba) ==
          (windows95 && area < kDosSceneryCount));
  }
}

} // namespace
} // namespace fu

int main() {
  using namespace fu;
  testCatalogue();
  testElevation();
  if (const char *data = std::getenv("FU_DATA")) testGreetings(data);
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("all fixes tests passed\n");
  return 0;
}
