#include "FlightPanel.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <ranges>

#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_sdlrenderer2.h>

#include "Flight.h"
#include "FlightMenu.h"
#include "MiniHud.h"

namespace fu {

namespace {

// The pilot's controls as DCS's control indicator draws them: the stick as
// a marker on a cross (roll across; pitch up and down, as seen from above:
// pushed forward it goes up, pulled back down), the throttle on a line to
// its left (full at the top) and the rudder on a line beneath. Small x's
// mark the centres.
void controlIndicator(const fuengine::Controls &c) {
  constexpr float kStick = 132.f, kGap = 12.f, kSide = 22.f; // pixels
  constexpr float kMarker = 9.f; // half a marker's size
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton("##controls",
                         ImVec2(kSide + kGap + kStick, kStick + kGap + kSide));
  ImDrawList *draw = ImGui::GetWindowDrawList();
  const ImU32 line = IM_COL32(210, 210, 210, 170),
              box = IM_COL32(255, 255, 255, 50),
              mark = IM_COL32(255, 255, 255, 235),
              trim = IM_COL32(255, 190, 60, 235);
  const auto centreMark = [&](ImVec2 p) {
    const float k = 3.5f;
    draw->AddLine({p.x - k, p.y - k}, {p.x + k, p.y + k}, line, 1.5f);
    draw->AddLine({p.x - k, p.y + k}, {p.x + k, p.y - k}, line, 1.5f);
  };
  const auto marker = [&](ImVec2 p) {
    draw->AddRectFilled({p.x - kMarker, p.y - kMarker},
                        {p.x + kMarker, p.y + kMarker}, box);
    const float k = 4.5f;
    draw->AddQuad({p.x, p.y - k}, {p.x + k, p.y}, {p.x, p.y + k},
                  {p.x - k, p.y}, mark, 1.5f);
  };

  // The stick.
  const float x0 = at.x + kSide + kGap, y0 = at.y, x1 = x0 + kStick,
              y1 = y0 + kStick;
  const ImVec2 centre((x0 + x1) * 0.5f, (y0 + y1) * 0.5f);
  const float reach = kStick * 0.5f - kMarker; // markers stay inside
  draw->AddLine({x0, centre.y}, {x1, centre.y}, line);
  draw->AddLine({centre.x, y0}, {centre.x, y1}, line);
  centreMark(centre);
  // The trim: a tick across the pitch axis, where it holds the elevator
  // (nose up is down, as the stick pulled back).
  const float ty = centre.y + std::clamp(c.trim, -1.f, 1.f) * reach;
  draw->AddLine({centre.x - 9.f, ty}, {centre.x + 9.f, ty}, trim, 2.f);
  marker({centre.x + std::clamp(c.roll, -1.f, 1.f) * reach,
          centre.y + std::clamp(c.pitch, -1.f, 1.f) * reach});

  // The throttle: idle at the bottom, full at the top.
  const float tx = at.x + kSide * 0.5f, low = y1 - kMarker, high = y0 + kMarker;
  draw->AddLine({tx, y0}, {tx, y1}, line);
  draw->AddLine({tx - 6.f, high}, {tx + 6.f, high}, line);
  draw->AddLine({tx - 6.f, low}, {tx + 6.f, low}, line);
  marker({tx, low + std::clamp(c.throttle, 0.f, 1.f) * (high - low)});

  // The rudder.
  const float ry = y1 + kGap + kSide * 0.5f;
  draw->AddLine({x0, ry}, {x1, ry}, line);
  centreMark({centre.x, ry});
  marker({centre.x + std::clamp(c.rudder, -1.f, 1.f) * reach, ry});
}

// Our own symbols, without the game's: a stick from above with an arrow the
// way to move it, or two pedals with the one to press marked.
void drawStickSymbol(ImDrawList *draw, ImVec2 at, float scale, StickSymbol s) {
  constexpr ImU32 kBase = IM_COL32(200, 206, 210, 255),
                  kMove = IM_COL32(60, 80, 92, 255);
  const auto point = [&](float x, float y) {
    return ImVec2(at.x + x * scale, at.y + y * scale);
  };
  // An arrow from (x, y), 44 long, along (dx, dy).
  const auto arrow = [&](float x, float y, float dx, float dy) {
    const float ex = x + dx * 28, ey = y + dy * 28;
    draw->AddLine(point(x, y), point(ex, ey), kMove, 14 * scale);
    draw->AddTriangleFilled(point(ex + dy * 17, ey - dx * 17),
                            point(ex - dy * 17, ey + dx * 17),
                            point(x + dx * 46, y + dy * 46), kMove);
  };
  if (s == StickSymbol::LeftPedal || s == StickSymbol::RightPedal) {
    const float side = s == StickSymbol::LeftPedal ? -1.f : 1.f;
    draw->AddLine(point(-30, side * 14), point(30, -side * 14), kBase,
                  9 * scale);
    for (const float x : {-30.f, 30.f}) {
      const float y = x * side > 0 ? -14.f : 14.f;
      draw->AddRectFilled(point(x - 12, y - 18), point(x + 12, y + 18), kBase,
                          3 * scale);
    }
    arrow(side * 30, -8, 0, -1);
    return;
  }
  const float dx = s == StickSymbol::Left    ? -1.f
                   : s == StickSymbol::Right ? 1.f
                                             : 0.f,
              dy = s == StickSymbol::Push   ? -1.f
                   : s == StickSymbol::Pull ? 1.f
                                            : 0.f;
  draw->AddCircle(point(0, 0), 26 * scale, kBase, 8, 11 * scale);
  arrow(0, 0, dx, dy);
}

} // namespace

FlightPanel::FlightPanel(SDL_Window *window, SDL_Renderer *renderer,
                         Settings &settings, const HeadTracker &tracker)
    : settings_(settings), tracker_(tracker), renderer_(renderer), board_(renderer) {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::GetIO().IniFilename = nullptr; // no imgui.ini next to the binary
  ImGui::StyleColorsDark();
  ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
  ImGui_ImplSDLRenderer2_Init(renderer);
}

FlightPanel::~FlightPanel() {
  board_.reset();
  for (SDL_Texture *t : stickTextures_)
    if (t) SDL_DestroyTexture(t);
  if (trailTexture_) SDL_DestroyTexture(trailTexture_);
  for (SDL_Texture *t : notepadTextures_)
    if (t) SDL_DestroyTexture(t);
  ImGui_ImplSDLRenderer2_Shutdown();
  ImGui_ImplSDL2_Shutdown();
  ImGui::DestroyContext();
}

void FlightPanel::processEvent(const SDL_Event &e) {
  ImGui_ImplSDL2_ProcessEvent(&e);
}

bool FlightPanel::wantsMouse() const { return ImGui::GetIO().WantCaptureMouse; }

bool FlightPanel::wantsKeyboard() const {
  return (settings_.panel || lessonShown()) &&
         ImGui::GetIO().WantCaptureKeyboard;
}

bool &FlightPanel::trailVisible(const Flight &f) {
  return f.lesson.active() ? settings_.trailInLesson : settings_.trailInFlight;
}

bool &FlightPanel::hudVisible(const Flight &f) {
  return f.view == View::Cockpit ? settings_.hudInCockpit
                                 : settings_.hudElsewhere;
}

void FlightPanel::toggleLesson() {
  settings_.lessonWindow = !lessonShown();
  lessonError_.clear();
}

void FlightPanel::newFrame() {
  ImGui_ImplSDLRenderer2_NewFrame();
  ImGui_ImplSDL2_NewFrame();
  ImGui::NewFrame();
}

void FlightPanel::build(Flight &f, const FrameTimes &times) {
  const size_t slot = frames_++ % kHistory;
  renderHistory_[slot] = static_cast<float>(times.render());
  loadHistory_[slot] = f.now.load / kGameGravity;

  newFrame();
  if (const double t = ImGui::GetTime(); t >= memoryDue_) {
    memoryDue_ = t + 1.;
    memoryNow_ = sampleMemory(f);
    if (memorySamples_ == 0) memoryFirst_ = memoryNow_;
    memoryHistory_[memorySamples_++ % kHistory] = {memoryNow_.parts,
                                                   memoryNow_.other()};
  }

  // The windows keep their order meanwhile: none takes the focus when it is
  // back (NoFocusOnAppearing).
  if (f.briefing) {
    act(f, board_.build(*f.briefing, "back to the flight (Esc)",
                        f.lesson.briefingFirst));
    ImGui::Render();
    return;
  }
  board_.reset(); // it was read; the next may have another size
  if (f.lessonNotes) {
    if (!notes_.get()) {
      notes_.update(renderer_, *f.lessonNotes);
      if (notes_.get())
        SDL_SetTextureScaleMode(notes_.get(), SDL_ScaleModeLinear);
    }
    drawBackdrop(notes_.get());
    drawBottomLine("any key: fly the lesson");
    ImGui::Render();
    return;
  }
  notes_.reset();

  // Over the picture, panel or not.
  std::string crash = fuengine::crashText(f.now.cause);
  for (char &c : crash)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  crash += "  (R restarts)";
  const char *banner = !f.engineError.empty() ? "THIS ENGINE CAN'T FLY"
                       : f.now.crashed        ? crash.c_str()
                       : f.physics->paused    ? "PAUSED  (P)"
                                              : nullptr;
  if (banner) {
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    ImFont *font = ImGui::GetFont();
    const float px = ImGui::GetFontSize() * 2.f;
    const ImVec2 size = font->CalcTextSizeA(px, FLT_MAX, 0.f, banner);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const ImVec2 at((display.x - size.x) * 0.5f, display.y * 0.25f);
    draw->AddText(font, px, ImVec2(at.x + 2, at.y + 2), IM_COL32(0, 0, 0, 200),
                  banner);
    draw->AddText(font, px, at,
                  f.now.crashed ? IM_COL32(255, 90, 70, 255)
                                : IM_COL32(255, 255, 255, 255),
                  banner);
    if (!f.engineError.empty()) {
      const char *why = f.engineError.c_str();
      const float wrap = display.x * 0.6f;
      const ImVec2 box =
          font->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, wrap, why);
      const ImVec2 below((display.x - box.x) * 0.5f, at.y + size.y + 8);
      draw->AddRectFilled(ImVec2(below.x - 6, below.y - 3),
                          ImVec2(below.x + box.x + 6, below.y + box.y + 3),
                          IM_COL32(0, 0, 0, 170));
      draw->AddText(font, ImGui::GetFontSize(), below, IM_COL32_WHITE, why,
                    nullptr, wrap);
    }
  }

