#pragma once
// The controls as they are set up, drawn: the keyboard and the gamepads, each
// key, stick and button with what it does, from the bindings in use. What is
// held down lights up.

#include <map>

#include <SDL.h>

#include "fuengine/Input.h"

namespace fuview {

// A joystick that is plugged in; `controller` too if SDL knows its layout.
struct Pad {
  SDL_Joystick *joystick = nullptr;
  SDL_GameController *controller = nullptr;
};
using Pads = std::map<SDL_JoystickID, Pad>;

// Draws both in the current ImGui window, over its width.
void controlsPage(const fuengine::ControlMapper &input, const Pads &pads);

} // namespace fuview
