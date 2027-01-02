#include "FlightMenu.h"
#include "FlightPanel.h"
#include "LogbookTable.h"
#include "MapLabel.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <stdexcept>
#include <utility>

#include <imgui.h>

#include "fu/FuScreens.h"
#include "fu/FuStrings.h"
#include "fu/Version.h"
#ifdef FUVIEW_HAS_FIXES
#include "fu/GameFixes.h"
#endif
#include "fuengine/Fu1995Engine.h"
#include "fuengine/SimpleEngine.h"

namespace fu {
namespace {

constexpr float kText = 20.f, kTitle = 44.f; // pixels
constexpr float kLogoSeconds = 3.f;
constexpr float kLoadingSeconds = 2.5f;      // at least, once the room is there
constexpr uint16_t kStartSound = 0x4d4;      // the game plays it then (0x101BE)
constexpr uint16_t kMasteredSound = 0x4dc;   // for a new star (0x4EC20)
constexpr const char *kUsualArea = "sedona"; // as FlightArgs has it
constexpr float kMouseTurn = 0.0025f;        // radians per pixel
constexpr float kKeyTurn = 1.8f, kPadTurn = 2.4f; // radians per second
constexpr Uint32 kDoubleClick = 400;              // ms
// The game's "Quit to DOS", for where this runs.
#if defined(_WIN32)
constexpr const char *kExit = "Exit to Windows";
#elif defined(__linux__)
constexpr const char *kExit = "Exit to Linux";
#else
constexpr const char *kExit = "Exit to DOS";
#endif
constexpr ImVec4 kProblem{1.f, 0.55f, 0.45f, 1.f};

// The menu's look: larger than the flight's windows.
class Style {
public:
  Style() {
    ImGui::PushFont(nullptr, kText);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 7));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10, 9));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
  }
  ~Style() {
    ImGui::PopStyleVar(4);
    ImGui::PopFont();
  }
  Style(const Style &) = delete;
  Style &operator=(const Style &) = delete;
};

constexpr ImGuiWindowFlags kScreen =
    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;

// A window over a part of the screen, without a frame.
bool beginArea(const char *name, ImVec2 at, ImVec2 size, float alpha,
               ImGuiWindowFlags more = 0) {
  ImGui::SetNextWindowPos(at);
  ImGui::SetNextWindowSize(size);
  ImGui::SetNextWindowBgAlpha(alpha);
  return ImGui::Begin(name, nullptr, kScreen | more);
}

// A screen of several parts that the arrows go between: one window over it all,
// which only shows its parts.
void beginParts(const char *name) {
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  beginArea(name, {0, 0}, ImGui::GetIO().DisplaySize, 0.f);
  ImGui::PopStyleVar();
}
bool beginPart(const char *name, ImVec2 at, ImVec2 size, float alpha) {
  ImVec4 back = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
  back.w = alpha;
  ImGui::SetCursorPos(at);
  ImGui::PushStyleColor(ImGuiCol_ChildBg, back);
  const bool open = ImGui::BeginChild(
      name, size,
      ImGuiChildFlags_NavFlattened | ImGuiChildFlags_AlwaysUseWindowPadding);
  ImGui::PopStyleColor();
  return open;
}

// The way back to the top, as a sign like the whiteboard's. True if clicked.
bool fboSign(ImVec2 size = {0, 0}) {
  ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(240, 236, 215, 255));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(255, 224, 120, 255));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(230, 190, 80, 255));
  ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(30, 40, 90, 255));
  const bool clicked = ImGui::Button("FBO", size);
  ImGui::PopStyleColor(4);
  ImGui::SetItemTooltip("Back to the main menu");
  return clicked;
}

bool escape(const SDL_Event &e) {
  // An open list closes first; that is ImGui's.
  const bool list = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId |
                                               ImGuiPopupFlags_AnyPopupLevel);
  if (list) return false;
  return (e.type == SDL_KEYDOWN && !e.key.repeat &&
          e.key.keysym.sym == SDLK_ESCAPE) ||
         (e.type == SDL_CONTROLLERBUTTONDOWN &&
          e.cbutton.button == SDL_CONTROLLER_BUTTON_B);
}

// Arrows and gamepad between the buttons, or not. In a flight they fly.
void navigation(bool on) {
  ImGuiIO &io = ImGui::GetIO();
  constexpr ImGuiConfigFlags kBoth =
      ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
  io.ConfigFlags = on ? io.ConfigFlags | kBoth : io.ConfigFlags & ~kBoth;
  io.ConfigNavCursorVisibleAlways = on;
}

// The engines to pick from; true if another was.
bool engineCombo(const fuengine::EngineRegistry &engines, std::string &id) {
  std::string name = id;
  for (const fuengine::EngineInfo &e : engines.engines())
    if (e.id == id) name = e.name;
  bool changed = false;
  if (ImGui::BeginCombo("flight engine", name.c_str())) {
    for (const fuengine::EngineInfo &e : engines.engines()) {
      if (ImGui::Selectable(e.name.c_str(), e.id == id) && e.id != id) {
        id = e.id;
        changed = true;
      }
      ImGui::SetItemTooltip("%s", e.description.c_str());
    }
    ImGui::EndCombo();
  }
  return changed;
}

bool viewCombo(View &view, const char *label) {
  bool changed = false;
  if (ImGui::BeginCombo(label, viewName(view))) {
    for (const View v : kAllViews)
      if (ImGui::Selectable(viewName(v), v == view)) {
        view = v;
        changed = true;
      }
    ImGui::EndCombo();
  }
  return changed;
}

// How the flight is drawn, in the menu and in a flight. True if that changed.
bool graphicsSettings(MenuContext &c) {
  Settings &s = c.settings;
  RenderOptions &r = s.render;
  const Settings before = s;
  const float wide = 260;
  ImGui::SeparatorText("Picture");
  const auto sizeName = [](int w, int h) {
    return std::to_string(w) + " x " + std::to_string(h);
  };
  ImGui::SetNextItemWidth(wide);
  if (ImGui::BeginCombo("resolution", sizeName(s.width, s.height).c_str(),
                        ImGuiComboFlags_HeightLarge)) {
    const auto choice = [&](const std::string &name, int w, int h) {
      if (ImGui::Selectable(name.c_str(), w == s.width && h == s.height)) {
        s.width = w;
        s.height = h;
      }
    };
    constexpr int kSizes[][2] = {{320, 200},  {640, 400},  {640, 480},
                                 {800, 500},  {800, 600},  {1024, 640},
                                 {1024, 768}, {1280, 800}, {1920, 1080}};
    for (const auto &[w, h] : kSizes) choice(sizeName(w, h), w, h);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const int w = int(display.x), h = int(display.y);
    choice("the window's, " + sizeName(w, h), w, h);
    ImGui::EndCombo();
  }
  ImGui::SetItemTooltip("Of the view out of the airplane, enlarged to fill the "
                        "window.\nThe processor draws it: twice the pixels "
                        "take up to twice the time.");
  constexpr struct {
    const char *name;
    bool textures, lighting;
  } kSurfaces[] = {{"untextured", false, false},
                   {"untextured, lit", false, true},
                   {"textured", true, false},
                   {"textured, lit", true, true}};
  for (const auto &l : kSurfaces) {
    if (l.lighting) ImGui::SameLine(210);
    if (ImGui::RadioButton(l.name, r.textures == l.textures &&
                                       r.lighting == l.lighting)) {
      r.textures = l.textures;
      r.lighting = l.lighting;
    }
  }
  constexpr struct {
    const char *name;
    bool airplane, ground;
  } kShadows[] = {{"none", false, false},
                  {"on the airplane and in the cockpit", true, false},
                  {"on the ground", false, true},
                  {"on both", true, true}};
  const auto chosen = [&r](const auto &s) {
    return r.shadowOnAirplane == s.airplane && r.shadowOnGround == s.ground;
  };
  ImGui::SetNextItemWidth(wide);
  if (ImGui::BeginCombo(
          "airplane's shadow",
          std::find_if(std::begin(kShadows), std::end(kShadows), chosen)
              ->name)) {
    for (const auto &s : kShadows)
      if (ImGui::Selectable(s.name, chosen(s))) {
        r.shadowOnAirplane = s.airplane;
        r.shadowOnGround = s.ground;
      }
    ImGui::EndCombo();
  }
  ImGui::Checkbox("fluffy smoke", &r.smokePuffs);

  ImGui::SeparatorText("Terrain");
  static const struct {
    const char *name;
    float distance;
  } kDetails[] = {{"low", 0.3f},
                  {"normal", RenderOptions{}.lodDistance},
                  {"high", 2.f},
                  {"highest", 16.f}};
  const char *detail = "custom";
  for (const auto &d : kDetails)
    if (d.distance == r.lodDistance) detail = d.name;
  ImGui::SetNextItemWidth(wide);
  if (ImGui::BeginCombo("terrain detail", detail)) {
    for (const auto &d : kDetails)
      if (ImGui::Selectable(d.name, d.distance == r.lodDistance))
        r.lodDistance = d.distance;
    ImGui::EndCombo();
  }
  ImGui::SetNextItemWidth(wide);
  ImGui::SliderFloat("##lodDistance", &r.lodDistance, 0.05f, 16.f,
                     "full up to %.2f tiles", ImGuiSliderFlags_Logarithmic);
  ImGui::SetItemTooltip("Each time the distance doubles, the ground gets one "
                        "step coarser.");
  ImGui::BeginDisabled(!r.lighting);
  ImGui::Checkbox("smooth shading", &r.smoothTerrain);
  ImGui::SetItemTooltip("Of the lit ground. Off: one shade per triangle.");
  ImGui::EndDisabled();
  ImGui::Checkbox("the ground goes on beyond the area", &r.mirror);
  ImGui::SetItemTooltip("Reflected at its edges, as in the game.");
  ImGui::BeginDisabled(!r.mirror);
  ImGui::SetNextItemWidth(wide);
  ImGui::SliderInt("how far you see it", &r.mirrorRadius, 1,
                   kMaxTerrainDistance, "%d tiles");
  ImGui::Checkbox("haze", &r.haze);
  ImGui::EndDisabled();
  const RenderOptions &b = before.render;
  return s.width != before.width || s.height != before.height ||
         r.textures != b.textures || r.lighting != b.lighting ||
         r.shadowOnAirplane != b.shadowOnAirplane ||
         r.shadowOnGround != b.shadowOnGround ||
         r.smoothTerrain != b.smoothTerrain || r.smokePuffs != b.smokePuffs ||
         r.lodDistance != b.lodDistance || r.mirror != b.mirror ||
         r.mirrorRadius != b.mirrorRadius || r.haze != b.haze;
}

// The settings with `preview` beside them, or below in a narrow window.
template <class Preview> bool graphicsPage(MenuContext &c, Preview preview) {
  constexpr float kSettings = 460;
  const ImVec2 room = ImGui::GetContentRegionAvail();
  const bool beside = room.x > kSettings + 300;
  const ImGuiChildFlags flags = ImGuiChildFlags_NavFlattened;
  bool changed = false;
  if (ImGui::BeginChild("##graphics",
                        {beside ? kSettings : 0, beside ? 0 : room.y * 0.6f},
                        flags))
    changed = graphicsSettings(c);
  ImGui::EndChild();
  if (beside) ImGui::SameLine();
  if (ImGui::BeginChild("##preview", {0, 0}, flags,
                        ImGuiWindowFlags_NoScrollbar))
    preview();
  ImGui::EndChild();
  return changed;
}

} // namespace

