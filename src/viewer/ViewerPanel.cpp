#include "ViewerPanel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_sdlrenderer2.h>

#include "ControlSliders.h"
#include "GameCatalog.h"
#include "Viewer.h"
#ifdef FUVIEW_HAS_FIXES
#include "fu/GameFixes.h"
#endif

namespace fu::viewer {

namespace {

// A replay whose area is on screen: the camera can move with it.
bool replayShown(const Viewer &v) {
  return v.replay && v.item().area &&
         v.item().area->index == v.replay->track.area;
}

} // namespace

ViewerPanel::ViewerPanel(SDL_Window *window, SDL_Renderer *renderer)
    : renderer_(renderer) {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::GetIO().IniFilename = nullptr; // no imgui.ini next to the binary
  ImGui::StyleColorsDark();
  ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
  ImGui_ImplSDLRenderer2_Init(renderer);
}

ViewerPanel::~ViewerPanel() {
  if (briefingTexture_) SDL_DestroyTexture(briefingTexture_);
  ImGui_ImplSDLRenderer2_Shutdown();
  ImGui_ImplSDL2_Shutdown();
  ImGui::DestroyContext();
}

void ViewerPanel::processEvent(const SDL_Event &e) {
  ImGui_ImplSDL2_ProcessEvent(&e);
}

bool ViewerPanel::wantsMouse() const {
  return visible && ImGui::GetIO().WantCaptureMouse;
}

bool ViewerPanel::wantsKeyboard() const {
  return visible && ImGui::GetIO().WantCaptureKeyboard;
}

void ViewerPanel::build(Viewer &v, double renderMs, double frameMs) {
  renderHistory_[frames_++ % kHistory] = static_cast<float>(renderMs);

  ImGui_ImplSDLRenderer2_NewFrame();
  ImGui_ImplSDL2_NewFrame();
  ImGui::NewFrame();
  lessonVoice(v);
  if (visible) {
    ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.8f);
    if (ImGui::Begin("fu_viewer  (F1 hides this panel)", nullptr,
                     ImGuiWindowFlags_AlwaysAutoResize)) {
      scene(v);
      camera(v);
      performance(v, renderMs, frameMs);
      rendering(v);
      if (v.item().isTerrain() || v.item().area) terrain(v);
      gameBugs(v);
      if (ImGui::CollapsingHeader("Mouse and keys")) {
        ImGui::TextUnformatted(
            "drag: orbit   wheel: zoom   right-drag: pan (areas)\n"
            "Tab / arrows: next / previous item, orbit\n"
            "W wireframe  L lighting  T textures  B sky\n"
            "C culling  V level tint  M mirror  [ ] detail distance\n"
            "Space pause replay  F cockpit  R reset view  S screenshot\n"
            "F1 panel  Esc/Q quit");
      }
    }
    ImGui::End();
  }
  ImGui::Render();
}

void ViewerPanel::present() {
  ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer_);
}

void ViewerPanel::scene(Viewer &v) {
  // Everything loaded so far (game data, demo content).
  ImGui::SetNextItemWidth(260);
  char label[128];
  std::snprintf(label, sizeof label, "%s  [%zu/%zu]", v.item().name().c_str(),
                v.current + 1, v.items.size());
  if (ImGui::BeginCombo("##item", label)) {
    for (size_t i = 0; i < v.items.size(); ++i) {
      const bool selected = i == v.current;
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::Selectable(v.items[i].name().c_str(), selected) && !selected)
        v.select(i);
      if (selected) ImGui::SetItemDefaultFocus();
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (ImGui::ArrowButton("##prev", ImGuiDir_Left))
    v.select(v.current + v.items.size() - 1);
  ImGui::SameLine();
  if (ImGui::ArrowButton("##next", ImGuiDir_Right)) v.select(v.current + 1);
  ImGui::SameLine();
  ImGui::TextDisabled("loaded");

  if (v.catalog) gameData(v);
}

// Pick any model, terrain area or flight recording from the game, one tab
// each; it is loaded on first use. The tab follows what is shown when that
// changes (a pick, the arrow keys, a replay), and can be switched to browse.
void ViewerPanel::gameData(Viewer &v) {
  const GameCatalog &cat = *v.catalog;
  enum Tab { kObjects, kAreas, kFbos, kRecordings };
  const bool replaying = replayShown(v);
  const std::string shown = v.item().key + (replaying ? "+replay" : "");
  int open = -1;
  if (shown != shownKey_) {
    shownKey_ = shown;
    open = replaying       ? kRecordings
           : v.fbo()       ? kFbos
           : v.item().area ? kAreas
                           : kObjects;
  }
  auto flags = [&](int tab) {
    return open == tab ? ImGuiTabItemFlags_SetSelected : 0;
  };
  if (!ImGui::BeginTabBar("##game")) return;
  const std::string key = v.item().key; // items may grow below

  if (ImGui::BeginTabItem("Objects", nullptr, flags(kObjects))) {
    std::string preview = "(choose a model)";
    for (const auto &m : cat.models())
      if (key == GameCatalog::modelKey(m.id)) preview = m.name;
    ImGui::SetNextItemWidth(260);
    if (ImGui::BeginCombo("##models", preview.c_str(),
                          ImGuiComboFlags_HeightLarge)) {
      for (const auto &m : cat.models()) {
        char text[64];
        std::snprintf(text, sizeof text, "%-8s 0x%04x%s", m.name.c_str(), m.id,
                      aircraftOfModel(m.id) ? "  aircraft" : "");
        const bool selected = key == GameCatalog::modelKey(m.id);
        if (ImGui::Selectable(text, selected) && !selected) {
          const uint16_t id = m.id;
          v.open(GameCatalog::modelKey(id), [&] { return cat.model(id); });
        }
        if (selected) ImGui::SetItemDefaultFocus();
      }
      ImGui::EndCombo();
    }
    controlSurfaces(v);
    ImGui::EndTabItem();
  }

  if (ImGui::BeginTabItem("Terrain areas", nullptr, flags(kAreas))) {
    std::string preview = "(choose an area)";
    for (const auto &a : cat.areas())
      if (key == GameCatalog::areaKey(a.file)) preview = a.name;
    ImGui::SetNextItemWidth(260);
    if (ImGui::BeginCombo("##areas", preview.c_str())) {
      for (const auto &a : cat.areas()) {
        const bool selected = key == GameCatalog::areaKey(a.file);
        if (ImGui::Selectable(a.name.c_str(), selected) && !selected) {
          const std::string file = a.file;
          v.open(GameCatalog::areaKey(file),
                 [&] { return cat.area(file, v.settings.terrain); });
        }
        if (selected) ImGui::SetItemDefaultFocus();
      }
      ImGui::EndCombo();
    }
    ImGui::EndTabItem();
  }

  if (ImGui::BeginTabItem("FBOs", nullptr, flags(kFbos))) {
    std::string preview = "(choose an FBO)";
    for (const auto &a : cat.areas())
      if (key == GameCatalog::fboKey(a.file)) preview = a.name;
    ImGui::SetNextItemWidth(260);
    if (ImGui::BeginCombo("##fbos", preview.c_str())) {
      for (const auto &a : cat.areas()) {
        if (!cat.hasFbo(a)) continue;
        const bool selected = key == GameCatalog::fboKey(a.file);
        if (ImGui::Selectable(a.name.c_str(), selected) && !selected) try {
            const std::string file = a.file;
            v.open(GameCatalog::fboKey(file), [&] { return cat.fbo(file); });
            fboProblem_.clear();
          } catch (const std::exception &e) {
            fboProblem_ = e.what();
          }
        if (selected) ImGui::SetItemDefaultFocus();
      }
      ImGui::EndCombo();
    }
    if (!fboProblem_.empty()) {
      ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30);
      ImGui::TextUnformatted(fboProblem_.c_str());
      ImGui::PopTextWrapPos();
    }
    ImGui::EndTabItem();
  }

  if (ImGui::BeginTabItem("Flight recordings", nullptr, flags(kRecordings))) {
    recordings(v);
    ImGui::EndTabItem();
  }
  if (ImGui::BeginTabItem("Sounds")) {
    sounds(v);
    ImGui::EndTabItem();
  }
  if (ImGui::BeginTabItem("Instructor")) {
    instructor(v);
    ImGui::EndTabItem();
  }
  if (ImGui::BeginTabItem("Lessons")) {
    lessons(v);
    ImGui::EndTabItem();
  }
  if (ImGui::BeginTabItem("Briefings")) {
    briefings(v);
    ImGui::EndTabItem();
  }
  ImGui::EndTabBar();
}

