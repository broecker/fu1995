#pragma once
// How the game shows a student what to correct in a lesson (FLIGHT.EXE's
// 0x1B8F8 and 0x2D550; docs/FORMATS.md, "The arrow and the stick symbols"):
// a solid arrow in front of the airplane, turned by the errors of the step's
// check, and symbols of the stick and the pedals at the picture's edges. Seen
// straight from behind, the arrow's shaft is a small blue triangle between
// the head's green (left) and red (right) sides: nothing to correct.

#include <array>
#include <vector>

#include <glm/glm.hpp>

#include "fuview/Aircraft.h"
#include "fuview/GameData.h"
#include "fuview/Mesh.h"

namespace fuview {

// The arrow in metres and the viewer's axes (x right, y up, the nose at -z).
// It turns about the back end of its shaft, the origin. The game's is 0.25 m
// to the right of that.
Mesh lessonArrow();

// The arrow turned against the errors, in whole degrees: the nose too high,
// rolled too far right, the nose too far right. In the viewer's axes.
glm::mat3 lessonArrowTurn(int noseHigh, int rolledRight, int noseRight);

// The arrow from the pilot's eye, in metres in the airplane's axes. The game
// has it 6 m before the airplane's reference point, and above it by a height
// per aircraft; its eye is 1 m above that point.
glm::vec3 lessonArrowPlace(Aircraft aircraft);

// The symbols, in the order of the game's pictures.
enum class StickSymbol { Pull, Left, Right, LeftPedal, RightPedal, Push };
constexpr int kStickSymbols = 6;
// Those to show for these errors: over 7 degrees off.
std::vector<StickSymbol> stickSymbols(int noseHigh, int rolledRight,
                                      int noseRight);

// The game's pictures of them (the resource 0x48F), at one of its four
// sizes, 0..3: 18, 18, 35 and 66 pixels wide for a pull. Transparent around
// the symbol. Throws FormatError if it isn't that resource.
std::array<Image, kStickSymbols> stickPictures(const Bytes &resource,
                                               int size = 3);
// The same from the game's files; throws std::runtime_error without them.
std::array<Image, kStickSymbols> stickPictures(const GameFiles &files,
                                               int size = 3);

} // namespace fuview