  if (f.recorder.recording() || f.replaying()) {
    char text[64];
    const double t = f.replaying() ? f.now.time : f.recorder.seconds();
    std::snprintf(text, sizeof text, "%s %d:%02d",
                  f.replaying() ? "REPLAY" : "REC  (F5)",
                  static_cast<int>(t) / 60, static_cast<int>(t) % 60);
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    const ImVec2 size = ImGui::CalcTextSize(text);
    const ImVec2 at(ImGui::GetIO().DisplaySize.x - size.x - 12, 10);
    draw->AddText(ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 200), text);
    draw->AddText(
        at, f.replaying() ? IM_COL32_WHITE : IM_COL32(255, 90, 70, 255), text);
  }

  if (f.towed() && !f.briefing) {
    char text[64];
    std::snprintf(text, sizeof text, "ON TOW  rope %.0f m  (Space lets go)",
                  f.ropeLength());
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    const ImVec2 &window = ImGui::GetIO().DisplaySize;
    const ImVec2 at((window.x - ImGui::CalcTextSize(text).x) / 2, 10);
    draw->AddText(ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 200), text);
    draw->AddText(at, IM_COL32_WHITE, text);
  }

  if (hudVisible(f)) drawMiniHud(f);
  if (settings_.panel) {
    ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.7f);
    if (ImGui::Begin("flight_unlimited  (F1 hides this)", nullptr,
                     ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoFocusOnAppearing)) {
      flight(f);
      recordings(f);
      physics(f);
      camera(f);
      human(f);
      weather(f);
      performance(f, times);
      graphics(f);
    }
    ImGui::End();
  }
  if (lessonShown()) lesson(f);
  if (trailVisible(f)) trail(f);
  if (settings_.notepad && f.lesson.active()) notepad(f);
  if (f.lesson.captions && f.lesson.active()) lessonCaption(f);
  stickSymbols(f);
  ImGui::Render();
}

void FlightPanel::present() {
  ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer_);
  // SDL only collects it until now: for the frame's times.
  SDL_RenderFlush(renderer_);
}

