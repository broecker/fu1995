// SdlInput.h on SDL's virtual joysticks: no hardware, no window.

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include <cmath>
#include <cstdio>

#include "fuengine/SdlInput.h"

namespace {

int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,    \
                   #cond);                                                     \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

constexpr int kSkipped = 77;

#if SDL_VERSION_ATLEAST(2, 24, 0)
using namespace fuengine;

SDL_Joystick *attach(SDL_JoystickType type, const char *name, int axes,
                     int buttons, int hats) {
  SDL_VirtualJoystickDesc desc{};
  desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
  desc.type = Uint16(type);
  desc.name = name;
  desc.naxes = Uint16(axes);
  desc.nbuttons = Uint16(buttons);
  desc.nhats = Uint16(hats);
  const int index = SDL_JoystickAttachVirtualEx(&desc);
  return index < 0 ? nullptr : SDL_JoystickOpen(index);
}

// Everything that happened to the sticks into the mapper.
const Controls &pump(ControlMapper &input, bool paused = false) {
  SDL_JoystickUpdate();
  SDL_Event e;
  while (SDL_PollEvent(&e))
    if (paused)
      handleSdlRelease(input, e);
    else
      handleSdlEvent(input, e);
  return input.update(1.f);
}

void testStick(SDL_Joystick *stick) {
  CHECK(stickKind(stick) == StickKind::Stick);
  const StickSetup setup = stickDefaults(StickKind::Stick, stick);
  CHECK(stickText(setup) ==
        "roll, pitch, rudder, throttle; brakes, none, none, none, none, none; "
        "look up, look right, look down, look left");
  // Where it is before it is bound: left, and the lever pushed forward.
  SDL_JoystickSetVirtualAxis(stick, 0, -32768);
  SDL_JoystickSetVirtualAxis(stick, 3, -32768);
  ControlMapper input = ControlMapper::defaultKeyboard();
  pump(input);
  CHECK(input.controls().roll == 0);
  input.set(ControlAxis::Throttle, 0.25f);
  input.update(0.f);
  input.bind(stickBindings(SDL_JoystickInstanceID(stick), setup));
  readAxes(input, stick);
  Controls c = input.update(0.f);
  CHECK(c.roll == -1);
  CHECK(c.throttle == 0.25f); // until the lever is moved
  SDL_JoystickSetVirtualAxis(stick, 3, 0);
  c = pump(input);
  CHECK(std::abs(c.throttle - 0.5f) < 1e-3f);
  // The hat looks and the trigger brakes, while held.
  SDL_JoystickSetVirtualHat(stick, 0, SDL_HAT_RIGHTDOWN);
  SDL_JoystickSetVirtualButton(stick, 0, 1);
  c = pump(input);
  CHECK(c.viewYaw == 1 && c.viewPitch == -1 && c.brakeLeft == 1);
  SDL_JoystickSetVirtualHat(stick, 0, SDL_HAT_CENTERED);
  SDL_JoystickSetVirtualButton(stick, 0, 0);
  c = pump(input);
  CHECK(c.viewYaw == 0 && c.viewPitch == 0 && c.brakeLeft == 0);
  // Behind the pause screen it is let go, but not pressed.
  SDL_JoystickSetVirtualHat(stick, 0, SDL_HAT_RIGHT);
  c = pump(input);
  CHECK(c.viewYaw == 1);
  SDL_JoystickSetVirtualHat(stick, 0, SDL_HAT_UP);
  c = pump(input, true);
  CHECK(c.viewYaw == 0 && c.viewPitch == 0);
  SDL_JoystickSetVirtualHat(stick, 0, SDL_HAT_CENTERED);
  pump(input, true);
}

int run() {
  SDL_SetMainReady();
  // There is no window to have the focus.
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  if (SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_EVENTS) != 0) {
    std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
    return kSkipped;
  }
  SDL_Joystick *stick =
      attach(SDL_JOYSTICK_TYPE_FLIGHT_STICK, "Made-up Stick", 4, 6, 1);
  if (!stick) {
    std::fprintf(stderr, "no virtual joysticks: %s\n", SDL_GetError());
    SDL_Quit();
    return kSkipped;
  }
  testStick(stick);
  // SDL's type counts, then the name.
  SDL_Joystick *lever =
      attach(SDL_JOYSTICK_TYPE_THROTTLE, "Made-up Lever", 1, 0, 0);
  CHECK(lever && stickKind(lever) == StickKind::Throttle);
  SDL_Joystick *pedals =
      attach(SDL_JOYSTICK_TYPE_UNKNOWN, "Made-up Pedals", 3, 0, 0);
  CHECK(pedals && stickKind(pedals) == StickKind::Pedals);
  SDL_Joystick *wheel =
      attach(SDL_JOYSTICK_TYPE_WHEEL, "Made-up Racer", 3, 9, 0);
  CHECK(wheel && stickKind(wheel) == StickKind::None);
  for (SDL_Joystick *j : {stick, lever, pedals, wheel}) SDL_JoystickClose(j);
  SDL_Quit();
  if (!failures) std::printf("joysticks: all tests passed\n");
  return failures ? 1 : 0;
}
#else
int run() { return kSkipped; }
#endif

} // namespace

int main(int, char **) { return run(); }