void headTrackingSetting(Settings &s, const HeadTracker &t) {
  ImGui::Checkbox("head tracking with opentrack", &s.headTracking);
  ImGui::SetItemTooltip(
      "The cockpit view follows your head. In opentrack, pick the output\n"
      "\"UDP over network\", set its address to 127.0.0.1 and its port to\n"
      "%d, and press Start. Its own keys center the view, and its mapping\n"
      "sets how far the view turns.",
      s.headTrackingPort);
  if (!s.headTracking) return;
  ImGui::Indent();
  ImGui::SetNextItemWidth(120);
  int port = s.headTrackingPort;
  // Once it is typed: not every digit is a port to listen at.
  ImGui::InputInt("port", &port, 0);
  if (ImGui::IsItemDeactivatedAfterEdit())
    s.headTrackingPort = std::clamp(port, 1, 65535);
  if (!t.problem().empty()) {
    ImGui::TextColored(kProblem, "%s", t.problem().c_str());
  } else if (!t.tracking()) {
    ImGui::TextDisabled("waiting for opentrack");
  } else {
    const HeadPose p = t.pose();
    ImGui::TextDisabled("%+.0f° right  %+.0f° up  %+.0f° tilted left", p.yaw,
                        p.pitch, p.roll);
    ImGui::TextDisabled("%+.0f cm right  %+.0f cm up  %+.0f cm back",
                        p.offset.x * 100.f, p.offset.y * 100.f,
                        p.offset.z * 100.f);
  }
  ImGui::Unindent();
}

namespace {

// The other settings that are the same in the menu and in a flight.
void settingsPage(MenuContext &c) {
  Settings &s = c.settings;
  if (!ImGui::BeginTable("##settings", 2)) return;
  ImGui::TableNextColumn();
  ImGui::SeparatorText("Sound");
  ImGui::Checkbox("sound", &s.sound);
  if (c.mixer) {
    const auto slider = [](const char *name, float &volume) {
      ImGui::SetNextItemWidth(220);
      ImGui::SliderFloat(name, &volume, 0.f, 1.f, "%.2f");
    };
    slider("volume", s.volume);
    slider("effects", s.effectsVolume);
    slider("instructor", s.speechVolume);
    slider("glider's vario", s.varioVolume);
    s.apply(*c.mixer);
  } else {
    ImGui::TextDisabled("no sound device, or no game data");
  }
  ImGui::SeparatorText("Menu");
  ImGui::Checkbox("walk around in the FBO", &s.fbo);
  ImGui::SetItemTooltip("The game's room as the main menu. Off: a list.");
  ImGui::SeparatorText("Lessons");
  ImGui::Checkbox("whiteboard first", &s.briefingFirst);
  ImGui::Checkbox("demo first", &s.demoFirst);
  ImGui::Checkbox("the instructor's voice", &s.voice);
  ImGui::Checkbox("captions", &s.captions);
  ImGui::Checkbox("arrow and stick symbols", &s.guide);
  ImGui::Checkbox("try again after a failed maneuver", &s.retry);
#ifdef FUVIEW_HAS_FIXES
  ImGui::SeparatorText("Game bugs");
  ImGui::Checkbox("fix the game's bugs", &s.fixBugs);
  ImGui::SetItemTooltip("Off: as the game ships.");
  if (ImGui::TreeNode("what that changes")) {
    for (const fixes::GameBug &b : fixes::knownBugs()) {
      if (!b.fix) continue;
      ImGui::PushTextWrapPos(0);
      ImGui::TextUnformatted(b.title);
      ImGui::PopTextWrapPos();
      if (!ImGui::BeginItemTooltip()) continue;
      ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30);
      ImGui::TextUnformatted(b.details);
      ImGui::Separator();
      ImGui::TextUnformatted(b.fix);
      ImGui::PopTextWrapPos();
      ImGui::EndTooltip();
    }
    ImGui::TreePop();
  }
#endif
#ifdef FUVIEW_HAS_AREAS
  ImGui::SeparatorText("Extras");
  ImGui::Checkbox("custom content", &s.customContent);
  ImGui::SetItemTooltip(
      "Offers your own areas beside the game's: those in the current folder,\n"
      "next to this program, or where they are installed.");
#endif
  ImGui::TableNextColumn();
  ImGui::SeparatorText("Pilot");
  std::string name = s.human;
  for (const auto &info : c.humans.models())
    if (info.id == s.human) name = info.name;
  ImGui::SetNextItemWidth(220);
  if (ImGui::BeginCombo("human factors", name.c_str())) {
    for (const auto &info : c.humans.models()) {
      if (ImGui::Selectable(info.name.c_str(), info.id == s.human))
        s.human = info.id;
      ImGui::SetItemTooltip("%s", info.description.c_str());
    }
    ImGui::EndCombo();
  }
  ImGui::SetItemTooltip("What the g and the sun do to your sight");
  ImGui::Checkbox("lens flare", &s.render.lensFlare);
  ImGui::Checkbox("the head moves with the g", &s.headMotion);
  headTrackingSetting(s, c.headTracker);
  ImGui::SeparatorText("Airplane");
  breakupControls(s.breakups);
  ImGui::SeparatorText("Weather");
  weatherControls(c.weathers, s.weather, s.conditions);
  ImGui::SeparatorText("Windows in flight");
  ImGui::Checkbox("panel (F1)", &s.panel);
  ImGui::Checkbox("lesson (F2)", &s.lessonWindow);
  ImGui::Checkbox("flight path (F3) in lessons", &s.trailInLesson);
  ImGui::Checkbox("flight path (F3) in free flight", &s.trailInFlight);
  ImGui::Checkbox("notepad (F4) in lessons", &s.notepad);
  ImGui::Checkbox("mini-HUD (F6) in the cockpit", &s.hudInCockpit);
  ImGui::Checkbox("mini-HUD (F6) in the other views", &s.hudElsewhere);
  ImGui::EndTable();
}

// Without the game's screens, our own with the same buttons.
void fill(Image &img, int x0, int y0, int x1, int y1, Rgba c) {
  for (int y = std::max(0, y0); y < std::min(img.height, y1); ++y)
    for (int x = std::max(0, x0); x < std::min(img.width, x1); ++x) {
      uint8_t *p = img.pixel(x, y);
      p[0] = c.r, p[1] = c.g, p[2] = c.b, p[3] = 255;
    }
}

// Where an area without a picture is: a pin, its point at the bottom.
Image mapPin() {
  Image img(20, 28);
  for (int y = 0; y < img.height; ++y)
    for (int x = 0; x < img.width; ++x) {
      const float dx = x + 0.5f - 10, dy = y + 0.5f - 10,
                  r = std::hypot(dx, dy),
                  half = dy > 0 ? 9.f * (28 - y) / 18.f : 0.f; // of the point
      if (r > 9.5f && std::abs(dx) > half) continue;
      const Rgba c = r < 3.5f ? Rgba{250, 245, 225, 255}
                     : r > 8 && std::abs(dx) > half - 1.5f
                         ? Rgba{110, 10, 20, 255}
                         : Rgba{190, 25, 40, 255};
      fill(img, x, y, x + 1, y + 1, c);
    }
  return img;
}

constexpr int kBullseye = 36;      // across, as on the game's map of America
constexpr int kLargeBullseye = 48; // and of Europe

// What is at a point of the bullseye, seen from its middle, where the dart is
// in: nothing beside both.
std::optional<Rgba> bullseyeAt(float x, float y) {
  // Along the dart from its point, and across it, to the lower right.
  constexpr float kX = 0.745f, kY = -0.667f;
  const float along = x * kX + y * kY, across = y * kX - x * kY;
  const float side = std::abs(across), back = along - 0.9f * side;
  if (side < 5 && back > 20.5f && back < 25) // two feathers, like a V
    return side < 0.7f                 ? Rgba{143, 97, 67, 255}
           : side > 3.2f || across > 2 ? Rgba{254, 233, 76, 255}
                                       : Rgba{248, 146, 42, 255};
  if (along > 9 && along < 23) { // the body, thick in front
    const float half = 4.8f - 0.29f * (along - 9);
    if (side < half) {
      const bool shaded = across > 0.45f * half,
                 band = (along > 9.8f && along < 11.4f) ||
                        (along > 13 && along < 14.8f);
      if (band)
        return shaded ? Rgba{248, 146, 42, 255} : Rgba{254, 233, 76, 255};
      return shaded                  ? Rgba{103, 108, 105, 255}
             : across < -0.4f * half ? Rgba{180, 219, 217, 255}
                                     : Rgba{150, 199, 200, 255};
    }
  }
  if (along > 0 && along <= 9 &&
      side < (along > 7.5f ? 3.6f : 0.9f)) // the needle
    return Rgba{80, 98, 94, 255};
  const float r = std::hypot(x, y);
  if (r > kBullseye / 2) return std::nullopt;
  const bool white = int(r / (kBullseye / 2) * 5) % 2 == 1,
             shadow = x > 1.5f && std::abs(y - 0.16f * x) < 1 + 0.18f * x;
  if (shadow) return white ? Rgba{126, 136, 133, 255} : Rgba{154, 20, 19, 255};
  return white ? Rgba{242, 243, 243, 255} : Rgba{198, 24, 60, 255};
}

// The picture with a bullseye and a dart in it, as the game marks the area it
// is in. The dart may reach past the picture on the right, and is then the
// only thing there.
Image bullseye(const Image &picture, int size) {
  const float scale = float(size) / kBullseye;
  const int right = int(std::ceil(26 * scale)), // of the middle, for the dart
      above = int(std::ceil(24 * scale));
  const int wide = std::max(picture.width, size);
  Image img(std::max(wide, wide / 2 + right),
            std::max(picture.height, 2 * above));
  const int left = (wide - picture.width) / 2,
            top = (img.height - picture.height) / 2;
  for (int y = 0; y < picture.height; ++y)
    std::copy_n(picture.pixel(0, y), size_t(picture.width) * 4,
                img.pixel(left, top + y));
  constexpr int kFine = 4; // points a pixel, each way, for smooth edges
  for (int y = 0; y < img.height; ++y)
    for (int x = 0; x < img.width; ++x) {
      int sum[3] = {}, hits = 0;
      for (int i = 0; i < kFine * kFine; ++i) {
        const auto c = bullseyeAt(
            (x + (i % kFine + 0.5f) / kFine - wide * 0.5f) / scale,
            (y + (i / kFine + 0.5f) / kFine - img.height * 0.5f) / scale);
        if (!c) continue;
        sum[0] += c->r, sum[1] += c->g, sum[2] += c->b, ++hits;
      }
      if (!hits) continue;
      uint8_t *p = img.pixel(x, y);
      const float over = float(hits) / (kFine * kFine),
                  under = p[3] / 255.f * (1 - over), all = over + under;
      for (int k = 0; k < 3; ++k)
        p[k] = uint8_t(
            std::lround((float(sum[k]) / hits * over + p[k] * under) / all));
      p[3] = uint8_t(std::lround(all * 255));
    }
  return img;
}

} // namespace

struct Selection {
  Layout layout;
  std::vector<LayoutView::Note> notes;

  // A framed button, or a text alone if there is no action.
  void add(int x, int y, int w, int h, std::string label, LayoutAction action,
           Rgba frame = {}) {
    LayoutButton b;
    b.left = x, b.top = y, b.right = x + w, b.bottom = y + h;
    b.action = action;
    if (action.kind != LayoutAction::Kind::None) {
      for (Image *look : {&b.up, &b.down}) {
        *look = Image(w, h);
        fill(*look, 0, 0, w, h, frame);
        const uint8_t light = look == &b.up ? 246 : 222;
        fill(*look, 3, 3, w - 3, h - 3, {light, light, light});
      }
    }
    layout.buttons.push_back(std::move(b));
    notes.push_back({std::move(label), "", true});
  }
};

