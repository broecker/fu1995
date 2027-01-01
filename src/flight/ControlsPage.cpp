#include "ControlsPage.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "fuengine/SdlInput.h"

namespace fu {
namespace {

using fuengine::ControlAxis;

// What a key belongs to, by colour.
enum class Group { Stick, Rudder, Throttle, Trim, Brakes, Look, Program };
constexpr Group kGroups[] = {Group::Stick,  Group::Rudder, Group::Throttle,
                             Group::Trim,   Group::Brakes, Group::Look,
                             Group::Program};

ImU32 groupColor(Group g, int alpha = 255) {
  switch (g) {
  case Group::Stick:
    return IM_COL32(58, 110, 190, alpha);
  case Group::Rudder:
    return IM_COL32(150, 82, 170, alpha);
  case Group::Throttle:
    return IM_COL32(178, 92, 40, alpha);
  case Group::Trim:
    return IM_COL32(140, 118, 30, alpha);
  case Group::Brakes:
    return IM_COL32(176, 58, 62, alpha);
  case Group::Look:
    return IM_COL32(44, 130, 100, alpha);
  case Group::Program:
    break;
  }
  return IM_COL32(92, 98, 110, alpha);
}

const char *groupName(Group g) {
  switch (g) {
  case Group::Stick:
    return "stick";
  case Group::Rudder:
    return "rudder";
  case Group::Throttle:
    return "throttle (glider: airbrakes)";
  case Group::Trim:
    return "trim (stays)";
  case Group::Brakes:
    return "wheel brakes";
  case Group::Look:
    return "look around";
  case Group::Program:
    break;
  }
  return "the program";
}

Group groupOf(ControlAxis a) {
  switch (a) {
  case ControlAxis::Roll:
  case ControlAxis::Pitch:
    return Group::Stick;
  case ControlAxis::Rudder:
    return Group::Rudder;
  case ControlAxis::Throttle:
    return Group::Throttle;
  case ControlAxis::Trim:
    return Group::Trim;
  case ControlAxis::BrakeLeft:
  case ControlAxis::BrakeRight:
    return Group::Brakes;
  case ControlAxis::ViewYaw:
  case ControlAxis::ViewPitch:
    break;
  }
  return Group::Look;
}

// What moving a control that way does (Controls.h has the signs): in full, and
// as fits on a key.
struct Words {
  const char *full, *brief;
};
Words wordsFor(ControlAxis a, bool positive) {
  switch (a) {
  case ControlAxis::Roll:
    return positive ? Words{"roll right", "right"} : Words{"roll left", "left"};
  case ControlAxis::Pitch:
    return positive ? Words{"pull", "pull"} : Words{"push", "push"};
  case ControlAxis::Rudder:
    return positive ? Words{"right rudder", "right"}
                    : Words{"left rudder", "left"};
  case ControlAxis::Throttle:
    return positive ? Words{"throttle up", "more"}
                    : Words{"throttle down", "less"};
  case ControlAxis::Trim:
    return positive ? Words{"trim nose up", "up"}
                    : Words{"trim nose down", "down"};
  case ControlAxis::BrakeLeft:
    return Words{"left brake", "left"};
  case ControlAxis::BrakeRight:
    return Words{"right brake", "right"};
  case ControlAxis::ViewYaw:
    return positive ? Words{"look right", "right"} : Words{"look left", "left"};
  case ControlAxis::ViewPitch:
    break;
  }
  return positive ? Words{"look up", "up"} : Words{"look down", "down"};
}

// The program's own keys (main.cpp), by what is printed on them.
struct ProgramKey {
  SDL_Keycode key;
  const char *brief, *full;
};
constexpr ProgramKey kProgramKeys[] = {
    {SDLK_ESCAPE, "pause", "this screen"},
    {SDLK_F1, "panel", "the panel"},
    {SDLK_F2, "lesson", "the Lesson window"},
    {SDLK_F3, "path", "the flight path"},
    {SDLK_F4, "notes", "the notepad"},
    {SDLK_F5, "record", "record the flight"},
    {SDLK_PRINTSCREEN, "photo", "screenshot"},
    {SDLK_SPACE, "let go of the tow rope", "let go of the tow rope"},
    {SDLK_t, "lesson", "start the lesson, take over"},
    {SDLK_c, "view", "chase, orbit, cockpit"},
    {SDLK_r, "again", "restart"},
    {SDLK_o, "smoke", "smoke"},
    {SDLK_p, "pause", "pause without this"},
    {SDLK_m, "sound", "sound"},
    {SDLK_HOME, "ahead", "look ahead"},
};

// A key of the picture: where it starts and how wide it is, in key widths.
struct Cap {
  SDL_Scancode code;
  float x, y, w = 1;
};

// An ANSI keyboard without the number pad.
const std::vector<Cap> &keyboard() {
  static const std::vector<Cap> kCaps = [] {
    std::vector<Cap> k;
    const auto run = [&k](float x, float y, std::initializer_list<int> codes) {
      for (const int c : codes) k.push_back({SDL_Scancode(c), x++, y});
    };
    const auto letters = [&run](float x, float y, const char *keys) {
      for (; *keys; ++keys) run(x++, y, {SDL_SCANCODE_A + (*keys - 'A')});
    };
    k.push_back({SDL_SCANCODE_ESCAPE, 0, 0});
    for (int i = 0; i < 12; ++i)
      run(2.f + float(i) + float(i / 4) * 0.5f, 0, {SDL_SCANCODE_F1 + i});
    run(15.5f, 0, {SDL_SCANCODE_PRINTSCREEN});
    constexpr float kTop = 1.3f;
    run(0, kTop, {SDL_SCANCODE_GRAVE});
    for (int i = 0; i < 10; ++i)
      run(1.f + float(i), kTop, {SDL_SCANCODE_1 + i});
    run(11, kTop, {SDL_SCANCODE_MINUS, SDL_SCANCODE_EQUALS});
    k.push_back({SDL_SCANCODE_BACKSPACE, 13, kTop, 2});
    k.push_back({SDL_SCANCODE_TAB, 0, kTop + 1, 1.5f});
    letters(1.5f, kTop + 1, "QWERTYUIOP");
    run(11.5f, kTop + 1, {SDL_SCANCODE_LEFTBRACKET, SDL_SCANCODE_RIGHTBRACKET});
    k.push_back({SDL_SCANCODE_BACKSLASH, 13.5f, kTop + 1, 1.5f});
    k.push_back({SDL_SCANCODE_CAPSLOCK, 0, kTop + 2, 1.75f});
    letters(1.75f, kTop + 2, "ASDFGHJKL");
    run(10.75f, kTop + 2, {SDL_SCANCODE_SEMICOLON, SDL_SCANCODE_APOSTROPHE});
    k.push_back({SDL_SCANCODE_RETURN, 12.75f, kTop + 2, 2.25f});
    k.push_back({SDL_SCANCODE_LSHIFT, 0, kTop + 3, 2.25f});
    letters(2.25f, kTop + 3, "ZXCVBNM");
    run(9.25f, kTop + 3,
        {SDL_SCANCODE_COMMA, SDL_SCANCODE_PERIOD, SDL_SCANCODE_SLASH});
    k.push_back({SDL_SCANCODE_RSHIFT, 12.25f, kTop + 3, 2.75f});
    k.push_back({SDL_SCANCODE_LCTRL, 0, kTop + 4, 1.5f});
    k.push_back({SDL_SCANCODE_LALT, 2.5f, kTop + 4, 1.5f});
    k.push_back({SDL_SCANCODE_SPACE, 4, kTop + 4, 6});
    k.push_back({SDL_SCANCODE_RALT, 10, kTop + 4, 1.5f});
    k.push_back({SDL_SCANCODE_RCTRL, 13.5f, kTop + 4, 1.5f});
    run(15.5f, kTop,
        {SDL_SCANCODE_INSERT, SDL_SCANCODE_HOME, SDL_SCANCODE_PAGEUP});
    run(15.5f, kTop + 1,
        {SDL_SCANCODE_DELETE, SDL_SCANCODE_END, SDL_SCANCODE_PAGEDOWN});
    run(16.5f, kTop + 3, {SDL_SCANCODE_UP});
    run(15.5f, kTop + 4,
        {SDL_SCANCODE_LEFT, SDL_SCANCODE_DOWN, SDL_SCANCODE_RIGHT});
    return k;
  }();
  return kCaps;
}
constexpr float kKeysWide = 18.5f, kKeysHigh = 6.3f;

// What is printed on the key, with the layout in use.
std::string capName(SDL_Scancode code) {
  switch (code) {
  case SDL_SCANCODE_ESCAPE:
    return "Esc";
  case SDL_SCANCODE_PRINTSCREEN:
    return "PrtSc";
  case SDL_SCANCODE_PAGEUP:
    return "PgUp";
  case SDL_SCANCODE_PAGEDOWN:
    return "PgDn";
  case SDL_SCANCODE_LEFT:
    return "<";
  case SDL_SCANCODE_RIGHT:
    return ">";
  case SDL_SCANCODE_UP:
    return "^";
  case SDL_SCANCODE_DOWN:
    return "v";
  default:
    break;
  }
  std::string name = SDL_GetKeyName(SDL_GetKeyFromScancode(code));
  return name.empty() ? SDL_GetScancodeName(code) : name;
}

void centred(ImDrawList *draw, float px, ImVec2 at, ImU32 color,
             const std::string &text) {
  ImFont *font = ImGui::GetFont();
  const ImVec2 size = font->CalcTextSizeA(px, FLT_MAX, 0.f, text.c_str());
  draw->AddText(font, px, {at.x - size.x * 0.5f, at.y - size.y * 0.5f}, color,
                text.c_str());
}

void drawKeyboard(const fuengine::ControlMapper &input, float high) {
  const float unit =
      std::min(ImGui::GetContentRegionAvail().x / kKeysWide, high / kKeysHigh);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImGui::Dummy({kKeysWide * unit, kKeysHigh * unit});
  ImDrawList *draw = ImGui::GetWindowDrawList();
  const Uint8 *held = SDL_GetKeyboardState(nullptr);
  for (const Cap &cap : keyboard()) {
    std::string brief;
    Group group = Group::Program;
    bool used = false;
    int brakes = 0;
    for (const fuengine::KeyBinding &b : input.keyBindings()) {
      if (b.key != cap.code) continue;
      if (groupOf(b.control) == Group::Brakes && ++brakes == 2) {
        brief = "brakes";
        break;
      }
      used = true;
      group = groupOf(b.control);
      if (b.action == fuengine::KeyAction::Set)
        brief = std::to_string(std::lround(b.value * 100)) + "%";
      else
        brief = wordsFor(b.control, b.value > 0).brief;
      if (!brakes) break; // the other brake may be on it too
    }
    for (const ProgramKey &p : kProgramKeys)
      if (!used && SDL_GetScancodeFromKey(p.key) == cap.code) {
        used = true;
        brief = p.brief;
      }
    const float gap = unit * 0.05f;
    const ImVec2 a(at.x + cap.x * unit + gap, at.y + cap.y * unit + gap),
        b(at.x + (cap.x + cap.w) * unit - gap, at.y + (cap.y + 1) * unit - gap);
    const bool down = held[cap.code] != 0;
    draw->AddRectFilled(a, b,
                        down   ? IM_COL32(245, 225, 120, 255)
                        : used ? groupColor(group)
                               : IM_COL32(48, 50, 56, 255),
                        unit * 0.12f);
    draw->AddRect(a, b, IM_COL32(0, 0, 0, 160), unit * 0.12f);
    const ImU32 ink = down   ? IM_COL32(20, 20, 20, 255)
                      : used ? IM_COL32_WHITE
                             : IM_COL32(130, 132, 138, 255);
    const float middle = (a.x + b.x) * 0.5f;
    std::string name = capName(cap.code);
    if (!used && cap.w == 1 && name.size() > 3) name = name.substr(0, 3);
    centred(draw, unit * (name.size() > 3 ? 0.3f : 0.36f),
            {middle, a.y + unit * (brief.empty() ? 0.45f : 0.28f)}, ink, name);
    if (!brief.empty())
      centred(draw, std::max(unit * 0.27f, 11.f), {middle, a.y + unit * 0.67f},
              ink, brief);
  }
}

void legend() {
  const float px = ImGui::GetFontSize();
  bool first = true;
  for (const Group g : kGroups) {
    if (!first) ImGui::SameLine(0, px * 1.2f);
    first = false;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(
        at, {at.x + px * 0.9f, at.y + px * 0.9f}, groupColor(g), 3.f);
    ImGui::Dummy({px, px});
    ImGui::SameLine(0, px * 0.3f);
    ImGui::TextUnformatted(groupName(g));
  }
}

// A part of the gamepad and what it does.
struct Part {
  std::string text;
  Group group = Group::Program;
  bool used = false;
};

void add(Part &p, ControlAxis control, const std::string &text) {
  if (!p.used) p.group = groupOf(control);
  p.text += (p.used ? ", " : "") + text;
  p.used = true;
}

// What the gamepad's axes and buttons do: by its bindings, or as one is set up
// when it is plugged in, without one.
class PadBindings {
public:
  PadBindings(const fuengine::ControlMapper &input, SDL_JoystickID id,
              SDL_GameController *gc)
      : id_(id), gc_(gc), axes_(input.axisBindings()),
        keys_(input.keyBindings()) {}