// The Briefings tab: a lesson's whiteboard (GRSCHOOL.RES), which the game
// shows before the lesson loads, built up a step at a time. The board itself
// is drawn over the scene, beside the panel.
void ViewerPanel::briefings(Viewer &v) {
  language(v);
  const BriefingLibrary *lib = nullptr;
  const StringLibrary *text = nullptr;
  try {
    lib = v.catalog->briefings(language_);
    text = v.catalog->strings(language_);
  } catch (const std::exception &e) {
    ImGui::TextDisabled("%s", e.what());
  }
  if (!lib) {
    ImGui::TextDisabled("%s/%s not found",
                        kInstructorLanguages[language_].folder,
                        BriefingLibrary::kFile);
    return;
  }
  auto lessonName = [&](int l) {
    char buf[64];
    const std::string name = text ? text->get(kLessonNames, l) : "";
    std::snprintf(buf, sizeof buf, "%2d %.48s", l, name.c_str());
    return std::string(buf);
  };
  const int count = BriefingLibrary::kLessons;
  lesson_ = std::clamp(lesson_, 0, count - 1);
  ImGui::SetNextItemWidth(260);
  if (ImGui::BeginCombo("##briefing", lessonName(lesson_).c_str(),
                        ImGuiComboFlags_HeightLarge)) {
    for (int l = 0; l < count; ++l)
      if (ImGui::Selectable(lessonName(l).c_str(), l == lesson_)) lesson_ = l;
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (ImGui::ArrowButton("##prevbriefing", ImGuiDir_Left) && lesson_ > 0)
    --lesson_;
  ImGui::SameLine();
  if (ImGui::ArrowButton("##nextbriefing", ImGuiDir_Right) &&
      lesson_ + 1 < count)
    ++lesson_;

  // Decode on a new pick.
  const std::string key =
      std::to_string(language_) + ":" + std::to_string(lesson_);
  if (key != briefingKey_) {
    briefingKey_ = key;
    briefing_.reset();
    briefingError_.clear();
    briefingStep_ = 0;
    briefingDrawn_ = -1;
    briefingPlaying_ = false;
    try {
      briefing_ = lib->briefing(lesson_);
      briefingPages_ = lib->pageStarts(lesson_);
    } catch (const std::exception &e) {
      briefingError_ = e.what();
    }
  }
  if (!briefing_) {
    ImGui::TextColored(ImVec4(1.f, 0.7f, 0.3f, 1.f), "%s",
                       briefingError_.c_str());
    return;
  }
  const Movie &m = *briefing_;
  const int steps = static_cast<int>(m.frames.size());

  // The steps: the title's board first, then one added at a time.
  if (briefingPlaying_) {
    briefingTime_ += ImGui::GetIO().DeltaTime;
    while (briefingStep_ + 1 < steps &&
           m.frames[briefingStep_ + 1].time <= briefingTime_)
      ++briefingStep_;
    if (briefingStep_ + 1 >= steps) briefingPlaying_ = false;
  }
  ImGui::BeginDisabled(steps < 2);
  if (ImGui::Button(briefingPlaying_ ? "pause" : "play")) {
    briefingPlaying_ = !briefingPlaying_;
    if (briefingPlaying_) {
      if (briefingStep_ + 1 >= steps) briefingStep_ = 0;
      briefingTime_ = m.frames[briefingStep_].time;
    }
  }
  ImGui::SetItemTooltip("Runs through the steps at the movie's own pace,\n"
                        "one every %.1f s.",
                        steps > 1 ? m.frames[1].time - m.frames[0].time : 0.f);
  ImGui::SameLine();
  if (ImGui::ArrowButton("##prevstep", ImGuiDir_Left) && briefingStep_ > 0) {
    --briefingStep_;
    briefingPlaying_ = false;
  }
  ImGui::SameLine();
  if (ImGui::ArrowButton("##nextstep", ImGuiDir_Right) &&
      briefingStep_ + 1 < steps) {
    ++briefingStep_;
    briefingPlaying_ = false;
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(200);
  int shown = briefingStep_ + 1;
  char format[32];
  std::snprintf(format, sizeof format, "step %%d of %d", steps);
  if (ImGui::SliderInt("##step", &shown, 1, std::max(steps, 1), format)) {
    briefingStep_ = std::clamp(shown, 1, steps) - 1;
    briefingPlaying_ = false;
  }
  ImGui::EndDisabled();
  int page = 1;
  for (const int start : briefingPages_)
    if (start > 0 && start < steps && briefingStep_ >= start) ++page;
  int pages = 1;
  for (const int start : briefingPages_)
    if (start > 0 && start < steps) ++pages;
  if (pages > 1)
    ImGui::Text("board %d of %d", page, pages);
  else if (steps == 1)
    ImGui::TextDisabled("one frame: this board isn't built up in steps");
  ImGui::TextDisabled("%d x %d, 256 colours; drawn beside the panel", m.width,
                      m.height);

  // The step's picture, as a texture.
  if (!briefingTexture_) {
    briefingTexture_ =
        SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32,
                          SDL_TEXTUREACCESS_STREAMING, m.width, m.height);
    if (briefingTexture_)
      SDL_SetTextureScaleMode(briefingTexture_, SDL_ScaleModeLinear);
    briefingDrawn_ = -1;
  }
  if (!briefingTexture_) return;
  int tw = 0, th = 0;
  SDL_QueryTexture(briefingTexture_, nullptr, nullptr, &tw, &th);
  if (tw != m.width || th != m.height) {
    SDL_DestroyTexture(briefingTexture_);
    briefingTexture_ = nullptr; // made anew next frame
    return;
  }
  if (briefingDrawn_ != briefingStep_) {
    const Image rgba = toRgba(m.frames[briefingStep_].image, m.palette);
    SDL_UpdateTexture(briefingTexture_, nullptr, rgba.rgba.data(),
                      rgba.width * 4);
    briefingDrawn_ = briefingStep_;
  }

  // Over the scene, in the room beside the panel (or the whole window if
  // that is too narrow), as large as fits.
  const ImVec2 view = ImGui::GetMainViewport()->Size;
  const float margin = 12;
  float left = ImGui::GetWindowPos().x + ImGui::GetWindowSize().x + margin;
  if (view.x - left < 240) left = margin;
  const float w = view.x - left - margin, h = view.y - 2 * margin;
  if (w <= 0 || h <= 0) return;
  const float scale = std::min(w / m.width, h / m.height);
  const ImVec2 size{m.width * scale, m.height * scale};
  const ImVec2 at{left + (w - size.x) / 2, margin + (h - size.y) / 2};
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  draw->AddRectFilled({0, 0}, view, IM_COL32(0, 0, 0, 190));
  draw->AddImage(
      static_cast<ImTextureID>(reinterpret_cast<intptr_t>(briefingTexture_)),
      at, {at.x + size.x, at.y + size.y});
}

// Every sound effect, to listen to: click one to play it.
void ViewerPanel::sounds(Viewer &v) {
  const SoundLibrary *lib = v.catalog->sounds();
  if (!lib) {
    ImGui::TextDisabled("%s not found", SoundLibrary::kFile);
    return;
  }
  Mixer *mixer = v.mixer.get();
  const VoiceSettings voice{soundRate_, 1.f, 0.f, soundLoop_};
  if (!mixer) {
    ImGui::TextDisabled("no sound device: just the list");
  } else {
    float volume = mixer->masterGain();
    ImGui::SetNextItemWidth(120);
    if (ImGui::SliderFloat("##volume", &volume, 0.f, 1.f, "volume %.2f"))
      mixer->setMasterGain(volume);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(140);
    if (ImGui::SliderFloat("##pitch", &soundRate_, 0.25f, 4.f, "pitch %.2fx",
                           ImGuiSliderFlags_Logarithmic))
      mixer->set(soundVoice_, {soundRate_, 1.f, 0.f, soundLoop_});
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
      soundRate_ = 1.f;
      mixer->set(soundVoice_, {soundRate_, 1.f, 0.f, soundLoop_});
    }
    ImGui::SetItemTooltip("Playback speed: 2 is an octave up. Right-click: "
                          "1x.\nThe game pitches its engine loops by RPM:\n"
                          "the low loop is recorded at 400 RPM, the high\n"
                          "loop at 2200.");
    ImGui::SameLine();
    if (ImGui::Checkbox("loop", &soundLoop_)) mixer->set(soundVoice_, voice);
    ImGui::SameLine();
    if (ImGui::Button("stop")) mixer->stopAll();
    if (const auto at = mixer->position(soundVoice_)) {
      const float length = lib->sound(sound_)->seconds();
      ImGui::Text("0x%04x: %.1f / %.1f s", sound_, *at, length);
      for (Aircraft aircraft : kAllAircraft) {
        if (isGlider(aircraft)) continue;
        if (sound_ == engineSound(aircraft, EngineSound::LowLoop))
          ImGui::SameLine(), ImGui::Text("(as at %.0f RPM)", 400 * soundRate_);
        if (sound_ == engineSound(aircraft, EngineSound::HighLoop))
          ImGui::SameLine(), ImGui::Text("(as at %.0f RPM)", 2200 * soundRate_);
      }
    } else {
      ImGui::TextDisabled("click a sound to play it");
    }
  }

  const ImGuiTableFlags flags =
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
  if (!ImGui::BeginTable("##sounds", 4, flags, ImVec2(0, 300))) return;
  ImGui::TableSetupScrollFreeze(0, 1);
  ImGui::TableSetupColumn("id", ImGuiTableColumnFlags_WidthFixed);
  ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableSetupColumn("length", ImGuiTableColumnFlags_WidthFixed);
  ImGui::TableSetupColumn("kHz", ImGuiTableColumnFlags_WidthFixed);
  ImGui::TableHeadersRow();
  for (uint16_t id : lib->ids()) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    char label[16];
    std::snprintf(label, sizeof label, "%04x", id);
    std::shared_ptr<const Sound> s;
    std::string error;
    try {
      s = lib->sound(id);
    } catch (const std::exception &e) {
      error = e.what();
    }
    const bool playing = id == sound_ && mixer && mixer->playing(soundVoice_);
    if (ImGui::Selectable(label, playing,
                          ImGuiSelectableFlags_SpanAllColumns) &&
        s && mixer) {
      mixer->stop(soundVoice_);
      sound_ = id;
      soundVoice_ = mixer->play(s, voice);
    }
    ImGui::TableNextColumn();
    const std::string name = soundName(id);
    if (!error.empty())
      ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", error.c_str());
    else if (name.empty())
      ImGui::TextDisabled("?");
    else
      ImGui::TextUnformatted(name.c_str());
    if (!s) continue;
    ImGui::TableNextColumn();
    ImGui::Text("%.2f s", s->seconds());
    ImGui::TableNextColumn();
    ImGui::Text("%.1f%s", s->rate / 1000.f, s->channels == 2 ? " st" : "");
    if (s->channels == 2) ImGui::SetItemTooltip("stereo");
  }
  ImGui::EndTable();
}

