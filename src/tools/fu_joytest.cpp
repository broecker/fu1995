// fu_joytest: list every joystick SDL2 sees and show its axes, buttons, hats
// and trackballs live. Joysticks plugged in or pulled out while it runs are
// picked up; every input event is also printed to stdout. Any axis or button
// of any stick can be bound to any of the pilot's controls through the
// engine's ControlMapper (fuengine/Input.h), and the resulting Controls are
// shown beside the control surfaces the game would record for them.
//
//   fu_joytest          open the window (Esc or closing it quits)

#include <SDL.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_sdlrenderer2.h>

#include "fuengine/AircraftState.h"
#include "fuengine/Input.h"

#include "ControlSliders.h"

namespace {

struct Stick {
  SDL_Joystick *handle = nullptr;
  SDL_JoystickID id = -1;
  std::string name, guid;
  int balls = 0;
  std::vector<int> ballX, ballY; // accumulated trackball motion
};

// Keyed by instance id, which is what joystick events and bindings carry.
std::map<SDL_JoystickID, Stick> sticks;

// The mapping itself lives in these: the mapper is rebuilt from them whenever
// the panel changes one, since ControlMapper only appends and clears.
fuengine::ControlMapper mapper;
std::vector<fuengine::AxisBinding> axisBindings;

// A digital source on a control: a button, or one direction of a hat. The
// panel keeps the parts apart and packs them into a key code only for the
// mapper, so it never has to take a code back to pieces.
struct ButtonBinding {
  SDL_JoystickID device = 0;
  int hat = -1;  // -1 for a button, otherwise which hat
  int index = 0; // the button's number, or the hat's direction (0 to 3)
  fuengine::ControlAxis control = fuengine::ControlAxis::Rudder;
  fuengine::KeyAction action = fuengine::KeyAction::Deflect;
  float value = 1;
};
std::vector<ButtonBinding> buttonBindings;
bool bindingsChanged = true;

fuengine::KeyBinding keyBindingFor(const ButtonBinding &b) {
  const int key = b.hat < 0
                      ? fuengine::keys::buttonCode(b.device, b.index)
                      : fuengine::keys::hatCode(b.device, b.hat, b.index);
  return {key, b.control, b.action, b.value, 0.f};
}

void rebuildMapper() {
  mapper.clearBindings();
  for (const auto &b : axisBindings) mapper.bind(b);
  for (const auto &b : buttonBindings) mapper.bind(keyBindingFor(b));
  bindingsChanged = false;
}

// The raw joystick axis this pad's mapping puts a gamepad control on, or -1.
// Worth asking rather than assuming an order: an Xbox pad's driver reports the
// left trigger above the right, while SDL's own axis enum has them the other
// way round.
int mappedAxis(SDL_GameController *gc, SDL_GameControllerAxis a) {
  const SDL_GameControllerButtonBind b =
      SDL_GameControllerGetBindForAxis(gc, a);
  return b.bindType == SDL_CONTROLLER_BINDTYPE_AXIS ? b.value.axis : -1;
}

const char *hatDirName(int d) {
  static const char *const names[] = {"up", "right", "down", "left"};
  return names[d & 3];
}

// The direction a single hat bit stands for, or -1 for a diagonal or none.
int hatDirection(Uint8 mask) {
  using namespace fuengine::keys;
  switch (mask) {
  case SDL_HAT_UP:
    return kHatUp;
  case SDL_HAT_RIGHT:
    return kHatRight;
  case SDL_HAT_DOWN:
    return kHatDown;
  case SDL_HAT_LEFT:
    return kHatLeft;
  default:
    return -1;
  }
}

// A gamepad's sticks and triggers on the controls they usually fly. Signs are
// Controls.h's, the pilot's: +1 is stick right, stick back, right pedal, look
// right and look up, while SDL points a stick's y downwards.
void bindGamepad(SDL_JoystickID id, int deviceIndex) {
  SDL_GameController *gc = SDL_GameControllerOpen(deviceIndex);
  if (!gc) return;
  using enum fuengine::ControlAxis;
  // A stick rests at its centre and drifts there, so it wants a dead zone; a
  // trigger rests hard at one end, where a dead zone would do nothing but eat
  // the middle of its travel.
  constexpr float kStickDead = 0.1f;
  const auto bind = [id](int axis, fuengine::ControlAxis control, float scale,
                         float offset, float deadzone) {
    if (axis < 0) return;
    axisBindings.push_back({id, axis, control, scale, offset, deadzone, 0.f});
    std::printf("        bound axis %d -> %s\n", axis,
                fuengine::controlAxisName(control));
  };
  bind(mappedAxis(gc, SDL_CONTROLLER_AXIS_LEFTX), Roll, 1.f, 0.f, kStickDead);
  bind(mappedAxis(gc, SDL_CONTROLLER_AXIS_LEFTY), Pitch, 1.f, 0.f, kStickDead);
  // Each trigger is half the rudder: resting at -1 they cancel, and pressed
  // alone each reaches its own full pedal. Two bindings on one control add up,
  // so a split pair needs no mode of its own.
  bind(mappedAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT), Rudder, -0.5f, -0.5f,
       0.f);
  bind(mappedAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT), Rudder, 0.5f, 0.5f,
       0.f);
  bind(mappedAxis(gc, SDL_CONTROLLER_AXIS_RIGHTX), ViewYaw, 1.f, 0.f,
       kStickDead);
  bind(mappedAxis(gc, SDL_CONTROLLER_AXIS_RIGHTY), ViewPitch, -1.f, 0.f,
       kStickDead);
  // A gamepad button onto a control. Most pads report the d-pad as a hat, a
  // few as four buttons, so take whichever the mapping says it is.
  const auto bindButton = [id, gc](SDL_GameControllerButton button,
                                   fuengine::ControlAxis control, float value) {
    const SDL_GameControllerButtonBind b =
        SDL_GameControllerGetBindForButton(gc, button);
    ButtonBinding bb{id, -1, 0, control, fuengine::KeyAction::Adjust, value};
    if (b.bindType == SDL_CONTROLLER_BINDTYPE_HAT) {
      bb.hat = b.value.hat.hat;
      bb.index = hatDirection(static_cast<Uint8>(b.value.hat.hat_mask));
      if (bb.index < 0) return;
    } else if (b.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) {
      bb.index = b.value.button;
    } else {
      return;
    }
    buttonBindings.push_back(bb);
    const char *name = fuengine::controlAxisName(control);
    if (bb.hat < 0)
      std::printf("        bound button %d -> %s\n", bb.index, name);
    else
      std::printf("        bound hat %d %s -> %s\n", bb.hat,
                  hatDirName(bb.index), name);
  };
  // The d-pad trims, up for nose down as PageUp does on the keyboard, and the
  // shoulder buttons work the throttle. Both are levers: they move while held
  // and stay where they are let go, idle to full in about two seconds.
  bindButton(SDL_CONTROLLER_BUTTON_DPAD_UP, Trim, -1.f);
  bindButton(SDL_CONTROLLER_BUTTON_DPAD_DOWN, Trim, 1.f);
  bindButton(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, Throttle, -1.f);
  bindButton(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, Throttle, 1.f);
  SDL_GameControllerClose(gc); // the joystick below keeps the device open
  bindingsChanged = true;
}

