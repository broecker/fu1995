#pragma once
// The graphics page's preview: a flight's picture from a camera that circles
// the airplane, drawn with the settings as they are, and how fast that goes.

#include <SDL.h>

#include "fu/Mesh.h"

namespace fu {

// A picture that changes every frame, and may change its size.
class PictureTexture {
public:
  PictureTexture() = default;
  ~PictureTexture() { reset(); }
  PictureTexture(const PictureTexture &) = delete;
  PictureTexture &operator=(const PictureTexture &) = delete;

  void update(SDL_Renderer *renderer, const Image &image);
  void reset(); // before its renderer goes
  SDL_Texture *get() const { return texture_; }

private:
  SDL_Texture *texture_ = nullptr;
  int width_ = 0, height_ = 0;
};

// Over the whole window, on Dear ImGui's list behind its windows: a picture as
// large as there is room for, on black, and a line of text at the bottom.
void drawBackdrop(SDL_Texture *picture);
void drawBottomLine(const char *text);

// Frames per second, now and on average since the last restart().
class FrameRate {
public:
  void restart() { *this = {}; }
  // `seconds` since the last frame, of which its picture took `drawMs`.
  void add(double seconds, double drawMs);
  // 0 until there are some.
  double now() const { return now_; }
  double average() const { return time_ > 0 ? frames_ / time_ : 0; }
  double drawMs() const { return drawMs_; }

private:
  int skip_ = 3;                    // loading, or still the old settings
  double time_ = 0;                 // seconds
  long frames_ = 0;                 // in them
  double lately_ = 0, drawing_ = 0; // since the numbers changed: s, ms
  int late_ = 0;                    // and frames
  double now_ = 0, drawMs_ = 0;
};

// The picture as large as the ImGui window has room for, and the rate below.
void showPreview(SDL_Texture *picture, const FrameRate &rate);

} // namespace fu
