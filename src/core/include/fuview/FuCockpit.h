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
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "fuview/Aircraft.h"
#include "fuview/FuModel.h"
#include "fuview/Mesh.h"

namespace fuview {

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
  glm::vec2 centre{0.f}; // texels
  glm::vec2 twelve{0.f}; // centre to 12 o'clock on the ring
  glm::vec2 three{0.f};  // centre to 3 o'clock
  std::vector<std::pair<float, float>> scale; // (value, degrees), ascending
};

struct CockpitPanel {
  uint16_t texture = 0; // the panel's texture id (material "texNNNN")
  SpeedUnit speedUnit = SpeedUnit::Knots;
  std::vector<Dial> dials;
  // Needles painted into the texture, to cover (dial index, angle).
  std::vector<std::pair<int, float>> paintedNeedles;
  // The exterior model's canopy texture, if a slip string lies on it.
  uint16_t canopyTexture = 0;
};

const CockpitPanel &cockpitPanel(Aircraft aircraft);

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

// The glider's slip ("yaw") string: a strip of red tape on the canopy in front
// of the pilot (in the cockpit model) holds a string that the airflow blows
// back across the canopy; it shows the slip. The game draws it where its
// models call back with function 1 (op 42), as a straight line. This lays it
// over the canopy of the exterior model instead, in a few segments.
struct YawString {
  static constexpr int kMaxSegments = 8;
  glm::vec3 anchor{0.f}; // where it is taped: cockpit model, viewer axes (m)
  float length = 0.12f;  // m
  // The canopy, in cockpit model coordinates.
  std::vector<std::array<glm::vec3, 3>> canopy;

  // The canopy's height and normal (pointing out) under (x, z), if any.
  bool surface(float x, float z, float &height, glm::vec3 &normal) const;
  // The string's segments + 1 points (1 segment: a straight line, as in the
  // game), from the anchor along `flow` (the relative airflow at the string,
  // cockpit axes), each step turned into the canopy's surface and, with more
  // than one segment, put back onto it. The two models' canopies differ by a
  // few centimetres, so it follows the canopy's shape from the anchor (its
  // height above or below the surface there is kept).
  std::vector<glm::vec3> lay(const glm::vec3 &flow, int segments) const;

  // The air passing the string, from the aircraft's velocity through the air
  // and its turning (rad/s), both in the cockpit's axes (x right, y up, z
  // aft). `eyeOffset` is the cockpit model's origin in the exterior's, which
  // the aircraft turns about.
  glm::vec3 airflow(const glm::vec3 &velocity, const glm::vec3 &spin,
                    const glm::vec3 &eyeOffset) const;

  // The string is drawn as a red ribbon at the end of the cockpit's mesh:
  // addRibbon() adds its vertices and faces once, and appendRibbon() gives the
  // vertices' positions, every frame, after the cockpit's own. It is 3 mm
  // wide and turned to face the eye, but at least about a pixel wide, so that
  // it doesn't break up in a small picture; see pixelSize(). Segments that
  // aren't used collapse onto its end.
  static constexpr int kRibbonVertices = 2 * (kMaxSegments + 1);
  void addRibbon(Mesh &cockpit) const;
  void appendRibbon(const glm::vec3 &flow, int segments, const glm::vec3 &eye,
                    float pixel, std::vector<glm::vec3> &positions) const;
};

// How wide a pixel is, in metres, one metre in front of a camera with this
// vertical field (degrees) and picture height.
float pixelSize(float fovY, int height);

// The direction the string trails in: it follows the airflow, eased.
struct StringFlow {
  glm::vec3 direction{0, 0, 1}, velocity{0.f};
  // `dt` 0: there at once. Below a walking pace the string just lies aft.
  void follow(const glm::vec3 &air, float dt);
};

// The slip string of an aircraft from its two models: taped where the
// cockpit model has red faces within 6 cm of its op 42 callback 1 (the
// tape; else at the callback), lying on the exterior's canopy, moved into
// the cockpit model by `eyeOffset` (see eyeOffset()). nullopt for aircraft
// without one.
std::optional<YawString> yawString(Aircraft aircraft, const Mesh &exterior,
                                   const ModelRig &exteriorRig,
                                   const Mesh &cockpit,
                                   const ModelRig &cockpitRig,
                                   const glm::vec3 &eyeOffset);

} // namespace fuview
