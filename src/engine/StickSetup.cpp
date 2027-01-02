#include "fuengine/StickSetup.h"

#include <algorithm>
#include <charconv>
#include <cmath>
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

// Rests in the middle; the others are where they are put, or rest at an end.
bool springs(ControlAxis control) {
  return !controlAxisIsLever(control) && control != ControlAxis::BrakeLeft &&
         control != ControlAxis::BrakeRight;
}

// Enough travel, on both sides of the middle if it has one.
bool usable(ControlAxis control, int low, int high) {
  constexpr int kLeast = 10;
  if (low < -100 || high > 100) return false;
  return springs(control) ? low <= -kLeast && high >= kLeast
                          : high - low >= kLeast;
}

AxisBinding binding(int device, int axis, const StickAxis &stick) {
  const ControlAxis control = *stick.control;
  AxisBinding b{.device = device, .axis = axis, .control = control};
  b.low = stick.low / 100.f;
  b.high = stick.high / 100.f;
  if (!springs(control)) b.middle = (b.low + b.high) / 2;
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
  if (stick.reversed) b.scale = -b.scale;
  return b;
}

struct ActionInfo {
  const char *name;
  std::optional<ControlAxis> control;
  float value = 0;
};

ActionInfo info(ButtonAction a) {
  switch (a) {
  case ButtonAction::None:
    break;
  case ButtonAction::Brakes:
    return {"brakes", ControlAxis::BrakeLeft, 1.f};
  case ButtonAction::BrakeLeft:
    return {"left brake", ControlAxis::BrakeLeft, 1.f};
  case ButtonAction::BrakeRight:
    return {"right brake", ControlAxis::BrakeRight, 1.f};
  case ButtonAction::TrimUp:
    return {"trim nose up", ControlAxis::Trim, 1.f};
  case ButtonAction::TrimDown:
    return {"trim nose down", ControlAxis::Trim, -1.f};
  case ButtonAction::ThrottleUp:
    return {"throttle up", ControlAxis::Throttle, 1.f};
  case ButtonAction::ThrottleDown:
    return {"throttle down", ControlAxis::Throttle, -1.f};
  case ButtonAction::RudderLeft:
    return {"left rudder", ControlAxis::Rudder, -1.f};
  case ButtonAction::RudderRight:
    return {"right rudder", ControlAxis::Rudder, 1.f};
  case ButtonAction::LookUp:
    return {"look up", ControlAxis::ViewPitch, 1.f};
  case ButtonAction::LookDown:
    return {"look down", ControlAxis::ViewPitch, -1.f};
  case ButtonAction::LookLeft:
    return {"look left", ControlAxis::ViewYaw, -1.f};
  case ButtonAction::LookRight:
    return {"look right", ControlAxis::ViewYaw, 1.f};
  case ButtonAction::Pause:
    return {"pause", {}};
  case ButtonAction::View:
    return {"change view", {}};
  case ButtonAction::LookAhead:
    return {"look ahead", {}};
  case ButtonAction::ReleaseTow:
    return {"let go of the tow rope", {}};
  case ButtonAction::Smoke:
    return {"smoke", {}};
  case ButtonAction::Lesson:
    return {"start the lesson", {}};
  case ButtonAction::Restart:
    return {"restart", {}};
  case ButtonAction::Record:
    return {"record the flight", {}};
  case ButtonAction::Screenshot:
    return {"screenshot", {}};
  case ButtonAction::Sound:
    return {"sound", {}};
  }
  return {"none", {}};
}

std::string axesText(const StickAxes &axes) {
  std::string out;
  for (const StickAxis &a : axes) {
    if (!out.empty()) out += ", ";
    if (a.control && a.reversed) out += '-';
    out += a.control ? controlAxisName(*a.control) : "none";
    if (a.control && a.limited())
      out += " " + std::to_string(a.low) + ".." + std::to_string(a.high);
  }
  return out;
}

std::string buttonsText(const StickButtons &buttons) {
  std::string out;
  for (const ButtonAction a : buttons) {
    if (!out.empty()) out += ", ";
    out += buttonActionName(a);
  }
  return out;
}

// What is before the first `separator`, without the spaces around it; `text`
// is what comes after it, nothing once that was the last.
std::string_view next(std::optional<std::string_view> &text, char separator) {
  const size_t end = text->find(separator);
  std::string_view word = text->substr(0, end);
  while (word.starts_with(' ')) word.remove_prefix(1);
  while (word.ends_with(' ')) word.remove_suffix(1);
  if (end == std::string_view::npos)
    text.reset();
  else
    text->remove_prefix(end + 1);
  return word;
}

bool parseNumber(std::string_view word, int &out) {
  const char *const end = word.data() + word.size();
  const auto [at, error] = std::from_chars(word.data(), end, out);
  return error == std::errc() && at == end;
}