namespace {

// Paper with the aircraft from above.
Image placeholderPage(Aircraft which) {
  constexpr int kWide = 640, kHigh = 480;
  Image img(kWide, kHigh);
  const auto box = [&](float x0, float y0, float x1, float y1, Rgba c) {
    fill(img, int(x0), int(y0), int(x1), int(y1), c);
  };
  box(0, 0, kWide, kHigh, {236, 228, 206});
  for (int i = 0; i < 24; ++i) { // the fold
    const auto shade = uint8_t(24 - i);
    const Rgba c{uint8_t(236 - 3 * shade), uint8_t(228 - 3 * shade),
                 uint8_t(206 - 3 * shade)};
    box(320 - i - 1, 0, 320 - i, kHigh, c);
    box(320 + i, 0, 321 + i, kHigh, c);
  }
  constexpr Rgba kColors[kAircraftCount] = {{190, 40, 40},
                                            {225, 150, 40},
                                            {200, 60, 90},
                                            {50, 80, 170},
                                            {120, 130, 140}};
  const Rgba paint = kColors[aircraftIndex(which)],
             dark{uint8_t(paint.r / 2), uint8_t(paint.g / 2),
                  uint8_t(paint.b / 2)};
  const float span = isGlider(which) ? 145.f : 105.f,
              chord = isGlider(which) ? 11.f : 21.f, x = 480, y = 230;
  if (which == Aircraft::Pitts) // the lower wing, further back
    box(x - span + 8, y - 28, x + span - 8, y + 24, dark);
  box(x - span, y - 30, x + span, y - 30 + 2 * chord, paint);
  for (int i = -90; i < 125; ++i) { // the fuselage, thinner towards the tail
    const float half = i < 0 ? 13.f - 4.f * float(i * i) / 8100.f
                             : 13.f - 9.f * float(i) / 125.f;
    box(x - half, y + float(i), x + half, y + float(i) + 1, paint);
  }
  box(x - 36, y + 102, x + 36, y + 122, paint);
  box(x - 6, y - 20, x + 6, y + 18, {60, 80, 100});
  if (!isGlider(which)) box(x - 34, y - 96, x + 34, y - 92, {50, 50, 50});
  return img;
}

Selection placeholderAircraft(Aircraft a) {
  using Kind = LayoutAction::Kind;
  using Start = LayoutAction::Start;
  constexpr Rgba kInk{40, 60, 150, 255};
  Selection s;
  s.layout.picture = placeholderPage(a);
  s.add(20, 60, 130, 60, "Fly now", {Kind::Aircraft, 0, Start::Air}, kInk);
  s.add(165, 60, 130, 60, "Start on runway", {Kind::Aircraft, 0, Start::Runway},
        kInk);
  s.add(20, 140, 130, 60, "Start on taxiway",
        {Kind::Aircraft, 0, Start::Taxiway}, kInk);
  s.add(20, 390, 130, 60, "Go back to F.B.O.", {Kind::Leave}, kInk);
  s.add(345, 30, 36, 36, "<", {Kind::Turn, -1}, kInk);
  s.add(579, 30, 36, 36, ">", {Kind::Turn, 1}, kInk);
  s.add(381, 30, 198, 36, aircraftName(a), {});
  s.add(165, 390, 150, 60, "A placeholder for the game's page", {});
  return s;
}

// The number of an area by its name or file; -1: it isn't the game's.
int gameArea(const std::string &name) {
  const std::string file = sceneryFileName(name);
  for (int i = 0; i < kSceneryCount; ++i)
    if (sceneryFileName(std::to_string(i)) == file) return i;
  return -1;
}

// The same for every way to name an area.
std::string areaKey(const std::string &name) {
  const int area = gameArea(name);
  return area < 0 ? name : std::to_string(area);
}

constexpr int kBoardLessons = 6; // on a placeholder board

Selection placeholderLessons(const std::vector<FlightLesson::Choice> &lessons,
                             int group) {
  using Kind = LayoutAction::Kind;
  constexpr Rgba kLesson{225, 170, 40, 255}, kGrey{140, 140, 140, 255};
  const int groups =
      std::max(1, (int(lessons.size()) + kBoardLessons - 1) / kBoardLessons);
  group = std::clamp(group, 0, groups - 1);
  Selection s;
  s.layout.picture = Image(640, 480);
  fill(s.layout.picture, 0, 0, 640, 480, {112, 78, 46, 255});
  fill(s.layout.picture, 48, 12, 592, 412, {150, 152, 156, 255});
  fill(s.layout.picture, 58, 22, 582, 402, {238, 240, 238, 255});
  s.add(160, 28, 320, 40, "Select a lesson, group " + std::to_string(group + 1),
        {});
  for (int i = 0; i < kBoardLessons; ++i) {
    const size_t n = size_t(group) * kBoardLessons + i;
    if (n < lessons.size())
      s.add(80 + 165 * (i % 3), 85 + 115 * (i / 3), 150, 90, lessons[n].name,
            {Kind::Lesson, lessons[n].number}, kLesson);
  }
  s.add(80, 325, 90, 60, "FBO", {Kind::Leave}, kLesson);
  if (group > 0)
    s.add(230, 325, 90, 60, "Previous", {Kind::Open, lessonLayoutId(group - 1)},
          kGrey);
  if (group + 1 < groups)
    s.add(335, 325, 90, 60, "Next", {Kind::Open, lessonLayoutId(group + 1)},
          kGrey);
  return s;
}

Selection placeholderMap(int map) {
  using Kind = LayoutAction::Kind;
  constexpr Rgba kPlace{170, 40, 50, 255}, kSign{120, 90, 60, 255};
  Selection s;
  s.layout.picture = Image(640, 480);
  fill(s.layout.picture, 0, 0, 640, 480, {120, 180, 205, 255});
  fill(s.layout.picture, 40, 40, 600, 330, {205, 215, 170, 255});
  const auto place = [&](int area, int x, int y) {
    s.add(x, y, 130, 56,
          sceneryDisplayName(sceneryFileName(std::to_string(area))),
          {Kind::Area, area}, kPlace);
    Image &chosen = s.layout.buttons.back().chosen;
    chosen = Image(130, 56);
    fill(chosen, 0, 0, 130, 56, kPlace);
    fill(chosen, 6, 6, 124, 50, {255, 220, 140, 255});
  };
  if (map == 0) {
    place(0, 60, 260);
    place(1, 440, 60);
    place(2, 130, 170);
    place(3, 400, 130);
    place(4, 380, 200);
  } else {
    place(5, 250, 170);
  }
  s.add(430, 370, 150, 40, map == 0 ? "Europe" : "America",
        {Kind::Open, mapLayoutId(1 - map)}, kSign);
  s.add(430, 415, 150, 40, "FBO", {Kind::Leave}, kSign);
  return s;
}

int find(const Layout &l, LayoutAction::Kind kind) {
  for (size_t i = 0; i < l.buttons.size(); ++i)
    if (l.buttons[i].action.kind == kind) return static_cast<int>(i);
  return -1;
}

} // namespace

FlightMenu::FlightMenu(SDL_Renderer *renderer, const FlightArgs &args,
                       MenuContext &c)
    : renderer_(renderer), c_(c), args_(args), layout_(renderer),
      aircraft_(Aircraft::Extra), boardView_(renderer) {
  fuengine::registerBuiltinEngines(engines_);
  if (!args.aircraft.empty())
    lessonPlane_ = aircraft_ = parseAircraft(args.aircraft);
  if (args.data.empty()) {
    lessons_.loadPlaceholders();
    defaultEngine_ = defaultEngine(aircraft_);
    return;
  }
  const GameFiles files(args.data);
  lessons_.load(files);
  // The rest it does without.
  const auto attempt = [](auto &&what) {
    try {
      what();
    } catch (const std::exception &e) {
      std::fprintf(stderr, "flight_unlimited: %s\n", e.what());
    }
  };
  // To name the one that will fly; the flight reads them for itself.
  attempt([&] { fuengine::Fu1995Engine::setGame(files); });
  defaultEngine_ = defaultEngine(aircraft_);
  try {
    layouts_ = std::make_unique<ResFile>(openLayouts(files));
  } catch (const std::exception &e) {
    layoutProblem_ = e.what();
    std::fprintf(stderr, "flight_unlimited: %s\n", e.what());
  }
  attempt([&] {
    const ResFile screens = files.openRes(kScreensFile);
    attempt(
        [&] { title_ = texture(firstPicture(screens, FirstScreen::Title)); });
    if (args.menu)
      attempt(
          [&] { logo_ = texture(firstPicture(screens, FirstScreen::Logo)); });
  });
  if (logo_) logoLeft_ = kLogoSeconds;
  attempt([&] { logbook_.emplace(files); });
  attempt([&] { loadFbo(files); });
  if (args.menu && c_.mixer && c_.settings.sound)
    attempt([&] {
      const SoundLibrary sounds(files.openRes(SoundLibrary::kFile));
      sound_ = c_.mixer->play(sounds.sound(kStartSound));
    });
}

FlightMenu::~FlightMenu() {
  holdMouse(false);
  quiet();
  for (SDL_Texture *t : {logo_, title_})
    if (t) SDL_DestroyTexture(t);
}

void FlightMenu::quiet() {
  if (c_.mixer && sound_ != Mixer::kNoVoice) c_.mixer->stop(sound_);
  sound_ = Mixer::kNoVoice;
}

SDL_Texture *FlightMenu::texture(const Image &img) {
  SDL_Texture *t =
      SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32,
                        SDL_TEXTUREACCESS_STATIC, img.width, img.height);
  if (!t) return nullptr;
  SDL_UpdateTexture(t, nullptr, img.rgba.data(), img.width * 4);
  SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
  return t;
}

void FlightMenu::go(Screen s) {
  if (s == Screen::Fbo) {
    if (fboArea_ != areaKey(args_.area))
      s = Screen::Loading;
    else if (!enterFbo())
      s = Screen::Top;
  }
  screen_ = s;
  fresh_ = true;
  problem_.clear();
  if (s == Screen::Loading) showLoading();
  // A file may have changed since: a tow plane put into an area.
  if (s == Screen::Aircraft || s == Screen::Map) updateAreas();
  if (s == Screen::Aircraft) showAircraft();
  if (s == Screen::Lessons) showLessons();
  if (s == Screen::Logbook) readFlights();
  if (s == Screen::Map) {
    map_ = area() < 0 ? customAreaMap().value_or(0) : mapOfArea(area());
    showMap();
  }
}

void FlightMenu::open(const std::string &problem) {
  board_.reset();
  launch_.reset();
  updateAreas();
  go(logoLeft_ > 0 ? Screen::Logo : home());
  problem_ = problem;
}

void FlightMenu::openLogbook(const std::string &problem, bool mastered) {
  logoLeft_ = 0; // for a start with the menu
  board_.reset();
  launch_.reset();
  updateAreas();
  go(Screen::Logbook);
  if (!problem.empty()) logProblem_ = problem;
  if (mastered) {
    quiet();
    sound_ = play(effects_, kMasteredSound, 1.f);
  }
}

void FlightMenu::back() {
  if (screen_ == Screen::Board) {
    board_.reset();
    go(Screen::Lessons);
  } else if (screen_ == Screen::Map) {
    go(mapFrom_);
  } else {
    go(home());
  }
}

