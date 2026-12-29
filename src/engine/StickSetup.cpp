#include "fuengine/StickSetup.h"

#include <algorithm>
#include <initializer_list>

namespace fuengine {

namespace {

char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

bool contains(std::string_view name,
              std::initializer_list<std::string_view> words) {
  return std::any_of(words.begin(), words.end(), [name](std::string_view w) {
    return std::search(name.begin(), name.end(), w.begin(), w.end(),
                       [](char a, char b) { return lower(a) == b; }) !=
           name.end();
  });
}

// Which axis is what; -1: it has none.
struct Layout {
  int rudder = -1, throttle = -1;
};

Layout stickLayout(std::string_view name, int axes) {
  // A wheel to turn, with the levers beside it.
  if (contains(name, {"yoke"})) return {-1, 2};
  // The throttle comes before the twist grip on these.
  if (contains(name, {"t.flight"})) return {3, 2};
  if (contains(name, {"x52"})) return {5, 2};
  // Without a twist grip the third is the throttle.
  if (axes == 3) return {-1, 2};
  return {2, 3};
}

int throttleAxis(std::string_view name, int axes) {
  // Levers only, or first; otherwise a thumb stick's two axes come before.
  return axes < 4 || contains(name, {"quadrant", "x-56"}) ? 0 : 2;
}

// Everything that springs back to the middle.
constexpr float kDead = 0.05f;

AxisBinding binding(int device, int axis, ControlAxis control, bool reversed) {
  AxisBinding b{.device = device, .axis = axis, .control = control};
  switch (control) {
  case ControlAxis::Throttle: // open pushed forward
    b.scale = -0.5f;
    b.offset = 0.5f;
    break;
  case ControlAxis::BrakeLeft:
  case ControlAxis::BrakeRight:
    b.scale = b.offset = 0.5f;
    break;
  case ControlAxis::Trim: // a lever, too
    break;
  case ControlAxis::ViewPitch: // up pushed forward
    b.scale = -1.f;
    [[fallthrough]];
  default:
    b.deadzone = kDead;
  }
  if (reversed) b.scale = -b.scale;
  return b;
}

} // namespace

StickKind stickKind(std::string_view name, int axes, int buttons) {
  if (axes < 1) return StickKind::None;
  if (contains(name, {"pedal", "rudder", "crosswind"}))
    return StickKind::Pedals;
  if (contains(name, {"throttle", "quadrant"})) return StickKind::Throttle;
  if (axes < 2 || buttons < 1 || contains(name, {"wheel"}))
    return StickKind::None;
  return StickKind::Stick;
}

StickAxes stickDefaults(StickKind kind, std::string_view name, int axes) {
  StickAxes out(std::max(axes, 0));
  const auto set = [&out](int axis, ControlAxis control) {
    if (axis >= 0 && axis < int(out.size())) out[axis].control = control;
  };
  switch (kind) {
  case StickKind::None:
    break;
  case StickKind::Stick: {
    const Layout l = stickLayout(name, axes);
    set(0, ControlAxis::Roll);
    set(1, ControlAxis::Pitch);
    set(l.rudder, ControlAxis::Rudder);
    set(l.throttle, ControlAxis::Throttle);
    break;
  }
  case StickKind::Throttle:
    set(throttleAxis(name, axes), ControlAxis::Throttle);
    break;
  case StickKind::Pedals:
    if (axes >= 3) { // the toe brakes come first
      set(0, ControlAxis::BrakeLeft);
      set(1, ControlAxis::BrakeRight);
    }
    set(axes >= 3 ? 2 : 0, ControlAxis::Rudder);
    break;
  }
  return out;
}

std::string stickText(const StickAxes &axes) {
  std::string out;
  for (const StickAxis &a : axes) {
    if (!out.empty()) out += ", ";
    if (a.control && a.reversed) out += '-';
    out += a.control ? controlAxisName(*a.control) : "none";
  }
  return out;
}

std::optional<StickAxes> parseStickAxes(std::string_view text) {
  StickAxes out;
  while (true) {
    const size_t comma = text.find(',');
    std::string_view word = text.substr(0, comma);
    while (word.starts_with(' ')) word.remove_prefix(1);
    while (word.ends_with(' ')) word.remove_suffix(1);
    StickAxis axis;
    if (word != "none") {
      axis.reversed = word.starts_with('-');
      if (axis.reversed) word.remove_prefix(1);
      for (int i = 0; i < kControlAxisCount; ++i)
        if (word == controlAxisName(ControlAxis(i)))
          axis.control = ControlAxis(i);
      if (!axis.control) return {};
    }
    out.push_back(axis);
    if (comma == std::string_view::npos) return out;
    text.remove_prefix(comma + 1);
  }
}

DeviceBindings stickBindings(int device, const StickAxes &axes, int buttons,
                             int hats) {
  DeviceBindings out;
  bool stick = false;
  for (int i = 0; i < int(axes.size()); ++i) {
    if (!axes[i].control) continue;
    const ControlAxis control = *axes[i].control;
    stick |= control == ControlAxis::Roll || control == ControlAxis::Pitch;
    out.axes.push_back(binding(device, i, control, axes[i].reversed));
  }
  if (!stick) return out;
  if (hats > 0) {
    const auto look = [&](int direction, ControlAxis control, float value) {
      out.keys.push_back({keys::hatCode(device, 0, direction), control,
                          KeyAction::Deflect, value, 0.f});
    };
    look(keys::kHatUp, ControlAxis::ViewPitch, 1.f);
    look(keys::kHatDown, ControlAxis::ViewPitch, -1.f);
    look(keys::kHatRight, ControlAxis::ViewYaw, 1.f);
    look(keys::kHatLeft, ControlAxis::ViewYaw, -1.f);
  }
  if (buttons > 0)
    for (ControlAxis brake : {ControlAxis::BrakeLeft, ControlAxis::BrakeRight})
      out.keys.push_back(
          {keys::buttonCode(device, 0), brake, KeyAction::Deflect, 1.f, 0.f});
  return out;
}

} // namespace fuengine
