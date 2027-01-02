#pragma once
// The game's selection screens, from PANEL4.RES: a 640 x 480 picture with
// buttons on it, each of which says what it does. The magazine that an
// aircraft is picked from, the whiteboards that a lesson is picked from and
// the maps with the areas are such layouts. See docs/FORMATS.md, "Layouts".

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "fu/Aircraft.h"
#include "fu/GameData.h"
#include "fu/Mesh.h"
#include "fu/ResFile.h"

namespace fu {

inline constexpr const char *kLayoutFile = "PANEL4.RES";

// What a button does, as FLIGHT.EXE takes it (0x56D08): four bytes, the first
// of which says what the others are.
struct LayoutAction {
  enum class Kind {
    Leave,    // back to the hangar (and whatever isn't known)
    Open,     // another layout: `value` is its id
    Lesson,   // `value` is its number
    Area,     // `value` is its number
    Aircraft, // fly the one shown, from `start`
    Turn,     // the next (`value` 1) or the previous (-1) aircraft, or page
    None,
  };
  enum class Start { Air, Runway, Taxiway };

  Kind kind = Kind::None;
  int value = 0;
  Start start = Start::Air;
};
LayoutAction layoutAction(const std::array<uint8_t, 4> &bytes);

struct LayoutButton {
  int left = 0, top = 0, right = 0, bottom = 0; // in the picture
  Image up, down; // at the top left; down while it is pressed. May be empty.
  Image chosen;   // instead of both where it is what is picked already
  LayoutAction action;
};

struct Layout {
  Image picture;
  std::vector<LayoutButton> buttons;
};

// The disc may have several files of that name; this is the first that holds the
// screens. Throws std::runtime_error without one.
ResFile openLayouts(const GameFiles &files);

// The layout that starts at resource `id`. Throws FormatError, or
// std::runtime_error if the file doesn't have it.
Layout readLayout(const ResFile &file, uint16_t id);

// The magazine's page about an aircraft (0x73290).
Layout aircraftLayout(const ResFile &file, Aircraft aircraft);

// The whiteboards with the lessons: the game's groups (0x57753).
inline constexpr int kLessonLayouts = 8;
constexpr uint16_t lessonLayoutId(int group) {
  return static_cast<uint16_t>(0x438 + 6 * group);
}

// The marks on them for a lesson that was flown (a tick) and one that was
// mastered (a star), in the colours of the layout `id`. They go outside the
// button's top right corner (0x5727D). Empty where the file has none.
struct LessonMarks {
  Image tick, star;
};
LessonMarks lessonMarks(const ResFile &file, uint16_t id);

// The maps with the areas to fly over: America, and Europe with Dinan and, in
// the Windows 95 edition, Bordeaux ([0x139902], 0x577A4). The areas' buttons have a `chosen` look.
inline constexpr int kMapLayouts = 2;
constexpr uint16_t mapLayoutId(int map) {
  return static_cast<uint16_t>(0x469 + 7 * map);
}
constexpr int mapOfArea(int area) { return area == 5 || area == 9 ? 1 : 0; }
Layout mapLayout(const ResFile &file, int map);

// Where a place is on those maps, in the picture's pixels; nothing if it is on
// neither. Both are Mercator maps, measured by 25 cities on them: on average
// within 3 pixels.
struct MapPlace {
  int map = 0;
  float x = 0, y = 0;
};
std::optional<MapPlace> placeOnMap(double latitude, double longitude);

} // namespace fu