void FlightPanel::flight(Flight &f) {
  if (!ImGui::CollapsingHeader("Flight", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  ImGui::TextUnformatted(f.title().c_str());
  if (ImGui::Button("restart")) f.restart();
  ImGui::SetItemTooltip("Back to the start (R).");
  ImGui::SameLine();
  ImGui::Checkbox("pause", &f.physics->paused);

  float timeScale = static_cast<float>(f.physics->timeScale);
  ImGui::SetNextItemWidth(150);
  if (ImGui::SliderFloat("##timescale", &timeScale, 0.1f, 4.f, "time x %.2f",
                         ImGuiSliderFlags_Logarithmic))
    f.physics->timeScale = timeScale;
  if (f.towed()) {
    if (ImGui::Button("let go of the rope")) f.releaseTow();
    ImGui::SetItemTooltip("Ends the tow (Space).");
    ImGui::SameLine();
    ImGui::Text("rope %.0f m", f.ropeLength());
  } else if (!f.towNote.empty()) {
    ImGui::TextDisabled("%s", f.towNote.c_str());
  }
  controls(f);
  sound(f);
  if (!status_.empty()) {
    ImGui::PushTextWrapPos(420);
    ImGui::TextUnformatted(status_.c_str());
    ImGui::PopTextWrapPos();
  }
}

void FlightPanel::recordings(Flight &f) {
  if (!ImGui::CollapsingHeader("Recordings")) {
    recordedListed_ = false;
    return;
  }
  const auto attempt = [&](auto &&what) {
    try {
      what();
      f.recordingNote.clear();
    } catch (const std::exception &e) {
      f.recordingNote = e.what();
    }
  };
  const bool recording = f.recorder.recording();
  if (f.replaying()) {
    if (ImGui::Button("stop the replay")) f.stopReplay();
    ImGui::SetItemTooltip("Your own flight goes on where it was.");
  } else {
    ImGui::BeginDisabled(f.demonstrating());
    if (ImGui::Button(recording ? "stop and save" : "record")) {
      if (recording)
        f.stopRecording();
      else
        f.startRecording();
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Records the flight in the game's format (F5).\n"
                          "A crash or a restart ends it, too.");
  }
  ImGui::SameLine();
  const std::string problem = f.towplaneProblem();
  ImGui::BeginDisabled(!problem.empty());
  if (ImGui::Button("start as the tow plane"))
    attempt([&] { f.startAsTowplane(); });
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ImGui::SetTooltip("%s", problem.empty()
                                ? "On the runway, a rope's length (50 m) "
                                  "ahead of where the glider stands."
                                : problem.c_str());

  // Read again when one may have come.
  if (!recordedListed_ || (recordedWas_ && !recording)) {
    recorded_ = f.recordedFlights();
    recordedListed_ = true;
  }
  recordedWas_ = recording;
  if (recorded_.empty())
    ImGui::TextDisabled("none of this area yet");
  else if (ImGui::BeginListBox(
               "##recorded",
               ImVec2(320,
                      ImGui::GetTextLineHeightWithSpacing() *
                          (std::min<size_t>(recorded_.size(), 6) + 0.5f)))) {
    for (const auto &file : recorded_)
      if (ImGui::Selectable(file.stem().string().c_str()))
        attempt([&] { f.replay(file); });
    ImGui::EndListBox();
    ImGui::SetItemTooltip("Click one to replay it.");
  }
  if (!f.recordingNote.empty()) {
    ImGui::PushTextWrapPos(420);
    ImGui::TextUnformatted(f.recordingNote.c_str());
    ImGui::PopTextWrapPos();
  }
}

void FlightPanel::startLesson(Flight &f) {
  lessonError_.clear();
  try {
    f.startLesson();
  } catch (const std::exception &e) {
    lessonError_ = e.what();
  }
}

void FlightPanel::startDemo(Flight &f) {
  lessonError_.clear();
  try {
    f.startDemo();
  } catch (const std::exception &e) {
    lessonError_ = e.what();
  }
}

void FlightPanel::showBriefing(Flight &f) {
  lessonError_.clear();
  try {
    f.showBriefing();
  } catch (const std::exception &e) {
    lessonError_ = e.what();
  }
}

void FlightPanel::act(Flight &f, BoardView::Action action) {
  switch (action) {
  case BoardView::Action::None:
    return;
  case BoardView::Action::Fly:
    lessonError_.clear();
    try {
      f.flyFromBriefing();
    } catch (const std::exception &e) {
      lessonError_ = e.what();
    }
    return;
  case BoardView::Action::Back:
    f.briefing.reset();
    return;
  case BoardView::Action::Menu:
    menuWanted_ = true;
    return;
  }
}

bool FlightPanel::briefingEvent(Flight &f, const SDL_Event &e) {
  if (!f.briefing) return false;
  bool used = false;
  act(f, board_.event(*f.briefing, e, used));
  return used;
}

bool FlightPanel::notesEvent(Flight &f, const SDL_Event &e) {
  if (!f.lessonNotes) return false;
  switch (e.type) {
  case SDL_KEYDOWN:
    if (!e.key.repeat) f.lessonNotes.reset(); // not one held since before
    return true;
  case SDL_MOUSEBUTTONDOWN:
  case SDL_CONTROLLERBUTTONDOWN:
    f.lessonNotes.reset();
    return true;
  case SDL_JOYBUTTONDOWN:
    // A gamepad's comes as one of a controller, too.
    if (!SDL_GameControllerFromInstanceID(e.jbutton.which))
      f.lessonNotes.reset();
    return true;
  case SDL_MOUSEMOTION:
  case SDL_MOUSEWHEEL:
    return true;
  default:
    return false;
  }
}

void FlightPanel::endFlight() {
  notes_.reset();
  recordedListed_ = recordedWas_ = false;
  board_.reset();
  menuWanted_ = false;
  status_.clear();
  lessonError_.clear();
  logShown_ = 0;
  memorySamples_ = 0;
  memoryDue_ = 0;
}

namespace {

ImVec4 lineColor(FlightLesson::Line::Kind kind) {
  switch (kind) {
  case FlightLesson::Line::Kind::Good:
    return {0.5f, 0.95f, 0.5f, 1.f};
  case FlightLesson::Line::Kind::Bad:
    return {1.f, 0.45f, 0.35f, 1.f};
  case FlightLesson::Line::Kind::Note:
    return {1.f, 0.85f, 0.4f, 1.f};
  case FlightLesson::Line::Kind::Say:
    break;
  }
  return {1.f, 1.f, 1.f, 1.f};
}

constexpr ImVec4 kHintColor{1.f, 0.75f, 0.3f, 1.f};
// The level game's, as the game colours them: held or not.
constexpr ImVec4 kHeldColor{0.5f, 0.7f, 1.f, 1.f};
constexpr ImVec4 kMissedColor{1.f, 0.4f, 0.35f, 1.f};
constexpr float kLessonWidth = 340.f;
constexpr ImVec4 kDemoColor{0.55f, 0.8f, 1.f, 1.f};
// An error this large fills a hint's bar (the checks cap most at 45).
constexpr float kFullError = 45.f;

} // namespace

// The Lesson window: what to fly, who judges, and what they say.
void FlightPanel::lesson(Flight &f) {
  FlightLesson &l = f.lesson;
  // In the right corner at its full width: it is narrower before a lesson.
  const float full = kLessonWidth + 2 * ImGui::GetStyle().WindowPadding.x;
  ImGui::SetNextWindowPos(
      ImVec2(std::max(ImGui::GetIO().DisplaySize.x - full - 10, 10.f), 10),
      ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowBgAlpha(0.7f);
  if (!ImGui::Begin("Lesson  (F2 hides this)", nullptr,
                    ImGuiWindowFlags_AlwaysAutoResize |
                        ImGuiWindowFlags_NoFocusOnAppearing)) {
    ImGui::End();
    return;
  }
  if (l.lessons.empty()) {
    ImGui::TextDisabled("no lessons: the game's %s is needed",
                        LessonLibrary::kFile);
    ImGui::End();
    return;
  }

  // The choices, for the next start.
  const auto &infos = l.analyzers.analyzers();
  const auto judge =
      std::find_if(infos.begin(), infos.end(),
                   [&](const auto &i) { return i.id == l.analyzer; });
  ImGui::SetNextItemWidth(kLessonWidth - 80);
  if (ImGui::BeginCombo("grading",
                        judge == infos.end() ? "" : judge->name.c_str())) {
    for (const auto &info : infos) {
      if (ImGui::Selectable(info.name.c_str(), info.id == l.analyzer))
        l.analyzer = info.id;
      ImGui::SetItemTooltip("%s", info.description.c_str());
    }
    ImGui::EndCombo();
  }
  const auto label = [](const FlightLesson::Choice &c) {
    return std::to_string(c.number) + "  " + c.name;
  };
  l.selected =
      std::clamp(l.selected, 0, static_cast<int>(l.lessons.size()) - 1);
  ImGui::SetNextItemWidth(kLessonWidth - 80);
  if (ImGui::BeginCombo("maneuver", label(l.lessons[l.selected]).c_str(),
                        ImGuiComboFlags_HeightLarge)) {
    for (int i = 0; i < static_cast<int>(l.lessons.size()); ++i) {
      const auto &c = l.lessons[i];
      if (ImGui::Selectable(
              label(c).c_str(), i == l.selected,
              c.flyable || c.demo ? 0 : ImGuiSelectableFlags_Disabled))
        l.selected = i;
      if (!c.flyable &&
          ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", c.demo ? "Only a demonstration: the "
                                         "instructor flies, you watch."
                                       : "Unfinished in the game, or its "
                                         "demonstration is missing.");
    }
    ImGui::EndCombo();
  }
  const bool sameLesson = l.active() && &l.lesson() == &l.lessons[l.selected];
  if (ImGui::Button(!sameLesson ? "start (T)"
                    : l.demonstrating() && l.lesson().flyable
                        ? "fly it (T)"
                        : "start over (T)"))
    startLesson(f);
  ImGui::SameLine();
  ImGui::BeginDisabled(!l.active());
  if (ImGui::Button("stop")) f.stopLesson();
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::BeginDisabled(!l.lessons[l.selected].demo);
  if (ImGui::Button("watch the demo")) startDemo(f);
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ImGui::SetTooltip("%s", l.lessons[l.selected].demo
                                ? "The instructor flies it, as recorded for "
                                  "the game; then it is\nyour turn."
                                : "This lesson has no demonstration.");
  ImGui::BeginDisabled(!l.lessons[l.selected].hasBriefing);
  if (ImGui::Button("whiteboard")) showBriefing(f);
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ImGui::SetTooltip("%s", l.lessons[l.selected].hasBriefing
                                ? "The lesson's briefing. The flight waits."
                                : "The game's GRSCHOOL.RES is needed.");
  ImGui::SameLine();
  ImGui::Checkbox("whiteboard first", &l.briefingFirst);
  ImGui::SetItemTooltip("The first time you start a lesson its whiteboard "
                        "comes first,\nas in the game. T goes on.");
  ImGui::Checkbox("demo first", &l.demoFirst);
  ImGui::SetItemTooltip("The first time you start a lesson the instructor "
                        "shows it,\nas in the game. T takes over.");
  ImGui::SameLine();
  ImGui::Checkbox("start at altitude", &l.atAltitude);
  ImGui::SetItemTooltip(
      "Start back over the runway, at the altitude the lesson wants\n"
      "(%d m above the highest ground; in custom areas, above the\n"
      "highest within two tiles). Off: go on from where you are; the\n"
      "lesson has you climb there first if you are lower.",
      l.lessons[l.selected].script->minAltitude);
  ImGui::BeginDisabled(!f.instructor || !f.mixer);
  ImGui::Checkbox("voice", &l.voice);
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ImGui::SetTooltip("%s", !f.instructor ? "The game's AUDINSTR.RES is needed."
                            : !f.mixer
                                ? "No sound device."
                                : "The instructor speaks the lines (M turns "
                                  "off all sound).");
  ImGui::SameLine();
  ImGui::Checkbox("captions", &l.captions);
  ImGui::SetItemTooltip("What to do, the largest error and the score, over the "
                        "picture;\nthe instructor's latest words too while the "
                        "notepad (F4) is hidden.");
  ImGui::SameLine();
  ImGui::Checkbox("try again", &l.retry);
  ImGui::SetItemTooltip("After a failed maneuver, or too close to the ground, "
                        "the lesson\nstarts again by itself from where you "
                        "are, as in the game.");
  ImGui::Checkbox("arrow and stick symbols", &l.guide);
  ImGui::SetItemTooltip(
      "As in the game: the arrow before the airplane points where the nose\n"
      "should go and rolls the way to roll. Seen straight from behind, all\n"
      "is well. The symbols say what to do with the stick and the pedals,\n"
      "from 8 degrees off.");
  if (!lessonError_.empty()) {
    ImGui::PushStyleColor(ImGuiCol_Text,
                          lineColor(FlightLesson::Line::Kind::Bad));
    ImGui::PushTextWrapPos(kLessonWidth);
    ImGui::TextUnformatted(lessonError_.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
  }
  if (!l.active()) {
    ImGui::End();
    return;
  }

  // Where the flight is in it.
  const auto &p = l.follower().progress();
  const int count = static_cast<int>(l.lesson().script->segments.size());
  ImGui::SeparatorText(l.lesson().name.c_str());
  if (l.demonstrating())
    ImGui::TextColored(kDemoColor, "the instructor flies the %s",
                       aircraftName(f.aircraft));
  if (l.following()) {
    ImGui::Text("%s", l.phase().c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("step %d of %d", std::min(p.step + 1, count), count);
    if (!l.demonstrating()) ImGui::TextUnformatted(l.task().c_str());
    ImGui::ProgressBar(std::max(p.maneuver, 0.f), ImVec2(kLessonWidth, 0),
                       p.maneuver < 0 ? "not begun yet" : nullptr);
    for (const std::string &s : l.panel())
      ImGui::TextColored(kHintColor, "%s", s.c_str());
    const auto corrections = l.corrections();
    if (!corrections.empty()) {
      std::string note;
      for (const std::string &s : l.targets())
        note += (note.empty() ? "" : " ") + s;
      ImGui::TextUnformatted(note.c_str());
      for (const auto &c : corrections)
        ImGui::TextColored(c.held ? kHeldColor : kMissedColor, "%s",
                           c.text.c_str());
    }
    // Always as many lines, so the window doesn't jump.
    constexpr size_t kHints = 3;
    for (size_t i = 0; i < kHints && corrections.empty() && !l.demonstrating();
         ++i) {
      if (i < p.hints.size()) {
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
                              ImVec4(0.65f, 0.4f, 0.1f, 1.f));
        ImGui::ProgressBar(std::min(p.hints[i].error / kFullError, 1.f),
                           ImVec2(kLessonWidth, 0), p.hints[i].text.c_str());
        ImGui::PopStyleColor();
      } else if (i == 0) {
        ImGui::ProgressBar(0.f, ImVec2(kLessonWidth, 0), "nothing to correct");
      } else {
        ImGui::Dummy(ImVec2(kLessonWidth, ImGui::GetFrameHeight()));
      }
    }
  } else if (l.pause() == FlightLesson::Break::Phase::Low) {
    ImGui::TextDisabled("too low; climb and it starts again");
  } else if (l.opening()) {
    ImGui::TextDisabled("the instructor's introduction; T skips it");
  } else if (l.pause() != FlightLesson::Break::Phase::None) {
    ImGui::TextDisabled("failed; it starts again in a moment");
  } else if (const auto g = l.follower().grade()) {
    ImGui::TextColored(lineColor(FlightLesson::Line::Kind::Good),
                       "score %.1f of 10", g->score / 10.);
    ImGui::Text("the maneuver %.0f%%, the exit %.0f%%", g->maneuver, g->exit);
    ImGui::SetItemTooltip("Three quarters of the score are the maneuver, one "
                          "is the\nheading and altitude it ended on.");
  } else if (l.demonstrating()) {
    ImGui::TextDisabled(l.lesson().flyable ? "over; your turn is next"
                                           : "over");
  } else {
    ImGui::TextDisabled("over; T starts it again");
  }

  // What was said.
  if (ImGui::BeginChild("##log", ImVec2(kLessonWidth, 150),
                        ImGuiChildFlags_Borders)) {
    for (const auto &line : l.log()) {
      ImGui::TextDisabled("%5.1f", line.time);
      ImGui::SameLine();
      ImGui::PushStyleColor(ImGuiCol_Text, lineColor(line.kind));
      ImGui::TextWrapped("%s", line.text.c_str());
      ImGui::PopStyleColor();
    }
    if (l.log().size() != logShown_) ImGui::SetScrollHereY(1.f);
    logShown_ = l.log().size();
  }
  ImGui::EndChild();
  if (ImGui::TreeNode("steps")) {
    for (const auto &s : l.steps())
      ImGui::Text("%6.1f s  %2d  %-26s %5.1f", s.time, s.step,
                  l.stepName(s.step).c_str(), s.penalty);
    ImGui::TextDisabled("the last column: the step's penalty, once it is over");
    ImGui::TreePop();
  }
  ImGui::End();
}

// Over the picture's lower part: the latest line for a few seconds, what to
// do now and the largest error.
void FlightPanel::lessonCaption(const Flight &f) {
  constexpr double kShown = 6; // seconds of flight
  const FlightLesson &l = f.lesson;
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  ImFont *font = ImGui::GetFont();
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float px = ImGui::GetFontSize() * 1.5f, wrap = display.x * 0.6f;
  struct Text {
    std::string words;
    ImVec4 color;
    ImVec2 size;
  };
  std::vector<Text> lines;
  const auto text = [&](const std::string &s, ImVec4 color) {
    if (!s.empty())
      lines.push_back(
          {s, color, font->CalcTextSizeA(px, FLT_MAX, wrap, s.c_str())});
  };
  const auto show = [&] {
    constexpr float kGap = 10;
    float high = 0;
    for (const Text &l : lines) high += l.size.y + kGap;
    float y = display.y * 0.78f;
    if (hudVisible(f)) y = std::min(y, miniHudTop() - high);
    for (const Text &l : lines) {
      const ImVec2 at((display.x - l.size.x) * 0.5f, y);
      draw->AddRectFilled(ImVec2(at.x - 8, at.y - 3),
                          ImVec2(at.x + l.size.x + 8, at.y + l.size.y + 3),
                          IM_COL32(0, 0, 0, 130), 4.f);
      draw->AddText(font, px, at, ImGui::ColorConvertFloat4ToU32(l.color),
                    l.words.c_str(), nullptr, wrap);
      y += l.size.y + kGap;
    }
  };
  if (const auto g = l.follower().grade()) {
    char score[48];
    std::snprintf(score, sizeof score, "Score %.1f of 10", g->score / 10.);
    text(score, lineColor(FlightLesson::Line::Kind::Good));
    if (!settings_.notepad) { // it is written there
      text(l.debrief(), lineColor(FlightLesson::Line::Kind::Say));
      text(l.restartHint(), ImVec4(1.f, 1.f, 1.f, 1.f));
    }
  } else if (!l.log().empty()) {
    const auto &line = l.log().back();
    // The result stays until the next try. What is on the notepad isn't here
    // too, if that shows.
    if (!(line.written && settings_.notepad) &&
        (!l.following() || l.now() - line.time < kShown))
      text(line.text, lineColor(line.kind));
  }
  if (l.demonstrating()) {
    text(l.lesson().flyable ? "The instructor flies.  T: your turn"
                            : "The instructor flies.",
         kDemoColor);
    show();
    return;
  }
  if (!l.following() || l.follower().progress().targets) {
    if (l.following()) levelGame(f); // says what to do
    show();
    return;
  }
  if (const std::string task = l.task(); !task.empty())
    text(task, ImVec4(1.f, 1.f, 1.f, 1.f));
  const auto &hints = l.follower().progress().hints;
  if (!hints.empty()) text(hints.front().text, kHintColor);
  show();
}

// What the level game has to correct, over the picture's upper part. The game
// has it at the picture's left; here the windows are there, so it is nearer
// the middle.
void FlightPanel::levelGame(const Flight &f) {
  const FlightLesson &l = f.lesson;
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  ImFont *font = ImGui::GetFont();
  const float px = ImGui::GetFontSize() * 1.5f, pad = px * 0.5f,
              line = px * 1.25f;
  const float middle = ImGui::GetIO().DisplaySize.x * 0.5f, top = 12.f;

  std::vector<FlightLesson::Correction> lines = l.corrections();
  // The phase, or the countdown: the game has that red either way.
  lines.insert(lines.begin(), {l.phase(), false});
  const auto width = [&](const std::string &s) {
    return font->CalcTextSizeA(px, FLT_MAX, 0.f, s.c_str()).x;
  };
  // Wide enough for most, so that it doesn't jump with every number.
  float wide = px * 13;
  for (const auto &c : lines) wide = std::max(wide, width(c.text));
  // Between the windows where they open.
  const float right = middle + px * 7;
  ImVec2 at(right - wide - 2 * pad, top);
  draw->AddRectFilled(at, ImVec2(right, top + 2 * pad + line * lines.size()),
                      IM_COL32(0, 0, 0, 130), 4.f);
  at = ImVec2(at.x + pad, at.y + pad);
  for (const auto &c : lines) {
    draw->AddText(
        font, px, at,
        ImGui::ColorConvertFloat4ToU32(c.held ? kHeldColor : kMissedColor),
        c.text.c_str());
    at.y += line;
  }
}

// The game's notepad at the right of its screen: the instructor's last words,
// or the level game's targets.
void FlightPanel::notepad(const Flight &f) {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const auto plane = static_cast<size_t>(aircraftIndex(f.aircraft));
  const Image &picture = f.notepads[plane];
  constexpr float kShape = 226.f / 141.f; // the pictures' height by width
  // Below the Lesson window, where both open.
  const float height = std::max(display.y * 0.36f, 200.f);
  ImGui::SetNextWindowPos(ImVec2(display.x - 10, display.y - 10),
                          ImGuiCond_FirstUseEver, ImVec2(1, 1));
  ImGui::SetNextWindowSize(ImVec2(height / kShape, height),
                           ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSizeConstraints(
      ImVec2(100, 100 * kShape), ImVec2(1000, 1000 * kShape),
      [](ImGuiSizeCallbackData *d) {
        d->DesiredSize.y = d->DesiredSize.x * kShape;
      });
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
  if (ImGui::Begin("Notepad", nullptr,
                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar |
                       ImGuiWindowFlags_NoScrollWithMouse |
                       ImGuiWindowFlags_NoBackground |
                       ImGuiWindowFlags_NoFocusOnAppearing)) {
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    const ImVec2 end(at.x + size.x, at.y + size.y);
    constexpr NotepadPaper kPaper;
    SDL_Texture *&texture = notepadTextures_[plane];
    if (!texture && picture.width > 0) {
      texture = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32,
                                  SDL_TEXTUREACCESS_STATIC, picture.width,
                                  picture.height);
      if (texture) {
        SDL_UpdateTexture(texture, nullptr, picture.rgba.data(),
                          picture.width * 4);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
      }
    }
    if (texture) {
      draw->AddImage(reinterpret_cast<ImTextureID>(texture), at, end);
    } else {
      draw->AddRectFilled(at, end, IM_COL32(255, 247, 150, 255), 4.f);
      constexpr int kRules = 13;
      for (int k = 0; k < kRules; ++k) {
        const float y =
            at.y + size.y * (kPaper.top + (kPaper.bottom - kPaper.top) *
                                              float(k) / float(kRules));
        draw->AddLine(ImVec2(at.x, y), ImVec2(end.x, y),
                      IM_COL32(150, 170, 210, 255));
      }
      draw->AddRectFilled(ImVec2(at.x + size.x * 0.28f, at.y),
                          ImVec2(at.x + size.x * 0.78f, at.y + size.y * 0.13f),
                          IM_COL32(110, 110, 110, 255), 3.f);
    }
    // As large as fits: the longest lines take more of the paper.
    std::string words = f.lesson.notepad();
    if (const std::string hint = f.lesson.restartHint(); !hint.empty())
      words += (words.empty() ? "" : "\n\n") + hint;
    const float wide = size.x * (kPaper.right - kPaper.left),
                high = size.y * (kPaper.bottom - kPaper.top);
    float px = size.x * 0.095f;
    while (px > 8.f &&
           ImGui::GetFont()->CalcTextSizeA(px, FLT_MAX, wide, words.c_str()).y >
               high)
      px -= 1.f;
    draw->AddText(
        ImGui::GetFont(), px,
        ImVec2(at.x + size.x * kPaper.left, at.y + size.y * kPaper.top),
        IM_COL32(30, 30, 40, 255), words.c_str(), nullptr, wide);
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
}

// Where the game has them (0x2D550): the push at the top, the pull below, the
// rolls a third down on their sides and the pedals two thirds. Its picture is
// narrower and has no windows over its sides, so here they are nearer the
// middle, and the pull is above the captions.
void FlightPanel::stickSymbols(const Flight &f) {
  const auto errors = f.lesson.guidance();
  if (!errors) return;
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float scale = std::max(1.f, std::floor(display.y / 700.f));
  constexpr float kSide = 0.15f; // of the width, from the middle
  for (const StickSymbol s : fu::stickSymbols(
           errors->noseHigh, errors->rolledRight, errors->noseRight)) {
    const auto i = static_cast<size_t>(s);
    const bool pedals =
        s == StickSymbol::LeftPedal || s == StickSymbol::RightPedal;
    ImVec2 at(display.x * 0.5f, 0.f); // the symbol's middle
    if (s == StickSymbol::Left || s == StickSymbol::LeftPedal)
      at.x -= display.x * kSide;
    if (s == StickSymbol::Right || s == StickSymbol::RightPedal)
      at.x += display.x * kSide;
    at.y = display.y * (s == StickSymbol::Push   ? 0.09f
                        : s == StickSymbol::Pull ? 0.7f
                        : pedals                 ? 0.6f
                                                 : 0.35f);
    if (f.stickPictures) {
      const Image &img = (*f.stickPictures)[i];
      SDL_Texture *&texture = stickTextures_[i];
      if (!texture) {
        texture =
            SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32,
                              SDL_TEXTUREACCESS_STATIC, img.width, img.height);
        if (!texture) continue;
        SDL_UpdateTexture(texture, nullptr, img.rgba.data(), img.width * 4);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
      }
      const float w = img.width * scale * 0.5f, h = img.height * scale * 0.5f;
      draw->AddImage(reinterpret_cast<ImTextureID>(texture),
                     ImVec2(at.x - w, at.y - h), ImVec2(at.x + w, at.y + h));
      continue;
    }
    drawStickSymbol(draw, at, scale, s);
  }
}

// The game's box at the left of its screen: the trail in its cube, in pixels as
// large as there.
void FlightPanel::trail(const Flight &f) {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float scale = std::max(1.f, std::floor(display.y / 400.f));
  ImGui::SetNextWindowPos(ImVec2(10, display.y - 10), ImGuiCond_FirstUseEver,
                          ImVec2(0, 1));
  ImGui::SetNextWindowBgAlpha(0.7f);
  if (ImGui::Begin("Path  (F3)", nullptr,
                   ImGuiWindowFlags_AlwaysAutoResize |
                       ImGuiWindowFlags_NoFocusOnAppearing)) {
    const Image img = trailPicture(f.trail.crumbs(), f.now.axes, f.trailTurn);
    if (!trailTexture_)
      trailTexture_ =
          SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32,
                            SDL_TEXTUREACCESS_STREAMING, img.width, img.height);
    if (trailTexture_) {
      SDL_SetTextureScaleMode(trailTexture_, SDL_ScaleModeNearest);
      SDL_UpdateTexture(trailTexture_, nullptr, img.rgba.data(), img.width * 4);
      ImGui::Image(reinterpret_cast<ImTextureID>(trailTexture_),
                   ImVec2(img.width * scale, img.height * scale));
      ImGui::SetItemTooltip(
          "The last 15 seconds, as in the game: green where all the errors\n"
          "were small, red where not. The white squares are the floor and\n"
          "the ceiling of a cube of 300 m.");
    }
  }
  ImGui::End();
}

void FlightPanel::sound(Flight &f) {
  if (!f.sounds) {
    ImGui::TextDisabled("no sound: the game's SOUNDFX.RES is needed");
    return;
  }
  if (!f.mixer) {
    ImGui::TextDisabled("no sound device");
    return;
  }
  ImGui::Checkbox("sound", &f.sound);
  ImGui::SetItemTooltip(
      "M toggles. As the game plays it: the engine's two loops, each\n"
      "pitched by the RPM it was recorded at and cross-faded around\n"
      "1300 RPM, and the wind, louder with the airspeed (the glider's\n"
      "also higher). The time scale pitches the engine. The tires roll\n"
      "(on the disc, but unused by the game) and squeal at touchdown.");
  ImGui::SameLine();
  float volume = f.mixer->masterGain();
  ImGui::SetNextItemWidth(150);
  if (ImGui::SliderFloat("##volume", &volume, 0.f, 1.f, "volume %.2f"))
    f.mixer->setMasterGain(settings_.volume = volume);
  if (isGlider(f.aircraft)) {
    float vario = f.mixer->groupGain(SoundGroup::Vario);
    ImGui::SetNextItemWidth(150);
    if (ImGui::SliderFloat("##vario", &vario, 0.f, 1.f, "vario %.2f"))
      f.mixer->setGroupGain(SoundGroup::Vario, settings_.varioVolume = vario);
    ImGui::SetItemTooltip(
        "Goes with the variometer's needle: beeps while it is up,\n"
        "higher and quicker the further, and a low steady tone from\n"
        "1 m/s (2 knots) down. Not in the game.");
    ImGui::SameLine();
    ImGui::Text("%+.1f m/s", f.vario.climb);
  }
  if (!f.sound || f.physics->paused) return;
  if (!isGlider(f.aircraft) && f.now.rpm > 0)
    ImGui::Text("engine loops: low x %.2f at %.0f%%, high x %.2f at %.0f%%",
                f.engineLoops.lowRate, f.engineLoops.lowGain * 100.f,
                f.engineLoops.highRate, f.engineLoops.highGain * 100.f);
  ImGui::Text("wind: x %.2f at %.0f%%", f.wind.rate, f.wind.gain * 100.f);
  if (f.tires.rollGain > 0)
    ImGui::Text("tires: x %.2f at %.0f%%", f.tires.rollRate,
                f.tires.rollGain * 100.f);
}

// The controls, and beside them their values and the control surfaces.
void FlightPanel::controls(const Flight &f) {
  const fuengine::AircraftState &s = f.now;
  const fuengine::Controls &c = f.controls;
  const bool glider = isGlider(f.aircraft);
  controlIndicator(c);
  ImGui::SetItemTooltip(
      "The controls, as DCS shows them: the stick on the cross (pushed\n"
      "forward, the marker goes up), the trim as the orange tick on it,\n"
      "the %s on the left (%s at the top) and the rudder at the\n"
      "bottom.",
      glider ? "airbrake lever" : "throttle", glider ? "closed" : "full");
  ImGui::SameLine();
  ImGui::BeginGroup();
  ImGui::Text("roll     %+.2f", c.roll);
  ImGui::Text("pitch    %+.2f", c.pitch);
  ImGui::Text("trim     %+.2f", c.trim);
  ImGui::Text("rudder   %+.2f", c.rudder);
  ImGui::Text("%s %.2f", glider ? "brakes in" : "throttle ", c.throttle);
  ImGui::Spacing();
  ImGui::TextDisabled("surfaces");
  ImGui::Text("elevator %+.2f", s.elevator);
  ImGui::Text("aileron  %+.2f", s.aileron);
  ImGui::Text("rudder   %+.2f", s.rudder);
  ImGui::EndGroup();
  ImGui::SetItemTooltip("The control surfaces as the game's flight model "
                        "holds them:\naileron and rudder > 0 roll and yaw "
                        "left.");
}

void FlightPanel::physics(Flight &f) {
  if (!ImGui::CollapsingHeader("Physics")) return;

  const fuengine::EngineInfo engine = f.physics->engine();
  ImGui::BeginDisabled(f.demonstrating()); // nothing to switch: a replay
  ImGui::SetNextItemWidth(150);
  if (ImGui::BeginCombo("##engine", engine.name.c_str())) {
    for (const fuengine::EngineInfo &e : f.engines.engines()) {
      if (ImGui::Selectable(e.name.c_str(), e.id == engine.id) &&
          e.id != engine.id) {
        try {
          status_ = f.switchEngine(e.id);
        } catch (const std::exception &x) {
          status_ = x.what();
        }
      }
      ImGui::SetItemTooltip("%s", e.description.c_str());
    }
    ImGui::EndCombo();
  } else {
    ImGui::SetItemTooltip("The flight engine: switching takes over in "
                          "mid-air.\n%s",
                          engine.description.c_str());
  }
  ImGui::EndDisabled();

  if (engine.step > 0) {
    ImGui::SameLine();
    ImGui::Text("fixed step 1/%.0f s, on its own thread", 1.f / engine.step);
  }

  const fuengine::AircraftState &s = f.now;
  const Readout r = f.readout();
  ImGui::Text("t %.1f s, %s", s.time,
              s.crashed    ? fuengine::crashText(s.cause)
              : s.onGround ? "on the ground"
                           : "flying");
  if (r.altimeterFeet)
    ImGui::Text("%.0f m above the ground, altimeter %.0f ft", r.aboveGround,
                *r.altimeterFeet);
  else
    ImGui::Text("%.0f m above the ground", r.aboveGround);
  ImGui::Text("airspeed %.1f m/s (%.0f kt), ground %.1f m/s, climb %+.1f m/s",
              r.airspeed, r.airspeed * 1.9438f, r.groundSpeed, r.climb);
  ImGui::Text("heading %03.0f°, pitch %+.0f°, bank %+.0f°", r.heading, r.pitch,
              r.bank);
  if (s.loadShare > 0 || s.speedShare > 0)
    ImGui::Text("of what breaks it: load %.0f %%, airspeed %.0f %%",
                s.loadShare * 100, s.speedShare * 100);
  ImGui::Text("angle of attack %+.1f°, sideslip %+.1f°", r.alpha, r.beta);
  ImGui::SetItemTooltip("Sideslip > 0: the air comes from the right.");
  ImGui::Text("turning: pitch %+.0f, roll %+.0f, yaw %+.0f °/s", r.rates.x,
              r.rates.y, -r.rates.z);
  ImGui::SetItemTooltip("Pitching up, rolling right and yawing right are "
                        "positive.");
  ImGui::Text("load %+.2f g (lowest %+.1f, highest %+.1f)", r.load, f.loadMin,
              f.loadMax);
  ImGui::PlotLines("##load", loadHistory_.data(),
                   static_cast<int>(std::min(frames_, kHistory)),
                   static_cast<int>(frames_ % kHistory), "load (g)", -3.f, 9.f,
                   ImVec2(310, 40));
  if (isGlider(f.aircraft))
    ImGui::Text("airbrake lever %.0f (127: closed)", s.rpm);
  else
    ImGui::Text("engine %.0f rpm", s.rpm);

  ImGui::Text("position %.0f, %.0f, %.0f m", s.position.x, s.position.y,
              s.position.z);
  ImGui::SetItemTooltip("Game metres: x east, y north, z up.");
}

void FlightPanel::camera(Flight &f) {
  if (!ImGui::CollapsingHeader("Camera")) return;
  for (View v : kAllViews) {
    if (ImGui::RadioButton(viewName(v), f.view == v)) f.setView(v);
    ImGui::SameLine();
  }
  ImGui::TextDisabled("(C)");
  switch (f.view) {
  case View::Chase:
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##chasedistance", &f.chaseDistance, 6.f, 500.f,
                       "%.0f m behind", ImGuiSliderFlags_Logarithmic);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##chasepitch", &f.chasePitch, -89.f, 89.f,
                       "%.0f° above");
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##chaselook", &f.chaseLook, -180.f, 180.f,
                       "turned %+.0f°");
    break;
  case View::Orbit:
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##orbitdistance", &f.orbitDistance, 6.f, 5000.f,
                       "%.0f m away", ImGuiSliderFlags_Logarithmic);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##orbitpitch", &f.orbitPitch, -89.f, 89.f,
                       "%.0f° above");
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##orbityaw", &f.orbitYaw, -180.f, 540.f,
                       "around %.0f°");
    break;
  case View::Cockpit:
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##lookyaw", &f.lookYaw, -180.f, 180.f, "look %+.0f°");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##lookpitch", &f.lookPitch, -90.f, 90.f, "%+.0f° up");
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##fov", &f.fov, 20.f, 110.f, "field %.0f°");
    if (f.panel) {
      ImGui::SameLine();
      ImGui::Checkbox("needles", &f.needles);
    }
    if (f.cockpit.positions.empty()) {
      ImGui::SameLine();
      ImGui::TextDisabled("(no cockpit model)");
    }
    break;
  case View::Forward:
    ImGui::SetNextItemWidth(150);
    ImGui::SliderFloat("##fov", &f.fov, 20.f, 110.f, "field %.0f°");
    break;
  }
  ImGui::Checkbox("mini-HUD (F6)", &hudVisible(f));
  ImGui::SetItemTooltip("The bar at the bottom. The cockpit view has a switch "
                        "of its own.");
  if (ImGui::Button("look ahead")) f.lookAhead();
  ImGui::SameLine();
  if (ImGui::Button("screenshot")) status_ = "wrote " + f.screenshot();
}

