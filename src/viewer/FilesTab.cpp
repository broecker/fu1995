#include "FilesTab.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <exception>

#include <imgui.h>

#include "GameCatalog.h"

namespace fu::viewer {

PanelPicture::~PanelPicture() { clear(); }

void PanelPicture::clear() {
  if (texture_) SDL_DestroyTexture(texture_);
  texture_ = nullptr;
}

void PanelPicture::set(SDL_Renderer *renderer, const Image &image) {
  if (image.width != width_ || image.height != height_) clear();
  if (!texture_) {
    texture_ = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                 SDL_TEXTUREACCESS_STREAMING, image.width,
                                 image.height);
    if (!texture_) return;
    SDL_SetTextureBlendMode(texture_, SDL_BLENDMODE_BLEND);
    width_ = image.width;
    height_ = image.height;
  }
  SDL_UpdateTexture(texture_, nullptr, image.rgba.data(), image.width * 4);
}

void PanelPicture::drawBesidePanel() const {
  if (!texture_) return;
  const ImVec2 view = ImGui::GetMainViewport()->Size;
  const float margin = 12;
  float left = ImGui::GetWindowPos().x + ImGui::GetWindowSize().x + margin;
  if (view.x - left < 240) left = margin;
  const float w = view.x - left - margin, h = view.y - 2 * margin;
  if (w <= 0 || h <= 0) return;
  // Small ones no more than four times, with their pixels to see.
  const float scale = std::min({w / float(width_), h / float(height_), 4.f});
  SDL_SetTextureScaleMode(texture_, width_ < 320 ? SDL_ScaleModeNearest
                                                 : SDL_ScaleModeLinear);
  const ImVec2 size{float(width_) * scale, float(height_) * scale};
  const ImVec2 at{left + (w - size.x) / 2, margin + (h - size.y) / 2};
  ImDrawList *draw = ImGui::GetBackgroundDrawList();
  draw->AddRectFilled({0, 0}, view, IM_COL32(0, 0, 0, 190));
  draw->AddImage(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(texture_)),
                 at, {at.x + size.x, at.y + size.y});
}

void FilesTab::listFiles(const GameFiles &files) {
  for (const std::string &path : files.paths()) {
    File f;
    f.path = path;
    // With its folder: three languages have the same names.
    auto slash = path.find_last_of("/\\");
    if (slash != std::string::npos && slash > 0)
      slash = path.find_last_of("/\\", slash - 1);
    f.label = slash == std::string::npos ? path : path.substr(slash + 1);
    try {
      f.info = fileInfo(path, files.head(path, 512));
    } catch (const std::exception &e) {
      f.info = {FileKind::Unknown, e.what()};
    }
    if (f.info.kind != FileKind::Known) files_.push_back(std::move(f));
  }
}

void FilesTab::open(const GameFiles &files, size_t file) {
  file_ = file;
  contents_.reset();
  only_.reset();
  at_.reset();
  movie_.reset();
  sound_.reset();
  text_.clear();
  problem_.clear();
  drawn_ = false;
  picture_.clear();
  const File &f = files_[file];
  try {
    Bytes bytes = files.read(f.path);
    if (f.info.kind == FileKind::Resources)
      contents_.emplace(ResFile::fromBytes(std::move(bytes), f.path));
    else if (f.info.kind == FileKind::Sound)
      sound_ = std::make_shared<const Sound>(decodeVoc(bytes));
    else
      text_ = fileText(f.path, bytes);
  } catch (const std::exception &e) {
    problem_ = e.what();
  }
}

bool FilesTab::shown(size_t at) const {
  return !only_ || contents_->contents()[at].kind == *only_;
}

void FilesTab::select(size_t at, Mixer *mixer) {
  at_ = at;
  item_ = 0;
  drawn_ = false;
  movie_.reset();
  sound_.reset();
  text_.clear();
  problem_.clear();
  picture_.clear();
  if (mixer) mixer->stop(voice_);
  const Content &c = contents_->contents()[at];
  if (c.empty) return;
  try {
    switch (c.kind) {
    case ContentKind::Picture:
    case ContentKind::Palette:
    case ContentKind::Font:
      break; // drawn when shown
    case ContentKind::Sound:
      sound_ = contents_->sound(at);
      if (mixer) voice_ = mixer->play(sound_, {});
      break;
    case ContentKind::Movie:
      movie_ = contents_->movie(at);
      break;
    default:
      text_ = contents_->text(at);
    }
  } catch (const std::exception &e) {
    problem_ = e.what();
  }
}

void FilesTab::step(int by, Mixer *mixer) {
  const int count = int(contents_->contents().size());
  int i = at_ ? int(*at_) + by : 0;
  while (i >= 0 && i < count && !shown(size_t(i))) i += by;
  if (i < 0 || i >= count) return;
  select(size_t(i), mixer);
  scroll_ = true;
}

