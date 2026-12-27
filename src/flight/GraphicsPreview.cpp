#include "GraphicsPreview.h"

#include <algorithm>

#include <imgui.h>

namespace fuview {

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

} // namespace fuview
