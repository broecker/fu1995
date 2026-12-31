#pragma once
// Flight Unlimited 3D models (CDROM/GENPILE/MODELRES.RES).
//
// A model is a header followed by a program for Looking Glass's 3D interpreter
// (interp.asm r1.38, the version in FLIGHT.EXE). The decoder follows every
// branch of that program once and collects all polygons, so the result is the
// whole model regardless of view direction. See docs/FORMATS.md for the layout
// and the opcode table.
//
// The input is untrusted: every read is bounds-checked, every instruction is
// visited at most once, nesting is limited, and malformed programs throw
// FormatError.

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include "fu/Aircraft.h"
#include "fu/Binary.h"
#include "fu/Mesh.h"
#include "fu/ResFile.h"

namespace fu {

struct ModelHeader {
  std::string name;
  uint16_t polygons = 0;
  uint16_t points = 0;
  uint16_t parameters = 0; // u16 at 0x4e: how many the program's joints use
  size_t programStart = 0;
};

// Parses the fixed model header; throws FormatError if the data isn't an
// interpreter model.
ModelHeader parseModelHeader(ByteView data);

// Decodes one model. `vcolors` is the shared colour table; `textures[i]` is the
// material for texture index i of this model's texture list (tmap polygons with
// an index outside the list get a magenta placeholder).
//
// Flight Unlimited's model axes are x toward the tail, y toward the right wing,
// z up, in metres. The mesh is Y-up with the nose toward -Z and the right wing
// toward +X (checked against the registration lettering, which reads correctly
// on both sides of the fin).
Mesh decodeModel(ByteView data, std::span<const Rgba> vcolors,
                 std::span<const Material> textures);

// The moving parts of a model: its sub-objects (ops 40 and 41), which the game
// animates per frame from a list of parameters passed when it draws the model
// (copied to a table at 0x140094 in FLIGHT.EXE). Op 40 rotates the part about
// its local x axis (the hinge) by its parameter's angle; op 41 slides it along
// local x by its parameter's distance. On the aircraft the parameters are the
// control surfaces: see aircraftParameters().
struct ModelJoint {
  int parent = -1;     // enclosing joint, -1 = the body
  int parameter = 0;   // index into the parameter list
  bool slides = false; // op 41: translate instead of rotate
  // Rest transform (all parameters 0), absolute: viewer position = origin +
  // rotation · local, with local in the model's own axes (x toward the tail, y
  // right, z up) as the program defines the part.
  glm::vec3 origin{0.f};
  glm::mat3 rotation{1.f};
  glm::vec3 hinge{0.f}; // local x (the hinge or slide direction) in viewer axes
};

// Op 42: the program calls back into the game at a point, to draw something
// there itself: 0 is the propeller hub of the powered aircraft, 1 the
// glider's slip string, where it is taped to the canopy.
// Also used for:
// Op 44: Special points. Used here to define 'attachment points' for smoke
// systems. Most airplane only have one, the Grob glider has two.
struct ModelCallback {
  int index = 0;           // which function
  glm::vec3 position{0.f}; // viewer axes, at rest
  int joint = -1;          // the part it moves with, -1 = the body
};

struct ModelRig {
  std::vector<ModelJoint> joints;
  std::vector<ModelCallback> callbacks;
  std::vector<ModelCallback> specials;
  std::vector<int> vertexJoint; // per mesh position: -1 = the body
  int parameterCount = 0;       // from the model header (u16 at 0x4e)