  Part axis(SDL_GameControllerAxis a) const {
    Part p;
    if (!gc_) {
      for (const auto &d : fuengine::kGamepadAxes)
        if (d.axis == a) name(p, a, d.control, d.scale);
      return p;
    }
    const auto bind = SDL_GameControllerGetBindForAxis(gc_, a);
    if (bind.bindType == SDL_CONTROLLER_BINDTYPE_AXIS)
      for (const auto &b : axes_)
        if (b.device == id_ && b.axis == bind.value.axis)
          name(p, a, b.control, b.scale);
    return p;
  }

  Part button(SDL_GameControllerButton which) const {
    Part p;
    if (!gc_) {
      for (const auto &d : fuengine::kGamepadButtons)
        if (d.button == which)
          add(p, d.control, wordsFor(d.control, d.value > 0).full);
      return p;
    }
    const int key = fuengine::gamepadKey(gc_, id_, which);
    for (const auto &b : keys_)
      if (key >= 0 && b.key == key)
        add(p, b.control, wordsFor(b.control, b.value > 0).full);
    return p;
  }

  bool held(SDL_GameControllerButton b) const {
    return gc_ && SDL_GameControllerGetButton(gc_, b);
  }
  float value(SDL_GameControllerAxis a) const {
    return gc_ ? SDL_GameControllerGetAxis(gc_, a) / 32767.f : 0.f;
  }

private:
  static void name(Part &p, SDL_GameControllerAxis a, ControlAxis control,
                   float scale) {
    // A trigger only goes one way.
    if (a == SDL_CONTROLLER_AXIS_TRIGGERLEFT ||
        a == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)
      add(p, control, wordsFor(control, scale > 0).full);
    else
      add(p, control, fuengine::controlAxisName(control));
  }

