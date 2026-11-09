#pragma once
// The instrument panels of the cockpit models (0x1a95 + aircraft). Each panel
// is one texture with empty dials: the game paints the needles into it, so
// they distort with the texture as it is mapped onto the panel. This
// describes each dial (where it is in the texture, its scale) and paints the
// needles for a set of readings.
//
// A dial is an ellipse in the texture: its centre and the vectors from there
// to 12 and to 3 o'clock on the scale's ring, in texels. That covers dials
// drawn squeezed or stretched along x or y (the Decathlon's and Pitts's are
// about three times as tall as wide) and skewed ones. Angles on a scale are
// degrees clockwise from 12 o'clock on the undistorted dial, and may run
// past 360 (the Grob's airspeed indicator goes round more than once).
//
// The positions and scales were measured on the textures by drawing them over
// the dials; the airspeed scales of the Extra, Pitts and Sukhoi are the
// game's own needle tables (docs/FORMATS.md).

#include <array>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "fuview/Mesh.h"

namespace fu93::fuview {

enum class Instrument {
  Airspeed,      // in the panel's speed unit
  Altimeter,     // feet: two hands, 1000 and 10000 ft a turn
  VerticalSpeed, // feet per minute
  Variometer,    // knots, up and down
  GMeter,        // g
  Tachometer,    // hundreds of RPM
};

enum class SpeedUnit { Knots, MilesPerHour, KilometresPerHour };

struct Dial {
  Instrument instrument;
  std::array<float, 2> centre; // texels
  std::array<float, 2> twelve; // centre to 12 o'clock on the ring
  std::array<float, 2> three;  // centre to 3 o'clock
  std::vector<std::pair<float, float>> scale; // (value, degrees), ascending
};

struct CockpitPanel {
  uint16_t texture = 0; // the panel's texture id (material "texNNNN")
  SpeedUnit speedUnit = SpeedUnit::Knots;
  std::vector<Dial> dials;
  // Needles painted into the texture, to cover (dial index, angle).
  std::vector<std::pair<int, float>> paintedNeedles;
};

// The panel of aircraft 0..4, or nullptr.
const CockpitPanel *cockpitPanel(int aircraft);

// Where a dial's needle points for a value: the scale interpolated, held at
// its ends.
float dialAngle(const Dial &dial, float value);

// What the instruments are given, in physical units.
struct InstrumentReadings {
  float airspeed = 0;      // m/s along the nose
  float altitude = 0;      // feet, as the altimeter shows (Altimeter::feet)
  float verticalSpeed = 0; // m/s, up
  float load = 1;          // g
  // The g-meter's telltales: the lowest and highest load so far (g, held
  // within +-10 as the game does, 0x6CE64); drawn if set.
  bool telltales = false;
  float loadMin = 1, loadMax = 1;
  float rpm = 0;
  // Read as the game does, with its unit slips (see the fixes library's
  // airspeed-indicator and vertical-speed-factor): the airspeed converted to
  // mph (x 2.232) and shown on knots dials as is and on km/h dials times
  // 1.852; feet per minute times 191.7 instead of 196.85.
  bool asGame = true;
};

// The value a dial shows for these readings, in its own units.
float dialValue(const Dial &dial, SpeedUnit unit, const InstrumentReadings &r);

// Paints the needles for these readings into `panel`, a copy of the panel's
// texture `clean` (same size; it is overwritten from `clean` first): white
// needles with a dark hub, the altimeter's long and short hands, the
// g-meter's telltales (red: lowest, green: highest) under its needle, and the
// panel's painted needles covered in the dial's colour.
void paintNeedles(Image &panel, const Image &clean, const CockpitPanel &p,
                  const InstrumentReadings &r);

} // namespace fu93::fuview
