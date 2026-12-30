#pragma once
// The panel's Files tab: every file on the CD, and what is in the resource
// files (FuContents.h), to look at, listen to or read. Pictures are drawn over
// the scene, beside the panel.

#include <optional>
#include <string>
#include <vector>

#include <SDL.h>

#include "fu/FuAudio.h"
#include "fu/FuContents.h"
#include "fu/GameData.h"
#include "fu/Mesh.h"

namespace fu::viewer {

class GameCatalog;

// A picture shown over the scene.
class PanelPicture {
public:
  PanelPicture() = default;
  ~PanelPicture();
  PanelPicture(const PanelPicture &) = delete;
  PanelPicture &operator=(const PanelPicture &) = delete;

  void set(SDL_Renderer *renderer, const Image &image);
  void clear();
  // In the room beside the current window (or in the whole view if that is too
  // narrow), as large as fits.
  void drawBesidePanel() const;

private:
  SDL_Texture *texture_ = nullptr;
  int width_ = 0, height_ = 0;
};

class FilesTab {
public:
  // `mixer`: null without a sound device.
  void build(const GameCatalog &catalog, Mixer *mixer, SDL_Renderer *renderer);

private:
  struct File {
    std::string path, label;
    FileInfo info;
  };
  void listFiles(const GameFiles &files);
  void open(const GameFiles &files, size_t file);
  void select(size_t at, Mixer *mixer);
  void step(int by, Mixer *mixer); // to the next one of the kind shown
  bool shown(size_t at) const;
  void resourceTable(Mixer *mixer);
  void details(Mixer *mixer, SDL_Renderer *renderer);
  void lines() const;
  void soundControls(Mixer *mixer);

  std::vector<File> files_;
  std::optional<size_t> file_;
  std::optional<ResourceContents> contents_; // of a resource file
  std::optional<ContentKind> only_;          // the kind listed; none: all
  std::optional<size_t> at_;                 // the one picked
  int item_ = 0;                             // or a movie's frame
  std::optional<Movie> movie_;
  std::shared_ptr<const Sound> sound_;
  Mixer::VoiceId voice_ = Mixer::kNoVoice;
  std::vector<std::string> text_;
  std::string problem_;
  PanelPicture picture_;
  bool drawn_ = false; // picture_ is up to date
  bool scroll_ = false;
};

} // namespace fu::viewer
