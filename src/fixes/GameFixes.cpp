#include "fuview/GameFixes.h"

#include <cstring>

namespace fu93::fuview::fixes {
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

} // namespace fu93::fuview::fixes
