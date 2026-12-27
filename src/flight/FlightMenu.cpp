#include "FlightMenu.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include <glm/gtc/constants.hpp>
#include <imgui.h>

#include "FlightPanel.h"
#include "fuview/FuScreens.h"

namespace fuview {
namespace {

constexpr float kText = 20.f, kTitle = 44.f; // pixels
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
bool fboSign() {
  ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(240, 236, 215, 255));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(255, 224, 120, 255));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(230, 190, 80, 255));
  ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(30, 40, 90, 255));
  const bool clicked = ImGui::Button("FBO");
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
    for (const View v : {View::Chase, View::Orbit, View::Cockpit})
      if (ImGui::Selectable(viewName(v), v == view)) {
        view = v;
        changed = true;
      }
    ImGui::EndCombo();
  }
  return changed;
}

// The settings that are the same in the menu and in a flight.
void settingsPage(MenuContext &c) {
  Settings &s = c.settings;
  if (!ImGui::BeginTable("##settings", 2)) return;
  ImGui::TableNextColumn();
  ImGui::SeparatorText("Sound");
  ImGui::Checkbox("sound", &s.sound);
  if (c.mixer) {
    float volume = c.mixer->masterGain();
    ImGui::SetNextItemWidth(220);
    if (ImGui::SliderFloat("volume", &volume, 0.f, 1.f, "%.2f"))
      c.mixer->setMasterGain(volume);
  } else {
    ImGui::TextDisabled("no sound device, or no game data");
  }
  ImGui::SeparatorText("Lessons");
  ImGui::Checkbox("whiteboard first", &s.briefingFirst);
  ImGui::Checkbox("demo first", &s.demoFirst);
  ImGui::Checkbox("the instructor's voice", &s.voice);
  ImGui::Checkbox("captions", &s.captions);
  ImGui::Checkbox("arrow and stick symbols", &s.guide);
  ImGui::Checkbox("try again after a failed maneuver", &s.retry);
  ImGui::TableNextColumn();
  ImGui::SeparatorText("Picture");
  ImGui::Checkbox("lighting", &s.render.lighting);
  ImGui::Checkbox("textures", &s.render.textures);
  ImGui::Checkbox("haze", &s.render.haze);
  ImGui::Checkbox("fluffy smoke", &s.render.smokePuffs);
  ImGui::Checkbox("the head moves with the g", &s.headMotion);
  ImGui::SeparatorText("Windows in flight");
  ImGui::Checkbox("panel (F1)", &c.panel->visible);
  ImGui::Checkbox("lesson (F2)", &c.panel->lessonVisible);
  ImGui::Checkbox("flight path (F3)", &c.panel->trailVisible);
  ImGui::Checkbox("notepad (F4)", &c.panel->notepadVisible);
  ImGui::EndTable();
}