void openStick(int deviceIndex) {
  SDL_Joystick *j = SDL_JoystickOpen(deviceIndex);
  if (!j) {
    std::printf("could not open joystick %d: %s\n", deviceIndex,
                SDL_GetError());
    return;
  }
  Stick s;
  s.handle = j;
  s.id = SDL_JoystickInstanceID(j);
  const char *name = SDL_JoystickName(j);
  s.name = name ? name : "(unnamed)";
  char guid[33];
  SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(j), guid, sizeof guid);
  s.guid = guid;
  s.balls = SDL_JoystickNumBalls(j);
  s.ballX.assign(s.balls, 0);
  s.ballY.assign(s.balls, 0);
  std::printf("added   #%d \"%s\" guid %s: %d axes, %d buttons, %d hats, "
              "%d balls\n",
              s.id, s.name.c_str(), s.guid.c_str(), SDL_JoystickNumAxes(j),
              SDL_JoystickNumButtons(j), SDL_JoystickNumHats(j), s.balls);
  if (SDL_IsGameController(deviceIndex)) bindGamepad(s.id, deviceIndex);
  sticks[s.id] = std::move(s);
}

void closeStick(SDL_JoystickID id) {
  auto it = sticks.find(id);
  if (it == sticks.end()) return;
  std::printf("removed #%d \"%s\"\n", id, it->second.name.c_str());
  SDL_JoystickClose(it->second.handle);
  sticks.erase(it);
  const auto gone = [id](const auto &b) { return b.device == id; };
  std::erase_if(axisBindings, gone);
  std::erase_if(buttonBindings, gone);
  bindingsChanged = true;
}

