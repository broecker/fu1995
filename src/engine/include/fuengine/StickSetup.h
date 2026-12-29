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
  bool operator==(const StickAxis &) const = default;
};
using StickAxes = std::vector<StickAxis>; // by the device's axis number

// By its name, which says "pedals" or "throttle" for most that are. One with
// fewer than two axes or without a button isn't taken for a stick: some
// keyboards and mice show up as joysticks too.
StickKind stickKind(std::string_view name, int axes, int buttons);
// The axes of such a device. The order of the twist grip and the throttle
// depends on the model, which the name tells for some.
StickAxes stickDefaults(StickKind kind, std::string_view name, int axes);

// "roll, pitch, rudder, -throttle, none": a minus for reversed.
std::string stickText(const StickAxes &axes);
// Nothing if that isn't such a text.
std::optional<StickAxes> parseStickAxes(std::string_view text);

// To a ControlMapper. What has the stick itself (roll or pitch) also looks
// around with its first hat and brakes with its first button, the trigger.
DeviceBindings stickBindings(int device, const StickAxes &axes, int buttons,
                             int hats);

} // namespace fuengine
