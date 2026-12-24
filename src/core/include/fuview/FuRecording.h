#pragma once
// Flight Unlimited flight recordings (RECORD/DEMO.nn, TOWPLANE.n, PLANE.TOW,
// RECf.ll; GENPILE/HOOPnnnG.REC): the demo flights, tow-plane paths, saved
// flights and hoop-course ghosts the game replays. Written by Recording in the
// game's src/flite/recorder.cc and recfile.cc (see docs/FORMATS.md for the
// layout and the code in FLIGHT.EXE).
//
//   18-byte header: u8 version (1), u32 area (0..5), u32 aircraft (0..4),
//   u8 0, u32 width, u32 depth: the size of the terrain it was recorded on, in
//   128 m units (6 per tile)
//   then blocks of 4008 bytes: 50 slots of 80 bytes, then two int32:
//     +4000 first status slot (counts down from 50)
//     +4004 last sample slot  (counts up from -1)
//   Samples fill a block from the front, status records from the back.
//
// A sample is 20 int32 in 16.16 fixed point: time (s); position (m: x east,
// y north with the area's north-west corner at 0, z up); a rotation whose rows
// are the plane's right, forward and up axes; velocity (m/s); three control
// inputs (-1 ... 1); engine RPM.
//
// The game's world repeats the area and its mirror image: positions wrap at
// twice the area's size (x in [0, 2W), y in (-2H, 0]), so a flight that
// leaves the area jumps by 2W or 2H. unwrap() removes those jumps.
//
// Some demos were recorded on other terrain layouts (the header's size differs
// from today's area: swapped, or a 3 x 3 airfield); they don't meet the
// ground of the current scenery. A 3 x 3 size (18 x 18) is the SM file's world:
// the airfield tile and its neighbours (smOrigin places it in the LG area).

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>

#include "fuview/Binary.h"
#include "fuview/FuTerrain.h"
#include "fuview/GameData.h"
#include "fuview/Mesh.h"

namespace fuview {

struct RecordingSample {
  float time = 0;                  // seconds since the recording started
  glm::vec3 position{0.f};         // game metres: x east, y north, z up
  glm::mat3 axes{1.f};             // columns: right, forward, up; unit length
  glm::vec3 velocity{0.f};         // m/s
  std::array<float, 3> controls{}; // elevator, aileron, rudder (inferred)
  // Engine RPM; for the glider the airbrake lever (127 = closed).
  float rpm = 0;
  // The load along the up axis, in m/s² (9.8 = 1 g): the change in velocity
  // plus gravity, as the game works it out in playback (FLIGHT.EXE 0x76DE6)
  // for the g-meter and the glider's wing bend. Computed, not stored.
  float load = 0;
};

// The records at the back of each block: a time and a raw snapshot that is not
// decoded (it holds values that look like heap addresses).
struct RecordingStatus {
  float time = 0;
  std::array<int32_t, 20> raw{};
};

class Recording {
public:
  static constexpr size_t kHeaderSize = 18;
  static constexpr size_t kBlockSize = 4008;
  static constexpr int kSlots = 50;
  static constexpr size_t kSlotSize = 80;
  static constexpr int kAircraftCount = 5;

  // Throws FormatError if the data is not a version-1 recording (SUPER.DMO,
  // for one, is a different format).
  static Recording parse(ByteView data, const std::string &name);

  std::string name;                          // the file name
  std::array<uint8_t, kHeaderSize> header{}; // as stored
  int area = 0;                              // scenery 0..5 (CATnnLG)
  int aircraft = 0;                          // 0..4, see aircraftName()
  int width = 0, depth = 0; // recorded terrain size in kSizeUnit (m)
  static constexpr float kSizeUnit = 128.f;
  std::vector<RecordingSample> samples; // in time order
  std::vector<RecordingStatus> status;  // in time order

  // Fills each sample's load from the velocities and axes (parse() does).
  void computeLoads();

  float startTime() const;
  float endTime() const;
  // The pose at time t (clamped to the recording): position from the
  // neighbouring samples and their velocities, orientation by slerp.
  RecordingSample at(float t) const;
  Bounds bounds() const; // of the positions, in game metres

  // Makes the track continuous where the game wrapped it (a jump of more than
  // half a period between samples), given the area's size in game metres.
  // Returns the number of jumps removed.
  int unwrap(float areaWidth, float areaDepth);
  // With the size the header records.
  int unwrap();
  // Whether it was recorded on terrain of this area's size and orientation.
  bool matches(const TerrainArea &area) const;
  // Recorded on a 3 x 3 world: an SM file, the tiles around the airfield.
  bool onAirfieldTiles() const { return width == 18 && depth == 18; }
  // Where the recording's origin lies in the area, in game metres: (0, 0)
  // unless it was recorded on the airfield's 3 x 3 tiles.
  glm::vec3 origin(const TerrainArea &area) const;
};

// "Extra 300S" ... "Grob G103 Twin II" for 0..4; the models are 0x1a90 + i.
const char *aircraftName(int aircraft);
inline uint16_t aircraftModel(int aircraft) {
  return static_cast<uint16_t>(0x1a90 + aircraft);
}
// The aircraft as seen from its cockpit (0x1a95 + i; FLIGHT.EXE loads it with
// the others at 0x192DB): a simpler model whose origin is the pilot's eye.
// 0x1aa9 + i are lower-detail versions.
inline uint16_t cockpitModel(int aircraft) {
  return static_cast<uint16_t>(0x1a95 + aircraft);
}

// Game coordinates to the area's mesh coordinates (x east, y up, z south,
// centred on the grid): positions use the area's tile size and height step,
// so recorded altitudes stay on the ground the mesh shows.
glm::vec3 gameToArea(const TerrainArea &area, const glm::vec3 &game);
// Directions (axes, velocity): (x, y, z) -> (x, z, -y), not scaled.
inline glm::vec3 gameDirection(const glm::vec3 &v) { return {v.x, v.z, -v.y}; }

// Every recording on the CD: RECORD/* (demos, tow planes, saved flights),
// GENPILE/*.REC (hoop ghosts) and GENPILE/SUPER.0..4, sorted by folder and
// name. RECORD/SUPER.DMO is among them but in another format: parse rejects it.
std::vector<std::string> recordingPaths(const GameFiles &files);

// The height the game adds to a recording's z when it replays it (the
// recorder took [0x1ACD58] off when it recorded): 0, so that a demo flies
// where the airplane is, except for the landing demo, DEMO.03, which it puts
// on the runway (0x77A46): the area's highest ground (Scenery::
// highestGround) less 627.72 m.
float replayHeightOffset(const std::string &name, float highestGround);

// A lesson's demo (DEMO.nn) made ready to fly over an area, without the jumps
// of the world's wrapping. Over the area it was recorded on it stays where it
// was flown. Over another (`ownArea` false), or if it was recorded on an older
// layout of this one, its start is moved over the point `over` (x and y,
// game metres), to the lesson's altitude (`minAltitude` over the highest
// ground) + 100 m, where the game lifts the airplane before a demo, or higher
// if the demo would come near the ground. The landing demo can't be moved:
// over another area this throws std::runtime_error.
Recording placedDemo(const Recording &demo, const TerrainArea &area,
                     bool ownArea, float highestGround, float minAltitude,
                     const glm::vec3 &over);

} // namespace fuview