const char *hatName(Uint8 v) {
  switch (v) {
  case SDL_HAT_CENTERED:
    return "centered";
  case SDL_HAT_UP:
    return "up";
  case SDL_HAT_RIGHT:
    return "right";
  case SDL_HAT_DOWN:
    return "down";
  case SDL_HAT_LEFT:
    return "left";
  case SDL_HAT_RIGHTUP:
    return "right-up";
  case SDL_HAT_RIGHTDOWN:
    return "right-down";
  case SDL_HAT_LEFTUP:
    return "left-up";
  case SDL_HAT_LEFTDOWN:
    return "left-down";
  default:
    return "?";
  }
}

// Joystick input events go to stdout; anything else is ignored.
void logEvent(const SDL_Event &e) {
  switch (e.type) {
  case SDL_JOYAXISMOTION:
    std::printf("#%d axis %d = %d\n", e.jaxis.which, e.jaxis.axis,
                e.jaxis.value);
    break;
  case SDL_JOYBUTTONDOWN:
  case SDL_JOYBUTTONUP:
    std::printf("#%d button %d %s\n", e.jbutton.which, e.jbutton.button,
                e.jbutton.state ? "down" : "up");
    break;
  case SDL_JOYHATMOTION:
    std::printf("#%d hat %d %s\n", e.jhat.which, e.jhat.hat,
                hatName(e.jhat.value));
    break;
  case SDL_JOYBALLMOTION:
    std::printf("#%d ball %d %+d %+d\n", e.jball.which, e.jball.ball,
                e.jball.xrel, e.jball.yrel);
    break;
  }
}

// Every axis and button of every open stick, straight into the mapper. Polling
// rather than following events keeps a binding honest the moment it is edited,
// instead of waiting for the axis to move again; setKey only acts on a change,
// so holding a button down stays a single press.
void pollDevices() {
  for (auto &[id, s] : sticks) {
    const int axes = SDL_JoystickNumAxes(s.handle);
    for (int a = 0; a < axes; ++a)
      mapper.setAxis(id, a, SDL_JoystickGetAxis(s.handle, a) / 32767.f);
    const int buttons = SDL_JoystickNumButtons(s.handle);
    for (int b = 0; b < buttons; ++b)
      mapper.setKey(fuengine::keys::buttonCode(id, b),
                    SDL_JoystickGetButton(s.handle, b) != 0);
    // Each of a hat's directions is its own key, so a diagonal presses two.
    static constexpr Uint8 kDirs[] = {SDL_HAT_UP, SDL_HAT_RIGHT, SDL_HAT_DOWN,
                                      SDL_HAT_LEFT};
    const int hats = SDL_JoystickNumHats(s.handle);
    for (int h = 0; h < hats; ++h) {
      const Uint8 v = SDL_JoystickGetHat(s.handle, h);
      for (int d = 0; d < 4; ++d)
        mapper.setKey(fuengine::keys::hatCode(id, h, d), (v & kDirs[d]) != 0);
    }
  }
}

std::string deviceLabel(SDL_JoystickID id) {
  auto it = sticks.find(id);
  char buf[96];
  std::snprintf(buf, sizeof buf, "#%d %s", id,
                it == sticks.end() ? "(gone)" : it->second.name.c_str());
  return buf;
}

// The combos and drags below fill their table cell, so their labels are
// hidden and the table's header names the column instead.

