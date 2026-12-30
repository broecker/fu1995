#pragma once
// Looking Glass 2D-library fonts, as System Shock has them too: the resources
// of type "font" in BMFONT.RES, STRINGS.RES and PANEL4.RES. See
// docs/FORMATS.md, "Fonts".

#include <array>
#include <vector>

#include <glm/vec2.hpp>

#include "fu/Binary.h"
#include "fu/LgImage.h"
#include "fu/Mesh.h"

namespace fu {

struct LgFont {
  int first = 0, last = 0; // the characters it has, in code page 437
  int height = 0;
  bool coloured = false; // each pixel a palette index, 0 see-through; else bits
  std::vector<int> starts; // each character's column in `strip`, and the end
  IndexedImage strip;      // all of them side by side

  int width(int character) const; // 0 for one it doesn't have
};

// Throws FormatError.
LgFont decodeFont(ByteView data);

// Every character in rows of sixteen, see-through behind them. White if the
// font has no colours of its own.
Image fontSheet(const LgFont &font, const Palette &palette);

// FONTRES.RES's letters, drawn with lines: for each its points, 0 to 1 with y
// down, and which of them a line joins.
struct StrokeLetter {
  std::vector<glm::vec2> points;
  std::vector<std::array<uint8_t, 2>> lines;
};
// Throws FormatError.
std::vector<StrokeLetter> decodeStrokeFont(ByteView data);
// All of them in rows of sixteen, white, see-through behind them.
Image strokeSheet(const std::vector<StrokeLetter> &letters);

} // namespace fu