  SDL_JoystickID id_;
  SDL_GameController *gc_;
  std::vector<fuengine::AxisBinding> axes_;
  std::vector<fuengine::KeyBinding> keys_;
};

// Two parts on one label: "roll, pitch".
Part joined(Part a, const Part &b) {
  if (!a.used) return b;
  if (b.used) a.text += ", " + b.text;
  return a;
}

void drawGamepad(const PadBindings &pad, float high) {
  constexpr float kWide = 760, kHigh = 240;
  const float s =
      std::min(ImGui::GetContentRegionAvail().x / kWide, high / kHigh);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImGui::Dummy({kWide * s, kHigh * s});
  ImDrawList *draw = ImGui::GetWindowDrawList();
  const auto p = [&](float x, float y) {
    return ImVec2(at.x + x * s, at.y + y * s);
  };
  constexpr ImU32 kBody = IM_COL32(66, 70, 80, 255),
                  kIdle = IM_COL32(112, 117, 128, 255),
                  kLit = IM_COL32(245, 225, 120, 255),
                  kLine = IM_COL32(190, 195, 205, 150);
  const auto fill = [&](const Part &part, bool lit) {
    return lit ? kLit : part.used ? groupColor(part.group) : kIdle;
  };
  // A label at the picture's side, with a line to the part.
  const auto label = [&](const Part &part, const char *name, bool left, float y,
                         ImVec2 to) {
    if (!part.used) return;
    const float px = std::max(14.f * s, 12.f);
    const std::string text = std::string(name) + ": " + part.text;
    ImFont *font = ImGui::GetFont();
    const ImVec2 size = font->CalcTextSizeA(px, FLT_MAX, 0.f, text.c_str());
    const ImVec2 edge = p(left ? 225 : 535, y);
    const float x = left ? edge.x - size.x - 10 * s : edge.x + 10 * s;
    draw->AddLine(edge, to, kLine, 1.5f);
    draw->AddRectFilled({x - 6 * s, edge.y - size.y * 0.5f - 3 * s},
                        {x + size.x + 6 * s, edge.y + size.y * 0.5f + 3 * s},
                        groupColor(part.group), 4 * s);
    draw->AddText(font, px, {x, edge.y - size.y * 0.5f}, IM_COL32_WHITE,
                  text.c_str());
  };

  const Part lt = pad.axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT),
             rt = pad.axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT),
             lb = pad.button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER),
             rb = pad.button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER),
             ls = joined(pad.axis(SDL_CONTROLLER_AXIS_LEFTX),
                         pad.axis(SDL_CONTROLLER_AXIS_LEFTY)),
             rs = joined(pad.axis(SDL_CONTROLLER_AXIS_RIGHTX),
                         pad.axis(SDL_CONTROLLER_AXIS_RIGHTY)),
             up = pad.button(SDL_CONTROLLER_BUTTON_DPAD_UP),
             down = pad.button(SDL_CONTROLLER_BUTTON_DPAD_DOWN),
             start{"this screen", Group::Program, true},
             press{"next view", Group::Program, true};

  // Triggers and shoulder buttons, behind the body.
  const float pulledL = pad.value(SDL_CONTROLLER_AXIS_TRIGGERLEFT),
              pulledR = pad.value(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
  draw->AddRectFilled(p(268, 8), p(322, 40), fill(lt, pulledL > 0.05f), 10 * s);
  draw->AddRectFilled(p(438, 8), p(492, 40), fill(rt, pulledR > 0.05f), 10 * s);
  draw->AddRectFilled(p(260, 36), p(334, 60),
                      fill(lb, pad.held(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)),
                      8 * s);
  draw->AddRectFilled(p(426, 36), p(500, 60),
                      fill(rb, pad.held(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)),
                      8 * s);
  // The body: a bar and two grips.
  draw->AddRectFilled(p(250, 54), p(510, 166), kBody, 46 * s);
  for (const float side : {-1.f, 1.f}) {
    const float x = 380 + side * 96;
    draw->AddLine(p(x, 120), p(x + side * 24, 205), kBody, 62 * s);
    draw->AddCircleFilled(p(x + side * 24, 205), 31 * s, kBody);
  }

  // The sticks, leaning as they are held.
  const auto stick = [&](const Part &part, float x, float y,
                         SDL_GameControllerAxis ax, SDL_GameControllerAxis ay,
                         SDL_GameControllerButton pressed) {
    const float dx = pad.value(ax), dy = pad.value(ay);
    draw->AddCircleFilled(p(x, y), 25 * s, IM_COL32(40, 42, 48, 255));
    draw->AddCircleFilled(
        p(x + dx * 10, y + dy * 10), 18 * s,
        fill(part, std::hypot(dx, dy) > 0.15f || pad.held(pressed)));
  };
  stick(ls, 296, 94, SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY,
        SDL_CONTROLLER_BUTTON_LEFTSTICK);
  stick(rs, 422, 140, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY,
        SDL_CONTROLLER_BUTTON_RIGHTSTICK);

  // The d-pad.
  const auto arm = [&](const Part &part, float dx, float dy,
                       SDL_GameControllerButton b) {
    const float x = 338 + dx * 16, y = 140 + dy * 16;
    draw->AddRectFilled(p(x - 8, y - 8), p(x + 8, y + 8),
                        fill(part, pad.held(b)), 3 * s);
  };
  const Part left = pad.button(SDL_CONTROLLER_BUTTON_DPAD_LEFT),
             right = pad.button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
  draw->AddRectFilled(p(330, 132), p(346, 148), kIdle);
  arm(up, 0, -1, SDL_CONTROLLER_BUTTON_DPAD_UP);
  arm(down, 0, 1, SDL_CONTROLLER_BUTTON_DPAD_DOWN);
  arm(left, -1, 0, SDL_CONTROLLER_BUTTON_DPAD_LEFT);
  arm(right, 1, 0, SDL_CONTROLLER_BUTTON_DPAD_RIGHT);

  // The four buttons, and Back and Start.
  constexpr struct {
    SDL_GameControllerButton button;
    float x, y;
    const char *name;
  } kFace[] = {{SDL_CONTROLLER_BUTTON_Y, 464, 74, "Y"},
               {SDL_CONTROLLER_BUTTON_A, 464, 114, "A"},
               {SDL_CONTROLLER_BUTTON_X, 444, 94, "X"},
               {SDL_CONTROLLER_BUTTON_B, 484, 94, "B"}};
  for (const auto &f : kFace) {
    draw->AddCircleFilled(p(f.x, f.y), 11 * s,
                          fill(pad.button(f.button), pad.held(f.button)));
    centred(draw, 13 * s, p(f.x, f.y), IM_COL32(30, 32, 36, 255), f.name);
  }
  draw->AddRectFilled(p(352, 88), p(368, 98),
                      fill(pad.button(SDL_CONTROLLER_BUTTON_BACK),
                           pad.held(SDL_CONTROLLER_BUTTON_BACK)),
                      4 * s);
  draw->AddRectFilled(p(392, 88), p(408, 98),
                      fill(start, pad.held(SDL_CONTROLLER_BUTTON_START)),
                      4 * s);

  label(lt, "left trigger", true, 20, p(270, 22));
  label(lb, "left bumper", true, 50, p(262, 48));
  label(ls, "left stick", true, 94, p(280, 94));
  label(up, "d-pad up", true, 136, p(330, 124));
  label(down, "d-pad down", true, 164, p(330, 158));
  label(rt, "right trigger", false, 20, p(490, 22));
  label(rb, "right bumper", false, 50, p(498, 48));
  label(start, "start", false, 94, p(408, 92));
  label(rs, "right stick", false, 136, p(438, 136));
  label(press, "right stick press", false, 164, p(436, 150));
}

