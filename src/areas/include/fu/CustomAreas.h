#pragma once
// Custom areas: terrains that aren't the game's, made from open aerial photos
// and height data by src/tools/fu_area. Each is one zip file, or a folder with
// the same files:
//
//   area.conf    text, "key = value" (ConfigFile.h); see AreaInfo
//   heights.png  16-bit grey, 64 samples per tile and one more at the end, the
//                north row first: height.base + sample * height.step metres
//   photo.jpg    or photo.png: photo.pixels squared for every tile
//   water.png    white on lakes, 128 pixels squared for every tile; may be
//                missing
//   map.png      a picture for the game's map, up to 64 x 64; may be missing
//   loading.jpg  or loading.png: the picture that shows while the area loads,
//                "Greetings from ..."; may be missing. See docs/CUSTOM_FBO.md
//   towplane.rec the tow plane's flight, recorded in flight_unlimited over this
//                area, from a rope's length ahead of start.runway; may be
//                missing, then the glider can't start on the ground
//   fbo.glb      the FBO, or fbo.gltf with the files it names; may be missing,
//                then it is Sedona's. See docs/CUSTOM_FBO.md
//
// A tile is the game's size, 768 m. North is up, and heights are metres above
// sea level. The file's name without .zip is the area's id, "samedan".

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "fu/ConfigFile.h"
#include "fu/FuFbo.h"
#include "fu/FuRecording.h"
#include "fu/FuTerrain.h"

namespace fu::areas {

// What area.conf says.
struct AreaInfo {
  std::filesystem::path path;
  std::string id;
  std::string name, region, airport; // "Samedan", "Graubünden", ...
  std::string credit;    // whose photos and heights, with " | " between
                         // the sources; empty: it doesn't say
  std::string season;    // of the photo, "summer"; may be empty
  std::string photoDate; // "2023-07"; may be empty
  // Where the sun was when the photo was taken, if given: degrees clockwise
  // from north, and degrees up.
  std::optional<glm::vec2> sun;
  int columns = 0, rows = 0;
  int photoPixels = 256;                // per tile
  float heightBase = 0, heightStep = 0; // metres
  // The airfield's latitude and longitude in degrees, if given.
  std::optional<glm::dvec2> position;
  std::optional<AirfieldInfo> airfield;
  std::optional<FboPlace> fbo; // where the FBO stands, if given
  // From the airfield's place on the game's map to the picture's middle, in
  // the map's pixels, where others are in the way.
  glm::ivec2 mapOffset{0};

  // "Samedan, Graubünden", or the name alone.
  std::string displayName() const;
  bool towplane = false; // it brings a towplane.rec
};

// Throws FormatError, saying which value is missing or makes no sense.
AreaInfo parseAreaInfo(const ConfigValues &values);

// Where they are looked for: in the folder `named` alone, or if that is empty
// in the current folder, the program's (programFolders() in FindGame.h), and
// "areas" in dataFolder(). Each folder is in there once.
std::vector<std::filesystem::path> areaFolders(const std::string &named = "");

// The areas directly in these folders, by name. Links to an area's zip file or
// folder count, whatever their name; the area's id is the link's name then. Of
// two with the same id the first folder's goes. One that can't be read is left
// out and `problems` says why; other zip files and folders, those without an
// area.conf, are passed over. A folder that isn't there has none.
std::vector<AreaInfo>
findAreas(const std::vector<std::filesystem::path> &folders,
          std::vector<std::string> *problems = nullptr);
// The one with this id, in any case; nothing if there is none. Throws
// FormatError if none with this id can be read.
std::optional<AreaInfo>
findArea(const std::vector<std::filesystem::path> &folders,
         const std::string &id);

// Its map.png; nothing if there is none. Throws FormatError.
std::optional<Image> readMapPicture(const AreaInfo &area);
// Its loading.jpg or loading.png, likewise.
std::optional<Image> readLoadingPicture(const AreaInfo &area);

// Its FBO, with anchors but not furnished (furnishFbo()); nothing if it has none
// of its own. Throws FormatError.
std::optional<FboRoom> loadFbo(const AreaInfo &area);
// Where that or the usual one stands: where area.conf says, else beside the
// taxiway's start, looking at the runway, else in the middle of the area.
FboPlace fboPlace(const AreaInfo &area);

// For the terminal: the folders looked in, each area found in them with its
// file (and where that leads, through a link), which of them have the same
// name, and what was left out (findAreas()'s `problems`).
std::string listing(const std::vector<std::filesystem::path> &folders,
                    const std::vector<AreaInfo> &areas,
                    const std::vector<std::string> &problems);

// For the terminal, when it is loaded: the file it is from, whether there is a
// tow plane in it, and whose photos and heights it has.
std::string describe(const AreaInfo &area);

// Its towplane.rec; null if there is none. Named "<id>-towplane.rec", so that
// Recording::isNamedAfter() knows it. Throws FormatError, also if it isn't of
// this terrain or doesn't start where a tow plane stands, within 100 m of
// start.runway. loadArea() also asks for it to start on the ground.
std::shared_ptr<const Recording> readTowplane(const AreaInfo &area);

// Its terrain, ready to fly over. Throws FormatError.
LoadedArea loadArea(const AreaInfo &area);

} // namespace fu::areas