void FlightMenu::launch(int lesson, StartAt at) {
  FlightArgs a = args_;
  c_.settings.apply(a);
  if (lesson < 0)
    a.aircraft = std::to_string(aircraftIndex(aircraft_));
  else
    a.aircraft =
        lessonPlane_ ? std::to_string(aircraftIndex(*lessonPlane_)) : "";
  a.startAt = at;
  if (at != StartAt::Air && !hasWheels(engine()))
    a.engine = fuengine::SimpleEngine::kId;
  a.lesson = lesson;
  a.briefing = false; // it was read here
  a.demosSeen = demosSeen;
  a.lessonsTried = lessonsTried;
  a.greeted = greeted;
  launch_ = a;
  preview_.reset(); // the flight needs its memory
  previewOf_.clear();
  launchShown_ = 0;
  lessonNotes_.reset();
  if (lesson < 0) return;
  if (const auto notes = readLessonNotes(args_.data, lesson)) {
    lessonNotes_.update(renderer_, *notes);
    if (lessonNotes_.get())
      SDL_SetTextureScaleMode(lessonNotes_.get(), SDL_ScaleModeLinear);
  }
}

std::optional<FlightArgs> FlightMenu::takeLaunch() {
  if (!launch_ || launchShown_ < 2) return std::nullopt;
  quiet(); // the flight has an engine of its own
  if (c_.mixer)
    for (Mixer::VoiceId *voice : {&fboArcadeVoice_, &fboOutsideVoice_})
      c_.mixer->stop(std::exchange(*voice, Mixer::kNoVoice));
  holdMouse(false);
  launch_->loaded = loadedArea();
  return std::exchange(launch_, std::nullopt);
}

// The game's screen, or ours if it can't be read; the screen then says why.
template <class Theirs, class Ours>
Selection FlightMenu::select(Theirs theirs, Ours ours) {
  if (layouts_) try {
      Selection s;
      s.layout = theirs();
      s.notes.resize(s.layout.buttons.size());
      layoutProblem_.clear();
      return s;
    } catch (const std::exception &e) {
      layoutProblem_ = e.what();
      std::fprintf(stderr, "flight_unlimited: %s\n", e.what());
    }
  return ours();
}

void FlightMenu::showAircraft(int focus) {
  Selection s = select([&] { return aircraftLayout(*layouts_, aircraft_); },
                       [&] { return placeholderAircraft(aircraft_); });
  for (size_t i = 0; i < s.layout.buttons.size(); ++i) {
    const LayoutAction &a = s.layout.buttons[i].action;
    if (a.kind != LayoutAction::Kind::Aircraft) continue;
    if (a.start == LayoutAction::Start::Air) {
      if (focus < 0) focus = static_cast<int>(i);
      continue;
    }
    if (!hasAirfield())
      s.notes[i].tip = args_.data.empty() && area() >= 0
                           ? "The placeholder hills have no airfield."
                           : "This area doesn't say where its airfield is.";
    else if (isGlider(aircraft_) && !hasTowplane())
      s.notes[i].tip = "This area has no tow plane for the glider.";
    else if (isGlider(aircraft_) && a.start != LayoutAction::Start::Runway)
      s.notes[i].tip = "The tow plane waits on the runway.";
    else if (!hasWheels(engine()))
      s.notes[i].tip = "Flown with the textbook engine: the one picked has no "
                       "wheels.";
    s.notes[i].enabled =
        hasAirfield() &&
        (!isGlider(aircraft_) ||
         (hasTowplane() && a.start == LayoutAction::Start::Runway));
  }
  layout_.show(std::move(s.layout), std::move(s.notes), focus);
}

void FlightMenu::showLessons() {
  Selection s =
      select([&] { return readLayout(*layouts_, lessonLayoutId(group_)); },
             [&] { return placeholderLessons(lessons_.lessons, group_); });
  LessonMarks marks;
  std::vector<LogEntry> flights;
  try {
    if (layouts_) marks = lessonMarks(*layouts_, lessonLayoutId(group_));
    if (const auto file = logbookFile()) flights = readLogbook(*file);
  } catch (const std::exception &e) { // without them, then
    std::fprintf(stderr, "flight_unlimited: no marks on the lessons: %s\n",
                 e.what());
  }
  int focus = -1;
  for (size_t i = 0; i < s.layout.buttons.size(); ++i) {
    const LayoutAction &a = s.layout.buttons[i].action;
    if (a.kind != LayoutAction::Kind::Lesson) continue;
    LayoutView::Note &note = s.notes[i];
    const int n = lessonIndex(a.value);
    if (n < 0 || !(lessons_.lessons[n].flyable || lessons_.lessons[n].demo)) {
      note.enabled = false;
      note.tip = "Unfinished in the game, or its demonstration is missing.";
      continue;
    }
    if (!lessons_.lessons[n].flyable)
      note.tip = "The instructor flies, you watch.";
    const int score = bestScore(flights, a.value);
    const LessonMark mark = lessonMark(score);
    if (mark != LessonMark::None)
      note.mark = mark == LessonMark::Star ? marks.star : marks.tick;
    if (mark != LessonMark::None && lessons_.lessons[n].flyable) {
      char best[96];
      std::snprintf(best, sizeof best,
                    mark == LessonMark::Star
                        ? "Mastered, with %.1f."
                        : "Best result: %.1f. Three tries in a row with an "
                          "average of 8.0 earn a star.",
                    score / 10.);
      note.tip = best;
    }
    if (focus < 0 || n == lessons_.selected) focus = static_cast<int>(i);
  }
  if (focus < 0) focus = find(s.layout, LayoutAction::Kind::Open);
  layout_.show(std::move(s.layout), std::move(s.notes), focus);
}

void FlightMenu::pickArea(const std::string &area) {
  args_.area = area;
  c_.location.save(area);
}

int FlightMenu::area() const { return gameArea(args_.area); }

std::string FlightMenu::areaName() const {
#ifdef FUVIEW_HAS_AREAS
  if (const auto *custom = customArea()) return custom->displayName();
#endif
  if (args_.data.empty() && area() >= 0) return "placeholder hills";
  const std::string name = sceneryDisplayName(sceneryFileName(args_.area));
  return name.empty() ? args_.area : name;
}

bool FlightMenu::hasAirfield() const {
#ifdef FUVIEW_HAS_AREAS
  if (const auto *custom = customArea()) return custom->airfield.has_value();
#endif
  return !args_.data.empty() || area() < 0;
}

bool FlightMenu::hasTowplane() const {
#ifdef FUVIEW_HAS_AREAS
  if (const auto custom = pickedArea()) return custom->towplane;
#endif
  return !args_.data.empty();
}

#ifdef FUVIEW_HAS_AREAS
const areas::AreaInfo *FlightMenu::customArea() const {
  if (area() >= 0) return nullptr; // the game's names come first
  for (const areas::AreaInfo &a : areas_)
    if (a.id == args_.area) return &a;
  return nullptr;
}

// It may come from the command line, with custom content switched off.
std::optional<areas::AreaInfo> FlightMenu::pickedArea() const {
  if (const areas::AreaInfo *a = customArea()) return *a;
  if (area() >= 0) return std::nullopt;
  return areas::findArea(areas::areaFolders(args_.areas), args_.area);
}

void FlightMenu::updateAreas() {
  areas_.clear();
  if (!c_.settings.customContent) {
    // One from the command line stays until the switch was used.
    if (area() < 0 && !args_.given.count("--area")) args_.area = kUsualArea;
    return;
  }
  std::vector<std::string> problems;
  areas_ = areas::findAreas(areas::areaFolders(args_.areas), &problems);
  // It was picked and is gone.
  if (area() < 0 && !customArea() && !args_.given.count("--area"))
    args_.area = kUsualArea;
  // The menu looks again and again: only what is new.
  std::string list = areas::listing(areas_, problems);
  if (list == areasListed_) return;
  std::printf("%s", list.c_str());
  std::fflush(stdout);
  areasListed_ = std::move(list);
}

// The custom areas, beside what the map shows.
void FlightMenu::customAreaCombo() {
  if (areas_.empty()) return;
  const areas::AreaInfo *picked = customArea();
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 13);
  if (ImGui::BeginCombo("##areas",
                        picked ? picked->displayName().c_str() : "Your areas",
                        ImGuiComboFlags_HeightLarge)) {
    if (args_.data.empty() &&
        ImGui::Selectable("placeholder hills", area() >= 0))
      pickArea(kUsualArea);
    for (const areas::AreaInfo &a : areas_) {
      ImGui::PushID(a.id.c_str());
      if (ImGui::Selectable(a.displayName().c_str(), &a == picked)) {
        pickArea(a.id);
        map_ = customAreaMap().value_or(map_);
        showMap(); // with the mark on it
      }
      if (!a.airport.empty()) ImGui::SetItemTooltip("%s", a.airport.c_str());
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }
  ImGui::SetItemTooltip("Areas that aren't the game's");
  ImGui::SameLine();
}

std::optional<int> FlightMenu::customAreaMap() const {
  const areas::AreaInfo *a = customArea();
  if (!a || !a->position) return std::nullopt;
  const auto place = placeOnMap(a->position->x, a->position->y);
  return place ? std::optional<int>(place->map) : std::nullopt;
}

// On the game's map only: where ours has them, it has no places for others.
void FlightMenu::addCustomAreas(Selection &s) {
  if (!layouts_ || !layoutProblem_.empty()) return;
  for (size_t i = 0; i < areas_.size(); ++i) {
    const areas::AreaInfo &a = areas_[i];
    if (!a.position) continue;
    const auto place = placeOnMap(a.position->x, a.position->y);
    if (!place || place->map != map_) continue;
    std::optional<Image> picture;
    try {
      picture = areas::readMapPicture(a);
    } catch (const std::exception &e) {
      std::fprintf(stderr, "flight_unlimited: %s\n", e.what());
    }
    LayoutButton b;
    const Image icon = picture ? *picture : mapPin();
    b.up = raisedIcon(icon);
    // The middle of a picture is on the place, but the point of a pin.
    float x = place->x + a.mapOffset.x, y = place->y + a.mapOffset.y;
    if (!picture) y -= icon.height * 0.5f;
    b.down = pressedIcon(icon);
    const int size = map_ == 0 ? kBullseye : kLargeBullseye;
    b.chosen = bullseye(b.up, size);
    const Image &shown = &a == customArea() ? b.chosen : b.up;
    // Without what the dart needs on the right: the name stays where it is.
    const int wide =
        &shown == &b.chosen ? std::max(b.up.width, size) : b.up.width;
    b.left = std::clamp(int(std::lround(x - wide * 0.5f)), 0,
                        s.layout.picture.width - shown.width);
    b.top = std::clamp(int(std::lround(y - shown.height * 0.5f)), 0,
                       s.layout.picture.height - shown.height);
    b.right = b.left + wide, b.bottom = b.top + shown.height;
    // Numbered on from the game's.
    b.action = {LayoutAction::Kind::Area, kSceneryCount + int(i)};
    s.layout.buttons.push_back(std::move(b));
    LayoutView::Note note;
    note.beside = mapLabel(a.name, map_ == 0 ? 15.f : 21.f); // as the game's
    note.tip = a.airport;
    note.chosen = &a == customArea();
    s.notes.push_back(std::move(note));
  }
}

