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

#include "fuview/Aircraft.h"
#include "fuview/Binary.h"

namespace fuengine::fu1995 {

using fuview::Aircraft;

// The game's globals after its set-up, by address (raw 32-bit values).
using Globals = std::map<uint32_t, int32_t>;

// The game's code: `size` bytes at a file address, with addresses in it
// `dataShift` above those of the file (0 for the file itself, 0x201000 in a
// memory dump). Throws if there is nothing there.
struct GameCode {
  std::function<fuview::ByteView(uint32_t address, size_t size)> at;
  uint32_t dataShift = 0;
};

// Follows straight-line code from `from` until it returns or gets to `to`,
// changing `globals`. Throws fuview::FormatError at anything else than the
// plain moves and sums the game's set-up consists of.
void follow(const GameCode &code, uint32_t from, uint32_t to, Globals &globals);

// What the game's set-up of an aircraft leaves in its globals.
Globals setUp(const GameCode &code, Aircraft aircraft);

// The contents of a parameters file (Fu1995Engine::loadParameters reads it)
// with all aircraft.
fuview::Bytes parametersFile(const GameCode &code);
// The same from FLIGHT.EXE; throws fuview::FormatError if it is not the CD's.
fuview::Bytes parametersFile(fuview::ByteView flightExe);

} // namespace fuengine::fu1995