// Without the game's pages: paper with the aircraft from above, plainly ours.
Image placeholderPage(Aircraft which) {
  constexpr int kWide = 640, kHigh = 480;
  Image img(kWide, kHigh);
  const auto box = [&](float x0, float y0, float x1, float y1, Rgba c) {
    for (int y = std::max(0, int(y0)); y < std::min(kHigh, int(y1)); ++y)
      for (int x = std::max(0, int(x0)); x < std::min(kWide, int(x1)); ++x) {
        uint8_t *p = img.pixel(x, y);
        p[0] = c.r, p[1] = c.g, p[2] = c.b, p[3] = 255;
      }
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

} // namespace

FlightMenu::FlightMenu(SDL_Renderer *renderer, const FlightArgs &args,
                       MenuContext &c)
    : renderer_(renderer), c_(c), args_(args), boardView_(renderer) {
  fuengine::registerBuiltinEngines(engines_);
  if (args.data.empty()) {
    lessons_.loadPlaceholders();
  } else {
    const GameFiles files(args.data);
    lessons_.load(files);
    try {
      screens_ = std::make_unique<ResFile>(files.openRes(kScreensFile));
    } catch (const std::exception &e) {
      std::fprintf(stderr, "%s: drawing our own\n", e.what());
    }
    if (screens_) try {
        background_ = texture(startPicture(*screens_));
      } catch (const std::exception &e) {
        std::fprintf(stderr, "%s\n", e.what());
      }
  }
  const Aircraft first = parseAircraft(args.aircraft);
  for (const Aircraft a : kAllAircraft) {
    if (a == first) page_ = static_cast<int>(pages_.size());
    std::vector<uint16_t> pictures;
    if (screens_) pictures = aircraftPages(*screens_, a);
    const int count = static_cast<int>(pictures.size());
    for (int i = 0; i < count; ++i)
      pages_.push_back({a, i + 1, count, pictures[i]});
    if (pictures.empty()) pages_.push_back({a, 1, 1});
  }
  from_ = page_;
}

FlightMenu::~FlightMenu() {
  if (background_) SDL_DestroyTexture(background_);
  for (Page &p : pages_)
    if (p.texture) SDL_DestroyTexture(p.texture);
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

SDL_Texture *FlightMenu::pageTexture(Page &p) {
  if (p.texture) return p.texture;
  if (p.picture) try {
      p.texture = texture(screenPicture(*screens_, *p.picture));
      return p.texture;
    } catch (const std::exception &e) {
      std::fprintf(stderr, "%s\n", e.what());
      p.picture.reset(); // ours, then
    }
  p.texture = texture(placeholderPage(p.aircraft));
  return p.texture;
}

void FlightMenu::go(Screen s) {
  screen_ = s;
  fresh_ = true;
  problem_.clear();
}

void FlightMenu::open(const std::string &problem) {
  board_.reset();
  launch_.reset();
  go(Screen::Top);
  problem_ = problem;
}

void FlightMenu::back() {
  if (screen_ == Screen::Board) {
    board_.reset();
    go(Screen::Lessons);
  } else {
    go(Screen::Top);
  }
}

void FlightMenu::launch(int lesson) {
  FlightArgs a = args_;
  c_.settings.apply(a);
  a.aircraft = std::to_string(aircraftIndex(aircraft()));
  a.lesson = lesson;
  a.briefing = false; // it was read here
  a.demosSeen = demosSeen;
  launch_ = a;
  launchShown_ = 0;
}

std::optional<FlightArgs> FlightMenu::takeLaunch() {
  if (!launch_ || launchShown_ < 2) return std::nullopt;
  return std::exchange(launch_, std::nullopt);
}

void FlightMenu::flip(int by) {
  const int to = std::clamp(page_ + by, 0, static_cast<int>(pages_.size()) - 1);
  if (to == page_) return;
  from_ = page_;
  page_ = to;
  turned_ = 0;
}

void FlightMenu::flipAircraft(int by) {
  const int to =
      std::clamp(aircraftIndex(aircraft()) + by, 0, int(kAircraftCount) - 1);
  for (size_t i = 0; i < pages_.size(); ++i)
    if (aircraftIndex(pages_[i].aircraft) == to) {
      if (aircraft() != pages_[i].aircraft) flip(static_cast<int>(i) - page_);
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
      std::fprintf(stderr, "fu_flight: %s\n", e.what()); // without, then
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
  if (launch_) return;
  if (screen_ == Screen::Board && board_) {
    bool used = false;
    act(boardView_.event(*board_, e, used));
    return;
  }
  if (escape(e)) {
    if (screen_ != Screen::Top) back();
    return;
  }
  if (screen_ != Screen::Book) return;
  if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId |
                                 ImGuiPopupFlags_AnyPopupLevel))
    return;
  if (e.type == SDL_KEYDOWN) {
    switch (e.key.keysym.sym) {
    case SDLK_RIGHT:
    case SDLK_SPACE:
      flip(1);
      break;
    case SDLK_LEFT:
    case SDLK_BACKSPACE:
      flip(-1);
      break;
    case SDLK_DOWN:
    case SDLK_PAGEDOWN:
      flipAircraft(1);
      break;
    case SDLK_UP:
    case SDLK_PAGEUP:
      flipAircraft(-1);
      break;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
      if (!e.key.repeat) launch(-1);
      break;
    default:
      break;
    }
  } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
    switch (e.cbutton.button) {
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
      flip(1);
      break;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
      flip(-1);
      break;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
      flipAircraft(1);
      break;
    case SDL_CONTROLLER_BUTTON_DPAD_UP:
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
      flipAircraft(-1);
      break;
    case SDL_CONTROLLER_BUTTON_A:
    case SDL_CONTROLLER_BUTTON_START:
      launch(-1);
      break;
    default:
      break;
    }
  } else if (e.type == SDL_MOUSEWHEEL && e.wheel.y != 0) {
    flip(e.wheel.y > 0 ? -1 : 1);
  }
}

