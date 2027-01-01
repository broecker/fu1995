#pragma once
// The controls as they are set up, drawn: the keyboard and the gamepads, each
// key, stick and button with what it does, from the bindings in use. What is
// held down lights up. What other joysticks do is picked here.

#include <map>
#include <string>
#include <vector>

#include <SDL.h>

#include "fuengine/Input.h"
#include "fuengine/StickSetup.h"

namespace fu {

// A joystick that is plugged in; `controller` too if SDL knows its layout.
struct Pad {
  SDL_Joystick *joystick = nullptr;
  SDL_GameController *controller = nullptr;
  // Without a controller: what it does, and the name that is stored under.
  fuengine::StickSetup setup;
  std::string key;
  bool changed = false; // by the page: `setup` is to be bound and stored
  int ranged = -1;      // the axis whose range it changed: counts from now on
  std::vector<Uint8> hats; // as they were last reported
};
using Pads = std::map<SDL_JoystickID, Pad>;

// Draws both in the current ImGui window, over its width.
void controlsPage(const fuengine::ControlMapper &input, Pads &pads);

} // namespace fu