// What the device is, to set all of it at once.
void stickKindCombo(Pad &pad) {
  using fuengine::StickKind;
  constexpr std::pair<StickKind, const char *> kKinds[] = {
      {StickKind::Stick, "flight stick"},
      {StickKind::Throttle, "throttle"},
      {StickKind::Pedals, "rudder pedals"},
      {StickKind::None, "nothing"}};
  const char *now = "your own";
  for (const auto &[kind, name] : kKinds)
    if (fuengine::stickDefaults(kind, pad.joystick) == pad.setup) now = name;
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("Used as");
  ImGui::SameLine();
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 11.f);
  if (!ImGui::BeginCombo("##used as", now)) return;
  for (const auto &[kind, name] : kKinds)
    if (ImGui::Selectable(name, name == now)) {
      pad.setup = fuengine::stickDefaults(kind, pad.joystick);
      pad.changed = true;
    }
  ImGui::EndCombo();
}

void stickAxisCombo(Pad &pad, fuengine::StickAxis &axis) {
  constexpr const char *kNone = "nothing";
  ImGui::SetNextItemWidth(-FLT_MIN);
  if (!ImGui::BeginCombo("##does",
                         axis.control ? fuengine::controlAxisName(*axis.control)
                                      : kNone))
    return;
  const auto pick = [&](std::optional<ControlAxis> control, const char *name) {
    if (!ImGui::Selectable(name, axis.control == control)) return;
    axis = {control, control && axis.reversed};
    pad.changed = true;
  };
  pick({}, kNone);
  for (int i = 0; i < fuengine::kControlAxisCount; ++i)
    pick(ControlAxis(i), fuengine::controlAxisName(ControlAxis(i)));
  ImGui::EndCombo();
}

