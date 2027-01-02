#include "fu/GameFixes.h"

#include <cstring>

namespace fu::fixes {
namespace {

constexpr int kSpringfield = 3;
constexpr int kSpringfieldStored = 51, kSpringfieldReal = 577;

constexpr GameBug kBugs[] = {
    {"springfield-elevation", "Springfield's airfield elevation is 51 ft",
     "Scenery resource 0x0807 holds each airfield's elevation at +0x124, "
     "which sets the altimeter. Five areas hold the real airport's (Denali "
     "1720, Sugarloaf 885, Sedona 4827, Sky Bryce 1263, Dinan 394 ft); "
     "CAT03LG/SM hold 51, also at +0x120 where the others have 0. Hartness "
     "State Airport is at 577 ft, so the game's altimeter reads 526 ft low "
     "throughout Springfield (confirmed in a memory dump).",
     "fuview uses 577 ft for Springfield's altimeter."},
    {"airspeed-indicator", "Airspeed indicators read 15% high",
     "The getter at 0x4FC44 multiplies the speed along the nose (m/s) by "
     "2.232, which gives mph, but the gauges treat the result as knots: the "
     "Extra's knots dial uses it as is, the Sukhoi's km/h dial multiplies by "
     "1.852 (knots to km/h). So the airspeed indicators read 2.232 / 1.944 "
     "= 1.148 times the true airspeed; only the Pitts's, whose dial is in "
     "mph, reads right.",
     "fuview's cockpit needles show the true airspeed."},
    {"g-meter-dial", "The g-meter dial is printed at the wrong scale",
     "The needles turn by 0xC08 / 65536 of a turn per g (16.9 degrees, "
     "0x6CE64), but the dial's numbers are about 20 degrees per g apart, so "
     "readings off the dial are about 0.83 times the load (telltales "
     "included). The values in memory are right.",
     nullptr},
    {"vertical-speed-factor", "The vertical speed indicator reads 2.6% low",
     "The getter at 0x4FC7C converts m/s to hundreds of ft/min with 1.917 "
     "(0x1EAC0) instead of 1.9685.",
     "fuview's cockpit needles use 1.9685."},
    {"windows95-greetings",
     "The Windows 95 disc has other \"Greetings from\" pictures",
     "SCRNRES.RES holds a picture for each area (0x5dd + area). In the "
     "Windows 95 edition's English file those of the first six areas are "
     "photos of airplanes, with ragged edges, in place of the pictures of "
     "the developers in the FBOs that the DOS edition has. Its French file "
     "still has the DOS edition's, pixel for pixel, with the English words.",
     "flight_unlimited shows the DOS edition's, from the French file. The "
     "five areas that only the Windows 95 edition has keep theirs."},
    {"level-game-heading", "The level game doesn't note its heading",
     "Lesson 2 draws an airspeed, an altitude and a heading to fly (0x5F930), "
     "but writes only the first two on the notepad. Of the heading the panel "
     "only tells how far there is still to turn.",
     "flight_unlimited notes the heading under the other two."},
};

} // namespace

std::span<const GameBug> knownBugs() { return kBugs; }

const GameBug *findBug(const char *id) {
  for (const GameBug &b : kBugs)
    if (std::strcmp(b.id, id) == 0) return &b;
  return nullptr;
}

int fieldElevationFeet(int location, int stored) {
  if (location == kSpringfield && stored == kSpringfieldStored)
    return kSpringfieldReal;
  return stored;
}

std::optional<Altimeter> altimeter(const TerrainArea &area) {
  if (!area.altimeter) return std::nullopt;
  Altimeter a = *area.altimeter;
  a.fieldElevationFeet =
      fieldElevationFeet(area.location, a.fieldElevationFeet);
  return a;
}

int apply(TerrainArea &area) {
  int changed = 0;
  if (const auto a = altimeter(area);
      a && a->fieldElevationFeet != area.altimeter->fieldElevationFeet) {
    area.altimeter = a;
    ++changed;
  }
  return changed;
}

Image greetingsPicture(const GameFiles &files, int area) {
  const bool windows95 = files.find(sceneryFileName("6")).has_value();
  if (windows95 && area >= 0 && area < kDosSceneryCount)
    if (const auto path = files.find("FRNPILE", kScreensFile))
      return fu::greetingsPicture(ResFile::fromBytes(files.read(*path), *path),
                                  area);
  return fu::greetingsPicture(files.openRes(kScreensFile), area);
}

} // namespace fu::fixes