void breakupControls(fuengine::Breakups &b) {
  using Air = fuengine::Breakups::Air;
  struct Choice {
    Air air;
    const char *name, *what;
  };
  static constexpr Choice kChoices[] = {
      {Air::Strict, "strict (1.5 x)",
       "The game's stricter setting: 1.5 times what the airplane is built for\n"
       "breaks it (the Sukhoi 1.3), and it takes less on the ground too."},
      {Air::Normal, "normal (1.8 x)",
       "What the game starts with: 1.8 times what the airplane is built for\n"
       "breaks it (the Sukhoi 1.6)."},
      {Air::Never, "never breaks",
       "No load and no speed breaks it, and it doesn't creak."},
  };
  const char *name = "";
  for (const Choice &c : kChoices)
    if (c.air == b.air) name = c.name;
  ImGui::SetNextItemWidth(220);
  if (ImGui::BeginCombo("plane strength", name)) {
    for (const Choice &c : kChoices) {
      if (ImGui::Selectable(c.name, c.air == b.air)) b.air = c.air;
      ImGui::SetItemTooltip("%s", c.what);
    }
    ImGui::EndCombo();
  }
  ImGui::SetItemTooltip("How much load and speed the airplane takes in the "
                        "air (engine fu1995)");
  ImGui::Checkbox("breaks when it hits the ground", &b.ground);
}