// What a button does, or a hat pushed one way, to pick; it lights up while
// `down`.
void stickButton(Pad &pad, const std::string &name, bool down,
                 fuengine::ButtonAction &action) {
  using fuengine::ButtonAction;
  const auto label = [](ButtonAction a) {
    return a == ButtonAction::None ? "nothing" : fuengine::buttonActionName(a);
  };
  const auto control = fuengine::buttonControl(action);
  const ImU32 color =
      down ? IM_COL32(245, 225, 120, 255)
      : action == ButtonAction::None
          ? IM_COL32(48, 50, 56, 255)
          : groupColor(control ? groupOf(*control) : Group::Program);
  const float em = ImGui::GetFontSize(), wide = em * 5.2f,
              high = ImGui::GetFrameHeight();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImDrawList *draw = ImGui::GetWindowDrawList();
  draw->AddRectFilled(at, {at.x + wide, at.y + high}, color, 3.f);
  centred(draw, em * 0.9f, {at.x + wide * 0.5f, at.y + high * 0.5f},
          down ? IM_COL32(20, 20, 20, 255) : IM_COL32_WHITE, name);
  ImGui::Dummy({wide, high});
  ImGui::SameLine(0, em * 0.3f);
  ImGui::SetNextItemWidth(-FLT_MIN);
  if (!ImGui::BeginCombo("##does", label(action), ImGuiComboFlags_HeightLarge))
    return;
  for (int i = 0; i < fuengine::kButtonActionCount; ++i) {
    const auto a = ButtonAction(i);
    if (a == ButtonAction::Pause) ImGui::Separator(); // the program's
    if (!ImGui::Selectable(label(a), a == action)) continue;
    action = a;
    pad.changed = true;
  }
  ImGui::EndCombo();
}