// When its photo was taken, and whose it is.
void FlightMenu::customAreaNote() {
  const areas::AreaInfo *a = customArea();
  if (!a) return;
  const std::string year = a->photoDate.substr(0, 4);
  std::string when = a->season;
  if (!year.empty()) when += (when.empty() ? "" : " ") + year;
  if (!when.empty()) {
    ImGui::SameLine(0, 0);
    ImGui::Text(", %s", when.c_str());
  }
  ImGui::SameLine();
  const std::string credit = a->credit.empty() ? "source not named" : a->credit;
  ImGui::TextDisabled("%s", credit.c_str()); // the window cuts it off
  if (ImGui::BeginItemTooltip()) {
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30);
    ImGui::TextUnformatted(credit.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
  }
}
#else
void FlightMenu::updateAreas() {}
void FlightMenu::customAreaCombo() {}
void FlightMenu::addCustomAreas(Selection &) {}
void FlightMenu::customAreaNote() {}
std::optional<int> FlightMenu::customAreaMap() const { return std::nullopt; }
#endif

bool FlightMenu::mapDue() const {
#ifdef FUVIEW_HAS_AREAS
  if (!areas_.empty()) return true;
#endif
  return !args_.data.empty();
}

void FlightMenu::showMap() {
  int focus = -1; // on the area
  Selection s = select([&] { return mapLayout(*layouts_, map_); },
                       [&] { return placeholderMap(map_); });
  for (size_t i = 0; i < s.layout.buttons.size(); ++i) {
    const LayoutAction &a = s.layout.buttons[i].action;
    if (a.kind != LayoutAction::Kind::Area) continue;
    if (args_.data.empty()) {
      s.notes[i].enabled = false;
      s.notes[i].tip = "This one needs the game's data.";
      continue;
    }
    if (a.value != area()) continue;
    s.notes[i].chosen = true;
  }
  addCustomAreas(s);
  for (size_t i = 0; i < s.notes.size(); ++i)
    if (s.notes[i].chosen) focus = static_cast<int>(i);
  if (focus < 0) focus = find(s.layout, LayoutAction::Kind::Area);
  layout_.show(std::move(s.layout), std::move(s.notes), focus);
}

int FlightMenu::lessonIndex(int number) const {
  for (size_t i = 0; i < lessons_.lessons.size(); ++i)
    if (lessons_.lessons[i].number == number) return static_cast<int>(i);
  return -1;
}

void FlightMenu::readFlights() {
  flights_.clear();
  logProblem_.clear();
  try {
    if (const auto file = logbookFile()) flights_ = readLogbook(*file);
  } catch (const std::exception &e) {
    logProblem_ = std::string("The logbook can't be read: ") + e.what();
  }
  logPage_ = LogbookPages::count(flights_.size()) - 1;
  if (logbook_) showLogbook();
}

void FlightMenu::showLogbook() {
  Layout page = logbook_->page(flights_, logPage_);
  const int exit = find(page, LayoutAction::Kind::Leave);
  layout_.show(std::move(page), {}, exit);
}

void FlightMenu::turn(int by) {
  if (screen_ == Screen::Logbook) {
    const int page = logPage_ + by;
    if (!logbook_ || page < 0 || page >= LogbookPages::count(flights_.size()))
      return;
    logPage_ = page;
    showLogbook();
    return;
  }
  if (screen_ == Screen::Aircraft) { // round and round
    aircraft_ = kAllAircraft[(aircraftIndex(aircraft_) + by + kAircraftCount) %
                             kAircraftCount];
    showAircraft();
    return;
  }
  // Only where the board has a button for it.
  for (const LayoutButton &b : layout_.layout().buttons)
    if (b.action.kind == LayoutAction::Kind::Open &&
        b.action.value == lessonLayoutId(group_ + by)) {
      group_ += by;
      showLessons();
      return;
    }
}

void FlightMenu::press(int button) {
  if (button < 0) return;
  const LayoutAction a = layout_.layout().buttons[button].action; // a copy
  switch (a.kind) {
  case LayoutAction::Kind::Leave:
    open();
    return;
  case LayoutAction::Kind::Open:
    for (int g = 0; g < kLessonLayouts; ++g)
      if (lessonLayoutId(g) == a.value) {
        group_ = g;
        showLessons();
      }
    for (int m = 0; m < kMapLayouts; ++m)
      if (mapLayoutId(m) == a.value) {
        map_ = m;
        showMap();
      }
    return;
  case LayoutAction::Kind::Area:
#ifdef FUVIEW_HAS_AREAS
    if (a.value >= kSceneryCount)
      pickArea(areas_.at(size_t(a.value - kSceneryCount)).id);
    else
#endif
      pickArea(std::to_string(a.value));
    back(); // picked: to where the map was opened
    return;
  case LayoutAction::Kind::Lesson:
    openLesson(lessonIndex(a.value));
    return;
  case LayoutAction::Kind::Aircraft:
    launch(-1, a.start == LayoutAction::Start::Runway    ? StartAt::Runway
               : a.start == LayoutAction::Start::Taxiway ? StartAt::Taxiway
                                                         : StartAt::Air);
    return;
  case LayoutAction::Kind::Turn:
    turn(a.value);
    return;
  case LayoutAction::Kind::None:
    return;
  }
}

void FlightMenu::openLesson(int index) {
  lessons_.selected = index;
  const FlightLesson::Choice &c = lessons_.lessons[index];
  if (c.hasBriefing && c_.settings.briefingFirst) {
    try {
      board_ = lessons_.briefing();
      go(Screen::Board);
      return;
    } catch (const std::exception &e) {
      std::fprintf(stderr, "flight_unlimited: %s\n", e.what()); // without, then
    }
  }
  launch(c.number);
}

void FlightMenu::act(BoardView::Action action) {
  switch (action) {
  case BoardView::Action::None:
    return;
  case BoardView::Action::Fly:
    launch(lessons_.lessons[lessons_.selected].number);
    return;
  case BoardView::Action::Back:
    back();
    return;
  case BoardView::Action::Menu:
    open();
    return;
  }
}

void FlightMenu::event(const SDL_Event &e) {
  if (launch_ || againFbo(e)) return;
  if (screen_ == Screen::Fbo) {
    if (e.type == SDL_MOUSEMOTION && mouseHeld_)
      fbo_->walk.look(-kMouseTurn * float(e.motion.xrel),
                      -kMouseTurn * float(e.motion.yrel));
    else if (escape(e))
      mouseFree_ = !mouseFree_;
    else if (mouseFree_ && e.type == SDL_MOUSEBUTTONDOWN) {
      if (e.button.button != SDL_BUTTON_LEFT) return;
      aimFbo(float(e.button.x), float(e.button.y));
      if (fbo_->pointedAt() >= 0)
        clickFbo();
      else
        mouseFree_ = false;
    } else if ((e.type == SDL_MOUSEBUTTONDOWN && mouseHeld_ &&
                e.button.button == SDL_BUTTON_LEFT) ||
               (e.type == SDL_KEYDOWN && !e.key.repeat &&
                (e.key.keysym.sym == SDLK_RETURN ||
                 e.key.keysym.sym == SDLK_KP_ENTER ||
                 e.key.keysym.sym == SDLK_SPACE)) ||
               (e.type == SDL_CONTROLLERBUTTONDOWN &&
                e.cbutton.button == SDL_CONTROLLER_BUTTON_A))
      clickFbo();
    return;
  }
  if (screen_ == Screen::Logo || screen_ == Screen::Loading) {
    // Anything goes on.
    if ((e.type == SDL_KEYDOWN && !e.key.repeat) ||
        e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONDOWN) {
      if (screen_ == Screen::Logo)
        logoLeft_ = 0;
      else if (loadingEntered_) // what is outside can load behind the windows
        screen_ = Screen::Fbo;
    }
    return;
  }
  if (screen_ == Screen::Board && board_) {
    bool used = false;
    act(boardView_.event(*board_, e, used));
    return;
  }
  if (escape(e)) {
    if (screen_ != Screen::Top) back();
    return;
  }
  const bool logbook = screen_ == Screen::Logbook && logbook_;
  if (screen_ != Screen::Aircraft && screen_ != Screen::Lessons &&
      screen_ != Screen::Map && !logbook)
    return;
  if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId |
                                 ImGuiPopupFlags_AnyPopupLevel))
    return;
  // Left and right turn the aircraft's pages and the logbook's; on a lesson
  // board they go from lesson to lesson, and page up and down turn it.
  const bool pages = screen_ == Screen::Aircraft || logbook;
  if (e.type == SDL_KEYDOWN) {
    const SDL_Keycode k = e.key.keysym.sym;
    if (k == SDLK_PAGEDOWN || (pages && k == SDLK_RIGHT)) return turn(1);
    if (k == SDLK_PAGEUP || (pages && k == SDLK_LEFT)) return turn(-1);
  } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
    const int b = e.cbutton.button;
    if (b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER ||
        (pages && b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT))
      return turn(1);
    if (b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER ||
        (pages && b == SDL_CONTROLLER_BUTTON_DPAD_LEFT))
      return turn(-1);
  } else if (e.type == SDL_MOUSEWHEEL && e.wheel.y != 0 &&
             !ImGui::GetIO().WantCaptureMouse) {
    return turn(e.wheel.y > 0 ? -1 : 1);
  }
  press(layout_.event(e));
}

void FlightMenu::build(float dt) {
  const Style style;
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  // The other screens have keys of their own.
  navigation(!launch_ &&
             (screen_ == Screen::Top || screen_ == Screen::Options ||
              screen_ == Screen::Credits ||
              (screen_ == Screen::Logbook && !logbook_)));
  if (!c_.settings.sound) quiet();
  // The notes on the lesson that loads; the flight goes on showing them.
  if (launch_ && lessonNotes_.get()) {
    ++launchShown_;
    ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    drawBackdrop(lessonNotes_.get());
    drawBottomLine("Loading the lesson...");
    return;
  }
  ImGui::GetBackgroundDrawList()->AddRectFilledMultiColor(
      {0, 0}, display, IM_COL32(70, 110, 160, 255), IM_COL32(70, 110, 160, 255),
      IM_COL32(24, 34, 52, 255), IM_COL32(24, 34, 52, 255));
  // Not where the board is put away: this frame may still draw it.
  if (screen_ != Screen::Board) boardView_.reset();
  ImGui::BeginDisabled(launch_.has_value());
  switch (screen_) {
  case Screen::Fbo:
    fbo(dt);
    break;
  case Screen::Top:
    top();
    break;
  case Screen::Logo:
    logo(dt);
    break;
  case Screen::Loading:
    loading(dt);
    break;
  case Screen::Aircraft:
    aircraftPage();
    break;
  case Screen::Lessons:
    lessonBoard();
    break;
  case Screen::Map:
    map();
    break;
  case Screen::Board:
    board_->update(launch_ ? 0.f : dt);
    act(boardView_.build(*board_, "back to the lessons (Esc)",
                         c_.settings.briefingFirst));
    break;
  case Screen::Options:
    options(dt);
    break;
  case Screen::Logbook:
    logbook();
    break;
  case Screen::Credits:
    credits();
    break;
  }
  ImGui::EndDisabled();
  // Not while another window is used.
  holdMouse(screen_ == Screen::Fbo && !launch_ && !mouseFree_ &&
            SDL_GetKeyboardFocus());
  if (!launch_ || lessonNotes_.get()) return; // those from the next frame on
  ++launchShown_;
  ImDrawList *draw = ImGui::GetForegroundDrawList();
  draw->AddRectFilled({0, 0}, display, IM_COL32(0, 0, 0, 150));
  const char *text = "Loading the flight...";
  const ImVec2 size =
      ImGui::GetFont()->CalcTextSizeA(kTitle, FLT_MAX, 0.f, text);
  draw->AddText(ImGui::GetFont(), kTitle,
                {(display.x - size.x) * 0.5f, (display.y - size.y) * 0.5f},
                IM_COL32_WHITE, text);
}