bool weatherControls(const fuweather::WeatherRegistry &weathers,
                     std::string &id, fuweather::Conditions &c) {
  const std::string idBefore = id;
  const fuweather::Conditions before = c;
  std::string name = id.empty() ? "automatic" : id;
  for (const auto &info : weathers.weathers())
    if (info.id == id) name = info.name;
  ImGui::SetNextItemWidth(220);
  if (ImGui::BeginCombo("weather", name.c_str())) {
    if (ImGui::Selectable("automatic", id.empty())) id.clear();
    ImGui::SetItemTooltip("The game's own in its areas, Custom in yours.");
    for (const auto &info : weathers.weathers()) {
      if (ImGui::Selectable(info.name.c_str(), info.id == id)) id = info.id;
      ImGui::SetItemTooltip("%s", info.description.c_str());
    }
    ImGui::EndCombo();
  }
  ImGui::BeginDisabled(id == fuweather::NoWeather::kId);
  const auto choice = [](const char *label, auto &value, int count) {
    ImGui::SetNextItemWidth(220);
    if (!ImGui::BeginCombo(label, fuweather::windName(value))) return;
    for (int i = 0; i < count; ++i) {
      const auto v = static_cast<std::decay_t<decltype(value)>>(i);
      if (ImGui::Selectable(fuweather::windName(v), v == value)) value = v;
    }
    ImGui::EndCombo();
  };
  choice("wind strength", c.wind, fuweather::kWindStrengths);
  ImGui::SetItemTooltip("breeze 5 mph, moderate 10, strong 15, full 20");
  choice("wind blows to the", c.windTo, fuweather::kWindDirections);
  ImGui::EndDisabled();
  return id != idBefore || c != before;
}