// All of them, side by side as they fit.
void stickButtons(Pad &pad) {
  auto &[axes, buttons, hats] = pad.setup;
  if (buttons.empty() && hats.empty()) return;
  const float em = ImGui::GetFontSize();
  const int columns =
      std::max(1, int(ImGui::GetContentRegionAvail().x / (em * 16.f)));
  if (!ImGui::BeginTable("##buttons", columns,
                         ImGuiTableFlags_SizingStretchSame))
    return;
  for (int i = 0; i < int(buttons.size()); ++i) {
    ImGui::TableNextColumn();
    ImGui::PushID(i);
    stickButton(pad, "button " + std::to_string(i + 1),
                SDL_JoystickGetButton(pad.joystick, i) != 0, buttons[i]);
    ImGui::PopID();
  }
  ImGui::PushID("hats");
  for (int i = 0; i < int(hats.size()); ++i) {
    ImGui::TableNextColumn();
    ImGui::PushID(i);
    const std::string number =
        hats.size() > 4 ? std::to_string(i / 4 + 1) + " " : "";
    stickButton(pad, "hat " + number + fuengine::hatDirectionName(i % 4),
                (SDL_JoystickGetHat(pad.joystick, i / 4) &
                 fuengine::hatMask(i % 4)) != 0,
                hats[i]);
    ImGui::PopID();
  }
  ImGui::PopID();
  ImGui::EndTable();
}