// Which stick a binding reads, as a combo over the open ones.
bool deviceCombo(int &device) {
  bool changed = false;
  ImGui::SetNextItemWidth(-FLT_MIN);
  if (!ImGui::BeginCombo("##device", deviceLabel(device).c_str()))
    return false;
  for (const auto &[id, s] : sticks)
    if (ImGui::Selectable(deviceLabel(id).c_str(), device == id)) {
      device = id;
      changed = true;
    }
  ImGui::EndCombo();
  return changed;
}

bool controlCombo(fuengine::ControlAxis &control) {
  bool changed = false;
  ImGui::SetNextItemWidth(-FLT_MIN);
  if (!ImGui::BeginCombo("##control", fuengine::controlAxisName(control)))
    return false;
  for (int i = 0; i < fuengine::kControlAxisCount; ++i) {
    const auto a = static_cast<fuengine::ControlAxis>(i);
    if (ImGui::Selectable(fuengine::controlAxisName(a), control == a)) {
      control = a;
      changed = true;
    }
  }
  ImGui::EndCombo();
  return changed;
}

// Picks one of count numbered things; empty when the stick has none.
bool numberCombo(int &value, int count) {
  bool changed = false;
  value = std::min(value, std::max(count - 1, 0));
  char preview[16];
  std::snprintf(preview, sizeof preview, "%d", value);
  ImGui::SetNextItemWidth(-FLT_MIN);
  if (!ImGui::BeginCombo("##n", count ? preview : "-")) return false;
  for (int i = 0; i < count; ++i) {
    char item[16];
    std::snprintf(item, sizeof item, "%d", i);
    if (ImGui::Selectable(item, value == i)) {
      value = i;
      changed = true;
    }
  }
  ImGui::EndCombo();
  return changed;
}

bool dragCell(const char *id, float &v, float lo, float hi, const char *fmt) {
  ImGui::SetNextItemWidth(-FLT_MIN);
  return ImGui::DragFloat(id, &v, 0.01f, lo, hi, fmt);
}

int axisCount(int device) {
  auto it = sticks.find(device);
  return it == sticks.end() ? 0 : SDL_JoystickNumAxes(it->second.handle);
}

// Which button or hat direction drives a binding: one list, the hats' four
// directions after the buttons, since a hat binds exactly as a button does.
bool sourceCombo(ButtonBinding &b) {
  auto it = sticks.find(b.device);
  const int buttons =
      it == sticks.end() ? 0 : SDL_JoystickNumButtons(it->second.handle);
  const int hats =
      it == sticks.end() ? 0 : SDL_JoystickNumHats(it->second.handle);
  char preview[32];
  if (b.hat < 0)
    std::snprintf(preview, sizeof preview, "button %d", b.index);
  else
    std::snprintf(preview, sizeof preview, "hat %d %s", b.hat,
                  hatDirName(b.index));
  bool changed = false;
  ImGui::SetNextItemWidth(-FLT_MIN);
  if (!ImGui::BeginCombo("##source", preview)) return false;
  for (int i = 0; i < buttons; ++i) {
    char item[32];
    std::snprintf(item, sizeof item, "button %d", i);
    if (ImGui::Selectable(item, b.hat < 0 && b.index == i)) {
      b.hat = -1;
      b.index = i;
      changed = true;
    }
  }
  for (int h = 0; h < hats; ++h)
    for (int d = 0; d < 4; ++d) {
      char item[32];
      std::snprintf(item, sizeof item, "hat %d %s", h, hatDirName(d));
      if (ImGui::Selectable(item, b.hat == h && b.index == d)) {
        b.hat = h;
        b.index = d;
        changed = true;
      }
    }
  ImGui::EndCombo();
  return changed;
}

// A control's range decides how a centred axis should reach it: the throttle
// runs 0 to 1, so it wants half the travel either side of centre, while the
// rest run -1 to 1 and want all of it. The sign is kept, so a binding that
// was inverted stays inverted and a reversed throttle lever keeps reading
// backwards.
void retargetShaping(fuengine::AxisBinding &b, fuengine::ControlAxis from) {
  if (b.control == from) return;
  const bool zeroBased = fuengine::controlAxisMin(b.control) == 0;
  b.scale = (b.scale < 0 ? -1.f : 1.f) * (zeroBased ? 0.5f : 1.f);
  b.offset = zeroBased ? 0.5f : 0.f;
}