void FlightPanel::weather(Flight &f) {
  if (!ImGui::CollapsingHeader("Weather")) return;
  std::string id = f.weatherChoice;
  fuweather::Conditions c = f.conditions;
  if (weatherControls(f.weathers, id, c)) f.setWeather(id, c);
  if (f.weatherChoice.empty())
    ImGui::TextDisabled("now: %s", f.weather->info().name.c_str());
  const auto bearing = [](double x, double y) {
    const double a = glm::degrees(std::atan2(x, y));
    return static_cast<int>(std::lround(a < 0 ? a + 360 : a)) % 360;
  };
  const glm::vec3 air = f.air();
  ImGui::Text("here: %.1f m/s to %03d, rising %+.1f m/s",
              glm::length(glm::vec2(air)), bearing(air.x, air.y), air.z);
  const glm::dvec2 at(f.now.position);
  std::vector<fuweather::Thermal> thermals = f.weather->thermals(at);
  // The nearest first; a large area has dozens.
  std::ranges::sort(thermals, {}, [&](const fuweather::Thermal &t) {
    return glm::length(t.position - at);
  });
  constexpr size_t kListed = 5;
  for (const fuweather::Thermal &t : thermals | std::views::take(kListed)) {
    const glm::dvec2 to = t.position - at;
    ImGui::Text("thermal: %4.1f km to %03d, %.0f m wide, up to %.0f m/s",
                glm::length(to) / 1000, bearing(to.x, to.y), 2 * t.radius,
                t.strength);
  }
  if (thermals.size() > kListed)
    ImGui::TextDisabled("and %zu further away", thermals.size() - kListed);
}

