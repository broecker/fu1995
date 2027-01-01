#pragma once
// What a joystick that isn't a gamepad flies with. A gamepad's layout is known
// (SdlInput.h). Of a flight stick, a throttle or a pair of pedals a program
// only learns the name and the number of axes, so what they do is a guess here
// that lets most of them fly at once, in a form the player can change and a
// program can store.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fuengine/Input.h"

namespace fuengine {

enum class StickKind { None, Stick, Throttle, Pedals };

// What one axis of the device does.
struct StickAxis {
  std::optional<ControlAxis> control; // nothing: it is left alone
  // Not reversed, the device reads as most do: -1 left, forward, or a pedal at
  // rest.
  bool reversed = false;
  // The part of its travel that is used, in percent of what the device reads
  // either way: a lever may have a detent before its end.
  int low = -100, high = 100;
  bool limited() const { return low != -100 || high != 100; }
  bool operator==(const StickAxis &) const = default;
};
// Lets the control reach its highest (or lowest) value where the device reads
// `value`, -1 ... 1. False, and nothing changes, if too little travel would be
// left.
bool setAxisEnd(StickAxis &axis, bool highest, float value);
using StickAxes = std::vector<StickAxis>; // by the device's axis number

// What a button does, or a direction of a hat. Up to kPause they move a control
// while held, which is the ControlMapper's. The others happen once when it is
// pressed, and are for the program to do.
enum class ButtonAction {
  None,
  Brakes, // both
  BrakeLeft,
  BrakeRight,
  TrimUp, // the nose
  TrimDown,
  ThrottleUp,
  ThrottleDown,
  RudderLeft,
  RudderRight,
  LookUp,
  LookDown,
  LookLeft,
  LookRight,
  Pause,
  View,
  LookAhead,
  ReleaseTow,
  Smoke,
  Lesson,
  Restart,
  Record,
  Screenshot,
  Sound,
};
inline constexpr int kButtonActionCount = int(ButtonAction::Sound) + 1;
// "brakes", "trim nose up", "change view" ...
const char *buttonActionName(ButtonAction a);
// The control it moves (of both brakes, the left); nothing for the program's.
std::optional<ControlAxis> buttonControl(ButtonAction a);
using StickButtons = std::vector<ButtonAction>;

struct StickSetup {
  StickAxes axes;
  StickButtons buttons; // by the device's button number
  StickButtons hats;    // four for each: up, right, down, left
  bool operator==(const StickSetup &) const = default;
};

// By its name, which says "pedals" or "throttle" for most that are. One with
// fewer than two axes or without a button isn't taken for a stick: some
// keyboards and mice show up as joysticks too.
StickKind stickKind(std::string_view name, int axes, int buttons);
// What such a device does. The order of the twist grip and the throttle depends
// on the model, which the name tells for some. A stick looks around with its
// first hat and brakes with its first button, the trigger.
StickSetup stickDefaults(StickKind kind, std::string_view name, int axes,
                         int buttons, int hats);

// "roll, pitch, -throttle -80..100, none; brakes, pause; look up, ...": the
// axes, with a minus for reversed and the travel if it isn't all, the buttons
// and the hats.
std::string stickText(const StickSetup &setup);
// Nothing if that isn't such a text. What it leaves out is as in `base`, and so
// is how many of each there are.
std::optional<StickSetup> parseStickSetup(std::string_view text,
                                          StickSetup base);

// To a ControlMapper. Not what the buttons do that is the program's.
DeviceBindings stickBindings(int device, const StickSetup &setup);

} // namespace fuengine
