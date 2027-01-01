#pragma once

// Bugs in Flight Unlimited's data and code, found while decoding it, and
// fuview's fixes for those that affect what it shows.
//
// fuview_core always reads the game's data as it is. This library is separate
// and optional (CMake option FUVIEW_WITH_FIXES), and nothing in it changes data
// unless a caller asks: the programs apply the fixes by default and can switch
// them off to show the game as it ships. docs/FORMATS.md has the evidence for
// each bug.

#include <optional>
#include <span>

#include "fu/FuScreens.h"
#include "fu/FuTerrain.h"
#include "fu/GameData.h"

namespace fu::fixes {

struct GameBug {
  const char *id;      // stable name, e.g. "springfield-elevation"
  const char *title;   // one line
  const char *details; // what the game does wrong, and how we know
  const char *fix;     // what fuview does about it; nullptr if nothing
};

// Every bug found so far, in the order they were found.
std::span<const GameBug> knownBugs();
// The bug called `id`, or nullptr.
const GameBug *findBug(const char *id);

// The airfield elevation (feet) that location 0..5 should have, given the
// value stored in its scenery file. Unchanged unless it is a known bug.
int fieldElevationFeet(int location, int stored);

// The area's altimeter with its data fixed; nullopt if it has none.
std::optional<Altimeter> altimeter(const TerrainArea &area);

// Applies every data fix to an area loaded from the game files. Returns the
// number of fixes that changed something.
int apply(TerrainArea &area);

// The "Greetings from ..." picture of area 0 ... 10, the DOS edition's where
// the Windows 95 edition's disc has another. Throws if there is none.
Image greetingsPicture(const GameFiles &files, int area);

} // namespace fu::fixes
