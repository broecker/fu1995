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
// Not used inside fuview_engine itself; flight_unlimited (src/flight) and
// fu_joytest (src/tools) feed their window's events through it.

#include <SDL.h>

#include <vector>

#include "fuengine/Input.h"
#include "fuengine/StickSetup.h"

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

// The hat bit a direction stands for, and the direction a single bit stands
// for (-1 for a diagonal or for centred).
inline constexpr Uint8 hatMask(int direction) {
  switch (direction) {
  case keys::kHatUp:
    return SDL_HAT_UP;
  case keys::kHatRight:
    return SDL_HAT_RIGHT;
  case keys::kHatDown:
    return SDL_HAT_DOWN;
  default:
    return SDL_HAT_LEFT;
  }
}
inline constexpr int hatDirection(Uint8 mask) {
  switch (mask) {
  case SDL_HAT_UP:
    return keys::kHatUp;
  case SDL_HAT_RIGHT:
    return keys::kHatRight;
  case SDL_HAT_DOWN:
    return keys::kHatDown;
  case SDL_HAT_LEFT:
    return keys::kHatLeft;
  default:
    return -1;
  }
}
inline const char *hatDirectionName(int direction) {
  static const char *const names[] = {"up", "right", "down", "left"};
  return names[direction & 3];
}

// A hat's four directions as four keys, so a diagonal presses two of them.
inline void setHat(ControlMapper &input, SDL_JoystickID device, int hat,
                   Uint8 value) {
  for (int d = 0; d < 4; ++d)
    input.setKey(keys::hatCode(device, hat, d), (value & hatMask(d)) != 0);
}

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
  case SDL_JOYHATMOTION:
    setHat(input, event.jhat.which, event.jhat.hat, event.jhat.value);
    return true;
  case SDL_WINDOWEVENT:
    if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) input.releaseAll();
    return false;
  default:
    return false;
  }
}

// The same while the controls are out of use, behind a menu: only what lets go
// of a key, a button or a hat, and where the axes are.
inline void handleSdlRelease(ControlMapper &input, const SDL_Event &event) {
  switch (event.type) {
  case SDL_KEYUP:
  case SDL_JOYBUTTONUP:
  case SDL_JOYAXISMOTION:
  case SDL_WINDOWEVENT:
    handleSdlEvent(input, event);
    break;
  case SDL_JOYHATMOTION: // the directions it isn't held in any more
    for (int d = 0; d < 4; ++d)
      if (!(event.jhat.value & hatMask(d)))
        input.setKey(keys::hatCode(event.jhat.which, event.jhat.hat, d), false);
    break;
  default:
    break;
  }
}

// Every axis, button and hat of an open joystick into the mapper. An
// alternative to following events: a program that edits its bindings while it
// runs wants this, since a changed binding then takes effect at once instead
// of waiting for the axis to be moved again. setKey only acts on a change, so
// a held button stays a single press either way.
inline void pollJoystick(ControlMapper &input, SDL_Joystick *joystick) {
  if (!joystick) return;
  const SDL_JoystickID id = SDL_JoystickInstanceID(joystick);
  const int axes = SDL_JoystickNumAxes(joystick);
  for (int a = 0; a < axes; ++a)
    input.setAxis(id, a, SDL_JoystickGetAxis(joystick, a) / 32767.f);
  const int buttons = SDL_JoystickNumButtons(joystick);
  for (int b = 0; b < buttons; ++b)
    input.setKey(keys::buttonCode(id, b),
                 SDL_JoystickGetButton(joystick, b) != 0);
  const int hats = SDL_JoystickNumHats(joystick);
  for (int h = 0; h < hats; ++h)
    setHat(input, id, h, SDL_JoystickGetHat(joystick, h));
}

// Where a joystick's axes are, for bindings made since they last moved. What a
// lever works (the throttle, the trim) stays as it is until the lever is moved:
// a flight starts with a throttle of its own.
inline void readAxes(ControlMapper &input, SDL_Joystick *joystick) {
  if (!joystick) return;
  const float throttle = input.controls().throttle,
              trim = input.controls().trim;
  const int axes = SDL_JoystickNumAxes(joystick);
  for (int a = 0; a < axes; ++a)
    // Some report nothing before they are touched, and SDL has 0 until then.
    if (Sint16 at; SDL_JoystickGetAxisInitialState(joystick, a, &at))
      input.setAxis(SDL_JoystickInstanceID(joystick), a,
                    SDL_JoystickGetAxis(joystick, a) / 32767.f);
  input.set(ControlAxis::Throttle, throttle);
  input.set(ControlAxis::Trim, trim);
}

