#pragma once
// Flight Unlimited hoop courses (HD/GENPILE/HOOPnnn.DAT), each flown by the
// ghost HOOPnnnG.REC. See docs/FORMATS.md for the layout and the code in
// FLIGHT.EXE that reads (0x49128) and draws (0x47A84) them.
//
//   0x000  5 high scores: four 16.16 split times and the hoops missed (i32)
//   0x064  5 pilot names, 20 bytes each
//   0x0C8  5 aircraft: 6 + 16 * aircraft
//   0x0DC  course header (0x24 bytes): +0 the hoop count (i16)
//   0x100  0x34 bytes, not yet known
//   0x134  the hoops, 0x44 bytes each:
//          +0 kind (bits 0-5) and pulse flag (bit 6), +1 size r (texels),
//          +2 colour (first of four palette shades), +3 .. +0xF in-memory
//          state; +0x10 position (16.16 texels: x east, y south, z up);
//          +0x1C a 3x3 matrix (16.16) whose row 0 is the ring's axis, against
//          the direction of flight; +0x40 two i16: wraps of the 1536-texel
//          world in x and y.
//
// The number nnn is the course number in octal (HOOP013 is course 11).

#include <array>
#include <optional>
#include <string>
#include <vector>

#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>

#include "fuview/Aircraft.h"
#include "fuview/Binary.h"
#include "fuview/LgImage.h"
#include "fuview/Mesh.h"

namespace fuview {

struct Hoop {
  static constexpr float kMetresPerUnit = 3.f; // a texel
  int kind = 0;         // 1: pyramids at +-45 deg and a 1/8 larger ring
  bool pulsing = false; // the ring grows and shrinks (0x49730)
  int size = 8;         // r, in texels: the pyramids sit about 2r out
  int colour = 0; // as stored: whatever the game last set (see hoopColour)
  // Game metres, as the recordings use them (x east, y north, z up), with the
  // file's wraps applied.
  glm::vec3 position{0.f};
  // The ring's axes in game axes: the stored matrix's rows, as columns (unit
  // length times a scale of about 0.8-1). axes[0] points back against the
  // direction of flight; game position = position + texels · axes · local.
  glm::mat3 axes{1.f};
  int wrapX = 0, wrapY = 0;

  // The direction of flight through the ring (unit).
  glm::vec3 direction() const;
  // Size and offset of the pyramids, in texels (0x47AE7, 0x47B19): s, and the
  // ring's r (times 9/8 for kind 1).
  float pyramidSize() const;
  float ringSize() const;
  // The pyramids' angles about the ring's axis, in degrees.
  std::array<float, 6> angles() const;
};

struct HoopScore {
  std::array<float, 4> splits{}; // s, at each quarter of the course
  int missed = 0;
  std::string pilot;
  std::optional<Aircraft> aircraft;
};

struct HoopCourse {
  static constexpr size_t kHeaderSize = 0x134, kHoopSize = 0x44;
  static constexpr int kWorldTexels = 1536; // 2 x 3 tiles of 256 texels

  int number = -1; // the course number, from the name (octal)
  std::array<HoopScore, 5> scores;
  std::vector<Hoop> hoops;

  // Throws FormatError if the size doesn't match the hoop count.
  static HoopCourse parse(ByteView data, int number = -1);
  // "HOOP013.DAT", "hoop013g.rec", "HOOP013" -> 11; -1 if not a hoop name.
  static int numberFromName(const std::string &name);
  // 11 -> "HOOP013.DAT".
  static std::string fileName(int number);

  // Moves the whole course by whole world repeats (4608 m) so that its first
  // hoop lies nearest `start`: the files keep wrap counts from wherever the
  // course was laid out, while a ghost starts in the first repeat.
  void alignTo(const glm::vec3 &start);
};

// The hoop as the game draws it (0x47864, 0x47A84): six triangular pyramids
// pointing at the ring's centre, in game metres. Each pyramid's four faces
// take four consecutive palette shades from `colour`; the pyramid numbered
// `highlight` (0..5) uses colour 51 instead, as the game marks the next hoop.
// `pulse` scales the ring (pulsing hoops).
Mesh hoopMesh(const Hoop &hoop, const Palette &palette, int colour,
              int highlight = -1, float pulse = 1.f);

// The colour the game gives hoop `index` (0x4A21F): green (14) for kinds 3
// and up; blue (21) for kind 1 and red (1) otherwise, a shade darker for
// every three hoops away from `next` (at most four), when a run is on
// (next >= 0). (Hoops flown or missed get other colours from their status,
// not yet known.)
int hoopColour(const Hoop &hoop, int index, int next = -1);

// The game's pulse for a pulsing hoop at time t (s): a triangle wave between
// 0 and 2 over 4 s, at least 1/r (0x49730).
float hoopPulse(const Hoop &hoop, int index, float t);

} // namespace fuview
