#include "LayoutView.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <utility>

#include <imgui.h>

namespace fu {

void LayoutView::reset() {
  if (picture_) SDL_DestroyTexture(picture_);
  for (const Looks &l : looks_)
    for (SDL_Texture *t : {l.up, l.down, l.chosen})
      if (t) SDL_DestroyTexture(t);
  picture_ = nullptr;
  looks_.clear();
  layout_ = {};
  notes_.clear();
  focus_ = pressed_ = -1;
  place_ = {};
}

SDL_Texture *LayoutView::texture(const Image &img) {
  if (img.width <= 0 || img.height <= 0) return nullptr;
  SDL_Texture *t =
      SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32,
                        SDL_TEXTUREACCESS_STATIC, img.width, img.height);
  if (!t) return nullptr;
  SDL_UpdateTexture(t, nullptr, img.rgba.data(), img.width * 4);
  SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
  SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
  return t;
}

void LayoutView::show(Layout layout, std::vector<Note> notes, int focus) {
  reset();
  layout_ = std::move(layout);
  notes_ = std::move(notes);
  notes_.resize(layout_.buttons.size());
  picture_ = texture(layout_.picture);
  for (const LayoutButton &b : layout_.buttons)
    looks_.push_back({texture(b.up), texture(b.down), texture(b.chosen)});
  focus_ = focus;
}

bool LayoutView::usable(int button) const {
  return button >= 0 && button < static_cast<int>(notes_.size()) &&
         notes_[button].enabled && !notes_[button].chosen &&
         layout_.buttons[button].action.kind != LayoutAction::Kind::None;
}

int LayoutView::at(float x, float y) const {
  if (place_.w <= 0 || place_.h <= 0) return -1;
  x = (x - place_.x) / place_.w * layout_.picture.width;
  y = (y - place_.y) / place_.h * layout_.picture.height;
  // The last is on top.
  for (int i = static_cast<int>(layout_.buttons.size()) - 1; i >= 0; --i) {
    const LayoutButton &b = layout_.buttons[i];
    if (x >= b.left && x < b.right && y >= b.top && y < b.bottom) return i;
  }
  return -1;
}

void LayoutView::move(int dx, int dy) {
  pointer_ = false;
  if (focus_ < 0 || focus_ >= static_cast<int>(layout_.buttons.size())) return;
  const LayoutButton &from = layout_.buttons[focus_];
  int best = -1;
  float least = 0;
  for (int i = 0; i < static_cast<int>(layout_.buttons.size()); ++i) {
    if (i == focus_ || !usable(i)) continue;
    const LayoutButton &to = layout_.buttons[i];
    const float x = (to.left + to.right - from.left - from.right) * 0.5f,
                y = (to.top + to.bottom - from.top - from.bottom) * 0.5f;
    const float ahead = x * dx + y * dy, aside = std::abs(x * dy + y * dx);
    if (ahead < 8) continue;
    const float far = ahead + 2 * aside; // rather straight on
    if (best < 0 || far < least) best = i, least = far;
  }
  if (best >= 0) focus_ = best;
}

int LayoutView::event(const SDL_Event &e) {
  const auto take = [&](int button) { return usable(button) ? button : -1; };
  switch (e.type) {
  case SDL_KEYDOWN:
    switch (e.key.keysym.sym) {
    case SDLK_LEFT:
      move(-1, 0);
      break;
    case SDLK_RIGHT:
      move(1, 0);
      break;
    case SDLK_UP:
      move(0, -1);
      break;
    case SDLK_DOWN:
      move(0, 1);
      break;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_SPACE:
      if (!e.key.repeat) return take(focus_);
      break;
    default:
      break;
    }
    return -1;
  case SDL_CONTROLLERBUTTONDOWN:
    switch (e.cbutton.button) {
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
      move(-1, 0);
      break;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
      move(1, 0);
      break;
    case SDL_CONTROLLER_BUTTON_DPAD_UP:
      move(0, -1);
      break;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
      move(0, 1);
      break;
    case SDL_CONTROLLER_BUTTON_A:
    case SDL_CONTROLLER_BUTTON_START:
      return take(focus_);
    default:
      break;
    }
    return -1;
  case SDL_MOUSEMOTION:
    pointer_ = true;
    return -1;
  case SDL_MOUSEBUTTONDOWN:
    if (e.button.button == SDL_BUTTON_LEFT && !ImGui::GetIO().WantCaptureMouse)
      pressed_ = take(at(float(e.button.x), float(e.button.y)));
    return -1;
  case SDL_MOUSEBUTTONUP: {
    if (e.button.button != SDL_BUTTON_LEFT) return -1;
    const int button = std::exchange(pressed_, -1);
    return button >= 0 && button == at(float(e.button.x), float(e.button.y))
               ? button
               : -1;
  }
  default:
    return -1;
  }
}