void FlightMenu::logo(float dt) {
  drawBackdrop(logo_);
  logoLeft_ -= dt;
  if (logoLeft_ > 0) return;
  logoLeft_ = 0;
  go(home());
}

FlightMenu::Screen FlightMenu::home() const {
  return fbo_ && c_.settings.fbo ? Screen::Fbo : Screen::Top;
}

void FlightMenu::loadFbo(const GameFiles &files) {
  auto view = std::make_unique<FboView>(&files);
  fboFiles_ = std::make_unique<GameFiles>(args_.data);
  fbo_ = std::move(view);
  // Without these it has no words or sounds.
  try {
    if (const auto path = files.find("ENGPILE", StringLibrary::kFile))
      fboLabels_ = StringLibrary(ResFile::fromBytes(files.read(*path), *path))
                       .table(kFboLabels);
    if (c_.mixer) {
      effects_ =
          std::make_unique<SoundLibrary>(files.openRes(SoundLibrary::kFile));
      outside_ = std::make_unique<SoundLibrary>(files.openRes(kFboSounds));
    }
  } catch (const std::exception &e) {
    std::fprintf(stderr, "flight_unlimited: %s\n", e.what());
  }
}

// The game's "Greetings from ...", a custom area's own, or one of the game's
// photos of an airplane with that area's name.
void FlightMenu::showLoading() {
  loadingShown_ = 0;
  loadingEntered_ = false;
  loadingLeft_ = kLoadingSeconds;
  // The first room after the start has the title, as in the game.
  loadingTitle_ = fboArea_.empty() && title_;
  if (loadingTitle_) return;
  Image picture;
  const auto attempt = [&picture](auto &&read) {
    if (picture.width == 0) try {
        picture = read();
      } catch (const std::exception &e) {
        std::fprintf(stderr, "flight_unlimited: %s\n", e.what());
      }
  };
  std::string name = area() >= 0 ? sceneryName(area()) : args_.area;
  if (area() >= 0)
    attempt([&] {
#ifdef FUVIEW_HAS_FIXES
      if (c_.settings.fixBugs)
        return fixes::greetingsPicture(*fboFiles_, area());
#endif
      return greetingsPicture(fboFiles_->openRes(kScreensFile), area());
    });
#ifdef FUVIEW_HAS_AREAS
  else
    attempt([&] {
      const auto custom = pickedArea();
      if (!custom) return Image{};
      name = custom->name;
      return areas::readLoadingPicture(*custom).value_or(Image{});
    });
#endif
  if (picture.width == 0) {
    attempt([&] {
      // Not the same for every area, but always the same for one.
      unsigned which = 0;
      for (const char c : args_.area)
        which = which * 31 + static_cast<unsigned char>(c);
      const bool windows95 = fboFiles_->find(sceneryFileName("6")).has_value();
      return airplanePhoto(fboFiles_->openRes(kScreensFile),
                           kAllAircraft[which % kAircraftCount], windows95);
    });
    if (picture.width == 0) { // the words alone
      picture = Image(640, 480);
      fill(picture, 0, 0, 640, 480, {30, 45, 70, 255});
    }
    writeGreetings(picture, name);
  }
  loadingPicture_.update(renderer_, picture);
  if (loadingPicture_.get())
    SDL_SetTextureScaleMode(loadingPicture_.get(), SDL_ScaleModeLinear);
}

// The picture first, then the room, which takes a moment, then what is outside.
void FlightMenu::loading(float dt) {
  drawBackdrop(loadingTitle_ ? title_ : loadingPicture_.get());
  ImGui::SetMouseCursor(ImGuiMouseCursor_None);
  if (loadingShown_ < 2) {
    ++loadingShown_;
    return;
  }
  if (!loadingEntered_) {
    loadingEntered_ = true;
    if (!enterFbo()) screen_ = Screen::Top;
    return;
  }
  updateOutside();
  loadingLeft_ -= dt;
  if (loadingLeft_ > 0) return;
  if (!outsideLoads()) {
    screen_ = Screen::Fbo;
    return;
  }
  drawBottomLine("Loading the scenery...    any key: go in now");
}

bool FlightMenu::outsideLoads() const {
#ifdef FUVIEW_HAS_AREAS
  return std::any_of(loads_.begin(), loads_.end(),
                     [this](const AreaLoad &l) { return l.id == outsideId_; });
#else
  return false;
#endif
}

bool FlightMenu::enterFbo() {
  if (!fbo_) return false;
  try {
    if (area() < 0) {
      enterCustomFbo();
    } else {
      fbo_->enter(*fboFiles_, area());
      fbo_->showPicture();
#ifdef FUVIEW_HAS_AREAS
      outsideId_.clear();
#endif
    }
    fboArea_ = areaKey(args_.area);
    return true;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "flight_unlimited: %s\n", e.what());
    fbo_.reset(); // the list does as well
    return false;
  }
}

#ifdef FUVIEW_HAS_AREAS
// When an area's file was last written; for a folder, when a file came or went.
static std::filesystem::file_time_type
written(const std::filesystem::path &path) {
  std::error_code error;
  return std::filesystem::last_write_time(path, error);
}
#endif

// With a room of its own if it has one, else in the usual one.
void FlightMenu::enterCustomFbo() {
  const int usual = gameArea(kUsualArea);
#ifdef FUVIEW_HAS_AREAS
  if (const auto info = pickedArea()) {
    if (fbo_->id() != info->id) {
      std::optional<FboRoom> room;
      try {
        room = areas::loadFbo(*info);
      } catch (const std::exception &e) { // the usual one does
        std::fprintf(stderr, "flight_unlimited: %s\n", e.what());
      }
      if (room)
        fbo_->enter(fboFiles_.get(), info->id, std::move(*room), usual);
      else
        fbo_->enter(*fboFiles_, usual);
    }
    if (outsideId_ == info->id && outsideWritten_ == written(info->path))
      return;
    outsideId_ = info->id;
    outsidePlace_ = areas::fboPlace(*info);
    fbo_->showTerrain(nullptr, outsidePlace_);
    if (std::none_of(loads_.begin(), loads_.end(),
                     [&](const AreaLoad &l) { return l.id == info->id; })) {
      std::printf("%s\n", areas::describe(*info).c_str());
      outsideWritten_ = written(info->path); // before it is read
      loads_.push_back(
          {info->id, std::async(std::launch::async, [area = *info] {
             return std::make_shared<const LoadedArea>(areas::loadArea(area));
           })});
    }
    return;
  }
  outsideId_.clear();
#endif
  fbo_->enter(*fboFiles_, usual);
  fbo_->showPicture();
}

void FlightMenu::updateOutside(bool wait) {
#ifdef FUVIEW_HAS_AREAS
  for (size_t i = 0; i < loads_.size();) {
    const bool wanted = loads_[i].id == outsideId_;
    if (!(wait && wanted) && loads_[i].area.wait_for(std::chrono::seconds(0)) !=
                                 std::future_status::ready) {
      ++i;
      continue;
    }
    try {
      auto area = loads_[i].area.get();
      if (wanted && fbo_) fbo_->showTerrain(std::move(area), outsidePlace_);
    } catch (const std::exception &e) { // the sky stays
      std::fprintf(stderr, "flight_unlimited: %s\n", e.what());
    }
    loads_.erase(loads_.begin() + std::ptrdiff_t(i));
  }
#else
  (void)wait;
#endif
}

std::shared_ptr<const LoadedArea> FlightMenu::loadedArea() {
#ifdef FUVIEW_HAS_AREAS
  if (!fbo_ || outsideId_ != args_.area) return nullptr;
  // Not as it was when the FBO loaded it: the flight reads it again.
  const auto info = pickedArea();
  if (!info || outsideWritten_ != written(info->path)) return nullptr;
  updateOutside(true);
  return fbo_->outside();
#else
  return nullptr;
#endif
}

void FlightMenu::holdMouse(bool hold) {
  if (hold == mouseHeld_) return;
  mouseHeld_ = hold;
  SDL_SetRelativeMouseMode(hold ? SDL_TRUE : SDL_FALSE);
}

Mixer::VoiceId FlightMenu::play(std::unique_ptr<SoundLibrary> &from,
                                uint16_t sound, float gain) {
  if (!from || !c_.mixer || !c_.settings.sound) return Mixer::kNoVoice;
  try {
    VoiceSettings voice;
    voice.gain = gain;
    return c_.mixer->play(from->sound(sound), voice);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "flight_unlimited: %s\n", e.what());
    from.reset(); // once is enough
    return Mixer::kNoVoice;
  }
}

void FlightMenu::walkFbo(float dt) {
  if (!SDL_GetKeyboardFocus()) return;
  const Uint8 *keys = SDL_GetKeyboardState(nullptr);
  const auto held = [&](SDL_Scancode a, SDL_Scancode b) {
    return keys[a] || keys[b] ? 1.f : 0.f;
  };
  float ahead = held(SDL_SCANCODE_W, SDL_SCANCODE_UP) -
                held(SDL_SCANCODE_S, SDL_SCANCODE_DOWN),
        right = held(SDL_SCANCODE_D, SDL_SCANCODE_D) -
                held(SDL_SCANCODE_A, SDL_SCANCODE_A);
  float turn = kKeyTurn * (held(SDL_SCANCODE_LEFT, SDL_SCANCODE_LEFT) -
                           held(SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT)),
        tilt = 0;
  for (const auto &[id, pad] : c_.pads) {
    if (!pad.controller) continue;
    const auto axis = [&](SDL_GameControllerAxis a) {
      constexpr float kDead = 0.2f; // of the way, in the middle
      const float v =
          float(SDL_GameControllerGetAxis(pad.controller, a)) / 32767.f;
      return std::abs(v) < kDead
                 ? 0.f
                 : (v - std::copysign(kDead, v)) / (1.f - kDead);
    };
    ahead -= axis(SDL_CONTROLLER_AXIS_LEFTY);
    right += axis(SDL_CONTROLLER_AXIS_LEFTX);
    turn -= kPadTurn * axis(SDL_CONTROLLER_AXIS_RIGHTX);
    tilt -= kPadTurn * 0.6f * axis(SDL_CONTROLLER_AXIS_RIGHTY);
  }
  fbo_->walk.look(turn * dt, tilt * dt);
  fbo_->walk.walk(std::clamp(ahead, -1.f, 1.f), std::clamp(right, -1.f, 1.f),
                  dt);
}