// One axis binding: which axis of which stick drives which control, and how.
// Returns false when its remove button was pressed.
bool axisBindingRow(fuengine::AxisBinding &b) {
  bool keep = true;
  ImGui::TableNextRow();
  ImGui::TableNextColumn();
  if (ImGui::SmallButton("x")) keep = false;
  ImGui::TableNextColumn();
  bindingsChanged |= deviceCombo(b.device);
  ImGui::TableNextColumn();
  bindingsChanged |= numberCombo(b.axis, axisCount(b.device));
  ImGui::TableNextColumn();
  const fuengine::ControlAxis was = b.control;
  if (controlCombo(b.control)) {
    retargetShaping(b, was);
    bindingsChanged = true;
  }
  ImGui::TableNextColumn();
  bindingsChanged |= dragCell("##scale", b.scale, -2.f, 2.f, "%+.2f");
  ImGui::TableNextColumn();
  bindingsChanged |= dragCell("##offset", b.offset, -1.f, 1.f, "%+.2f");
  ImGui::TableNextColumn();
  bindingsChanged |= dragCell("##dead", b.deadzone, 0.f, 0.95f, "%.2f");
  ImGui::TableNextColumn();
  bindingsChanged |= dragCell("##expo", b.expo, 0.f, 1.f, "%.2f");
  return keep;
}

bool buttonBindingRow(ButtonBinding &b) {
  bool keep = true;
  ImGui::TableNextRow();
  ImGui::TableNextColumn();
  if (ImGui::SmallButton("x")) keep = false;
  ImGui::TableNextColumn();
  int device = b.device;
  if (deviceCombo(device)) {
    // The source it had need not exist on the stick it moved to.
    b.device = device;
    b.hat = -1;
    b.index = 0;
    bindingsChanged = true;
  }
  ImGui::TableNextColumn();
  bindingsChanged |= sourceCombo(b);
  ImGui::TableNextColumn();
  bindingsChanged |= controlCombo(b.control);
  ImGui::TableNextColumn();
  static const char *const actions[] = {"deflect", "adjust", "set"};
  int action = static_cast<int>(b.action);
  ImGui::SetNextItemWidth(-FLT_MIN);
  if (ImGui::Combo("##action", &action, actions, 3)) {
    b.action = static_cast<fuengine::KeyAction>(action);
    bindingsChanged = true;
  }
  ImGui::TableNextColumn();
  bindingsChanged |= dragCell("##value", b.value, -1.f, 1.f, "%+.2f");
  return keep;
}

// Erases the binding at i when its row asked to go; otherwise steps past it.
template <class T, class Row>
void bindingRows(std::vector<T> &bindings, Row row) {
  for (std::size_t i = 0; i < bindings.size();) {
    ImGui::PushID(static_cast<int>(i));
    const bool keep = row(bindings[i]);
    ImGui::PopID();
    if (keep) {
      ++i;
    } else {
      bindings.erase(bindings.begin() + static_cast<long>(i));
      bindingsChanged = true;
    }
  }
}

