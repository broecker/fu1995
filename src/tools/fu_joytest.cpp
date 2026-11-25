// fu_joytest: list every joystick SDL2 sees and show its axes, buttons, hats
// and trackballs live. Joysticks plugged in or pulled out while it runs are
// picked up; every input event is also printed to stdout. Axes can be assigned
// to elevator, aileron and rudder, shown with the viewer's control sliders as
// the values the game's controls would take, with a deadzone per stick.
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
  // up; pushing left (-x) rolls left, which the game records as aileron > 0.
  std::array<int, 3> controlAxis{1, 0, -1};
  std::array<bool, 3> invert{false, true, false};
  // Fraction of the axis range around centre that reads as zero. Starts off so
  // the tool shows the stick as it is until a deadzone is dialled in.
  float deadzone = 0;
};

// Keyed by instance id, which is what joystick events carry.
std::map<SDL_JoystickID, Stick> sticks;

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
  if (axes > 3) s.controlAxis[2] = 3; // a twist grip or second stick's x
  std::printf("added   #%d \"%s\" guid %s: %d axes, %d buttons, %d hats, "
              "%d balls\n",
              s.id, s.name.c_str(), s.guid.c_str(), SDL_JoystickNumAxes(j),
              SDL_JoystickNumButtons(j), SDL_JoystickNumHats(j), s.balls);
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

// The game's controls as this stick would set them, on the viewer's sliders.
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
    char preview[16];
    std::snprintf(preview, sizeof preview, s.controlAxis[k] < 0 ? "none"
                                                                : "axis %d",
                  s.controlAxis[k]);
    ImGui::SetNextItemWidth(100);
    if (ImGui::BeginCombo(names[k], preview)) {
      if (ImGui::Selectable("none", s.controlAxis[k] < 0))
        s.controlAxis[k] = -1;
      for (int a = 0; a < axes; ++a) {
        char label[16];
        std::snprintf(label, sizeof label, "axis %d", a);
        if (ImGui::Selectable(label, s.controlAxis[k] == a))
          s.controlAxis[k] = a;
      }
      ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::Checkbox("invert", &s.invert[k]);
    ImGui::PopID();
    if (s.controlAxis[k] >= 0) {
      // -32768..32767 to -1..1, then to the control's range.
      float v = SDL_JoystickGetAxis(s.handle, s.controlAxis[k]) / 32767.f;
      if (v < -1) v = -1;
      v = deadzoned(v, s.deadzone);
      if (s.invert[k]) v = -v;
      c[k] = v * fuview::kControlRange[k];
    }
  }
  fuview::controlSliders(c); // shows c; dragging a slider changes nothing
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
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK) != 0) {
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