void ViewerPanel::playClip(Viewer &v, uint16_t id) {
  clip_ = id;
  scrollToClip_ = true;
  line_.reset();
  if (const InstructorScript *script = v.catalog->instructorScript()) {
    if (const auto text = script->clip(id).text) {
      line_ = text;
      textTable_ = text->table;
      scrollToLine_ = true;
    }
  }
  if (!v.mixer) return;
  v.mixer->stop(clipVoice_);
  clipVoice_ = Mixer::kNoVoice;
  try {
    if (const SoundLibrary *lib = v.catalog->instructor(language_))
      clipVoice_ = v.mixer->play(lib->sound(id));
  } catch (const std::exception &e) {
    status_ = e.what();
  }
}

// The flight instructor's voice: every clip, in each language, with the line
// it speaks (from FLIGHT.EXE's lesson tables, or found by ear). Clicking a
// clip plays it and selects its line below; clicking a line plays its clip.
void ViewerPanel::language(Viewer &v) {
  ImGui::SetNextItemWidth(120);
  if (ImGui::BeginCombo("##language", kInstructorLanguages[language_].name)) {
    for (size_t i = 0; i < std::size(kInstructorLanguages); ++i)
      if (ImGui::Selectable(kInstructorLanguages[i].name, i == language_) &&
          i != language_) {
        if (v.mixer) v.mixer->stop(clipVoice_);
        language_ = i;
      }
    ImGui::EndCombo();
  }
}

void ViewerPanel::instructor(Viewer &v) {
  language(v);
  const SoundLibrary *lib = nullptr;
  std::string error;
  try {
    lib = v.catalog->instructor(language_);
  } catch (const std::exception &e) {
    error = e.what();
  }
  if (!lib) {
    ImGui::SameLine();
    ImGui::TextDisabled("%s", error.empty() ? "not found" : error.c_str());
    return;
  }
  const InstructorScript *script = v.catalog->instructorScript();
  Mixer *mixer = v.mixer.get();
  if (mixer) {
    ImGui::SameLine();
    float volume = mixer->masterGain();
    ImGui::SetNextItemWidth(120);
    if (ImGui::SliderFloat("##volume", &volume, 0.f, 1.f, "volume %.2f"))
      mixer->setMasterGain(volume);
    ImGui::SameLine();
    ImGui::Checkbox("play on", &playOn_);
    ImGui::SetItemTooltip("When a clip ends, play the next one.");
    ImGui::SameLine();
    if (ImGui::Button("stop")) {
      mixer->stop(clipVoice_);
      playOn_ = false;
    }
    const auto &ids = lib->ids();
    if (!mixer->playing(clipVoice_) && playOn_ &&
        clipVoice_ != Mixer::kNoVoice) {
      // The clip has ended: on to the next.
      const auto next = std::upper_bound(ids.begin(), ids.end(), clip_);
      if (next != ids.end())
        playClip(v, *next);
      else
        playOn_ = false;
    }
    if (const auto now = mixer->position(clipVoice_))
      ImGui::Text("0x%04x (clip %d): %.1f / %.1f s", clip_, clip_ - 0x1db0,
                  *now, lib->seconds(clip_));
    else
      ImGui::TextDisabled("click a clip or a line to play it");
  } else {
    ImGui::TextDisabled("no sound device: just the lists");
  }
  if (!script)
    ImGui::TextDisabled("%s not found (or another build): clips and lines "
                        "are not linked",
                        InstructorScript::kFile);

  const ImGuiTableFlags flags =
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
  if (!ImGui::BeginTable("##clips", 3, flags, ImVec2(0, 260))) return;
  ImGui::TableSetupScrollFreeze(0, 1);
  ImGui::TableSetupColumn("clip");
  ImGui::TableSetupColumn("length");
  ImGui::TableSetupColumn("line", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableHeadersRow();
  const auto &ids = lib->ids();
  // Only the rows on screen: their lengths come from each clip's header.
  ImGuiListClipper clipper;
  clipper.Begin(static_cast<int>(ids.size()));
  const bool scroll = scrollToClip_;
  if (scroll) {
    const auto it = std::lower_bound(ids.begin(), ids.end(), clip_);
    clipper.IncludeItemByIndex(static_cast<int>(it - ids.begin()));
    scrollToClip_ = false;
  }
  const ImVec4 missing(1.f, 0.6f, 0.3f, 1.f);
  while (clipper.Step())
    for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
      const uint16_t id = ids[row];
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      char label[32];
      std::snprintf(label, sizeof label, "%04x %4d", id, id - 0x1db0);
      if (ImGui::Selectable(label, id == clip_,
                            ImGuiSelectableFlags_SpanAllColumns))
        playClip(v, id);
      if (id == clip_ && scroll) ImGui::SetScrollHereY(0.3f);
      ImGui::TableNextColumn();
      float seconds = -1;
      try {
        seconds = lib->seconds(id);
      } catch (const std::exception &) {
      }
      if (seconds < 0)
        ImGui::TextDisabled("?");
      else
        ImGui::Text("%.1f s", seconds);
      ImGui::TableNextColumn();
      const InstructorClip c = script ? script->clip(id) : InstructorClip{};
      if (c.text)
        ImGui::Text("0x%03x #%d%s", c.text->table, c.text->line,
                    c.byEar ? "  (by ear)" : "");
      if (!c.note.empty()) {
        if (c.text) ImGui::SameLine();
        ImGui::TextDisabled("%s", c.note.c_str());
      } else if (!c.text && script) {
        ImGui::TextColored(missing,
                           seconds == 0 ? "empty, no line" : "no line found");
      }
    }
  ImGui::EndTable();
  instructorText(v);
}