void FilesTab::resourceTable(Mixer *mixer) {
  const std::vector<Content> &all = contents_->contents();
  size_t counts[kContentKinds] = {};
  for (const Content &c : all) ++counts[size_t(c.kind)];
  const auto label = [&](std::optional<ContentKind> kind) {
    char buf[64];
    if (kind)
      std::snprintf(buf, sizeof buf, "%s (%zu)", contentKindName(*kind),
                    counts[size_t(*kind)]);
    else
      std::snprintf(buf, sizeof buf, "everything (%zu)", all.size());
    return std::string(buf);
  };
  ImGui::SetNextItemWidth(180);
  if (ImGui::BeginCombo("##kind", label(only_).c_str())) {
    if (ImGui::Selectable(label({}).c_str(), !only_)) only_.reset();
    for (size_t k = 0; k < kContentKinds; ++k) {
      const auto kind = static_cast<ContentKind>(k);
      if (counts[k] && ImGui::Selectable(label(kind).c_str(), only_ == kind))
        only_ = kind;
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (ImGui::ArrowButton("##previous", ImGuiDir_Left)) step(-1, mixer);
  ImGui::SameLine();
  if (ImGui::ArrowButton("##next", ImGuiDir_Right)) step(1, mixer);

  const ImGuiTableFlags flags =
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
  if (!ImGui::BeginTable("##contents", 4, flags, ImVec2(0, 240))) return;
  ImGui::TableSetupScrollFreeze(0, 1);
  ImGui::TableSetupColumn("id", ImGuiTableColumnFlags_WidthFixed);
  ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthFixed);
  ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableSetupColumn("bytes", ImGuiTableColumnFlags_WidthFixed);
  ImGui::TableHeadersRow();
  for (size_t i = 0; i < all.size(); ++i) {
    if (!shown(i)) continue;
    const Content &c = all[i];
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    char id[16];
    std::snprintf(id, sizeof id, "%04x", c.id);
    ImGui::PushID(int(i));
    if (ImGui::Selectable(id, at_ == i, ImGuiSelectableFlags_SpanAllColumns))
      select(i, mixer);
    ImGui::PopID();
    if (scroll_ && at_ == i) {
      ImGui::SetScrollHereY();
      scroll_ = false;
    }
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(contentKindName(c.kind));
    ImGui::TableNextColumn();
    if (c.items > 1)
      ImGui::Text("%d, %s", c.items, c.note.c_str());
    else
      ImGui::TextUnformatted(c.note.c_str());
    ImGui::TableNextColumn();
    ImGui::Text("%zu", c.bytes);
  }
  ImGui::EndTable();
}

void FilesTab::soundControls(Mixer *mixer) {
  ImGui::Text("%.2f s, %.1f kHz%s", sound_->seconds(),
              float(sound_->rate) / 1000.f,
              sound_->channels == 2 ? ", stereo" : "");
  if (!mixer) {
    ImGui::TextDisabled("no sound device");
    return;
  }
  ImGui::SameLine();
  if (mixer->playing(voice_)) {
    if (ImGui::Button("stop")) mixer->stop(voice_);
  } else if (ImGui::Button("play")) {
    voice_ = mixer->play(sound_, {});
  }
}

void FilesTab::lines() const {
  if (text_.empty()) return;
  if (ImGui::BeginChild("##lines", ImVec2(560, 260), ImGuiChildFlags_Borders,
                        ImGuiWindowFlags_HorizontalScrollbar)) {
    ImGuiListClipper clipper;
    clipper.Begin(int(text_.size()));
    while (clipper.Step())
      for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        ImGui::TextUnformatted(text_[size_t(i)].c_str());
  }
  ImGui::EndChild();
}

void FilesTab::details(Mixer *mixer, SDL_Renderer *renderer) {
  if (!problem_.empty())
    ImGui::TextColored(ImVec4(1.f, 0.7f, 0.3f, 1.f), "%s", problem_.c_str());
  if (sound_) soundControls(mixer);
  lines();
  if (!contents_ || !at_) return;
  const Content &c = contents_->contents()[*at_];
  if (c.kind == ContentKind::Model)
    ImGui::TextDisabled("to see in the Objects tab");
  if (c.kind == ContentKind::Lesson)
    ImGui::TextDisabled("to read in the Lessons tab");
  const bool picture = c.kind == ContentKind::Picture ||
                       c.kind == ContentKind::Palette ||
                       c.kind == ContentKind::Font;
  if (!picture && !movie_) return;
  const int count = movie_ ? int(movie_->frames.size())
                    : c.kind == ContentKind::Picture ? c.items
                                                     : 1;
  if (count > 1) {
    int one = item_ + 1;
    ImGui::SetNextItemWidth(260);
    if (ImGui::SliderInt("##item", &one, 1, count,
                         movie_ ? "frame %d" : "picture %d",
                         ImGuiSliderFlags_AlwaysClamp)) {
      item_ = one - 1;
      drawn_ = false;
    }
    ImGui::SameLine();
    ImGui::Text("of %d", count);
  }
  if (!drawn_) {
    drawn_ = true;
    problem_.clear();
    try {
      picture_.set(renderer, movie_
                                 ? toRgba(movie_->frames[size_t(item_)].image,
                                          movie_->palette)
                                 : contents_->picture(*at_, item_));
    } catch (const std::exception &e) {
      problem_ = e.what();
      picture_.clear();
    }
  }
  picture_.drawBesidePanel();
}

void FilesTab::build(const GameCatalog &catalog, Mixer *mixer,
                     SDL_Renderer *renderer) {
  if (!catalog.gameFiles()) {
    ImGui::TextDisabled("this needs the game data (--data)");
    return;
  }
  const GameFiles &files = *catalog.gameFiles();
  if (files_.empty()) listFiles(files);
  ImGui::SetNextItemWidth(300);
  if (ImGui::BeginCombo(
          "##file", file_ ? files_[*file_].label.c_str() : "(choose a file)",
          ImGuiComboFlags_HeightLargest)) {
    for (size_t i = 0; i < files_.size(); ++i) {
      ImGui::PushID(int(i));
      if (ImGui::Selectable(files_[i].label.c_str(), file_ == i)) {
        if (mixer) mixer->stop(voice_);
        open(files, i);
      }
      ImGui::PopID();
      ImGui::SameLine(240);
      ImGui::TextDisabled("%s", files_[i].info.what.empty()
                                    ? "?"
                                    : files_[i].info.what.c_str());
    }
    ImGui::EndCombo();
  }
  if (!file_) return;
  if (contents_) resourceTable(mixer);
  details(mixer, renderer);
}

} // namespace fu::viewer