std::optional<StickAxis> parseAxis(std::string_view word) {
  StickAxis axis;
  if (word == "none") return axis;
  if (const size_t dots = word.find(".."); dots != std::string_view::npos) {
    const size_t space = word.rfind(' ', dots);
    if (space == std::string_view::npos ||
        !parseNumber(word.substr(space + 1, dots - space - 1), axis.low) ||
        !parseNumber(word.substr(dots + 2), axis.high))
      return {};
    word = word.substr(0, space);
  }
  axis.reversed = word.starts_with('-');
  if (axis.reversed) word.remove_prefix(1);
  for (int i = 0; i < kControlAxisCount; ++i)
    if (word == controlAxisName(ControlAxis(i))) {
      axis.control = ControlAxis(i);
      if (!usable(*axis.control, axis.low, axis.high)) return {};
      return axis;
    }
  return {};
}

std::optional<ButtonAction> parseButton(std::string_view word) {
  for (int i = 0; i < kButtonActionCount; ++i)
    if (word == buttonActionName(ButtonAction(i))) return ButtonAction(i);
  return {};
}

// A list over the one that is there, which keeps its length; false if a word of
// it is unknown.
template <typename T, typename Parse>
bool parseList(std::string_view list, std::vector<T> &out, Parse parse) {
  if (list.empty()) return true;
  std::optional<std::string_view> rest = list;
  for (size_t i = 0; rest; ++i) {
    const std::optional<T> value = parse(next(rest, ','));
    if (!value) return false;
    if (i < out.size()) out[i] = *value;
  }
  return true;
}

} // namespace

const char *buttonActionName(ButtonAction a) { return info(a).name; }

std::optional<ControlAxis> buttonControl(ButtonAction a) {
  return info(a).control;
}

bool setAxisEnd(StickAxis &axis, bool highest, float value) {
  if (!axis.control || std::isnan(value)) return false;
  int low = axis.low, high = axis.high;
  // A little inside, so that the lever is sure to reach it there.
  const float percent = std::clamp(value, -1.f, 1.f) * 100.f;
  if ((binding(0, 0, axis).scale > 0) == highest)
    high = percent > 99.f ? 100 : int(std::floor(percent)) - 1;
  else
    low = percent < -99.f ? -100 : int(std::ceil(percent)) + 1;
  if (!usable(*axis.control, low, high)) return false;
  axis.low = low;
  axis.high = high;
  return true;
}

StickKind stickKind(std::string_view name, int axes, int buttons) {
  if (axes < 1) return StickKind::None;
  if (contains(name, {"pedal", "rudder", "crosswind"}))
    return StickKind::Pedals;
  if (contains(name, {"throttle", "quadrant"})) return StickKind::Throttle;
  if (axes < 2 || buttons < 1 || contains(name, {"wheel"}))
    return StickKind::None;
  return StickKind::Stick;
}

StickSetup stickDefaults(StickKind kind, std::string_view name, int axes,
                         int buttons, int hats) {
  StickSetup setup{StickAxes(std::max(axes, 0)),
                   StickButtons(std::max(buttons, 0)),
                   StickButtons(std::max(hats, 0) * 4)};
  StickAxes &out = setup.axes;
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
    if (buttons > 0) setup.buttons[0] = ButtonAction::Brakes;
    if (hats > 0) {
      setup.hats[keys::kHatUp] = ButtonAction::LookUp;
      setup.hats[keys::kHatRight] = ButtonAction::LookRight;
      setup.hats[keys::kHatDown] = ButtonAction::LookDown;
      setup.hats[keys::kHatLeft] = ButtonAction::LookLeft;
    }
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
  return setup;
}

std::string stickText(const StickSetup &setup) {
  return axesText(setup.axes) + "; " + buttonsText(setup.buttons) + "; " +
         buttonsText(setup.hats);
}

std::optional<StickSetup> parseStickSetup(std::string_view text,
                                          StickSetup base) {
  std::optional<std::string_view> rest = text;
  if (!parseList(next(rest, ';'), base.axes, parseAxis)) return {};
  if (rest && !parseList(next(rest, ';'), base.buttons, parseButton)) return {};
  if (rest && !parseList(next(rest, ';'), base.hats, parseButton)) return {};
  if (rest) return {};
  return base;
}

DeviceBindings stickBindings(int device, const StickSetup &setup) {
  DeviceBindings out;
  for (int i = 0; i < int(setup.axes.size()); ++i)
    if (const StickAxis &a = setup.axes[i]; a.control)
      out.axes.push_back(binding(device, i, a));
  const auto bind = [&out](int key, ButtonAction action) {
    const ActionInfo does = info(action);
    if (!does.control) return;
    // The levers stay where they are let go.
    const KeyAction how = controlAxisIsLever(*does.control)
                              ? KeyAction::Adjust
                              : KeyAction::Deflect;
    out.keys.push_back({key, *does.control, how, does.value, 0.f});
    if (action == ButtonAction::Brakes)
      out.keys.push_back({key, ControlAxis::BrakeRight, how, does.value, 0.f});
  };
  for (int i = 0; i < int(setup.buttons.size()); ++i)
    bind(keys::buttonCode(device, i), setup.buttons[i]);
  for (int i = 0; i < int(setup.hats.size()); ++i)
    bind(keys::hatCode(device, i / 4, i % 4), setup.hats[i]);
  return out;
}

} // namespace fuengine
