#pragma once
// The panel's Logbook tab: flight_unlimited's logbook, another file of its
// kind, or the game's own logs (HD/LOGS). Its pages are drawn over the scene,
// beside the panel.

#include <optional>
#include <string>
#include <vector>

#include <SDL.h>

#include "FilesTab.h"
#include "fu/Logbook.h"
#include "fu/LogbookPage.h"

namespace fu::viewer {

class LogbookTab {
public:
  // `files`: null without the game. `file`: one to open at first instead of the
  // player's own; empty: none.
  void build(const GameFiles *files, const std::string &file,
             SDL_Renderer *renderer);

private:
  struct Source {
    std::string label, path;
    bool game = false; // of the disc
  };
  void open(const GameFiles *files, size_t source);

  bool listed_ = false;
  std::vector<Source> sources_;
  size_t source_ = 0;
  std::optional<LogbookPages> pages_; // nothing without the game's pictures
  std::vector<LogEntry> entries_;
  int page_ = 0;
  std::string problem_;
  PanelPicture picture_;
  bool drawn_ = false; // picture_ is up to date
};

} // namespace fu::viewer
