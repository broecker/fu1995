#pragma once
// One of the game's selection screens (FuLayout.h) in the window: its picture
// and its buttons, for the mouse, the keys and a gamepad.

#include <string>
#include <vector>

#include <SDL.h>

#include "fu/FuLayout.h"

namespace fu {

class LayoutView {
public:
  explicit LayoutView(SDL_Renderer *renderer) : renderer_(renderer) {}
  ~LayoutView() { reset(); }
  LayoutView(const LayoutView &) = delete;
  LayoutView &operator=(const LayoutView &) = delete;

  // What a button is besides its picture, for each of the layout's.
  struct Note {
    std::string label = {}; // written on it, if its picture doesn't
    std::string tip = {};   // shown under the pointer
    bool enabled = true;
    bool chosen = false; // what is picked already: its look for that
    Image beside = {};   // drawn beside it: its name on the map
    Image mark = {};     // drawn outside its top right corner
  };
  // Shows a layout. The button that `focus` counts to is the one Enter takes.
  void show(Layout layout, std::vector<Note> notes, int focus);
  void reset(); // shows none
  bool shown() const { return !layout_.buttons.empty(); }
  const Layout &layout() const { return layout_; }

  // Enter, the arrows, the gamepad's cross and A, and clicks. The button that
  // was pressed, or -1.
  int event(const SDL_Event &e);
  // Draws it above the lowest `bar` pixels, inside an ImGui frame.
  void build(float bar);

private:
  int at(float x, float y) const; // the button there in the window, or -1
  bool usable(int button) const;
  void move(int dx, int dy); // the focus, to the next button that way
  SDL_Texture *texture(const Image &img);

  SDL_Renderer *renderer_;
  Layout layout_;
  std::vector<Note> notes_;
  SDL_Texture *picture_ = nullptr;
  struct Looks {
    SDL_Texture *up, *down, *chosen, *beside, *mark; // may be null
  };
  std::vector<Looks> looks_;
  int focus_ = -1;
  int pressed_ = -1;    // the mouse button went down on it
  bool pointer_ = true; // the mouse was used last: no mark on the focus
  SDL_FRect place_{};   // where the picture is in the window
};

} // namespace fu
