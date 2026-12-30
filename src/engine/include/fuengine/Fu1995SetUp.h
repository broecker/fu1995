#pragma once
// The parameters of the game's flight model, out of the player's own
// FLIGHT.EXE. The game keeps no file of them: it sets them in code (0x42CC0
// and one routine per aircraft: numbers moved to globals), then works out
// tables from the wing's geometry. Here the numbers are read out of that code
// by following it, and the tables are computed by a port of the game's.
// docs/FLIGHT_MODEL.md, "The parameters", has the addresses.

#include <cstdint>
#include <functional>
#include <map>

#include "fu/Aircraft.h"
#include "fu/Binary.h"

namespace fuengine::fu1995 {

using fu::Aircraft;

// The game came for DOS (1995) and for Windows 95 (1996), and later DOS CDs
// have a newer build (January 1996). FLIGHT.EXE differs, the flight model's
// set-up in it only in form; in the newer DOS one only by its addresses.
enum class Edition { Dos, Windows, Dos1996 };

// The game's globals after its set-up, by address (raw 32-bit values). The
// addresses are the first DOS edition's, for any.
using Globals = std::map<uint32_t, int32_t>;

// The game's code: `size` bytes at a file address, with addresses in it
// `dataShift` above those of the file (0 for the file itself, 0x201000 in a
// memory dump). Throws if there is nothing there.
struct GameCode {
  std::function<fu::ByteView(uint32_t address, size_t size)> at;
  uint32_t dataShift = 0;
  Edition edition = Edition::Dos;
};

// Follows straight-line code from `from` until it returns or gets to `to`,
// changing `globals`. Throws fu::FormatError at anything else than the
// plain moves and sums the game's set-up consists of.
void follow(const GameCode &code, uint32_t from, uint32_t to, Globals &globals);

// What the game's set-up of an aircraft leaves in its globals.
Globals setUp(const GameCode &code, Aircraft aircraft);

// The contents of a parameters file (Fu1995Engine::loadParameters reads it)
// with all aircraft.
fu::Bytes parametersFile(const GameCode &code);
// The same from FLIGHT.EXE, of any of these CDs; throws fu::FormatError if it
// is another.
fu::Bytes parametersFile(fu::ByteView flightExe);

} // namespace fuengine::fu1995