// As the game does it: next to the arcade cabinet one of its noises after the
// other (W 0x4550b0), and from outside something every few seconds (W 0x423350),
// none of the last two again.
void FlightMenu::fboSounds(float dt) {
  if (!c_.mixer || !c_.settings.sound) return;
  static std::minstd_rand random{std::random_device{}()};
  const auto pick = [&](int from, int to) {
    return static_cast<uint16_t>(
        std::uniform_int_distribution<int>(from, to)(random));
  };
  const auto between = [&](float from, float to) {
    return std::uniform_real_distribution<float>(from, to)(random);
  };

  if (!c_.mixer->playing(fboArcadeVoice_) && (fboArcadeIn_ -= dt) <= 0) {
    const auto &objects = fbo_->room().scene.objects;
    for (size_t i = 0; i < objects.size(); ++i) {
      if (fboAction(i).kind != FboAction::Kind::Credits) continue;
      const float distance =
          glm::length(glm::vec2(objects[i].position - fbo_->walk.eye()));
      if (distance >= 1) continue;
      fboArcadeVoice_ =
          play(effects_, pick(kFboFirstArcadeSound, kFboLastArcadeSound),
               1 - distance);
      fboArcadeIn_ = between(0.f, 0.4f);
    }
  }

  if (!c_.mixer->playing(fboOutsideVoice_) && (fboOutsideIn_ -= dt) <= 0) {
    uint16_t sound = 0;
    do sound = pick(kFboFirstSound, kFboLastSound);
    while (sound == fboHeard_[0] || sound == fboHeard_[1]);
    fboHeard_ = {fboHeard_[1], sound};
    fboOutsideVoice_ = play(outside_, sound, between(0.3f, 1.f));
    fboOutsideIn_ = between(2.f, 11.f);
  }
}

std::string FlightMenu::fboLabel(int place) const {
  if (place < 0) return {};
  if (fboAction(size_t(place)).kind == FboAction::Kind::Quit) return kExit;
  return size_t(place) < fboLabels_.size() ? fboLabels_[size_t(place)] : "";
}

void FlightMenu::aimFbo(float x, float y) {
  // As backdrop() fits the picture in.
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float w = float(c_.settings.width), h = float(c_.settings.height);
  const float half = std::min(display.x / w, display.y / h) * h / 2;
  if (half > 0)
    fbo_->aim(glm::vec2(x - display.x / 2, display.y / 2 - y) / half);
}

void FlightMenu::clickFbo() {
  const int place = fbo_->pointedAt();
  if (place < 0) return;
  fboClicked_ = place;
  fboClickedAt_ = SDL_GetTicks();
  const FboAction action = fboAction(size_t(place));
  switch (action.kind) {
  case FboAction::Kind::None:
    return;
  case FboAction::Kind::Map:
    mapFrom_ = Screen::Fbo;
    go(Screen::Map);
    return;
  case FboAction::Kind::Lessons:
    go(Screen::Lessons);
    return;
  case FboAction::Kind::Aircraft:
    aircraft_ = action.aircraft;
    go(Screen::Aircraft);
    return;
  case FboAction::Kind::Options:
    go(Screen::Options);
    return;
  case FboAction::Kind::Credits:
    go(Screen::Credits);
    return;
  case FboAction::Kind::Quit:
    quit_ = true;
    return;
  case FboAction::Kind::Drink:
    play(effects_, kFboCanSound);
    return;
  case FboAction::Kind::Hoops:
    fboMessage_ = "The hoop courses can't be flown here yet.";
    break;
  case FboAction::Kind::Logbook:
    go(Screen::Logbook);
    return;
  }
  fboMessageLeft_ = 3;
}

// A double click on an airplane flies it at once, as in the game: the first
// click has opened its page. On anything else the second does nothing, rather
// than press what came up under the pointer.
bool FlightMenu::againFbo(const SDL_Event &e) {
  if (e.type != SDL_MOUSEBUTTONDOWN || e.button.button != SDL_BUTTON_LEFT ||
      screen_ == Screen::Fbo || fboClicked_ < 0)
    return false;
  const int place = std::exchange(fboClicked_, -1);
  if (SDL_GetTicks() - fboClickedAt_ > kDoubleClick) return false;
  if (fboAction(size_t(place)).kind == FboAction::Kind::Aircraft &&
      screen_ == Screen::Aircraft)
    launch(-1);
  return true;
}

void FlightMenu::fbo(float dt) {
  fresh_ = false;
  if (!launch_) {
    walkFbo(dt);
    fboSounds(dt);
  }
  if (!mouseFree_)
    fbo_->aim(std::nullopt);
  else if (ImGui::IsMousePosValid())
    aimFbo(ImGui::GetMousePos().x, ImGui::GetMousePos().y);
  fbo_->update(dt);
  updateOutside();
  RenderOptions outside = c_.settings.render;
  // For a look at how a flight is drawn, not for here.
  outside.wireframe = outside.showLods = outside.showMirrors = false;
  outside.textures = true;
  fbo_->draw(c_.settings.width, c_.settings.height, outside);
  fbo_->picture(fboImage_);
  fboPicture_.update(renderer_, fboImage_);
  drawBackdrop(fboPicture_.get());

  const ImVec2 display = ImGui::GetIO().DisplaySize;
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  const int target = fbo_->target();
  if (mouseFree_) {
    if (target >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  } else {
    const ImVec2 middle(display.x * 0.5f, display.y * 0.5f);
    draw->AddCircleFilled(middle, 4.f, IM_COL32(0, 0, 0, 160));
    draw->AddCircleFilled(middle, 2.5f,
                          target >= 0 ? IM_COL32(255, 224, 120, 255)
                                      : IM_COL32(255, 255, 255, 200));
  }
  // Centred on a dark strip, `up` lines from the bottom.
  const auto write = [&](const std::string &text, float up, float size,
                         ImU32 color) {
    if (text.empty()) return;
    const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(
        size, FLT_MAX, display.x - 40, text.c_str());
    const ImVec2 at((display.x - extent.x) * 0.5f,
                    display.y - kText * up - extent.y);
    draw->AddRectFilled({at.x - 12, at.y - 5},
                        {at.x + extent.x + 12, at.y + extent.y + 5},
                        IM_COL32(0, 0, 0, 150), 4.f);
    draw->AddText(ImGui::GetFont(), size, at, color, text.c_str(), nullptr,
                  display.x - 40);
  };
  fboMessageLeft_ =
      target == fboClicked_ ? std::max(0.f, fboMessageLeft_ - dt) : 0.f;
  write(fboMessageLeft_ > 0 ? fboMessage_ : fboLabel(target), 1.2f,
        kText * 1.3f, IM_COL32_WHITE);
  if (!problem_.empty())
    write("The flight didn't start: " + problem_, 4.f, kText,
          ImGui::GetColorU32(kProblem));
  else if (mouseFree_)
    write("Click on something: open it    Esc: look around again", 4.f, kText,
          IM_COL32(255, 255, 255, 220));
  else if (fboHelpLeft_ > 0) {
    fboHelpLeft_ -= dt;
    write("Mouse: look    W A S D: walk    click: open    Esc: free the "
          "pointer",
          4.f, kText, IM_COL32(255, 255, 255, 220));
  }
}

void FlightMenu::top() {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  drawBackdrop(title_);
  const bool now = std::exchange(fresh_, false);
  ImGui::SetNextWindowPos({display.x * 0.06f, display.y * 0.5f},
                          ImGuiCond_Always, {0.f, 0.5f});
  ImGui::SetNextWindowBgAlpha(0.6f);
  if (ImGui::Begin("##top", nullptr,
                   kScreen | ImGuiWindowFlags_AlwaysAutoResize)) {
    if (!title_) { // else the picture says it
      ImGui::PushFont(nullptr, kTitle);
      ImGui::TextUnformatted("Flight Unlimited");
      ImGui::PopFont();
    }
    if (args_.data.empty())
      ImGui::TextDisabled(
          "placeholders: put the game's CD image (.iso, .bin) next to the "
          "program");
    const ImVec2 wide(title_ ? 220.f : 330.f, ImGui::GetFontSize() * 2.4f);
    if (now) ImGui::SetKeyboardFocusHere();
    if (ImGui::Button("Free flight", wide)) go(Screen::Aircraft);
    if (ImGui::Button("Lessons", wide)) go(Screen::Lessons);
    if (mapDue() && ImGui::Button("Map", wide)) {
      mapFrom_ = Screen::Top;
      go(Screen::Map);
    }
    if (ImGui::Button("Logbook", wide)) go(Screen::Logbook);
    if (ImGui::Button("Options", wide)) go(Screen::Options);
    if (ImGui::Button("Credits", wide)) go(Screen::Credits);
    if (ImGui::Button(kExit, wide)) quit_ = true;
    if (!problem_.empty()) {
      ImGui::PushTextWrapPos(wide.x + 10);
      ImGui::TextColored(kProblem, "The flight didn't start: %s",
                         problem_.c_str());
      ImGui::PopTextWrapPos();
    }
  }
  ImGui::End();
  ImGui::SetNextWindowPos({display.x - 16, display.y - 16}, ImGuiCond_Always,
                          {1.f, 1.f});
  ImGui::SetNextWindowBgAlpha(0.6f);
  if (ImGui::Begin("##version", nullptr,
                   kScreen | ImGuiWindowFlags_AlwaysAutoResize |
                       ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs)) {
    ImGui::PushFont(nullptr, kText * 1.5f);
    ImGui::Text("Version %s", version());
    ImGui::PopFont();
  }
  ImGui::End();
}

// Beside each other: what a flight is loaded with.
void FlightMenu::flightChoices(bool lesson) {
  const float unit = ImGui::GetFontSize();
  if (lesson) {
    ImGui::SetNextItemWidth(unit * 11);
    const char *own = "the lesson's";
    if (ImGui::BeginCombo("##aircraft",
                          lessonPlane_ ? aircraftName(*lessonPlane_) : own)) {
      if (ImGui::Selectable(own, !lessonPlane_)) lessonPlane_.reset();
      for (const Aircraft a : kAllAircraft)
        if (ImGui::Selectable(aircraftName(a), a == lessonPlane_))
          lessonPlane_ = a;
      ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Its own is the one the instructor shows it in");
    ImGui::SameLine();
  }
  if (mapDue()) {
    if (ImGui::Button(("Map: " + areaName() + "###map").c_str())) {
      mapFrom_ = screen_;
      go(Screen::Map);
    }
    ImGui::SetItemTooltip("Where to fly");
    ImGui::SameLine();
  }
  ImGui::SetNextItemWidth(unit * 6);
  viewCombo(c_.settings.view, "##view");
  ImGui::SetItemTooltip("The view to start in");
  ImGui::SameLine();
}

void FlightMenu::layoutScreen(float bar) {
  layout_.build(bar);
  if (layoutProblem_.empty()) return;
  ImGui::GetBackgroundDrawList()->AddText(
      {12, 8}, IM_COL32(200, 40, 30, 255),
      ("The game's screen can't be read: " + layoutProblem_).c_str());
}

void FlightMenu::aircraftPage() {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float row = ImGui::GetFrameHeight() + 18;
  layoutScreen(row);
  if (beginArea("##choices", {0, display.y - row}, {display.x, row}, 0.5f,
                ImGuiWindowFlags_NoNav)) {
    flightChoices(false);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    ImGui::SliderFloat("##height", &args_.height, 100.f, 2000.f, "%.0f m up");
    ImGui::SetItemTooltip("How high to start in the air, over the area's "
                          "highest ground");
  }
  ImGui::End();
}

void FlightMenu::lessonBoard() {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float row = ImGui::GetFrameHeight() + 18;
  layoutScreen(row);
  if (beginArea("##choices", {0, display.y - row}, {display.x, row}, 0.5f,
                ImGuiWindowFlags_NoNav)) {
    flightChoices(true);
    ImGui::Checkbox("whiteboard first", &c_.settings.briefingFirst);
    ImGui::SameLine();
    ImGui::Checkbox("demo first", &c_.settings.demoFirst);
  }
  ImGui::End();
}

void FlightMenu::map() {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float row = ImGui::GetFrameHeight() + 18;
  layoutScreen(row);
  bool leave = false;
  if (beginArea("##choices", {0, display.y - row}, {display.x, row}, 0.5f,
                ImGuiWindowFlags_NoNav)) {
    leave = ImGui::Button(mapFrom_ == Screen::Aircraft ? "to the aircraft (Esc)"
                          : mapFrom_ == Screen::Lessons ? "to the lessons (Esc)"
                                                        : "back (Esc)");
    ImGui::SameLine();
    customAreaCombo();
    ImGui::AlignTextToFramePadding();
    ImGui::Text("Flying over %s", areaName().c_str());
    customAreaNote();
  }
  ImGui::End();
  if (leave) back();
}

void FlightMenu::preview(float dt) {
  FlightArgs a = args_;
  c_.settings.apply(a);
  a.aircraft = std::to_string(aircraftIndex(aircraft_));
  a.startAt = StartAt::Air;
  a.lesson = -1;
  const std::string of = a.area + " " + a.aircraft;
  if (of != previewOf_) {
    if (!std::exchange(previewDue_, true)) { // it takes a while
      ImGui::TextDisabled("Loading the terrain...");
      return;
    }
    previewDue_ = false;
    previewOf_ = of;
    previewProblem_.clear();
    previewRate_.restart();
    try {
      a.loaded = loadedArea();
      preview_ = std::make_unique<Flight>(a);
      preview_->load();
      preview_->physics->paused = true;
      preview_->setPreview(true);
    } catch (const std::exception &e) {
      preview_.reset();
      previewProblem_ = e.what();
    }
  }
  if (!preview_) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(kProblem, "No preview: %s", previewProblem_.c_str());
    ImGui::PopTextWrapPos();
    return;
  }
  c_.settings.apply(*preview_);
  const Uint64 begun = SDL_GetPerformanceCounter();
  preview_->update(dt);
  preview_->draw();
  const double ms = 1000. * double(SDL_GetPerformanceCounter() - begun) /
                    double(SDL_GetPerformanceFrequency());
  preview_->picture(previewImage_);
  previewPicture_.update(renderer_, previewImage_);
  previewRate_.add(ImGui::GetIO().DeltaTime, ms);
  showPreview(previewPicture_.get(), previewRate_);
}

void FlightMenu::logbook() {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  if (logbook_) {
    layout_.build(0);
    if (!logProblem_.empty()) { // over the page's empty lines
      const float width = display.x * 0.7f, pad = 8;
      const ImVec2 size =
          ImGui::CalcTextSize(logProblem_.c_str(), nullptr, false, width);
      const ImVec2 at((display.x - size.x) * 0.5f, (display.y - size.y) * 0.5f);
      ImDrawList *draw = ImGui::GetForegroundDrawList();
      draw->AddRectFilled({at.x - pad, at.y - pad},
                          {at.x + size.x + pad, at.y + size.y + pad},
                          IM_COL32(0, 0, 0, 220));
      draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), at,
                    ImGui::GetColorU32(kProblem), logProblem_.c_str(), nullptr,
                    width);
    }
    return;
  }
  const float row = ImGui::GetFrameHeight() + 18;
  const bool now = std::exchange(fresh_, false);
  bool leave = false;
  beginParts("##logbookscreen");
  if (beginPart("##flights", {0, 0}, {display.x, display.y - row}, 0.75f)) {
    if (!logProblem_.empty())
      ImGui::TextColored(kProblem, "%s", logProblem_.c_str());
    logbookTable(flights_, {0, 0});
  }
  ImGui::EndChild();
  if (beginPart("##choices", {0, display.y - row}, {display.x, row}, 0.5f)) {
    if (now) ImGui::SetKeyboardFocusHere();
    leave = fboSign();
  }
  ImGui::EndChild();
  ImGui::End();
  if (leave) open();
}

