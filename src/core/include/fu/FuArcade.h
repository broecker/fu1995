#pragma once
// The arcade cabinet in the FBO: two fighters on its screen, who go on by
// themselves while nobody plays. The rules are the game's (Windows 95
// FLIGHT.EXE, 0x49d318), and so are the pictures and the list of moves, which
// are read from its files. See docs/FORMATS.md, "The arcade cabinet".

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "fu/Binary.h"
#include "fu/GameData.h"
#include "fu/Mesh.h"

namespace fu {

struct ArcadeStep {
  int8_t dx = 0, dy = 0; // pixels, dx towards the other one; y goes down
  std::array<uint8_t, 2> frame{}; // the picture, for each fighter
  uint8_t strike = 0, open = 0;   // how hard it hits, how badly it is hit
};
using ArcadeMove = std::vector<ArcadeStep>;

constexpr int kArcadeMoves = 13; // the first five only shuffle about

// The moves from FLIGHT.EXE, either edition's. Throws FormatError if they
// aren't there.
std::vector<ArcadeMove> arcadeMoves(ByteView exe);

struct ArcadePictures {
  Image background;            // the whole screen
  std::vector<Image> fighters; // three of each; alpha 0 around them
};
// Throws if the game's files don't have them.
ArcadePictures arcadePictures(const GameFiles &files);

class ArcadeFight {
public:
  // `dice`: a random number, 0 or more. Throws std::invalid_argument if a move
  // has no steps or a picture is missing.
  ArcadeFight(std::vector<ArcadeMove> moves, ArcadePictures pictures,
              std::function<int()> dice);

  struct Fighter {
    int x = 0, y = 0; // top left
    int health = 0;   // 0 ... 100
    int move = 0, step = 0;
    int thrown = 0; // steps it still flies back
  };
  const std::array<Fighter, 2> &fighters() const { return fighters_; }

  void step();
  void draw(Image &into) const; // of the background's size

private:
  void begin();
  void advance(int which);
  void collide();

  std::vector<ArcadeMove> moves_;
  ArcadePictures pictures_;
  std::function<int()> dice_;
  std::array<Fighter, 2> fighters_;
  int pause_ = 0; // steps until the next round
};

} // namespace fu