  bool empty() const { return joints.empty(); }
  // For each joint, the affine transform from the rest pose to the pose for
  // these parameters: rotations in degrees, slides in metres. Missing
  // parameters count as 0.
  std::vector<glm::mat4> pose(std::span<const float> params) const;
  // The rest positions moved to that pose.
  std::vector<glm::vec3> posed(std::span<const glm::vec3> rest,
                               std::span<const float> params) const;
};

struct RiggedModel {
  Mesh mesh;
  ModelRig rig;
};

RiggedModel decodeRiggedModel(ByteView data, std::span<const Rgba> vcolors,
                              std::span<const Material> textures);

// Where a cockpit model's origin (the pilot's eye) lies in its exterior
// model, in viewer axes (metres): the two models were built separately, so
// this lines up their rudder hinges (the first joint driven by parameter 3).
// nullopt if either has none.
std::optional<glm::vec3> eyeOffset(const ModelRig &exterior,
                                   const ModelRig &cockpit);

// How far above a cockpit model's origin the pilot's eye is, estimated (m):
// the origin sits about halfway down the instrument panel, so this takes the
// top of the panel (textured faces toward the pilot, near the centre line,
// 0.3-1.2 m ahead) plus 15 cm. The game's own value is not known.
float cockpitEyeHeight(const Mesh &cockpit);

// The parameters the game passes when it draws an aircraft,
// from FLIGHT.EXE at 0x678A0, for the recorded control values (elevator,
// aileron, rudder; positive aileron rolls left) and the last sample field
// (engine RPM, or the airbrake lever for the glider: 127 = closed):
//   0 left aileron  aileron / 4 turn     1 right aileron  -aileron / 4 turn
//   2 elevator      elevator / 6 turn    3 rudder         rudder / 4 turn
//   Pitts: 4, 5 the upper ailerons, as 0 and 1
//   Grob:  4..7 wing bend, from the load along the aircraft's up axis
//          (m/s², 9.8 = 1 g): load * 0xA7 / 65536 / 12 turn, about 0.75 deg
//          per g at each of the four hinges; 8, 9 airbrakes, sliding up to
//          1/8 m
// Rotations come out in degrees, slides in metres.
std::vector<float> aircraftParameters(Aircraft aircraft,
                                      std::span<const float, 3> controls,
                                      float lastField, float load = 0.f);

// Standard gravity as FLIGHT.EXE uses it (0x9CCCC in 16.16).
constexpr float kGameGravity = 9.8f;

// A piece an aircraft breaks into in a crash: a small model of its own. The
// mesh is as decodeModel() gives it, around the middle of the piece; the sizes
// are in the game's axes (x toward the tail, y right, z up; metres).
struct ModelPart {
  std::string name;        // "a0lflap"
  glm::vec3 halfSize{0.f}; // of the box around it
  glm::vec3 center{0.f};   // the middle of the piece in the whole aircraft
  Mesh mesh;
};

struct ModelInfo {
  uint16_t id = 0;
  std::string name;
  uint16_t polygons = 0;
  uint16_t points = 0;
};

class ModelLibrary {
public:
  static constexpr uint16_t kFirstModel = 0x1a90;
  static constexpr uint16_t kLastModel = 0x1ac2;
  static constexpr uint16_t kFirstParts = 0x1a9a;   // + aircraft
  static constexpr uint16_t kTextureLists = 0x1af4; // + (model - kFirstModel)
  static constexpr uint16_t kColorTable = 0x1ac7;
  static constexpr uint16_t kPaletteOffset =
      200; // palette of texture t is resource t + 200

  explicit ModelLibrary(ResFile res); // MODELRES.RES

  // Models with a valid interpreter header, in resource order.
  const std::vector<ModelInfo> &models() const { return models_; }
  // Model by resource id ("0x1a92", "6802") or by name ("pitts",
  // case-insensitive).
  std::optional<uint16_t> lookup(const std::string &idOrName) const;
  const std::vector<Rgba> &colorTable() const { return vcolors_; }

  Mesh load(uint16_t id) const;
  RiggedModel loadRigged(uint16_t id) const;
  // The pieces of a wrecked aircraft. Throws FormatError.
  std::vector<ModelPart> parts(Aircraft aircraft) const;

private:
  std::vector<Material> textureMaterials(uint16_t modelId) const;
  std::shared_ptr<Image> texture(uint32_t textureId) const;

  ResFile res_;
  std::vector<Rgba> vcolors_;
  std::vector<ModelInfo> models_;
  mutable std::map<uint32_t, std::shared_ptr<Image>> textureCache_;
};

} // namespace fu
