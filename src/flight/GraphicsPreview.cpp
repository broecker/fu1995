#include "GraphicsPreview.h"

#include <algorithm>

#include <imgui.h>

namespace fu {

void PictureTexture::update(SDL_Renderer *renderer, const Image &image) {
  if (!texture_ || width_ != image.width || height_ != image.height) {
    reset();
    texture_ = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                 SDL_TEXTUREACCESS_STREAMING, image.width,
                                 image.height);
    width_ = image.width;
    height_ = image.height;
  }
  if (texture_)
    SDL_UpdateTexture(texture_, nullptr, image.rgba.data(), image.width * 4);
}

void PictureTexture::reset() {
  if (texture_) SDL_DestroyTexture(texture_);
  texture_ = nullptr;
}

void drawBackdrop(SDL_Texture *picture) {
  int w = 0, h = 0;
  if (!picture || SDL_QueryTexture(picture, nullptr, nullptr, &w, &h) != 0)
    return;
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  const float scale = std::min(display.x / float(w), display.y / float(h));
  const ImVec2 size(float(w) * scale, float(h) * scale),
      at((display.x - size.x) * 0.5f, (display.y - size.y) * 0.5f);
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  draw->AddRectFilled({0, 0}, display, IM_COL32_BLACK);
  draw->AddImage(reinterpret_cast<ImTextureID>(picture), at,
                 {at.x + size.x, at.y + size.y});
}

void drawBottomLine(const char *text) {
  constexpr float kAbove = 20.f; // pixels to the window's edge
  const ImVec2 display = ImGui::GetIO().DisplaySize,
               size = ImGui::CalcTextSize(text),
               at((display.x - size.x) * 0.5f, display.y - kAbove - size.y);
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  draw->AddRectFilled({at.x - 12, at.y - 5},
                      {at.x + size.x + 12, at.y + size.y + 5},
                      IM_COL32(0, 0, 0, 150), 4.f);
  draw->AddText(at, IM_COL32_WHITE, text);
}

void FrameRate::add(double seconds, double drawMs) {
  if (skip_ > 0) {
    --skip_;
    return;
  }
  time_ += seconds;
  ++frames_;
  lately_ += seconds;
  drawing_ += drawMs;
  ++late_;
  if (lately_ < 0.25) return; // slowly enough to read
  now_ = late_ / lately_;
  drawMs_ = drawing_ / late_;
  lately_ = drawing_ = 0;
  late_ = 0;
}

void showPreview(SDL_Texture *picture, const FrameRate &rate) {
  int w = 0, h = 0;
  if (!picture || SDL_QueryTexture(picture, nullptr, nullptr, &w, &h) != 0)
    return;
  const ImVec2 room = ImGui::GetContentRegionAvail();
  const float text = 2 * ImGui::GetTextLineHeightWithSpacing();
  const float fit =
      std::max(0.05f, std::min(room.x / float(w), (room.y - text) / float(h)));
  ImGui::Image(reinterpret_cast<ImTextureID>(picture),
               {float(w) * fit, float(h) * fit});
  if (rate.now() <= 0) {
    ImGui::TextDisabled("measuring...");
    return;
  }
  ImGui::Text("%.0f fps now, %.0f on average", rate.now(), rate.average());
  ImGui::SetItemTooltip("Of the whole program, since the last change here. "
                        "Your screen's own rate is the most it shows.");
  ImGui::TextDisabled("drawing the picture takes %.1f ms", rate.drawMs());
}

} // namespace fu