void mappingPanel() {
  ImGui::SeparatorText("Mapping");
  if (sticks.empty()) {
    ImGui::TextDisabled("No sticks to bind.");
    return;
  }
  const SDL_JoystickID first = sticks.begin()->first;
  constexpr auto kFlags = ImGuiTableFlags_SizingStretchProp |
                          ImGuiTableFlags_BordersInnerV |
                          ImGuiTableFlags_RowBg;

  if (ImGui::BeginTable("axes", 8, kFlags)) {
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 20);
    ImGui::TableSetupColumn("stick", ImGuiTableColumnFlags_WidthStretch, 2.4f);
    ImGui::TableSetupColumn("axis");
    ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch,
                            1.8f);
    ImGui::TableSetupColumn("scale");
    ImGui::TableSetupColumn("offset");
    ImGui::TableSetupColumn("dead");
    ImGui::TableSetupColumn("expo");
    ImGui::TableHeadersRow();
    bindingRows(axisBindings, axisBindingRow);
    ImGui::EndTable();
  }
  if (ImGui::SmallButton("+ axis")) {
    axisBindings.push_back({first, 0, fuengine::ControlAxis::Roll, 1.f, 0.f,
                            0.f, 0.f});
    bindingsChanged = true;
  }

  if (ImGui::BeginTable("buttons", 6, kFlags)) {
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 20);
    ImGui::TableSetupColumn("stick", ImGuiTableColumnFlags_WidthStretch, 1.3f);
    ImGui::TableSetupColumn("source", ImGuiTableColumnFlags_WidthStretch,
                            1.4f);
    ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch,
                            1.4f);
    ImGui::TableSetupColumn("action", ImGuiTableColumnFlags_WidthStretch,
                            1.3f);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthFixed, 70);
    ImGui::TableHeadersRow();
    bindingRows(buttonBindings, buttonBindingRow);
    ImGui::EndTable();
  }
  if (ImGui::SmallButton("+ button")) {
    buttonBindings.push_back({first, -1, 0, fuengine::ControlAxis::Rudder,
                              fuengine::KeyAction::Deflect, 1.f});
    bindingsChanged = true;
  }
}

// What the pilot is asking for, and the control surfaces the game would record
// for it. Controls counts right and up as positive; the game's own values
// count rolling and yawing left as positive, which applyControlSurfaces does.
void controlsPanel(const fuengine::Controls &c) {
  ImGui::SeparatorText("Controls");
  ImGui::TextDisabled("the pilot's signs: + is stick right, stick back, "
                      "right pedal, look up");
  const auto show = [](const char *label, float v, float lo) {
    ImGui::SetNextItemWidth(220);
    float x = v;
    ImGui::SliderFloat(label, &x, lo, 1.f, "%+.2f");
  };
  show("roll", c.roll, -1.f);
  show("pitch", c.pitch, -1.f);
  show("rudder", c.rudder, -1.f);
  show("throttle", c.throttle, 0.f);
  show("view yaw", c.viewYaw, -1.f);
  show("view pitch", c.viewPitch, -1.f);
  show("trim", c.trim, -1.f);

  ImGui::SeparatorText("Control surfaces");
  ImGui::TextDisabled("as the game records them: + pitches up, rolls LEFT, "
                      "yaws LEFT");
  fuengine::AircraftState state;
  fuengine::applyControlSurfaces(c, 0, state);
  std::array<float, 3> surfaces{state.elevator, state.aileron, state.rudder};
  fuview::controlSliders(surfaces); // shows them; dragging changes nothing
}

void drawStick(Stick &s) {
  SDL_Joystick *j = s.handle;
  char header[160];
  std::snprintf(header, sizeof header, "#%d  %s###%d", s.id, s.name.c_str(),
                s.id);
  if (!ImGui::CollapsingHeader(header, ImGuiTreeNodeFlags_DefaultOpen)) return;
  ImGui::Text("GUID %s   vendor %04x product %04x", s.guid.c_str(),
              SDL_JoystickGetVendor(j), SDL_JoystickGetProduct(j));

  const int axes = SDL_JoystickNumAxes(j);
  ImGui::Text("Axes: %d", axes);
  for (int a = 0; a < axes; ++a) {
    const Sint16 v = SDL_JoystickGetAxis(j, a);
    char label[32];
    std::snprintf(label, sizeof label, "%6d", v);
    ImGui::Text("  %2d", a);
    ImGui::SameLine();
    ImGui::ProgressBar((v + 32768) / 65535.0f, ImVec2(300, 0), label);
  }

  const int buttons = SDL_JoystickNumButtons(j);
  ImGui::Text("Buttons: %d", buttons);
  for (int b = 0; b < buttons; ++b) {
    if (b % 8) ImGui::SameLine();
    const bool down = SDL_JoystickGetButton(j, b);
    ImGui::PushStyleColor(ImGuiCol_Button,
                          down ? ImVec4(0.1f, 0.8f, 0.2f, 1)
                               : ImVec4(0.25f, 0.25f, 0.25f, 1));
    char label[32];
    std::snprintf(label, sizeof label, "%d##b%d", b, b);
    ImGui::Button(label, ImVec2(28, 28));
    ImGui::PopStyleColor();
  }

  const int hats = SDL_JoystickNumHats(j);
  if (hats) ImGui::Text("Hats: %d", hats);
  for (int h = 0; h < hats; ++h)
    ImGui::Text("  %2d  %s", h, hatName(SDL_JoystickGetHat(j, h)));

  if (s.balls) ImGui::Text("Balls: %d", s.balls);
  for (int b = 0; b < s.balls; ++b)
    ImGui::Text("  %2d  x %d  y %d", b, s.ballX[b], s.ballY[b]);
}

} // namespace