// Whose work this is, by what is loaded.
void FlightMenu::credits() {
  drawBackdrop(title_);
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float row = ImGui::GetFrameHeight() + 18;
  const auto heading = [](const char *text) {
    ImGui::Spacing();
    ImGui::PushFont(nullptr, kText * 1.4f);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
  };
  const bool now = std::exchange(fresh_, false);
  bool leave = false;
  beginParts("##creditscreen");
  if (beginPart("##credits", {0, 0}, {display.x, display.y - row}, 0.75f)) {
    ImGui::PushTextWrapPos(0);
    heading("flight_unlimited");
    ImGui::Text("Version %s, by Markus Broecker. MIT license.", version());
    ImGui::TextUnformatted("Drawn with gfx1993. With SDL, Dear ImGui and glm"
#ifdef FUVIEW_HAS_AREAS
                           ", and stb_image by Sean Barrett"
#endif
                           ".");
#ifdef FUVIEW_HAS_AREAS
    ImGui::TextUnformatted("The names of your areas on the map are in "
                           "Devonshire by Astigmatic, SIL Open Font License.");
#endif
    if (!args_.data.empty()) {
      heading("Flight Unlimited");
      ImGui::TextUnformatted(
          "The aircraft, the flight model, the lessons, the instructor, the "
          "sounds and the game's areas come from your copy of the game by "
          "Looking Glass Technologies, 1995.");
    }
#ifdef FUVIEW_HAS_AREAS
    if (!areas_.empty()) heading("Your areas: photos and heights");
    for (const areas::AreaInfo &a : areas_) {
      ImGui::Text("%s", a.displayName().c_str());
      ImGui::Indent();
      if (a.credit.empty()) ImGui::TextDisabled("source not named");
      for (size_t from = 0; from < a.credit.size();) { // a line per source
        const size_t end =
            std::min(a.credit.find(" | ", from), a.credit.size());
        ImGui::TextWrapped("%s", a.credit.substr(from, end - from).c_str());
        from = end + 3;
      }
      ImGui::Unindent();
    }
#endif
    ImGui::PopTextWrapPos();
  }
  ImGui::EndChild();
  if (beginPart("##choices", {0, display.y - row}, {display.x, row}, 0.5f)) {
    if (now) ImGui::SetKeyboardFocusHere();
    leave = fboSign();
  }
  ImGui::EndChild();
  ImGui::End();
  if (leave) open();
}

void FlightMenu::options(float dt) {
  drawBackdrop(title_);
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float row = ImGui::GetFrameHeight() + 18;
  beginParts("##optionscreen");
  if (beginPart("##options", {0, 0}, {display.x, display.y - row}, 0.6f)) {
    if (ImGui::BeginTabBar("##pages")) {
      if (ImGui::BeginTabItem("Settings")) {
        ImGui::SetNextItemWidth(260);
        std::string id = engine();
        if (engineCombo(engines_, id)) c_.settings.engine = id;
        ImGui::SetNextItemWidth(260);
        viewCombo(c_.settings.view, "view to start in");
        const bool custom = c_.settings.customContent;
        settingsPage(c_);
        if (custom != c_.settings.customContent) {
          args_.given.erase("--area"); // the switch counts now
          updateAreas();
        }
        ImGui::EndTabItem();
      }
      if (ImGui::BeginTabItem("Graphics")) {
        if (graphicsPage(c_, [&] { preview(dt); })) previewRate_.restart();
        ImGui::EndTabItem();
      }
      if (ImGui::BeginTabItem("Controls")) {
        if (ImGui::BeginChild("##controls", {}, ImGuiChildFlags_NavFlattened))
          controlsPage(c_.input, c_.pads);
        ImGui::EndChild();
        ImGui::EndTabItem();
      }
      ImGui::EndTabBar();
    }
  }
  ImGui::EndChild();
  bool leave = false;
  if (beginPart("##choices", {0, display.y - row}, {display.x, row}, 0.5f))
    leave = fboSign();
  ImGui::EndChild();
  ImGui::End();
  if (leave) open();
}

void PauseScreen::open(Flight &f) {
  if (open_) return;
  open_ = fresh_ = true;
  status_.clear();
  wasPaused_ = f.physics->paused;
  f.physics->paused = true;
  f.input.releaseAll(); // the keys are the screen's now
}

void PauseScreen::close(Flight &f) {
  if (!open_) return;
  open_ = false;
  f.setPreview(false);
  f.physics->paused = wasPaused_;
  f.input.releaseAll();
  navigation(false);
}

PauseScreen::Action PauseScreen::event(const SDL_Event &e) {
  if (escape(e) || (e.type == SDL_CONTROLLERBUTTONDOWN &&
                    e.cbutton.button == SDL_CONTROLLER_BUTTON_START))
    return Action::Resume;
  return Action::None;
}

PauseScreen::Action PauseScreen::build(Flight &f, MenuContext &c,
                                       SDL_Texture *picture, double drawMs) {
  const Style style;
  navigation(true);
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const bool now = std::exchange(fresh_, false);
  ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, display,
                                                IM_COL32(0, 0, 0, 110));
  Action action = Action::None;
  bool preview = false;
  const float side = 250;
  beginParts("##pausescreen");
  if (beginPart("##pause", {0, 0}, {side, display.y}, 0.7f)) {
    ImGui::PushFont(nullptr, kTitle * 0.8f);
    ImGui::TextUnformatted("Paused");
    ImGui::PopFont();
    ImGui::PushTextWrapPos(side - 8);
    ImGui::Text("Version %s", version());
    ImGui::TextDisabled("%s", f.title().c_str());
    if (f.lesson.active())
      ImGui::TextDisabled("Lesson: %s", f.lesson.lesson().name.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    const ImVec2 wide(-FLT_MIN, ImGui::GetFontSize() * 2.2f);
    if (now) ImGui::SetKeyboardFocusHere();
    if (ImGui::Button("Resume (Esc)", wide)) action = Action::Resume;
    if (ImGui::Button("Start over", wide)) action = Action::Restart;
    if (fboSign(wide)) action = Action::Menu;
    if (ImGui::Button(kExit, wide)) action = Action::Quit;
  }
  ImGui::EndChild();
  if (beginPart("##pages", {side, 0}, {display.x - side, display.y}, 0.6f)) {
    if (ImGui::BeginTabBar("##pagetabs")) {
      if (ImGui::BeginTabItem("Controls")) {
        if (ImGui::BeginChild("##controls", {}, ImGuiChildFlags_NavFlattened))
          controlsPage(f.input, c.pads);
        ImGui::EndChild();
        ImGui::EndTabItem();
      }
      if (ImGui::BeginTabItem("Settings")) {
        std::string id = f.physics->engine().id;
        ImGui::BeginDisabled(f.demonstrating()); // a replay
        ImGui::SetNextItemWidth(260);
        if (engineCombo(f.engines, id)) {
          status_ = f.switchEngine(id);
          if (status_.empty()) c.settings.engine = id;
        }
        ImGui::EndDisabled();
        if (!status_.empty()) {
          ImGui::PushTextWrapPos(0);
          ImGui::TextColored(kProblem, "%s", status_.c_str());
          ImGui::PopTextWrapPos();
        }
        View view = f.view;
        ImGui::SetNextItemWidth(260);
        if (viewCombo(view, "view")) f.setView(view);
        c.settings.take(f);
        settingsPage(c);
        c.settings.apply(f);
        ImGui::EndTabItem();
      }
      if (ImGui::BeginTabItem("Graphics")) {
        preview = true;
        c.settings.take(f);
        const bool changed = graphicsPage(c, [&] {
          if (!f.previewing()) { // from the next frame on
            rate_.restart();
            return;
          }
          rate_.add(ImGui::GetIO().DeltaTime, drawMs);
          showPreview(picture, rate_);
        });
        if (changed) rate_.restart();
        c.settings.apply(f);
        ImGui::EndTabItem();
      }
      ImGui::EndTabBar();
    }
  }
  ImGui::EndChild();
  ImGui::End();
  f.setPreview(preview);
  return action;
}

} // namespace fu
