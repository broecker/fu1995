#pragma once
// The game's FBO, the room its main menu is: CDROM/GENPILE/FBOnnRES.RES, one
// for each area, with the airplanes and the furniture from MODELRES.RES. See
// docs/FORMATS.md, "The FBO".
//
// Positions are the scene's: x to the east, y to the north, z up, one unit is
// one cube of the room, which is about 2.7 m. Headings turn counter-clockwise
// from north, seen from above. The meshes and matrices are for the viewer's axes.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "fu/Aircraft.h"
#include "fu/GameData.h"
#include "fu/Mesh.h"

namespace fu {

struct FboWall {
  enum Side { North, South, East, West, Ceiling, Floor };
  Side side = North;
  bool seeThrough = false; // colour 0 shows what is outside
  uint16_t texture = 0;
};

struct FboCube {
  int x = 0, y = 0, z = 0;    // its south-west corner
  std::vector<FboWall> walls; // a side without one is open
};

struct FboObject {
  int group = 0;
  uint16_t model = 0;      // ModelLibrary's id
  glm::vec3 position{0.f}; // of the model's origin
  float heading = 0;       // radians
  bool lit = false;        // the others have the light painted on
  bool clickable = false;
  bool turns = false; // while it is looked at
  float scale = 1;
};

struct FboScene {
  glm::vec3 start{0.f}; // the player's, at the height of the eyes
  float heading = 0;    // radians
  std::vector<FboCube> cubes;
  std::vector<FboObject> objects;
};

// Throws FormatError.
FboScene parseFboScene(ByteView data);

// What a click on an object does. The game goes by the object's place in the
// scene's list, which starts with the same ones in every room (Windows 95
// FLIGHT.EXE, 0x4552b4).
struct FboAction {
  enum class Kind {
    None,
    Map,
    Hoops,
    Lessons,
    Logbook,
    Aircraft,
    Quit,
    Options,
    Drink, // the vending machine opens a can
    Credits,
  };
  Kind kind = Kind::None;
  Aircraft aircraft = Aircraft::Extra;
};
FboAction fboAction(size_t place);

// The labels of the objects, by their place in the list, in STRINGS.RES.
constexpr uint16_t kFboLabels = 0x259;
// SOUNDFX.RES: a can is opened, and the arcade cabinet's noises.
constexpr uint16_t kFboCanSound = 0x4dd;
constexpr uint16_t kFboFirstArcadeSound = 0x4de, kFboLastArcadeSound = 0x4e4;
// FBOSOUND.RES: what is heard from outside now and then: dogs, airplanes, ...
constexpr const char *kFboSounds = "FBOSOUND.RES";
constexpr uint16_t kFboFirstSound = 0x578, kFboLastSound = 0x587;

struct FboRoom {
  FboScene scene;
  // The walls' pictures, by id; those of see-through walls have alpha 0 where
  // the view outside shows.
  std::map<uint16_t, std::shared_ptr<Image>> textures;
  // All around the room, from the north clockwise, its horizon halfway down;
  // null if the game's files don't have it.
  std::shared_ptr<Image> outside;
};

// "FBO10RES.RES" for area 8: the number is octal.
std::string fboFileName(int area);
// Throws std::runtime_error or FormatError.
FboRoom loadFboRoom(const GameFiles &files, int area);

// Puts right what the game's rooms have out of place: Sedona's and Springfield's
// vending machines, which stand in the wall and can't be clicked, and airplanes
// that are sunk into their table or float over it. `bounds`: the objects'
// models', in the same order.
void tidyFboScene(FboScene &scene, int area, std::span<const Bounds> bounds);
// Takes away triangles that lie exactly on another one and have a single texel
// for a picture where the other one has a proper one: a table has each of its
// faces twice, once for each side.
void removeDoubles(Mesh &mesh);

// The scene's axes to the viewer's, a rotation.
constexpr glm::vec3 fboToViewer(const glm::vec3 &p) { return {p.y, p.z, p.x}; }

// The walls, floors and ceilings, with what is outside around them.
Mesh fboRoomMesh(const FboRoom &room);
// Where an object's model is, turned by `turned` radians more than the scene
// says.
glm::mat4 fboObjectMatrix(const FboObject &o, float turned = 0);

} // namespace fu