int main(int, char **) {
  // Keep reading the sticks while the window isn't focused.
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  // The gamepad subsystem only to read a pad's axis mapping; the sticks
  // themselves are read through the joystick API throughout.
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) !=
      0) {
    std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Window *window = SDL_CreateWindow(
      "fu_joytest", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 900,
      SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
  SDL_Renderer *renderer =
      window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_PRESENTVSYNC)
             : nullptr;
  if (!window || !renderer) {
    std::fprintf(stderr, "could not open a window: %s\n", SDL_GetError());
    SDL_Quit();
    return 1;
  }

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::GetIO().IniFilename = nullptr;
  ImGui::StyleColorsDark();
  ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
  ImGui_ImplSDLRenderer2_Init(renderer);

  // Sticks present at startup also arrive as SDL_JOYDEVICEADDED events, so
  // opening happens in the event loop only.
  std::printf("%d joystick(s) at startup\n", SDL_NumJoysticks());

  bool running = true;
  while (running) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      ImGui_ImplSDL2_ProcessEvent(&e);
      switch (e.type) {
      case SDL_QUIT:
        running = false;
        break;
      case SDL_KEYDOWN:
        if (e.key.keysym.sym == SDLK_ESCAPE) running = false;
        break;
      case SDL_JOYDEVICEADDED:
        openStick(e.jdevice.which); // a device index here
        break;
      case SDL_JOYDEVICEREMOVED:
        closeStick(e.jdevice.which); // an instance id here
        break;
      case SDL_JOYBALLMOTION: {
        auto it = sticks.find(e.jball.which);
        if (it != sticks.end() && e.jball.ball < it->second.balls) {
          it->second.ballX[e.jball.ball] += e.jball.xrel;
          it->second.ballY[e.jball.ball] += e.jball.yrel;
        }
        logEvent(e);
        break;
      }
      default:
        logEvent(e);
      }
    }

    ImGui_ImplSDLRenderer2_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();

    if (bindingsChanged) rebuildMapper();
    pollDevices();
    const fuengine::Controls &controls =
        mapper.update(ImGui::GetIO().DeltaTime);

    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("Joysticks", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
    ImGui::Text("%zu joystick(s) connected", sticks.size());
    if (sticks.empty()) ImGui::TextDisabled("Plug one in; it shows up here.");
    // The sticks as they read beside the mapping, so an axis can be watched
    // while the binding reading it is tuned.
    ImGui::BeginChild("devices", ImVec2(470, 0), ImGuiChildFlags_Borders);
    for (auto &[id, s] : sticks) drawStick(s);
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("mapping", ImVec2(0, 0), ImGuiChildFlags_Borders);
    mappingPanel();
    controlsPanel(controls);
    ImGui::EndChild();
    ImGui::End();
    ImGui::Render();

    SDL_SetRenderDrawColor(renderer, 20, 20, 24, 255);
    SDL_RenderClear(renderer);
    ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer);
    SDL_RenderPresent(renderer);
  }

  for (auto &[id, s] : sticks) SDL_JoystickClose(s.handle);
  sticks.clear();
  ImGui_ImplSDLRenderer2_Shutdown();
  ImGui_ImplSDL2_Shutdown();
  ImGui::DestroyContext();
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