void LayoutView::build(float bar) {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  draw->AddRectFilled({0, 0}, display, IM_COL32(20, 20, 20, 255));
  if (!shown()) return;
  // As large as fits, with its pixels square.
  const float wide = float(layout_.picture.width),
              high = float(layout_.picture.height),
              room = std::max(display.y - bar, 1.f);
  const float scale = std::min(display.x / wide, room / high);
  place_ = {(display.x - wide * scale) / 2, (room - high * scale) / 2,
            wide * scale, high * scale};
  const auto put = [&](SDL_Texture *t, int left, int top) {
    int w = 0, h = 0;
    if (!t || SDL_QueryTexture(t, nullptr, nullptr, &w, &h) != 0) return;
    const ImVec2 a(place_.x + left * scale, place_.y + top * scale);
    draw->AddImage(reinterpret_cast<ImTextureID>(t), a,
                   {a.x + w * scale, a.y + h * scale});
  };
  put(picture_, 0, 0);
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const int under = ImGui::GetIO().WantCaptureMouse ? -1 : at(mouse.x, mouse.y);
  for (int i = 0; i < static_cast<int>(layout_.buttons.size()); ++i) {
    const LayoutButton &b = layout_.buttons[i];
    const Note &note = notes_[i];
    const bool down = i == pressed_ && i == under;
    const Looks &looks = looks_[i];
    put(note.chosen && looks.chosen ? looks.chosen
        : down && looks.down        ? looks.down
                                    : looks.up,
        b.left, b.top);
    const ImVec2 a(place_.x + b.left * scale, place_.y + b.top * scale),
        z(place_.x + b.right * scale, place_.y + b.bottom * scale);
    if (!note.label.empty()) {
      const float size = 17 * scale, across = z.x - a.x - 12 * scale;
      const ImVec2 text = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, across,
                                                          note.label.c_str());
      draw->AddText(ImGui::GetFont(), size,
                    {(a.x + z.x - text.x) / 2, (a.y + z.y - text.y) / 2},
                    note.enabled ? IM_COL32(30, 50, 130, 255)
                                 : IM_COL32(30, 50, 130, 90),
                    note.label.c_str(), nullptr, across);
    }
    if (!note.beside.empty()) { // on the right, if there is room
      const float size = 20 * scale, gap = 3 * scale;
      const ImVec2 text = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.f,
                                                          note.beside.c_str());
      const float y = (a.y + z.y - text.y) / 2,
                  x = z.x + gap + text.x < place_.x + place_.w
                          ? z.x + gap
                          : a.x - gap - text.x;
      const float off = std::max(1.f, scale);
      for (const ImVec2 d : {ImVec2(-off, 0), ImVec2(off, 0), ImVec2(0, -off),
                             ImVec2(0, off)}) // the map has names of its own
        draw->AddText(ImGui::GetFont(), size, {x + d.x, y + d.y},
                      IM_COL32(245, 240, 215, 150), note.beside.c_str());
      draw->AddText(ImGui::GetFont(), size, {x, y}, IM_COL32(170, 10, 20, 255),
                    note.beside.c_str());
    }
    if (i == focus_ && !pointer_)
      draw->AddRect({a.x - 3, a.y - 3}, {z.x + 3, z.y + 3},
                    IM_COL32(255, 190, 40, 220), 4.f, 3.f, 0);
  }
  if (under < 0) return;
  if (usable(under)) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  if (!notes_[under].tip.empty())
    ImGui::SetTooltip("%s", notes_[under].tip.c_str());
}

} // namespace fu
