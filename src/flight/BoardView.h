#pragma once
// A lesson's whiteboard over the whole window, with a row of buttons beneath
// it: shown from the menu before the flight is loaded, and over a flight.

#include <SDL.h>

#include "fuview/FuBriefing.h"

namespace fuview {

class BoardView {
public:
  // What the reader wants, if anything but reading on.
  enum class Action {
    None,
    Fly,  // T, Enter, the board's FLY sign: into the lesson
    Back, // Esc: to where the board was opened
    Menu, // the board's FBO sign
  };

  explicit BoardView(SDL_Renderer *renderer) : renderer_(renderer) {}
  ~BoardView() { reset(); }
  BoardView(const BoardView &) = delete;
  BoardView &operator=(const BoardView &) = delete;

  // Its keys, buttons and clicks. Every key and mouse event is the board's
  // while it shows; `used` says whether this was one.
  Action event(BriefingPlayer &b, const SDL_Event &e, bool &used);
  // Draws it, inside an ImGui frame. `back` names where Back goes;
  // `briefingFirst` is the setting, for its box.
  Action build(BriefingPlayer &b, const char *back, bool &briefingFirst);
  // The board was put away: the next is another one.
  void reset();

private:
  bool on(const BoardSign &sign, float x, float y) const; // in the window

  SDL_Renderer *renderer_;
  // The step in the texture, remade for each one shown.
  SDL_Texture *texture_ = nullptr;
  int drawn_ = -1;
  SDL_FRect at_{}; // where it is in the window
};

} // namespace fuview