void FlightPanel::human(Flight &f) {
  if (!ImGui::CollapsingHeader("Pilot")) return;
  const std::string id = f.human->info().id;
  ImGui::SetNextItemWidth(200);
  if (ImGui::BeginCombo("human factors", f.human->info().name.c_str())) {
    for (const auto &info : f.humans.models()) {
      if (ImGui::Selectable(info.name.c_str(), info.id == id) && info.id != id)
        f.setHuman(info.id);
      ImGui::SetItemTooltip("%s", info.description.c_str());
    }
    ImGui::EndCombo();
  }
  ImGui::Checkbox("lens flare", &f.render.lensFlare);
  ImGui::SetItemTooltip("The sun's reflections in a lens. The glare that "
                        "whitens the picture is\none of the human factors.");
  const fuhuman::Vision &v = f.human->vision();
  ImGui::SameLine();
  ImGui::TextDisabled("gray %.0f %%  out %.0f %%  glare %.0f %%",
                      v.gray * 100.f, v.fade * 100.f, v.glare * 100.f);
  // The head the engine swings with the g (fu1995, simple; else zero).
  ImGui::Checkbox("the head moves with the g", &f.headMotion);
  ImGui::SetItemTooltip("In the cockpit view.");
  ImGui::SameLine();
  ImGui::TextDisabled("%+.1f cm right  %+.1f cm up", f.now.head.x * 100.f,
                      f.now.head.z * 100.f);
  headTrackingSetting(settings_, tracker_);
  breakupControls(f.breakups);
}

// Where the frame's time goes: a bar of the stages, one after the other, and
// their names and times.
void FlightPanel::stages(const FrameTimes &times) {
  constexpr ImU32 kColors[kFrameStages] = {
      IM_COL32(0x80, 0x80, 0x80, 255), IM_COL32(0xe2, 0x4d, 0x8b, 255),
      IM_COL32(0x33, 0x8c, 0xed, 255), IM_COL32(0xe7, 0x66, 0x24, 255),
      IM_COL32(0x00, 0xa8, 0x88, 255), IM_COL32(0x98, 0x87, 0xef, 255),
      IM_COL32(0xd9, 0xb0, 0x2c, 255), IM_COL32(0x50, 0x50, 0x58, 255)};
  const double frame = times.frame();
  if (frame <= 0) return;
  ImDrawList *draw = ImGui::GetWindowDrawList();
  const ImVec2 at = ImGui::GetCursorScreenPos(), size(310, 14);
  float x = at.x;
  for (size_t i = 0; i < kFrameStages; ++i) {
    const double ms = times.ms(static_cast<FrameStage>(i));
    const float next = x + size.x * static_cast<float>(ms / frame);
    draw->AddRectFilled({x, at.y}, {next, at.y + size.y}, kColors[i]);
    x = next;
  }
  ImGui::Dummy(size);
  if (!ImGui::BeginTable("##stages", 2, ImGuiTableFlags_SizingFixedFit)) return;
  const float square = ImGui::GetFontSize() * 0.6f;
  for (size_t i = 0; i < kFrameStages; ++i) {
    const auto stage = static_cast<FrameStage>(i);
    ImGui::TableNextColumn();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float y = p.y + (ImGui::GetTextLineHeight() - square) / 2;
    draw->AddRectFilled({p.x, y}, {p.x + square, y + square}, kColors[i]);
    ImGui::Dummy({square, square});
    ImGui::SameLine();
    ImGui::TextUnformatted(frameStageName(stage));
    if (stage == FrameStage::ImguiBuild)
      ImGui::SetItemTooltip("Dear ImGui: what the windows show, and their "
                            "triangles.");
    else if (stage == FrameStage::ImguiDraw)
      ImGui::SetItemTooltip("Dear ImGui: handing its triangles to SDL, which "
                            "passes them on to the\ngraphics card. Not what "
                            "the card then takes for them.");
    else if (stage == FrameStage::Present)
      ImGui::SetItemTooltip("Mostly the wait for the display's next refresh:\n"
                            "time to spare, not work.");
    ImGui::TableNextColumn();
    ImGui::Text("%5.1f ms", times.ms(stage));
  }
  ImGui::EndTable();
}

