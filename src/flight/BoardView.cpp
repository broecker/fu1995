#include "BoardView.h"

#include <algorithm>

#include <imgui.h>

namespace fuview {

void BoardView::reset() {
  if (texture_) SDL_DestroyTexture(texture_);
  texture_ = nullptr;
  drawn_ = -1;
  at_ = {};
}

bool BoardView::on(const BoardSign &sign, float x, float y) const {
  return at_.w > 0 && at_.h > 0 &&
         sign.contains((x - at_.x) / at_.w, (y - at_.y) / at_.h);
}

BoardView::Action BoardView::event(BriefingPlayer &b, const SDL_Event &e,
                                   bool &used) {
  used = true;
  switch (e.type) {
  case SDL_KEYDOWN:
    switch (e.key.keysym.sym) {
    case SDLK_SPACE:
    case SDLK_RIGHT:
      b.next();
      break;
    case SDLK_LEFT:
    case SDLK_BACKSPACE:
      b.back();
      break;
    case SDLK_t:
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
      if (!e.key.repeat) return Action::Fly; // not the T that opened it, held
      break;
    case SDLK_ESCAPE:
      if (!e.key.repeat) return Action::Back;
      break;
    default:
      break;
    }
    return Action::None;
  case SDL_CONTROLLERBUTTONDOWN:
    switch (e.cbutton.button) {
    case SDL_CONTROLLER_BUTTON_A:
      // Reads on, and at the end goes on.
      if (b.atEnd()) return Action::Fly;
      b.next();
      break;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
      b.next();
      break;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
      b.back();
      break;
    case SDL_CONTROLLER_BUTTON_START:
      return Action::Fly;
    case SDL_CONTROLLER_BUTTON_B:
      return Action::Back;
    default:
      break;
    }
    return Action::None;
  case SDL_MOUSEBUTTONDOWN:
    if (e.button.button != SDL_BUTTON_LEFT || ImGui::GetIO().WantCaptureMouse)
      return Action::None;
    if (on(kFlySign, float(e.button.x), float(e.button.y))) return Action::Fly;
    if (on(kFboSign, float(e.button.x), float(e.button.y))) return Action::Menu;
    b.next();
    return Action::None;
  case SDL_MOUSEMOTION:
  case SDL_MOUSEWHEEL:
    return Action::None;
  default:
    used = false;
    return Action::None;
  }
}

BoardView::Action BoardView::build(BriefingPlayer &b, const char *back,
                                   bool &briefingFirst) {
  const Movie &m = b.movie();
  if (!texture_) {
    texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32,
                                 SDL_TEXTUREACCESS_STATIC, m.width, m.height);
    if (texture_) SDL_SetTextureScaleMode(texture_, SDL_ScaleModeLinear);
    drawn_ = -1;
  }
  const int step = b.step();
  if (texture_ && drawn_ != step) {
    const Image rgba = toRgba(m.frames[step].image, m.palette);
    SDL_UpdateTexture(texture_, nullptr, rgba.rgba.data(), rgba.width * 4);
    drawn_ = step;
  }

  // As large as fits above the buttons.
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float bar = ImGui::GetFrameHeight() + 20;
  const float w = display.x, h = std::max(display.y - bar, 1.f);
  const float scale = std::min(w / m.width, h / m.height);
  const ImVec2 size(m.width * scale, m.height * scale);
  const ImVec2 at((w - size.x) / 2, (h - size.y) / 2);
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  draw->AddRectFilled({0, 0}, display, IM_COL32(20, 20, 20, 255));
  if (texture_)
    draw->AddImage(reinterpret_cast<ImTextureID>(texture_), at,
                   {at.x + size.x, at.y + size.y});
  at_ = {at.x, at.y, size.x, size.y};
  // The signs light up under the pointer.
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  for (const BoardSign &sign : {kFlySign, kFboSign})
    if (!ImGui::GetIO().WantCaptureMouse && on(sign, mouse.x, mouse.y)) {
      draw->AddRect({at.x + sign.left * size.x, at.y + sign.top * size.y},
                    {at.x + sign.right * size.x, at.y + sign.bottom * size.y},
                    IM_COL32(255, 220, 90, 255), 0, 0, 2.f);
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

  // The buttons, in the middle below it.
  Action action = Action::None;
  ImGui::SetNextWindowPos(ImVec2(display.x / 2, display.y), ImGuiCond_Always,
                          ImVec2(0.5f, 1.f));
  ImGui::SetNextWindowBgAlpha(0.f);
  if (ImGui::Begin("##briefing", nullptr,
                   ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                       ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_NoNav |
                       ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::BeginDisabled(b.step() == 0);
    if (ImGui::ArrowButton("##back", ImGuiDir_Left)) b.back();
    ImGui::EndDisabled();
    ImGui::SameLine();
    // As wide with either label, so that the row stays put.
    const float wide = ImGui::CalcTextSize("next board (Space)").x +
                       2 * ImGui::GetStyle().FramePadding.x;
    ImGui::BeginDisabled(b.atEnd());
    if (ImGui::Button(b.waits() ? "next board (Space)###next"
                                : "next (Space)###next",
                      ImVec2(wide, 0)))
      b.next();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("start the lesson (T)")) action = Action::Fly;
    ImGui::SameLine();
    if (ImGui::Button(back)) action = Action::Back;
    ImGui::SameLine();
    ImGui::Checkbox("whiteboard first", &briefingFirst);
    ImGui::SetItemTooltip("Show a lesson's whiteboard the first time you "
                          "start it.");
    ImGui::SameLine();
    if (b.boards() > 1)
      ImGui::TextDisabled("board %d of %d", b.board() + 1, b.boards());
    else
      ImGui::TextDisabled("step %d of %d", b.step() + 1, b.steps());
  }
  ImGui::End();
  return action;
}

} // namespace fuview
