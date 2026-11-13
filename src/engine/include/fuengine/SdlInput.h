#pragma once
// SDL2 events into a ControlMapper, for programs that have SDL
// (fuview_engine itself does not: include this header only where <SDL.h> is
// available).
//
//   SDL_Event event;
//   while (SDL_PollEvent(&event)) fuengine::handleSdlEvent(input, event);
//   const Controls &c = input.update(frameSeconds);
//
// Keys arrive as scancodes (positions on the keyboard, whatever the layout),
// which are the `keys` constants. Joystick axes arrive as device = the SDL
// instance id and axis = SDL's axis number, scaled to -1 ... 1; joystick
// buttons as keys::buttonCode(instance id, button). Bind them with
// AxisBinding and KeyBinding; SDL_Init must include SDL_INIT_JOYSTICK and
// the program must open the joysticks for those events to arrive.
//
// Not used inside fuview_engine and so only compile-checked: try it in the
// viewer before relying on it.

#include <SDL.h>

#include "fuengine/Input.h"

namespace fuengine {

static_assert(keys::kA == SDL_SCANCODE_A && keys::kZ == SDL_SCANCODE_Z &&
                  keys::k1 == SDL_SCANCODE_1 && keys::k0 == SDL_SCANCODE_0 &&
                  keys::kMinus == SDL_SCANCODE_MINUS &&
                  keys::kEquals == SDL_SCANCODE_EQUALS &&
                  keys::kComma == SDL_SCANCODE_COMMA &&
                  keys::kPeriod == SDL_SCANCODE_PERIOD &&
                  keys::kHome == SDL_SCANCODE_HOME &&
                  keys::kPageUp == SDL_SCANCODE_PAGEUP &&
                  keys::kEnd == SDL_SCANCODE_END &&
                  keys::kPageDown == SDL_SCANCODE_PAGEDOWN &&
                  keys::kRight == SDL_SCANCODE_RIGHT &&
                  keys::kLeft == SDL_SCANCODE_LEFT &&
                  keys::kDown == SDL_SCANCODE_DOWN &&
                  keys::kUp == SDL_SCANCODE_UP,
              "fuengine::keys are SDL scancodes");

// Feeds one event to the mapper; returns whether it was an input event.
inline bool handleSdlEvent(ControlMapper &input, const SDL_Event &event) {
  switch (event.type) {
  case SDL_KEYDOWN:
  case SDL_KEYUP:
    input.setKey(event.key.keysym.scancode, event.type == SDL_KEYDOWN);
    return true;
  case SDL_JOYAXISMOTION:
    input.setAxis(event.jaxis.which, event.jaxis.axis,
                  event.jaxis.value / 32767.f);
    return true;
  case SDL_JOYBUTTONDOWN:
  case SDL_JOYBUTTONUP:
    input.setKey(keys::buttonCode(event.jbutton.which, event.jbutton.button),
                 event.type == SDL_JOYBUTTONDOWN);
    return true;
  case SDL_WINDOWEVENT:
    if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) input.releaseAll();
    return false;
  default:
    return false;
  }
}

} // namespace fuengine