void FlightPanel::performance(Flight &f, const FrameTimes &times) {
  if (!ImGui::CollapsingHeader("Performance", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  const FrameStats &st = f.renderer.stats();
  ImGui::Text("%dx%d: render %.1f ms, frame %.1f ms (%.0f fps)",
              f.renderer.width(), f.renderer.height(), times.render(),
              times.frame(), times.frame() > 0 ? 1000.0 / times.frame() : 0.0);
  stages(times);
  const size_t n = std::min(frames_, kHistory);
  float peak = 1.f;
  for (size_t i = 0; i < n; ++i) peak = std::max(peak, renderHistory_[i]);
  char overlay[48];
  std::snprintf(overlay, sizeof overlay, "render ms, peak %.0f", peak);
  ImGui::PlotLines("##render", renderHistory_.data(), static_cast<int>(n),
                   static_cast<int>(frames_ % kHistory), overlay, 0.f,
                   peak * 1.1f, ImVec2(310, 40));
  ImGui::Text("%zu triangles, %d tiles drawn, %d culled", st.triangles,
              st.tilesDrawn, st.tilesCulled);

  std::string levels = "tiles per level:";
  for (size_t lod = 0; lod < f.area->lodCount(); ++lod)
    levels += " " + std::to_string(st.tilesPerLod[lod]);
  ImGui::TextUnformatted(levels.c_str());

  if (const double t = ImGui::GetTime(); t >= cpuDue_) {
    cpuDue_ = t + 0.25;
    if (const CpuSample s = cpu_.take(); s.valid) {
      cpuNow_ = s;
      cpuHistory_[cpuSamples_ % kHistory] = s.process;
      ++cpuSamples_;
    }
  }
  if (!cpuNow_.cores.empty()) {
    const float cores = static_cast<float>(cpuNow_.cores.size());
    ImGui::Text("CPU %.1f of %.0f cores, %d threads", cpuNow_.process, cores,
                cpuNow_.threads);
    const size_t cn = std::min(cpuSamples_, kHistory);
    std::snprintf(overlay, sizeof overlay, "cores busy, %.1f now",
                  cpuNow_.process);
    ImGui::PlotLines("##cpu", cpuHistory_.data(), static_cast<int>(cn),
                     static_cast<int>(cpuSamples_ % kHistory), overlay, 0.f,
                     cores, ImVec2(310, 40));
    ImGui::PlotHistogram("##cores", cpuNow_.cores.data(),
                         static_cast<int>(cpuNow_.cores.size()), 0,
                         "each core, 0 to 100%", 0.f, 1.f, ImVec2(310, 40));
    ImGui::SetItemTooltip("The whole machine, not just this program: that is "
                          "what /proc/stat counts.");
    ImGui::Text("  main (draws)      %5.2f", cpuNow_.main);
    for (const ThreadLoad &t : cpuNow_.named) {
      char label[32];
      std::snprintf(label, sizeof label, "%s x%d", t.name.c_str(), t.count);
      ImGui::Text("  %-17s %5.2f", label, t.load);
    }
    if (cpuNow_.workerCount) {
      char label[32];
      std::snprintf(label, sizeof label, "unnamed x%d", cpuNow_.workerCount);
      ImGui::Text("  %-17s %5.2f", label, cpuNow_.workers);
      ImGui::SetItemTooltip("Threads nobody named.");
    }
  }
  if (memorySamples_ &&
      ImGui::TreeNodeEx("Memory", ImGuiTreeNodeFlags_DefaultOpen)) {
    memory();
    ImGui::TreePop();
  }
}

namespace {

// By MemoryPart, then what is left over.
constexpr ImU32 kMemoryColors[kMemoryParts + 1] = {
    IM_COL32(0x33, 0x8c, 0xed, 255), IM_COL32(0xe7, 0x66, 0x24, 255),
    IM_COL32(0x00, 0xa8, 0x88, 255), IM_COL32(0xe2, 0x4d, 0x8b, 255),
    IM_COL32(0x0a, 0xac, 0x23, 255), IM_COL32(0x98, 0x87, 0xef, 255),
    IM_COL32(0x80, 0x80, 0x80, 255)};

double megabytes(size_t bytes) { return static_cast<double>(bytes) / 1048576.; }

} // namespace

// What takes the memory: the parts stacked over the last minutes, and each
// one's size now and what it has grown by since the flight began.
void FlightPanel::memory() {
  const MemorySample &now = memoryNow_;
  if (now.process.valid)
    ImGui::Text("%.0f MB in use, %.0f MB at most", megabytes(now.total()),
                megabytes(now.process.peak));
  else
    ImGui::Text("%.0f MB in the parts below", megabytes(now.total()));

  // The graph: a column for each sample, the newest at the right.
  const auto part = [](const MemoryPoint &p, size_t i) {
    return i < kMemoryParts ? p.parts[i] : p.other;
  };
  const size_t n = std::min(memorySamples_, kHistory);
  const auto sample = [&](size_t age) -> const MemoryPoint & {
    return memoryHistory_[(memorySamples_ - 1 - age) % kHistory];
  };
  size_t most = 1;
  for (size_t age = 0; age < n; ++age) {
    size_t sum = 0;
    for (size_t i = 0; i <= kMemoryParts; ++i) sum += part(sample(age), i);
    most = std::max(most, sum);
  }
  const ImVec2 size(310, 80), at = ImGui::GetCursorScreenPos();
  const float bottom = at.y + size.y, right = at.x + size.x,
              step = size.x / kHistory,
              scale = size.y / (static_cast<float>(most) * 1.1f);
  ImGui::InvisibleButton("##memory", size);
  ImDrawList *draw = ImGui::GetWindowDrawList();
  draw->AddRectFilled(at, ImVec2(right, bottom),
                      ImGui::GetColorU32(ImGuiCol_FrameBg));
  for (size_t age = 0; age < n; ++age) {
    // On whole pixels, so that no gaps show between the columns.
    const float x = std::floor(right - static_cast<float>(age) * step),
                left = std::floor(right - static_cast<float>(age + 1) * step);
    float y = bottom;
    for (size_t i = 0; i <= kMemoryParts; ++i) {
      const float top = y - static_cast<float>(part(sample(age), i)) * scale;
      draw->AddRectFilled(ImVec2(left, top), ImVec2(x, y), kMemoryColors[i]);
      y = top;
    }
  }
  if (ImGui::IsItemHovered()) {
    const float x = ImGui::GetIO().MousePos.x;
    const size_t age = static_cast<size_t>(std::max(0.f, (right - x) / step));
    if (age < n && ImGui::BeginTooltip()) {
      draw->AddLine(ImVec2(x, at.y), ImVec2(x, bottom), IM_COL32_WHITE);
      const MemoryPoint &p = sample(age);
      size_t sum = 0;
      for (size_t i = 0; i <= kMemoryParts; ++i) sum += part(p, i);
      ImGui::Text("%zu s ago: %.0f MB", age, megabytes(sum));
      for (size_t i = kMemoryParts + 1; i-- > 0;)
        if (part(p, i))
          ImGui::Text("%7.1f  %s", megabytes(part(p, i)),
                      i < kMemoryParts
                          ? memoryPartName(static_cast<MemoryPart>(i))
                          : "other");
      ImGui::EndTooltip();
    }
  }

  if (!ImGui::BeginTable("parts", 3, ImGuiTableFlags_SizingFixedFit)) return;
  ImGui::TableSetupColumn("part");
  ImGui::TableSetupColumn("MB now");
  ImGui::TableSetupColumn("since the start");
  ImGui::TableHeadersRow();
  const auto row = [&](size_t i, const char *name, const char *tip,
                       size_t bytes, size_t before) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    const float line = ImGui::GetTextLineHeight(), box = line * 0.7f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float y = p.y + (line - box) * 0.5f;
    draw->AddRectFilled(ImVec2(p.x, y), ImVec2(p.x + box, y + box),
                        kMemoryColors[i], 2.f);
    ImGui::Dummy(ImVec2(box, line));
    ImGui::SameLine();
    ImGui::TextUnformatted(name);
    if (tip) ImGui::SetItemTooltip("%s", tip);
    ImGui::TableNextColumn();
    ImGui::Text("%7.1f", megabytes(bytes));
    ImGui::TableNextColumn();
    ImGui::TextDisabled("%+8.1f", megabytes(bytes) - megabytes(before));
  };
  // The graph's order, from the top down.
  if (now.process.valid)
    row(kMemoryParts, "other",
        "The program itself, SDL, the menu's pictures, and memory that was\n"
        "freed but not given back to the system.",
        now.other(), memoryFirst_.other());
  for (size_t i = kMemoryParts; i-- > 0;) {
    const MemoryPart p = static_cast<MemoryPart>(i);
    row(i, memoryPartName(p),
        p == MemoryPart::DrawnTerrain
            ? "The meshes of the tiles in view, or lately in view."
            : nullptr,
        now.parts[i], memoryFirst_.parts[i]);
  }
  ImGui::EndTable();
}

void FlightPanel::graphics(Flight &f) {
  if (!ImGui::CollapsingHeader("Graphics", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  RenderOptions &r = f.render;
  ImGui::Checkbox("lighting", &r.lighting);
  ImGui::SameLine();
  ImGui::Checkbox("textures", &r.textures);
  ImGui::SameLine();
  ImGui::Checkbox("wireframe", &r.wireframe);
  ImGui::SameLine();
  ImGui::Checkbox("sky", &r.sky);
  ImGui::SameLine();
  ImGui::Checkbox("fluffy smoke", &r.smokePuffs);
  ImGui::SetItemTooltip("Smoke as textured cloud puffs; off: plain quads, "
                        "faster.");
  ImGui::Checkbox("shadow on the airplane", &r.shadowOnAirplane);
  ImGui::SameLine();
  ImGui::Checkbox("on the ground", &r.shadowOnGround);
  ImGui::BeginDisabled(!r.lighting);
  ImGui::Checkbox("smooth terrain", &r.smoothTerrain);
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::Checkbox("tint levels", &r.showLods);
  ImGui::SetNextItemWidth(310);
  ImGui::SliderFloat("##lodDistance", &r.lodDistance, 0.05f, 16.f,
                     "full detail within %.2f tiles",
                     ImGuiSliderFlags_Logarithmic);
  ImGui::Checkbox("mirror beyond edges", &r.mirror);
  ImGui::SetItemTooltip("As the game does: the area goes on reflected.");
  if (r.mirror) {
    ImGui::SameLine();
    ImGui::Checkbox("haze", &r.haze);
    ImGui::SameLine();
    ImGui::Checkbox("tint copies", &r.showMirrors);
    ImGui::SetNextItemWidth(310);
    ImGui::SliderInt("##mirrorRadius", &r.mirrorRadius, 1, kMaxTerrainDistance,
                     "window: %d cells each side");
  }
}

} // namespace fu