// Where an axis is, from the middle, and what of its travel is used.
void axisBar(float value, const fuengine::StickAxis &axis) {
  const ImU32 color = axis.control ? groupColor(groupOf(*axis.control))
                                   : IM_COL32(112, 117, 128, 255);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float wide = ImGui::GetContentRegionAvail().x,
              high = ImGui::GetFrameHeight(), middle = at.x + wide * 0.5f,
              end = middle + std::clamp(value, -1.f, 1.f) * wide * 0.5f;
  ImDrawList *draw = ImGui::GetWindowDrawList();
  const float top = at.y + high * 0.3f, bottom = at.y + high * 0.7f;
  draw->AddRectFilled({at.x, top}, {at.x + wide, bottom},
                      IM_COL32(48, 50, 56, 255), 3.f);
  draw->AddRectFilled({std::min(middle, end) - 1.f, top},
                      {std::max(middle, end) + 1.f, bottom}, color, 3.f);
  const auto mark = [&](int percent, float outer) {
    const float x = middle + percent / 100.f * wide * 0.5f;
    draw->AddRectFilled({std::min(x, outer), top}, {std::max(x, outer), bottom},
                        IM_COL32(16, 17, 20, 190), 3.f);
    draw->AddRectFilled({x - 1.f, at.y + high * 0.15f},
                        {x + 1.f, at.y + high * 0.85f}, IM_COL32_WHITE);
  };
  if (axis.low != -100) mark(axis.low, at.x);
  if (axis.high != 100) mark(axis.high, at.x + wide);
  ImGui::Dummy({wide, high});
}

