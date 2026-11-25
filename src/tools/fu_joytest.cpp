// fu_joytest: list every joystick SDL2 sees and show its axes, buttons, hats
// and trackballs live. Joysticks plugged in or pulled out while it runs are
// picked up; every input event is also printed to stdout. Axes can be assigned
// to elevator, aileron and rudder, shown with the viewer's control sliders as
// the values the game's controls would take, with a deadzone per stick. The
// rudder reads either one axis or a pair of pedals, a gamepad's triggers being
// the usual pair; two more axes aim the cockpit view.
//
//   fu_joytest          open the window (Esc or closing it quits)

#include <SDL.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_sdlrenderer2.h>

#include "ControlSliders.h"

namespace {

struct Stick {
  SDL_Joystick *handle = nullptr;
  SDL_JoystickID id = -1;
  std::string name, guid;
  int balls = 0;
  std::vector<int> ballX, ballY; // accumulated trackball motion
  // The axis driving elevator, aileron and rudder (-1: none), and whether it
  // is inverted. Defaults suit a flight stick: pulling back (+y) is elevator
  // up; pushing left (-x) rolls left, which the game records as aileron > 0,
  // and twisting right (+x) yaws right, recorded as rudder < 0.
  std::array<int, 3> controlAxis{1, 0, -1};
  std::array<bool, 3> invert{false, true, true};
  // Rudder from a pair of pedals, each on its own axis resting at its minimum
  // (a gamepad's triggers, or split pedals): the rudder is then how much
  // further the right pedal is pressed than the left, and controlAxis[2] is
  // unused. Off means rudder comes from that one axis instead.
  bool splitRudder = false;
  std::array<int, 2> pedalAxis{-1, -1}; // left, right
  // The axis looking around the cockpit, as view x (yaw) and view y (pitch).
  // A gamepad's right stick pushes +y downwards, so view y starts inverted.
  std::array<int, 2> viewAxis{-1, -1};
  std::array<bool, 2> viewInvert{false, true};
  // Fraction of the axis range around centre that reads as zero. Starts off so
  // the tool shows the stick as it is until a deadzone is dialled in.
  float deadzone = 0;
};

// How far the viewer looks around the cockpit, as Viewer::look clamps it:
// yaw and pitch in degrees, positive right and up. Recordings carry no view
// angles, so unlike the controls there is no recorded range to match.
constexpr std::array<float, 2> kViewRange{180, 90};

// Keyed by instance id, which is what joystick events carry.
std::map<SDL_JoystickID, Stick> sticks;

// The raw joystick axis this pad's mapping puts a gamepad control on, or -1.
// Worth asking rather than assuming an order: an Xbox pad's driver reports the
// left trigger above the right, while SDL's own axis enum has them the other
// way round.
int mappedAxis(SDL_GameController *gc, SDL_GameControllerAxis a) {
  const SDL_GameControllerButtonBind b =
      SDL_GameControllerGetBindForAxis(gc, a);
  return b.bindType == SDL_CONTROLLER_BINDTYPE_AXIS ? b.value.axis : -1;
}

void open(int deviceIndex) {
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
  const int axes = SDL_JoystickNumAxes(j);
  for (int &a : s.controlAxis)
    if (a >= axes) a = -1;
  // A gamepad keeps each trigger on its own axis, which the split pedals suit,
  // and has a right stick to look around with; anything else more likely has a
  // twist grip or a second stick's x for the rudder.
  SDL_GameController *gc = SDL_IsGameController(deviceIndex)
                               ? SDL_GameControllerOpen(deviceIndex)
                               : nullptr;
  if (gc) {
    const int lt = mappedAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    const int rt = mappedAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    if (lt >= 0 && rt >= 0) {
      s.splitRudder = true;
      s.pedalAxis = {lt, rt};
    }
    s.viewAxis = {mappedAxis(gc, SDL_CONTROLLER_AXIS_RIGHTX),
                  mappedAxis(gc, SDL_CONTROLLER_AXIS_RIGHTY)};
    SDL_GameControllerClose(gc); // the joystick above keeps the device open
  } else if (axes > 3) {
    s.controlAxis[2] = 3;
  }
  std::printf("added   #%d \"%s\" guid %s: %d axes, %d buttons, %d hats, "
              "%d balls\n",
              s.id, s.name.c_str(), s.guid.c_str(), SDL_JoystickNumAxes(j),
              SDL_JoystickNumButtons(j), SDL_JoystickNumHats(j), s.balls);
  if (s.splitRudder)
    std::printf("        gamepad: rudder on axes %d/%d, view on %d/%d\n",
                s.pedalAxis[0], s.pedalAxis[1], s.viewAxis[0], s.viewAxis[1]);
  sticks[s.id] = std::move(s);
}

void close(SDL_JoystickID id) {
  auto it = sticks.find(id);
  if (it == sticks.end()) return;
  std::printf("removed #%d \"%s\"\n", id, it->second.name.c_str());
  SDL_JoystickClose(it->second.handle);
  sticks.erase(it);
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

// Zero out |v| <= dz, then stretch what is left back over the full 0..1, so
// the control still reaches its limit and does not jump as it leaves centre.
float deadzoned(float v, float dz) {
  if (dz <= 0) return v;
  const float m = std::fabs(v);
  if (m <= dz) return 0;
  const float scaled = (m - dz) / (1 - dz);
  return v < 0 ? -scaled : scaled;
}

// An axis as -1..1. The raw range runs to -32768, so the low end clamps.
float axisValue(SDL_Joystick *j, int axis) {
  const float v = SDL_JoystickGetAxis(j, axis) / 32767.f;
  return v < -1 ? -1 : v;
}

// One pedal of a split pair as 0..1 of travel: such an axis rests at its
// minimum and runs to the maximum pressed, rather than sitting at centre.
float pedalTravel(SDL_Joystick *j, int axis) {
  return (axisValue(j, axis) + 1) * 0.5f;
}

// Picks which axis drives one thing; -1 is none.
void axisCombo(const char *label, int &axis, int axes) {
  char preview[16];
  std::snprintf(preview, sizeof preview, axis < 0 ? "none" : "axis %d", axis);
  ImGui::SetNextItemWidth(100);
  if (!ImGui::BeginCombo(label, preview)) return;
  if (ImGui::Selectable("none", axis < 0)) axis = -1;
  for (int a = 0; a < axes; ++a) {
    char item[16];
    std::snprintf(item, sizeof item, "axis %d", a);
    if (ImGui::Selectable(item, axis == a)) axis = a;
  }
  ImGui::EndCombo();
}

// The game's controls as this stick would set them, on the viewer's sliders,
// and where it would be looking.
void controls(Stick &s, int axes) {
  ImGui::PushID(s.id);
  ImGui::SeparatorText("Controls");
  ImGui::SetNextItemWidth(100);
  ImGui::SliderFloat("deadzone", &s.deadzone, 0.f, 0.5f, "%.2f",
                     ImGuiSliderFlags_AlwaysClamp);
  static const char *const names[] = {"elevator", "aileron", "rudder"};
  std::array<float, 3> c{};
  for (int k = 0; k < 3; ++k) {
    ImGui::PushID(k);
    float v = 0;
    const bool split = k == 2 && s.splitRudder;
    if (split) {
      axisCombo("rudder left", s.pedalAxis[0], axes);
      ImGui::SameLine();
      ImGui::Checkbox("split", &s.splitRudder);
      axisCombo("rudder right", s.pedalAxis[1], axes);
      // Right pedal less left, so this reads like a twist grip twisted right
      // and inverts into the game's sense below exactly as one does. Both
      // pedals pressed the same amount is neutral, as on real pedals.
      if (s.pedalAxis[0] >= 0) v -= pedalTravel(s.handle, s.pedalAxis[0]);
      if (s.pedalAxis[1] >= 0) v += pedalTravel(s.handle, s.pedalAxis[1]);
    } else {
      axisCombo(names[k], s.controlAxis[k], axes);
      if (k == 2) {
        ImGui::SameLine();
        ImGui::Checkbox("split", &s.splitRudder);
      }
      if (s.controlAxis[k] >= 0) v = axisValue(s.handle, s.controlAxis[k]);
    }
    ImGui::SameLine();
    ImGui::Checkbox("invert", &s.invert[k]);
    ImGui::PopID();
    v = deadzoned(v, s.deadzone);
    // Subtracting rather than negating leaves a centred axis at +0, so the
    // sliders read "+0.00" and not "-0.00".
    if (s.invert[k]) v = 0.f - v;
    c[k] = v * fuview::kControlRange[k];
  }
  fuview::controlSliders(c); // shows c; dragging a slider changes nothing

  ImGui::SeparatorText("View");
  static const char *const viewNames[] = {"view x", "view y"};
  std::array<float, 2> look{};
  for (int k = 0; k < 2; ++k) {
    ImGui::PushID(viewNames[k]);
    axisCombo(viewNames[k], s.viewAxis[k], axes);
    ImGui::SameLine();
    ImGui::Checkbox("invert", &s.viewInvert[k]);
    ImGui::PopID();
    float v = s.viewAxis[k] >= 0 ? axisValue(s.handle, s.viewAxis[k]) : 0;
    v = deadzoned(v, s.deadzone);
    if (s.viewInvert[k]) v = 0.f - v;
    look[k] = v * kViewRange[k];
  }
  ImGui::SetNextItemWidth(220);
  ImGui::SliderFloat("yaw", &look[0], -kViewRange[0], kViewRange[0],
                     "%+.0f deg");
  ImGui::SetItemTooltip("> 0: look right");
  ImGui::SetNextItemWidth(220);
  ImGui::SliderFloat("pitch", &look[1], -kViewRange[1], kViewRange[1],
                     "%+.0f deg");
  ImGui::SetItemTooltip("> 0: look up");
  ImGui::PopID();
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
    if (b % 16) ImGui::SameLine();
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

  if (axes) controls(s, axes);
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
      "fu_joytest", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 720, 640,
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
        open(e.jdevice.which); // a device index here
        break;
      case SDL_JOYDEVICEREMOVED:
        close(e.jdevice.which); // an instance id here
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
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("Joysticks", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
    ImGui::Text("%zu joystick(s) connected", sticks.size());
    if (sticks.empty()) ImGui::TextDisabled("Plug one in; it shows up here.");
    for (auto &[id, s] : sticks) drawStick(s);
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
