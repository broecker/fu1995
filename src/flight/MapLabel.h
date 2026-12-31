#pragma once
// The names of our own areas on the game's maps, and icons that go in when they
// are clicked; and the greetings of an area without a loading picture. The game has both in its pictures, so there is nothing to draw
// ours with: its lettering is close to the font Devonshire, only wider and
// bolder.

#include <string>

#include "fu/Mesh.h"

namespace fu {

// A name (UTF-8) in the maps' red, its capitals `height` pixels high.
Image mapLabel(const std::string &name, float height);

// The game's icons float over their shadow, and lie on the map while they are
// pressed. Both have kIconEdge more pixels on every side than the picture.
inline constexpr int kIconEdge = 6;
Image raisedIcon(const Image &picture);
Image pressedIcon(const Image &picture);

// Writes "Greetings from" and the name on a picture, for an area without one of
// its own to show while it loads. As the game's: white and yellow, with a
// shadow.
void writeGreetings(Image &picture, const std::string &name);

} // namespace fu