void FlightMenu::build(float dt) {
  const Style style;
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  // The book and the whiteboard have keys of their own.
  navigation(!launch_ && screen_ != Screen::Book && screen_ != Screen::Board);
  ImGui::GetBackgroundDrawList()->AddRectFilledMultiColor(
      {0, 0}, display, IM_COL32(70, 110, 160, 255), IM_COL32(70, 110, 160, 255),
      IM_COL32(24, 34, 52, 255), IM_COL32(24, 34, 52, 255));
  // Not where the board is put away: this frame may still draw it.
  if (screen_ != Screen::Board) boardView_.reset();
  ImGui::BeginDisabled(launch_.has_value());
  switch (screen_) {
  case Screen::Top:
    top();
    break;
  case Screen::Book:
    book(dt);
    break;
  case Screen::Lessons:
    lessonList();
    break;
  case Screen::Board:
    board_->update(launch_ ? 0.f : dt);
    act(boardView_.build(*board_, "back to the lessons (Esc)",
                         c_.settings.briefingFirst));
    break;
  case Screen::Options:
    options();
    break;
  }
  ImGui::EndDisabled();
  if (!launch_) return;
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

void FlightMenu::top() {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  if (background_) {
    int w = 1, h = 1;
    SDL_QueryTexture(background_, nullptr, nullptr, &w, &h);
    const float scale = std::min(display.x / float(w), display.y / float(h));
    const ImVec2 size(float(w) * scale, float(h) * scale),
        at((display.x - size.x) * 0.5f, (display.y - size.y) * 0.5f);
    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    draw->AddRectFilled({0, 0}, display, IM_COL32_BLACK);
    draw->AddImage(reinterpret_cast<ImTextureID>(background_), at,
                   {at.x + size.x, at.y + size.y});
  }
  const bool now = std::exchange(fresh_, false);
  ImGui::SetNextWindowPos({display.x * 0.06f, display.y * 0.5f},
                          ImGuiCond_Always, {0.f, 0.5f});
  ImGui::SetNextWindowBgAlpha(0.6f);
  if (ImGui::Begin("##top", nullptr,
                   kScreen | ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::PushFont(nullptr, kTitle);
    ImGui::TextUnformatted("Flight Unlimited");
    const float across = ImGui::GetItemRectSize().x;
    ImGui::PopFont();
    if (args_.data.empty())
      ImGui::TextDisabled("placeholders: --data has the game");
    const ImVec2 wide(across, ImGui::GetFontSize() * 2.4f);
    if (now) ImGui::SetKeyboardFocusHere();
    if (ImGui::Button("Free flight", wide)) go(Screen::Book);
    if (ImGui::Button("Lessons", wide)) go(Screen::Lessons);
    if (ImGui::Button("Options", wide)) go(Screen::Options);
    if (ImGui::Button("Quit", wide)) quit_ = true;
    if (!problem_.empty()) {
      ImGui::PushTextWrapPos(wide.x + 10);
      ImGui::TextColored(kProblem, "The flight didn't start: %s",
                         problem_.c_str());
      ImGui::PopTextWrapPos();
    }
  }
  ImGui::End();
}

// Beside each other: what a flight is loaded with.
void FlightMenu::flightChoices(bool withAircraft) {
  const float unit = ImGui::GetFontSize();
  if (withAircraft) {
    ImGui::SetNextItemWidth(unit * 11);
    if (ImGui::BeginCombo("##aircraft", aircraftName(aircraft()))) {
      for (const Aircraft a : kAllAircraft)
        if (ImGui::Selectable(aircraftName(a), a == aircraft())) {
          flipAircraft(aircraftIndex(a) - aircraftIndex(aircraft()));
          turned_ = 1; // not on the screen
        }
      ImGui::EndCombo();
    }
    ImGui::SameLine();
  }
  if (!args_.data.empty()) {
    const std::string file = sceneryFileName(args_.area);
    const std::string name = sceneryDisplayName(file);
    ImGui::SetNextItemWidth(unit * 12);
    if (ImGui::BeginCombo("##area",
                          name.empty() ? args_.area.c_str() : name.c_str())) {
      for (int i = 0; i < kSceneryCount; ++i) {
        const std::string its = sceneryFileName(std::to_string(i));
        if (ImGui::Selectable(sceneryDisplayName(its).c_str(), its == file))
          args_.area = std::to_string(i);
      }
      ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Where to fly");
    ImGui::SameLine();
  }
  ImGui::SetNextItemWidth(unit * 6);
  viewCombo(c_.settings.view, "##view");
  ImGui::SetItemTooltip("The view to start in");
  ImGui::SameLine();
}

void FlightMenu::book(float dt) {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float row = ImGui::GetFrameHeight() + 18;
  turned_ = std::min(turned_ + dt / 0.45f, 1.f);
  std::exchange(fresh_, false);

  // The aircraft, as tabs above the book.
  if (beginArea("##tabs", {0, 0}, {display.x, row}, 0.35f,
                ImGuiWindowFlags_NoNav)) {
    float wide = 0;
    for (const Aircraft a : kAllAircraft)
      wide += ImGui::CalcTextSize(aircraftName(a)).x +
              2 * ImGui::GetStyle().FramePadding.x +
              ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetCursorPosX(std::max((display.x - wide) * 0.5f, 4.f));
    for (const Aircraft a : kAllAircraft) {
      const bool open = a == aircraft();
      if (open)
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(190, 130, 40, 255));
      if (ImGui::Button(aircraftName(a)))
        flipAircraft(aircraftIndex(a) - aircraftIndex(aircraft()));
      if (open) ImGui::PopStyleColor();
      ImGui::SameLine();
    }
  }
  ImGui::End();

  // The open page. A leaf is half the picture: turning on, the old right half
  // closes to the middle and the new left half opens from there.
  const float high = display.y - 2 * row - 12;
  const float scale = std::max(std::min(display.x / 640.f, high / 480.f), 0.1f);
  const ImVec2 size(640 * scale, 480 * scale),
      at((display.x - size.x) * 0.5f, row + 6 + (high - size.y) * 0.5f);
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  const float middle = at.x + size.x * 0.5f, bottom = at.y + size.y;
  draw->AddRectFilled({at.x + 8, at.y + 8}, {at.x + size.x + 8, bottom + 8},
                      IM_COL32(0, 0, 0, 90));
  // A half of a page, `open` 0 ... 1 of its width from the fold.
  const auto half = [&](Page &p, bool right, float open) {
    const auto id = reinterpret_cast<ImTextureID>(pageTexture(p));
    const float edge = size.x * 0.5f * open;
    const int light = int(255 - 90 * (1 - open));
    const ImU32 tint = IM_COL32(light, light, light, 255);
    if (right)
      draw->AddImage(id, {middle, at.y}, {middle + edge, bottom}, {0.5f, 0},
                     {1, 1}, tint);
    else
      draw->AddImage(id, {middle - edge, at.y}, {middle, bottom}, {0, 0},
                     {0.5f, 1}, tint);
  };
  Page &now = pages_[page_];
  if (turned_ < 1) {
    Page &old = pages_[from_];
    const bool on = page_ > from_;
    half(on ? old : now, false, 1);
    half(on ? now : old, true, 1);
    const float turn = std::cos(turned_ * glm::pi<float>());
    if (turn > 0)
      half(old, on, turn);
    else
      half(now, !on, -turn);
  } else {
    half(now, false, 1);
    half(now, true, 1);
  }
  if (!now.picture && turned_ >= 1) {
    const auto write = [&](float px, float y, const char *text) {
      draw->AddText(ImGui::GetFont(), px * scale,
                    {at.x + 36 * scale, at.y + y * scale},
                    IM_COL32(50, 44, 36, 255), text, nullptr, 250 * scale);
    };
    write(24, 60, aircraftName(now.aircraft));
    write(12, 100,
          isGlider(now.aircraft)
              ? "A glider: no engine, and the throttle lever works its "
                "airbrakes."
              : "A placeholder. The game's own pages about this aircraft are "
                "shown here with --data.");
  }
  // Its sides turn it.
  if (!ImGui::GetIO().WantCaptureMouse) {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (mouse.x >= at.x && mouse.x < at.x + size.x && mouse.y >= at.y &&
        mouse.y < bottom) {
      const bool on = mouse.x > middle;
      if (on ? page_ + 1 < int(pages_.size()) : page_ > 0) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float x = on ? at.x + size.x - 22 : at.x + 22,
                    y = (at.y + bottom) * 0.5f, d = on ? 12.f : -12.f;
        draw->AddCircleFilled({x, y}, 18, IM_COL32(0, 0, 0, 130));
        draw->AddTriangleFilled({x - d * 0.5f, y - 10}, {x - d * 0.5f, y + 10},
                                {x + d * 0.8f, y}, IM_COL32_WHITE);
        if (!launch_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
          flip(on ? 1 : -1);
      }
    }
  }

  // What to fly it with.
  if (beginArea("##choices", {0, display.y - row}, {display.x, row}, 0.5f,
                ImGuiWindowFlags_NoNav)) {
    const bool leave = fboSign();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (now.count > 1)
      ImGui::Text("page %d of %d", now.number, now.count);
    else
      ImGui::TextUnformatted(aircraftName(now.aircraft));
    ImGui::SameLine();
    flightChoices(false);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    ImGui::SliderFloat("##height", &args_.height, 100.f, 2000.f, "%.0f m up");
    ImGui::SetItemTooltip("How high to start, over the area's highest ground");
    ImGui::SameLine();
    const char *fly = "Fly (Enter)";
    ImGui::SetCursorPosX(display.x - ImGui::CalcTextSize(fly).x -
                         2 * ImGui::GetStyle().FramePadding.x -
                         ImGui::GetStyle().WindowPadding.x);
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(40, 130, 60, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(55, 165, 80, 255));
    if (ImGui::Button(fly)) launch(-1);
    ImGui::PopStyleColor(2);
    if (leave) open();
  }
  ImGui::End();
}

// The lessons on a whiteboard.
void FlightMenu::lessonList() {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float row = ImGui::GetFrameHeight() + 18, frame = 26;
  const bool now = std::exchange(fresh_, false);
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  const ImVec2 a(frame, frame), b(display.x - frame, display.y - row - 14);
  draw->AddRectFilled({0, 0}, display, IM_COL32(112, 78, 46, 255));
  draw->AddRectFilled({a.x - 8, a.y - 8}, {b.x + 8, b.y + 8},
                      IM_COL32(150, 152, 156, 255), 4.f);
  draw->AddRectFilled(a, b, IM_COL32(243, 245, 243, 255));

  ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(30, 50, 130, 255));
  ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(60, 100, 200, 60));
  ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(60, 100, 200, 40));
  ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(60, 100, 200, 90));
  int open = -1;
  beginParts("##lessonscreen");
  if (beginPart("##lessons", {a.x + 20, a.y + 8},
                {b.x - a.x - 40, b.y - a.y - 16}, 0.f)) {
    ImGui::PushFont(nullptr, kTitle * 0.8f);
    ImGui::TextUnformatted("Lessons");
    ImGui::PopFont();
    if (lessons_.lessons.empty())
      ImGui::Text("The game's %s is needed.", LessonLibrary::kFile);
    const int count = static_cast<int>(lessons_.lessons.size());
    constexpr int kColumns = 3;
    const int rows = std::max((count + kColumns - 1) / kColumns, 1);
    if (ImGui::BeginTable("##list", kColumns)) {
      // Down the columns.
      for (int i = 0; i < rows * kColumns; ++i) {
        ImGui::TableNextColumn();
        const int n = i % kColumns * rows + i / kColumns;
        if (n >= count) continue;
        const FlightLesson::Choice &c = lessons_.lessons[n];
        const bool usable = c.flyable || c.demo;
        const std::string label = std::to_string(c.number) + "  " + c.name +
                                  (usable && !c.flyable ? "  (demo)" : "");
        if (now && n == lessons_.selected) ImGui::SetKeyboardFocusHere();
        if (ImGui::Selectable(label.c_str(), n == lessons_.selected,
                              usable ? 0 : ImGuiSelectableFlags_Disabled))
          open = n;
        if (!c.flyable &&
            ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
          ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_WHITE);
          ImGui::SetTooltip("%s", usable ? "The instructor flies, you watch."
                                         : "Unfinished in the game, or its "
                                           "demonstration is missing.");
          ImGui::PopStyleColor();
        }
      }
      ImGui::EndTable();
    }
  }
  ImGui::EndChild();
  ImGui::PopStyleColor(4);

  bool leave = false;
  if (beginPart("##choices", {0, display.y - row}, {display.x, row}, 0.5f)) {
    leave = fboSign();
    ImGui::SameLine();
    flightChoices(true);
    ImGui::Checkbox("whiteboard first", &c_.settings.briefingFirst);
    ImGui::SameLine();
    ImGui::Checkbox("demo first", &c_.settings.demoFirst);
  }
  ImGui::EndChild();
  ImGui::End();
  // Last: they leave this screen.
  if (leave)
    this->open();
  else if (open >= 0)
    openLesson(open);
}