// What a gamepad usually flies with: the left stick on roll and pitch, the
// right on the view, the triggers as a pair of rudder pedals, the d-pad
// trimming and the shoulder buttons working the throttle.
//
// Signs are Controls.h's, the pilot's, and SDL points a stick's y downwards.
struct GamepadAxis {
  SDL_GameControllerAxis axis;
  ControlAxis control;
  float scale, offset, deadzone;
};
// A stick rests at its centre and drifts there, so it wants a dead zone; a
// trigger rests hard at one end, where a dead zone would do nothing but eat
// the middle of its travel.
inline constexpr float kStickDead = 0.1f;
inline constexpr GamepadAxis kGamepadAxes[] = {
    {SDL_CONTROLLER_AXIS_LEFTX, ControlAxis::Roll, 1.f, 0.f, kStickDead},
    {SDL_CONTROLLER_AXIS_LEFTY, ControlAxis::Pitch, 1.f, 0.f, kStickDead},
    // Each trigger is half the rudder: resting at -1 they cancel, and pressed
    // alone each reaches its own full pedal. Two bindings on one control add
    // up, so a split pair needs no mode of its own.
    {SDL_CONTROLLER_AXIS_TRIGGERLEFT, ControlAxis::Rudder, -0.5f, -0.5f, 0.f},
    {SDL_CONTROLLER_AXIS_TRIGGERRIGHT, ControlAxis::Rudder, 0.5f, 0.5f, 0.f},
    {SDL_CONTROLLER_AXIS_RIGHTX, ControlAxis::ViewYaw, 1.f, 0.f, kStickDead},
    {SDL_CONTROLLER_AXIS_RIGHTY, ControlAxis::ViewPitch, -1.f, 0.f, kStickDead},
};
// The trim and the throttle are levers: a button moves them while held and
// leaves them where it is let go. A brake is on while its button is held.
struct GamepadButton {
  SDL_GameControllerButton button;
  ControlAxis control;
  float value;
};
inline constexpr GamepadButton kGamepadButtons[] = {
    // Trim nose down on d-pad up, as PageUp does on the keyboard.
    {SDL_CONTROLLER_BUTTON_DPAD_UP, ControlAxis::Trim, -1.f},
    {SDL_CONTROLLER_BUTTON_DPAD_DOWN, ControlAxis::Trim, 1.f},
    {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, ControlAxis::Throttle, -1.f},
    {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, ControlAxis::Throttle, 1.f},
    // One button for both brakes.
    {SDL_CONTROLLER_BUTTON_X, ControlAxis::BrakeLeft, 1.f},
    {SDL_CONTROLLER_BUTTON_X, ControlAxis::BrakeRight, 1.f},
};

// The code a gamepad's button arrives with, -1 without one. Most pads report
// the d-pad as a hat, a few as four buttons; SDL's mapping says which.
inline int gamepadKey(SDL_GameController *gc, SDL_JoystickID id,
                      SDL_GameControllerButton button) {
  const SDL_GameControllerButtonBind bind =
      SDL_GameControllerGetBindForButton(gc, button);
  if (bind.bindType == SDL_CONTROLLER_BINDTYPE_HAT) {
    const int dir = hatDirection(static_cast<Uint8>(bind.value.hat.hat_mask));
    return dir >= 0 ? keys::hatCode(id, bind.value.hat.hat, dir) : -1;
  }
  if (bind.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON)
    return keys::buttonCode(id, bind.value.button);
  return -1;
}

// The tables above for one gamepad. Which axis or button each entry is comes
// from SDL's mapping for the pad rather than from fixed numbers, because the
// raw numbering is the driver's: an Xbox pad reports its left trigger above
// its right, where SDL's own axis enum has them the other way round.
inline DeviceBindings gamepadDefaults(int deviceIndex, SDL_JoystickID id) {
  DeviceBindings out;
  SDL_GameController *gc = SDL_GameControllerOpen(deviceIndex);
  if (!gc) return out;
  for (const GamepadAxis &a : kGamepadAxes) {
    const SDL_GameControllerButtonBind bind =
        SDL_GameControllerGetBindForAxis(gc, a.axis);
    if (bind.bindType == SDL_CONTROLLER_BINDTYPE_AXIS)
      out.axes.push_back(
          {id, bind.value.axis, a.control, a.scale, a.offset, a.deadzone, 0.f});
  }
  for (const GamepadButton &b : kGamepadButtons)
    if (const int key = gamepadKey(gc, id, b.button); key >= 0)
      out.keys.push_back({key, b.control,
                          controlAxisIsLever(b.control) ? KeyAction::Adjust
                                                        : KeyAction::Deflect,
                          b.value, 0.f});
  SDL_GameControllerClose(gc); // the caller's own joystick handle keeps it open
  return out;
}

// What a joystick that isn't a gamepad is: SDL knows a few models, the name
// tells for most others.
inline StickKind stickKind(SDL_Joystick *joystick) {
  switch (SDL_JoystickGetType(joystick)) {
  case SDL_JOYSTICK_TYPE_FLIGHT_STICK:
    return StickKind::Stick;
  case SDL_JOYSTICK_TYPE_THROTTLE:
    return StickKind::Throttle;
  case SDL_JOYSTICK_TYPE_WHEEL:
  case SDL_JOYSTICK_TYPE_DANCE_PAD:
  case SDL_JOYSTICK_TYPE_GUITAR:
  case SDL_JOYSTICK_TYPE_DRUM_KIT:
    return StickKind::None;
  default:
    break;
  }
  const char *name = SDL_JoystickName(joystick);
  return stickKind(name ? name : "", SDL_JoystickNumAxes(joystick),
                   SDL_JoystickNumButtons(joystick));
}
inline StickAxes stickDefaults(StickKind kind, SDL_Joystick *joystick) {
  const char *name = SDL_JoystickName(joystick);
  return stickDefaults(kind, name ? name : "", SDL_JoystickNumAxes(joystick));
}
inline DeviceBindings stickBindings(SDL_Joystick *joystick,
                                    const StickAxes &axes) {
  return stickBindings(SDL_JoystickInstanceID(joystick), axes,
                       SDL_JoystickNumButtons(joystick),
                       SDL_JoystickNumHats(joystick));
}

} // namespace fuengine