// The Lessons tab: the scripts, in the instructor's language.
void ViewerPanel::lessons(Viewer &v) {
  language(v);
  if (v.mixer) {
    ImGui::SameLine();
    if (ImGui::Button("stop")) v.mixer->stop(clipVoice_);
    ImGui::SameLine();
    if (const auto now = v.mixer->position(clipVoice_))
      ImGui::Text("0x%04x: %.1f s", clip_, *now);
    else
      ImGui::TextDisabled("click a line to hear it");
  }
  lessonScript(v);
}

// A lesson's script (LESSRES.RES): its steps, and for each "say" step the
// line it speaks in one of the lesson's three runs. Clicking one plays it.
void ViewerPanel::lessonScript(Viewer &v) {
  const LessonLibrary *lessons = nullptr;
  try {
    lessons = v.catalog->lessons();
  } catch (const std::exception &e) {
    ImGui::TextDisabled("%s", e.what());
    return;
  }
  if (!lessons) {
    ImGui::TextDisabled("%s not found", LessonLibrary::kFile);
    return;
  }
  const InstructorScript *script = v.catalog->instructorScript();
  const StringLibrary *text = nullptr;
  try {
    text = v.catalog->strings(language_);
  } catch (const std::exception &) {
  }
  auto lessonName = [&](int l) {
    char buf[64];
    const std::string name = text ? text->get(kLessonNames, l) : "";
    std::snprintf(buf, sizeof buf, "%2d %.48s", l, name.c_str());
    return std::string(buf);
  };
  // Lessons with only the demonstration's run (the demos) start there.
  auto pickRun = [&](int l) {
    if (script && !script->say(l, 0, 0) &&
        script->say(l, 0, InstructorScript::kSayRuns - 1))
      sayRun_ = InstructorScript::kSayRuns - 1;
  };
  const int count = static_cast<int>(lessons->lessons().size());
  lesson_ = std::clamp(lesson_, 0, count - 1);
  ImGui::SetNextItemWidth(200);
  if (ImGui::BeginCombo("##lesson", lessonName(lesson_).c_str(),
                        ImGuiComboFlags_HeightLarge)) {
    for (int l = 0; l < count; ++l)
      if (ImGui::Selectable(lessonName(l).c_str(), l == lesson_)) {
        lesson_ = l;
        pickRun(l);
      }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (ImGui::ArrowButton("##prevlesson", ImGuiDir_Left) && lesson_ > 0)
    pickRun(--lesson_);
  ImGui::SameLine();
  if (ImGui::ArrowButton("##nextlesson", ImGuiDir_Right) && lesson_ + 1 < count)
    pickRun(++lesson_);
  ImGui::SameLine();
  ImGui::RadioButton("student a", &sayRun_, 0);
  ImGui::SetItemTooltip("The lines the student hears: the game picks a or b "
                        "by the scores in the lesson.");
  ImGui::SameLine();
  ImGui::RadioButton("b", &sayRun_, 1);
  ImGui::SameLine();
  ImGui::RadioButton("demo", &sayRun_, 2);
  ImGui::SetItemTooltip("The lines when the instructor flies.");
  const LessonScript &ls = lessons->lessons()[lesson_];
  ImGui::TextDisabled(
      "%zu steps; climbs to %d m above the highest ground first",
      ls.segments.size(), ls.minAltitude);

  const ImGuiTableFlags flags =
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
  if (!ImGui::BeginTable("##script", 5, flags, ImVec2(560, 400))) return;
  ImGui::TableSetupScrollFreeze(0, 1);
  ImGui::TableSetupColumn("#");
  ImGui::TableSetupColumn("step");
  ImGui::TableSetupColumn("score");
  ImGui::TableSetupColumn("clip");
  ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableHeadersRow();
  for (size_t i = 0; i < ls.segments.size(); ++i) {
    const LessonSegment &g = ls.segments[i];
    const bool say = g.type == uint8_t(SegmentType::Say);
    std::optional<InstructorScript::Spoken> spoken;
    if (say && script && (!g.demoOnly() || sayRun_ == 2))
      spoken = script->say(lesson_, g.line(), sayRun_);
    ImGui::PushID(static_cast<int>(i));
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    char label[24];
    std::snprintf(label, sizeof label, "%2zu", i);
    if (ImGui::Selectable(label, spoken && spoken->clip == clip_,
                          ImGuiSelectableFlags_SpanAllColumns) &&
        spoken)
      playClip(v, spoken->clip);
    ImGui::TableNextColumn();
    ImGui::Text("%2d %s", g.type, segmentName(g.type).c_str());
    ImGui::TableNextColumn();
    if (g.score >= 0) {
      ImGui::Text("%d x %.2g", g.score, g.weightValue());
      const auto d = script ? script->debrief(lesson_, g.score) : std::nullopt;
      if (d && text)
        ImGui::SetItemTooltip("Score item %d; its debrief, if it loses the "
                              "most:\n%s",
                              g.score, text->get(d->table, d->line).c_str());
    }
    ImGui::TableNextColumn();
    if (spoken) ImGui::Text("%04x", spoken->clip);
    ImGui::TableNextColumn();
    switch (SegmentType(g.type)) {
    case SegmentType::Climb:
      ImGui::Text("to %d m above the highest ground", ls.minAltitude);
      break;
    case SegmentType::FlyLevel:
    case SegmentType::Wait:
      ImGui::Text("%.2g s", g.seconds());
      break;
    case SegmentType::DiveForSpeed:
      ImGui::Text("%d mph", g.param);
      break;
    case SegmentType::Say:
      if (spoken) {
        const std::string line =
            text ? text->get(spoken->text.table, spoken->text.line) : "";
        if (line.empty())
          ImGui::TextDisabled("0x%03x #%d (no text)", spoken->text.table,
                              spoken->text.line);
        else
          ImGui::TextWrapped("%s", line.c_str());
      } else if (g.demoOnly() && sayRun_ != 2) {
        ImGui::TextDisabled("line %d, only in the demo", g.line());
      } else {
        ImGui::TextDisabled("line %d, not in this run", g.line());
      }
      break;
    default:
      if (g.param || g.value || g.option)
        ImGui::TextDisabled("param %d, value %.4g%s", g.param, g.seconds(),
                            g.option ? ", option" : "");
      break;
    }
    ImGui::PopID();
  }
  ImGui::EndTable();
}

// The game's text in the same language, to read along: one string table at a
// time, each line with its clip, if it has one.
void ViewerPanel::instructorText(Viewer &v) {
  const StringLibrary *text = nullptr;
  try {
    text = v.catalog->strings(language_);
  } catch (const std::exception &) {
  }
  if (!text || text->ids().empty()) {
    ImGui::TextDisabled("%s not found", StringLibrary::kFile);
    return;
  }
  const InstructorScript *script = v.catalog->instructorScript();
  // A table's label: what it is, if known, else its first line.
  auto label = [&](uint16_t id) {
    std::string what;
    if (id >= kFirstLessonLines && id <= kLastLessonLines) {
      what = "lesson table " + std::to_string(id - kFirstLessonLines + 1);
    } else if (id == kLessonNames) {
      what = "lesson names";
    } else if (id == kFundamentalsDemo) {
      what = "fundamentals demo";
    } else if (id == kInstructorCalls) {
      what = "instructor calls";
    } else if (id == kDebriefs) {
      what = "debriefs";
    } else {
      try {
        what = text->table(id).empty() ? "" : text->table(id).front();
      } catch (const std::exception &) {
      }
    }
    char buf[96];
    std::snprintf(buf, sizeof buf, "0x%04x %.70s", id, what.c_str());
    return std::string(buf);
  };
  ImGui::SeparatorText("Text");
  if (!std::binary_search(text->ids().begin(), text->ids().end(), textTable_))
    textTable_ = text->ids().front();
  ImGui::SetNextItemWidth(280);
  if (ImGui::BeginCombo("##table", label(textTable_).c_str(),
                        ImGuiComboFlags_HeightLarge)) {
    for (uint16_t id : text->ids())
      if (ImGui::Selectable(label(id).c_str(), id == textTable_))
        textTable_ = id;
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (ImGui::ArrowButton("##prevtable", ImGuiDir_Left)) {
    const auto it =
        std::lower_bound(text->ids().begin(), text->ids().end(), textTable_);
    if (it != text->ids().begin()) textTable_ = *(it - 1);
  }
  ImGui::SameLine();
  if (ImGui::ArrowButton("##nexttable", ImGuiDir_Right)) {
    const auto it =
        std::upper_bound(text->ids().begin(), text->ids().end(), textTable_);
    if (it != text->ids().end()) textTable_ = *it;
  }
  std::vector<std::string> lines;
  try {
    lines = text->table(textTable_);
  } catch (const std::exception &e) {
    ImGui::TextDisabled("%s", e.what());
    return;
  }
  const ImGuiTableFlags flags =
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
  if (!ImGui::BeginTable("##lines", 3, flags, ImVec2(0, 260))) return;
  ImGui::TableSetupScrollFreeze(0, 1);
  ImGui::TableSetupColumn("#");
  ImGui::TableSetupColumn("clip");
  ImGui::TableSetupColumn("line", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableHeadersRow();
  const bool scroll = scrollToLine_;
  scrollToLine_ = false;
  const ImVec4 missing(1.f, 0.6f, 0.3f, 1.f);
  for (size_t i = 0; i < lines.size(); ++i) {
    const TextLine here{textTable_, static_cast<uint16_t>(i)};
    const auto clip = script ? script->clipOf(here) : std::nullopt;
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    char label[24];
    std::snprintf(label, sizeof label, "%2zu", i);
    const bool selected = line_ && *line_ == here;
    if (ImGui::Selectable(label, selected,
                          ImGuiSelectableFlags_SpanAllColumns)) {
      line_ = here;
      if (clip) playClip(v, *clip);
    }
    if (selected && scroll) ImGui::SetScrollHereY(0.3f);
    ImGui::TableNextColumn();
    if (clip)
      ImGui::Text("%04x", *clip);
    else if (script && !lines[i].empty())
      ImGui::TextColored(missing, "none");
    ImGui::TableNextColumn();
    if (lines[i].empty())
      ImGui::TextDisabled("(empty)");
    else
      ImGui::TextWrapped("%s", lines[i].c_str());
  }
  ImGui::EndTable();
}

void ViewerPanel::performance(Viewer &v, double renderMs, double frameMs) {
  if (!ImGui::CollapsingHeader("Performance")) return;
  const FrameStats &st = v.renderer.stats();
  ImGui::Text("render %.1f ms   frame %.1f ms (%.0f fps)", renderMs, frameMs,
              frameMs > 0 ? 1000.0 / frameMs : 0.0);
  const size_t n = std::min(frames_, kHistory);
  float peak = 1.f;
  for (size_t i = 0; i < n; ++i) peak = std::max(peak, renderHistory_[i]);
  char overlay[48];
  std::snprintf(overlay, sizeof overlay, "render ms, peak %.0f", peak);
  ImGui::PlotLines("##render", renderHistory_.data(), static_cast<int>(n),
                   static_cast<int>(frames_ % kHistory), overlay, 0.f,
                   peak * 1.1f, ImVec2(300, 50));
  ImGui::Text("%zu triangles drawn", st.triangles);
  if (!v.item().area) return;

  // Tiles per detail level: what the LOD selection and culling did.
  const TerrainArea &area = *v.item().area;
  if (v.settings.render.mirror) {
    const int side = 2 * v.settings.render.mirrorRadius + 1;
    ImGui::Text("%d of %d cells drawn, %d culled", st.tilesDrawn,
                st.windowCells, st.tilesCulled);
    ImGui::Text("window %dx%d around cell %d, %d; filled %d times", side, side,
                st.windowColumn, st.windowRow, st.windowFills);
  } else {
    ImGui::Text("%d of %zu tiles drawn, %d culled", st.tilesDrawn,
                area.tiles.size(), st.tilesCulled);
  }
  if (ImGui::BeginTable("lods", 4,
                        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                            ImGuiTableFlags_SizingFixedFit)) {
    ImGui::TableSetupColumn("level");
    ImGui::TableSetupColumn("grid");
    ImGui::TableSetupColumn("tiles");
    ImGui::TableSetupColumn("triangles per tile");
    ImGui::TableHeadersRow();
    for (size_t lod = 0; lod < area.lodCount(); ++lod) {
      const int samples = 64 / (1 << lod) + 1;
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::Text("L%zu", lod);
      ImGui::TableNextColumn();
      ImGui::Text("%dx%d", samples, samples);
      ImGui::TableNextColumn();
      ImGui::Text("%d", st.tilesPerLod[lod]);
      ImGui::TableNextColumn();
      ImGui::Text("%zu", area.tiles.empty()
                             ? size_t(0)
                             : tileTriangleCount(static_cast<int>(lod),
                                                 area.tiles[0].skirtDepth > 0));
    }
    ImGui::EndTable();
  }
}

void ViewerPanel::rendering(Viewer &v) {
  if (!ImGui::CollapsingHeader("Rendering")) return;
  RenderOptions &r = v.settings.render;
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
  ImGui::SetItemTooltip("The replayed aircraft's, over an area.");

  // Light direction as azimuth / elevation in degrees.
  const glm::vec3 d = glm::normalize(r.lightDirection);
  float azimuth = glm::degrees(std::atan2(d.x, d.z));
  float elevation = glm::degrees(std::asin(std::clamp(d.y, -1.f, 1.f)));
  ImGui::SetNextItemWidth(140);
  bool changed =
      ImGui::SliderFloat("##az", &azimuth, -180.f, 180.f, "light azimuth %.0f");
  ImGui::SameLine();
  ImGui::SetNextItemWidth(140);
  changed |=
      ImGui::SliderFloat("##el", &elevation, -90.f, 90.f, "elevation %.0f");
  if (changed) {
    const float az = glm::radians(azimuth), el = glm::radians(elevation);
    r.lightDirection = {std::cos(el) * std::sin(az), std::sin(el),
                        std::cos(el) * std::cos(az)};
  }
}

void ViewerPanel::camera(Viewer &v) {
  if (!ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  if (const FboView *room = v.fbo()) {
    const FboWalk &w = room->walk;
    // As Blender and glTF's makers have it: metres to the east and north.
    ImGui::Text("at %.1f, %.1f m, heading %03.0f", w.eye().x * kFboUnit,
                w.eye().y * kFboUnit,
                std::fmod(360.f - glm::degrees(w.heading()), 360.f));
    const int target = room->target();
    ImGui::Text("looking at: %s",
                target < 0 ? "-" : fboPlaceName(size_t(target)));
    ImGui::TextDisabled("Up / Down walk, Left / Right turn, drag looks");
    if (ImGui::Button("to the start")) v.resetView();
    ImGui::SameLine();
    if (ImGui::Button("screenshot")) status_ = "wrote " + v.screenshot();
    if (!status_.empty()) {
      ImGui::SameLine();
      ImGui::TextUnformatted(status_.c_str());
    }
    return;
  }
  if (replayShown(v)) {
    struct Mode {
      CameraMode mode;
      const char *name, *tip;
    };
    static constexpr Mode kModes[] = {
        {CameraMode::Orbit, "free orbit",
         "Orbit where you like; panning switches to this."},
        {CameraMode::Follow, "follow", "Orbit around the aircraft."},
        {CameraMode::Chase, "chase", "Behind the aircraft, along its heading."},
        {CameraMode::Cockpit, "cockpit",
         "First person (F): from the pilot's eye, in the\n"
         "cockpit model. Drag to look around, wheel for the\n"
         "field of view, double-click to look ahead again."},
    };
    const CameraMode current = v.cameraMode();
    const bool cockpitModel = !v.replay->cockpitMesh.positions.empty();
    ImGui::SetNextItemWidth(140);
    if (ImGui::BeginCombo("view##cameramode",
                          kModes[static_cast<int>(current)].name)) {
      for (const Mode &m : kModes) {
        const bool off = m.mode == CameraMode::Cockpit && !cockpitModel;
        if (ImGui::Selectable(m.name, m.mode == current,
                              off ? ImGuiSelectableFlags_Disabled : 0))
          v.setCameraMode(m.mode);
        ImGui::SetItemTooltip("%s", m.tip);
      }
      ImGui::EndCombo();
    } else {
      ImGui::SetItemTooltip("%s", kModes[static_cast<int>(current)].tip);
    }
  }

  if (v.inCockpit()) {
    Replay &r = *v.replay;
    ImGui::SetNextItemWidth(140);
    ImGui::SliderFloat("##lookyaw", &r.lookYaw, -180.f, 180.f, "look %+.0f°");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120);
    ImGui::SliderFloat("##lookpitch", &r.lookPitch, -90.f, 90.f, "%+.0f° up");
    ImGui::SameLine();
    if (ImGui::Button("ahead")) r.lookYaw = r.lookPitch = 0;
    ImGui::SetNextItemWidth(140);
    ImGui::SliderFloat("##fov", &r.fov, 20.f, 110.f, "field %.0f°");
    ImGui::SetNextItemWidth(140);
    ImGui::SliderFloat("##headmotion", &r.headMotion, 0.f, 1.f,
                       "head motion %.2f");
    ImGui::SetItemTooltip("Forces push the pilot's head (about 4 cm per g at\n"
                          "1), springing back with some damping.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(140);
    ImGui::SliderFloat("##headlevel", &r.headLevel, 0.f, 1.f,
                       "head level %.2f");
    ImGui::SetItemTooltip("In a bank the head rolls back toward the horizon,\n"
                          "as pilots' heads do (up to 30 degrees).");
  } else {
    OrbitCamera &c = v.camera;
    ImGui::SetNextItemWidth(140);
    ImGui::SliderFloat("##yaw", &c.yaw, -180.f, 540.f, "yaw %.0f");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(140);
    ImGui::SliderFloat("##pitch", &c.pitch, -89.f, 89.f, "pitch %.0f");
    ImGui::SetNextItemWidth(288);
    ImGui::SliderFloat("##distance", &c.distance, c.sceneRadius * 0.002f,
                       c.sceneRadius * 50.f, "distance %.1f m",
                       ImGuiSliderFlags_Logarithmic);
    ImGui::Text("target %.0f, %.0f, %.0f m", c.target.x, c.target.y,
                c.target.z);
    if (const auto alt = v.altimeter()) {
      const float z = c.target.y * v.item().area->gameHeightScale();
      ImGui::Text("altimeter %.0f ft (%.0f m above sea level)", alt->feet(z),
                  alt->metres(z));
      ImGui::SetItemTooltip("What the game's altimeter would show at the "
                            "target:\nthe field elevation (%d ft) on the "
                            "runway.",
                            alt->fieldElevationFeet);
    }
  }
  if (ImGui::Button("reset view")) v.resetView();
  ImGui::SameLine();
  if (ImGui::Button("screenshot")) status_ = "wrote " + v.screenshot();
  if (!status_.empty()) {
    ImGui::SameLine();
    ImGui::TextUnformatted(status_.c_str());
  }
}

// An aircraft shown on its own: deflect its control surfaces by hand, as the
// game would draw them for these control values.
void ViewerPanel::controlSurfaces(Viewer &v) {
  const SceneItem &it = v.item();
  if (!it.rig || it.rig->empty() || !it.aircraft) return;
  ImGui::SeparatorText("Control surfaces");
  auto &c = v.settings.controls;
  bool changed = false;
  changed |= controlSliders(c);
  if (isGlider(*it.aircraft)) {
    ImGui::SetNextItemWidth(220);
    changed |= ImGui::SliderFloat("airbrakes", &v.settings.airbrakes, 0.f, 1.f,
                                  "%.2f");
    ImGui::SetNextItemWidth(220);
    changed |=
        ImGui::SliderFloat("g load", &v.settings.gLoad, -2.f, 5.3f, "%+.1f g");
    ImGui::SetItemTooltip("Bends the wings as the game does: about %.2f deg "
                          "per g at each of the four hinges.",
                          kGameGravity * 167.f / 65536.f / 12.f * 360.f);
  }
  if (ImGui::Button("neutral")) {
    c = {};
    v.settings.airbrakes = 0;
    v.settings.gLoad = 0;
    sweep_ = false;
    changed = true;
  }
  ImGui::SameLine();
  ImGui::Checkbox("sweep", &sweep_);
  ImGui::SetItemTooltip("Move every surface through its range.");
  if (sweep_) {
    sweepTime_ += ImGui::GetIO().DeltaTime;
    const double t = sweepTime_;
    c = {kControlRange[0] * static_cast<float>(std::sin(t * 1.3)),
         kControlRange[1] * static_cast<float>(std::sin(t * 1.9 + 1.0)),
         0.6f * static_cast<float>(std::sin(t * 1.1 + 2.0))};
    v.settings.airbrakes = 0.5f + 0.5f * static_cast<float>(std::sin(t * 0.7));
    v.settings.gLoad = 1.5f + 2.f * static_cast<float>(std::sin(t * 0.9 + 0.5));
    changed = true;
  }
  ImGui::TextDisabled("%zu moving parts", it.rig->joints.size());
  if (changed) v.applyControls();
}

// Flight recordings (RECORD/*): pick one to replay it over its area.
void ViewerPanel::recordings(Viewer &v) {
  if (!v.catalog) return;
  const auto &list = v.catalog->recordings();
  if (list.empty()) {
    ImGui::TextDisabled("no recordings in the game data");
    return;
  }

  const std::string current = v.replay ? v.replay->name : "";
  ImGui::SetNextItemWidth(300);
  if (ImGui::BeginCombo("##recordings",
                        v.replay ? current.c_str() : "(choose a recording)")) {
    for (size_t i = 0; i < list.size(); ++i) {
      const auto &r = list[i];
      char label[128];
      std::snprintf(label, sizeof label, "%-10s %-11s %-18s %4.0f s",
                    r.name.c_str(), sceneryName(r.area),
                    aircraftName(r.aircraft), r.duration);
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::Selectable(label, r.name == current)) {
        try {
          // Recorded tracks leave the defined boundary. Let's mirror the
          // terrain.
          v.settings.render.mirror = true;
          v.startReplay(r.name);
          status_.clear();
        } catch (const std::exception &e) {
          status_ = e.what();
        }
      }
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }
  if (!status_.empty()) ImGui::TextWrapped("%s", status_.c_str());
  if (!v.replay) return;
  Replay &r = *v.replay;
  ImGui::SameLine();
  if (ImGui::Button("stop")) {
    v.stopReplay();
    return;
  }

  if (!v.item().area || v.item().area->index != r.track.area) {
    ImGui::TextDisabled("its area is not shown");
    ImGui::SameLine();
    if (ImGui::Button("show it")) v.startReplay(r.name, r.time);
    return;
  }

  if (ImGui::Button(r.playing ? "pause" : "play")) r.playing = !r.playing;
  ImGui::SameLine();
  if (ImGui::Button("|<")) r.time = r.track.startTime();
  ImGui::SameLine();
  ImGui::SetNextItemWidth(200);
  ImGui::SliderFloat("##time", &r.time, r.track.startTime(), r.track.endTime(),
                     "%.1f s");
  ImGui::SetNextItemWidth(140);
  ImGui::SliderFloat("##speed", &r.speed, 0.1f, 8.f, "speed %.2fx",
                     ImGuiSliderFlags_Logarithmic);
  if (r.cockpit) {
    // The cockpit's instruments; the view itself is under Camera.
    ImGui::BeginDisabled(!r.panel);
    ImGui::Checkbox("needles", &r.needles);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("The instruments' needles, painted into the panel's\n"
                          "texture as the game does, from the recording:\n"
                          "airspeed along the nose, altimeter, vertical\n"
                          "speed (and the Grob's variometer), g, RPM. With\n"
                          "the game bugs fixed, true values; else as the\n"
                          "game reads them.");
    ImGui::SameLine();
    if (ImGui::Button("reset g")) v.resetTelltales();
    ImGui::SetItemTooltip("The g-meter's telltales, red and green, keep the\n"
                          "lowest and highest load: %+.1f to %+.1f g. They\n"
                          "start over with the replay; this resets them now.",
                          r.loadMin, r.loadMax);
    if (r.yawString) {
      ImGui::SameLine();
      ImGui::Checkbox("slip string", &r.showString);
      ImGui::SetItemTooltip(
          "The red string taped to the canopy, blown back by\n"
          "the air there (the aircraft's motion and its\n"
          "turning): slip %+.1f°. 1 segment: a straight\n"
          "line, as the game draws it.",
          r.slip);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(120);
      ImGui::SliderInt("##segments", &r.stringSegments, 1,
                       YawString::kMaxSegments, "%d segments");
    }
  }
  ImGui::Checkbox("track", &r.showTrack);
  ImGui::SetItemTooltip("Amber: flown; white: still to come; the vertical\n"
                        "line drops to the ground under the aircraft.");
  ImGui::SameLine();
  ImGui::Checkbox("aircraft", &r.showAircraft);
  ImGui::SameLine();
  ImGui::Checkbox("animate", &r.animate);
  ImGui::SetItemTooltip("Move the control surfaces as recorded.");
  ImGui::SameLine();
  ImGui::BeginDisabled(!v.mixer);
  ImGui::Checkbox("sound", &r.sound);
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::Checkbox("smoke", &r.smoke);

  {
    const float speed = glm::dot(r.now.velocity, r.now.axes[1]);
    const WindMix w = windMix(r.track.aircraft, speed);
    char engine[256] = "The glider has no engine: only the wind, rising in\n"
                       "pitch with airspeed.\n";
    if (!isGlider(r.track.aircraft)) {
      const EngineMix m = engineMix(r.track.aircraft, r.now.rpm, r.speed);
      std::snprintf(engine, sizeof engine,
                    "The engine: two loops, pitched by the RPM they were\n"
                    "recorded at, fading across a band around 1300 RPM.\n"
                    "At %.0f RPM:\n"
                    "  low loop  %3.0f%% volume, %.2fx speed\n"
                    "  high loop %3.0f%% volume, %.2fx speed\n",
                    r.now.rpm, m.lowGain * 100, m.lowRate, m.highGain * 100,
                    m.highRate);
    }
    ImGui::SetItemTooltip("%sAs the game plays it.\n%s"
                          "The wind, louder with airspeed (full at 300 mph):\n"
                          "  %3.0f%% volume, %.2fx speed at %.0f mph\n"
                          "Volume: in the Sounds tab.",
                          v.mixer ? "" : "(no sound device)\n", engine,
                          w.gain * 100, w.rate, std::abs(speed) * 2.232f);
  }
  if (r.course) {
    ImGui::SameLine();
    ImGui::Checkbox("hoops", &r.showHoops);
    ImGui::SetItemTooltip("The course this ghost flies (%s), drawn as the\n"
                          "game does: six pyramids around each ring; one\n"
                          "of the next hoop's turns white.",
                          HoopCourse::fileName(r.course->number).c_str());
  }

  const RecordingSample &s = r.now;
  const float speed = glm::length(s.velocity);
  ImGui::Text("%s", aircraftName(r.track.aircraft));
  if (r.course) {
    const HoopScore &best = r.course->scores[0];
    const int n = static_cast<int>(r.course->hoops.size());
    ImGui::Text("course %d: hoop %d of %d; best %.1f s by %s", r.course->number,
                std::min(r.nextHoop + 1, n), n, best.splits[3],
                best.pilot.c_str());
  }
  if (r.clearance)
    ImGui::Text("%.0f m above ground, %.0f km/h (%.0f kn), %.0f rpm",
                *r.clearance, speed * 3.6f, speed * 1.94384f, s.rpm);
  else
    ImGui::Text("altitude %.0f m, %.0f km/h (%.0f kn), %.0f rpm", s.position.z,
                speed * 3.6f, speed * 1.94384f, s.rpm);
  if (const auto alt = v.altimeter())
    ImGui::Text("altimeter %.0f ft (%.0f m above sea level)",
                alt->feet(s.position.z), alt->metres(s.position.z));
  ImGui::TextDisabled("elevator %+.2f  aileron %+.2f  rudder %+.2f  "
                      "load %+.1f g",
                      s.controls[0], s.controls[1], s.controls[2],
                      s.load / kGameGravity);
  if (r.track.onAirfieldTiles())
    ImGui::TextColored(ImVec4(1.f, 0.7f, 0.3f, 1.f),
                       "recorded on the 3x3 tiles around the airfield (the\n"
                       "SM file); beyond them its world differs from this");
  else if (!r.matchesArea)
    ImGui::TextColored(ImVec4(1.f, 0.7f, 0.3f, 1.f),
                       "recorded on a %gx%g-tile layout of this area:\n"
                       "it does not meet today's ground",
                       r.track.width / 6.0, r.track.depth / 6.0);
  if (r.leavesArea && !v.settings.render.mirror) {
    ImGui::TextColored(ImVec4(1.f, 0.7f, 0.3f, 1.f),
                       "flies beyond the area's edges");
    ImGui::SameLine();
    if (ImGui::Button("mirror terrain")) v.settings.render.mirror = true;
  }
  lessonDemo(v);
}

// Queues the demo's lines as the replay passes their steps, and says them
// one after another. A jump (seeking) skips the lines in between.
void ViewerPanel::lessonVoice(Viewer &v) {
  if (!v.replay || v.replay->lesson < 0 || !v.catalog) {
    voiceReplay_.clear();
    sayQueue_.clear();
    return;
  }
  const Replay &r = *v.replay;
  if (r.name != voiceReplay_) {
    voiceReplay_ = r.name;
    voiceHeard_ = r.time - 1e-3f;
    sayQueue_.clear();
  }
  const float from = voiceHeard_;
  voiceHeard_ = r.time;
  if (r.time < from || r.time - from > 1.f) {
    sayQueue_.clear();
    return;
  }
  const InstructorScript *script = v.catalog->instructorScript();
  using Kind = fuinstructor::LessonEvent::Kind;
  if (r.playing && demoVoice_ && script)
    for (const auto &e : r.lessonEvents)
      if (e.kind == Kind::Say && e.time > from && e.time <= r.time)
        if (const auto s = script->say(r.lesson, e.line, e.run))
          sayQueue_.push_back(s->clip);
  if (!demoVoice_) sayQueue_.clear();
  if (v.mixer && !sayQueue_.empty() && !v.mixer->playing(clipVoice_)) {
    playClip(v, sayQueue_.front());
    sayQueue_.pop_front();
  }
}

// A lesson's demonstration replaying (DEMO.nn): the step its script is on
// and the instructor's lines so far, as a lesson analyzer follows it (the
// game's, as the game runs it in mode 13, narrates but doesn't grade).
void ViewerPanel::lessonDemo(Viewer &v) {
  Replay &r = *v.replay;
  if (r.lesson < 0) return;
  const LessonLibrary *lessons = nullptr;
  const StringLibrary *text = nullptr;
  try {
    lessons = v.catalog->lessons();
    text = v.catalog->strings(language_);
  } catch (const std::exception &) {
  }
  if (!lessons) return;
  const LessonScript &ls = lessons->lessons()[r.lesson];
  const InstructorScript *script = v.catalog->instructorScript();
  const std::string name = text ? text->get(kLessonNames, r.lesson) : "";
  ImGui::SeparatorText("The instructor's demo");
  ImGui::Text("lesson %d: %s", r.lesson, name.c_str());
  ImGui::SameLine();
  ImGui::BeginDisabled(!v.mixer);
  ImGui::Checkbox("voice", &demoVoice_);
  ImGui::EndDisabled();
  ImGui::SetItemTooltip("Say the instructor's lines as the replay reaches\n"
                        "them, one after another (in the Instructor tab's\n"
                        "language).");
  ImGui::SetNextItemWidth(200);
  if (ImGui::BeginCombo("analyzer", v.analyzer.c_str())) {
    for (const auto &info : v.analyzers.analyzers())
      if (ImGui::Selectable(info.name.c_str(), info.id == v.analyzer)) {
        v.analyzer = info.id;
        v.analyzeLesson(r);
      } else if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", info.description.c_str());
      }
    ImGui::EndCombo();
  }

  // The script's steps and the lines said, in time order.
  using Kind = fuinstructor::LessonEvent::Kind;
  using Status = fuinstructor::LessonProgress::Status;
  std::vector<const fuinstructor::LessonEvent *> events, said;
  for (const auto &e : r.lessonEvents)
    if (e.kind == Kind::Step) events.push_back(&e);
  if (events.empty()) return;
  size_t now = 0;
  while (now + 1 < events.size() && events[now + 1]->time <= r.time) ++now;
  const int step = events[now]->step;
  const bool last = now + 1 == events.size();
  if (step < int(ls.segments.size())) {
    const LessonSegment &g = ls.segments[step];
    ImGui::Text("step %d of %zu: %s", step, ls.segments.size(),
                segmentName(g.type).c_str());
    if (g.type == 10 || g.type == 13)
      ImGui::SameLine(), ImGui::TextDisabled("checkpoint %d", g.param);
  }
  if (last && r.lessonEnd.status == Status::Unsupported &&
      r.lessonEnd.step < int(ls.segments.size()))
    ImGui::TextColored(ImVec4(1.f, 0.7f, 0.3f, 1.f),
                       "it stops here: type %d isn't followed yet",
                       ls.segments[r.lessonEnd.step].type);
  else if (last && r.lessonEnd.status == Status::Ended)
    ImGui::TextDisabled("the debrief: the game doesn't grade its demos");
  if (events[now]->guessed)
    ImGui::TextDisabled("(the last step ended by a guessed rule)");

  // The lines so far, the latest last; click to hear one again.
  for (const auto &e : r.lessonEvents)
    if (e.kind == Kind::Say && e.time <= r.time) said.push_back(&e);
  const size_t first = said.size() > 4 ? said.size() - 4 : 0;
  for (size_t i = first; i < said.size(); ++i) {
    const auto &e = *said[i];
    const auto s = script ? script->say(r.lesson, e.line, e.run) : std::nullopt;
    std::string line = s && text ? text->get(s->text.table, s->text.line) : "";
    if (line.empty()) line = "(no text)";
    char label[48];
    std::snprintf(label, sizeof label, "%5.1f s##said%zu", e.time, i);
    ImGui::PushID(static_cast<int>(i));
    if (ImGui::Selectable(label, s && s->clip == clip_,
                          ImGuiSelectableFlags_None, ImVec2(50, 0)) &&
        s)
      playClip(v, s->clip);
    ImGui::SameLine();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 440);
    ImGui::TextUnformatted(line.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopID();
  }

  if (ImGui::TreeNode("the steps' times")) {
    for (size_t i = 0; i < events.size(); ++i) {
      const auto &e = *events[i];
      const int t =
          e.step < int(ls.segments.size()) ? ls.segments[e.step].type : -1;
      ImGui::TextColored(i == now ? ImVec4(1.f, 0.85f, 0.4f, 1.f)
                                  : ImVec4(0.8f, 0.8f, 0.8f, 1.f),
                         "%6.2f s  step %2d  %s%s", e.time, e.step,
                         t >= 0 ? segmentName(uint8_t(t)).c_str() : "end",
                         e.guessed ? "  (guessed)" : "");
    }
    ImGui::TreePop();
  }
}

void ViewerPanel::terrain(Viewer &v) {
  if (!ImGui::CollapsingHeader("Terrain")) return;
  RenderOptions &r = v.settings.render;
  TerrainOptions &t = v.settings.terrain;
  bool rebuild = false;

  if (v.item().area) {
    // Per frame: no rebuild needed.
    ImGui::Checkbox("frustum culling", &r.culling);
    ImGui::SameLine();
    ImGui::Checkbox("backface culling", &r.backfaceCulling);
    ImGui::SameLine();
    ImGui::Checkbox("tint levels", &r.showLods);
    ImGui::Checkbox("draw by tiles", &r.tiled);
    ImGui::SetItemTooltip("Each processor core draws whole tiles of the "
                          "picture.\nOff: one triangle after the other. Both "
                          "give the same picture.");
    ImGui::BeginDisabled(!r.lighting);
    ImGui::Checkbox("smooth shading", &r.smoothTerrain);
    ImGui::EndDisabled();
    ImGui::SetNextItemWidth(288);
    ImGui::SliderFloat("##lodDistance", &r.lodDistance, 0.05f, 16.f,
                       "full detail within %.2f tiles",
                       ImGuiSliderFlags_Logarithmic);
    ImGui::Checkbox("mirror beyond edges", &r.mirror);
    ImGui::SetItemTooltip("As the game does: the area continues reflected,\n"
                          "drawn in a window of cells that follows the\n"
                          "orbit point (right-drag to pan). M toggles.");
    if (r.mirror) {
      ImGui::SameLine();
      ImGui::Checkbox("tint copies", &r.showMirrors);
      ImGui::SameLine();
      ImGui::Checkbox("haze", &r.haze);
      ImGui::SetItemTooltip("Fades the ground into the horizon before the\n"
                            "window ends, so its edge does not show.");
      ImGui::SetNextItemWidth(288);
      ImGui::SliderInt("##mirrorRadius", &r.mirrorRadius, 1, 16,
                       "window: %d cells each side");
    }

    if (!v.item().isTerrain()) return; // a custom area is as it is
    // These change the meshes: rebuilt when the control is released.
    ImGui::SetNextItemWidth(140);
    ImGui::SliderInt("##levels", &t.lodCount, 1, Scenery::kMaxAreaLods,
                     "%d detail levels");
    rebuild |= ImGui::IsItemDeactivatedAfterEdit();
    ImGui::SameLine();
    rebuild |= ImGui::Checkbox("skirts", &t.skirts);
  } else {
    ImGui::SetNextItemWidth(288);
    ImGui::SliderInt("##lod", &t.lod, 0, Scenery::kLods - 1, "level %d");
    rebuild |= ImGui::IsItemDeactivatedAfterEdit();
  }
  ImGui::SetNextItemWidth(140);
  ImGui::DragFloat("##tileSize", &t.tileSize, 8.f, 64.f, 16384.f,
                   "tile %.0f m");
  rebuild |= ImGui::IsItemDeactivatedAfterEdit();
  ImGui::SameLine();
  // Height step: the game's (the area's height unit at this tile size), or
  // set by hand.
  bool gameHeight = t.heightScale == 0.f;
  const float step = v.item().area ? v.item().area->heightStep : 0.f;
  if (gameHeight) {
    if (step > 0)
      ImGui::Text("height step %.2f m", step);
    else
      ImGui::TextUnformatted("height step: game's");
  } else {
    ImGui::SetNextItemWidth(140);
    ImGui::DragFloat("##heightScale", &t.heightScale, 0.05f, 0.01f, 64.f,
                     "height step %.2f m");
    rebuild |= ImGui::IsItemDeactivatedAfterEdit();
  }
  if (ImGui::Checkbox("game's height step", &gameHeight)) {
    t.heightScale = gameHeight ? 0.f : (step > 0 ? step : 4.f);
    rebuild = true;
  }
  ImGui::SetItemTooltip("A height step is s texels (3 m each in the game),\n"
                        "s from the area's header: 1.0 to 2.0.");
  ImGui::SameLine();
  if (ImGui::Button("game scale")) {
    t.tileSize = TerrainOptions::kGameTileSize;
    t.heightScale = 0.f;
    rebuild = true;
  }
  ImGui::SetItemTooltip("768 m tiles (3 m per texel), as in FLIGHT.EXE.");
  if (rebuild) v.rebuildTerrain();
}

} // namespace fu::viewer

namespace fu::viewer {

// The bugs found in the game, and whether fuview fixes them.
void ViewerPanel::gameBugs(Viewer &v) {
#ifdef FUVIEW_HAS_FIXES
  if (!ImGui::CollapsingHeader("Game bugs")) return;
  ImGui::Checkbox("fix game bugs", &v.settings.fixes);
  ImGui::SetItemTooltip("Off: show the game's data exactly as it ships.");
  for (const fixes::GameBug &b : fixes::knownBugs()) {
    ImGui::BulletText("%s", b.title);
    if (ImGui::BeginItemTooltip()) {
      ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.f);
      ImGui::TextUnformatted(b.details);
      if (b.fix) {
        ImGui::Separator();
        ImGui::TextUnformatted(b.fix);
      }
      ImGui::PopTextWrapPos();
      ImGui::EndTooltip();
    }
    ImGui::SameLine();
    if (!b.fix)
      ImGui::TextDisabled("(documented)");
    else if (v.settings.fixes)
      ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1.f), "(fixed)");
    else
      ImGui::TextColored(ImVec4(1.f, 0.7f, 0.3f, 1.f), "(not fixed)");
  }
#else
  (void)v;
#endif
}

} // namespace fu::viewer