void FlightMenu::options() {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float row = ImGui::GetFrameHeight() + 18;
  beginParts("##optionscreen");
  if (beginPart("##options", {0, 0}, {display.x, display.y - row}, 0.6f)) {
    if (ImGui::BeginTabBar("##pages")) {
      if (ImGui::BeginTabItem("Settings")) {
        ImGui::SetNextItemWidth(260);
        engineCombo(engines_, c_.settings.engine);
        ImGui::SetNextItemWidth(260);
        viewCombo(c_.settings.view, "view to start in");
        settingsPage(c_);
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

PauseScreen::Action PauseScreen::build(Flight &f, MenuContext &c) {
  const Style style;
  navigation(true);
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const bool now = std::exchange(fresh_, false);
  ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, display,
                                                IM_COL32(0, 0, 0, 110));
  Action action = Action::None;
  const float side = 210;
  beginParts("##pausescreen");
  if (beginPart("##pause", {0, 0}, {side, display.y}, 0.7f)) {
    ImGui::PushFont(nullptr, kTitle * 0.8f);
    ImGui::TextUnformatted("Paused");
    ImGui::PopFont();
    ImGui::PushTextWrapPos(side - 8);
    ImGui::TextDisabled("%s", f.title().c_str());
    if (f.lesson.active())
      ImGui::TextDisabled("Lesson: %s", f.lesson.lesson().name.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    const ImVec2 wide(-FLT_MIN, ImGui::GetFontSize() * 2.2f);
    if (now) ImGui::SetKeyboardFocusHere();
    if (ImGui::Button("Resume (Esc)", wide)) action = Action::Resume;
    if (ImGui::Button("Start over", wide)) action = Action::Restart;
    if (ImGui::Button("Quit", wide)) action = Action::Quit;
    ImGui::Spacing();
    if (fboSign()) action = Action::Menu;
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("main menu");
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
      ImGui::EndTabBar();
    }
  }
  ImGui::EndChild();
  ImGui::End();
  return action;
}

} // namespace fuview