// The ends of the travel in use, each put where the axis is held now.
void stickRange(Pad &pad, int i) {
  fuengine::StickAxis &axis = pad.setup.axes[i];
  const float value = SDL_JoystickGetAxis(pad.joystick, i) / 32767.f;
  const auto button = [&](const char *name, bool highest) {
    fuengine::StickAxis set = axis;
    const bool can = fuengine::setAxisEnd(set, highest, value);
    ImGui::BeginDisabled(!can);
    if (ImGui::Button(name)) {
      axis = set;
      pad.changed = true;
      pad.ranged = i;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
      ImGui::SetTooltip("Hold the axis where its %s is to be, then click.",
                        highest ? "maximum" : "minimum");
    ImGui::SameLine(0, ImGui::GetFontSize() * 0.3f);
  };
  button("min", false);
  button("max", true);
  ImGui::BeginDisabled(!axis.limited());
  if (ImGui::Button("all")) {
    axis.low = -100;
    axis.high = 100;
    pad.changed = true;
    pad.ranged = i;
  }
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ImGui::SetTooltip("Use all of its travel again.");
}

void stickAxes(Pad &pad) {
  if (pad.setup.axes.empty()) return;
  if (!ImGui::BeginTable("##axes", 5, ImGuiTableFlags_SizingStretchProp))
    return;
  const float em = ImGui::GetFontSize();
  ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em * 4.f);
  ImGui::TableSetupColumn("");
  ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em * 9.f);
  ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em * 9.f);
  ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em * 7.f);
  for (int i = 0; i < int(pad.setup.axes.size()); ++i) {
    fuengine::StickAxis &axis = pad.setup.axes[i];
    ImGui::PushID(i);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::Text("axis %d", i + 1);
    ImGui::TableNextColumn();
    axisBar(SDL_JoystickGetAxis(pad.joystick, i) / 32767.f, axis);
    ImGui::TableNextColumn();
    stickAxisCombo(pad, axis);
    ImGui::TableNextColumn();
    stickRange(pad, i);
    ImGui::TableNextColumn();
    ImGui::BeginDisabled(!axis.control);
    if (ImGui::Checkbox("reversed", &axis.reversed)) pad.changed = true;
    ImGui::EndDisabled();
    ImGui::PopID();
  }
  ImGui::EndTable();
}

// A joystick SDL has no layout for: what it does, to change.
void drawStick(Pad &pad) {
  stickKindCombo(pad);
  stickAxes(pad);
  stickButtons(pad);
}

} // namespace

void controlsPage(const fuengine::ControlMapper &input, Pads &pads) {
  // Both fit in the window at once, unless it is small.
  const float high = std::max(ImGui::GetContentRegionAvail().y, 480.f);
  const float keysHigh = high * 0.4f, padHigh = high * 0.33f;
  ImGui::SeparatorText("Keyboard");
  drawKeyboard(input, keysHigh);
  ImGui::PushFont(nullptr, 15.f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 3));
  legend();
  if (ImGui::BeginTable("##program", 4)) {
    for (const ProgramKey &p : kProgramKeys) {
      ImGui::TableNextColumn();
      ImGui::Text("%s", capName(SDL_GetScancodeFromKey(p.key)).c_str());
      ImGui::SameLine(ImGui::GetFontSize() * 3.f);
      ImGui::TextDisabled("%s", p.full);
    }
    ImGui::EndTable();
  }
  ImGui::PopStyleVar();
  ImGui::PopFont();
  bool any = false;
  for (auto &[id, pad] : pads) {
    const char *name = SDL_JoystickName(pad.joystick);
    if (!name) name = "joystick";
    ImGui::PushID(id);
    ImGui::SeparatorText(name);
    if (pad.controller)
      drawGamepad(PadBindings(input, id, pad.controller), padHigh);
    else
      drawStick(pad);
    ImGui::PopID();
    any = true;
  }
  if (any) return;
  ImGui::SeparatorText("Gamepad (none connected; one would work like this)");
  drawGamepad(PadBindings(input, -1, nullptr), padHigh);
}

} // namespace fu
