#include "LogbookTab.h"

#include <algorithm>
#include <exception>

#include <imgui.h>

#include "LogbookTable.h"

namespace fu::viewer {

void LogbookTab::open(const GameFiles *files, size_t source) {
  source_ = source;
  entries_.clear();
  problem_.clear();
  const Source &s = sources_[source];
  try {
    entries_ = s.game ? gameLogbook(files->read(s.path)) : readLogbook(s.path);
  } catch (const std::exception &e) {
    problem_ = e.what();
  }
  page_ = LogbookPages::count(entries_.size()) - 1; // the latest
  drawn_ = false;
}

void LogbookTab::build(const GameFiles *files, const std::string &file,
                       SDL_Renderer *renderer) {
  if (!listed_) {
    listed_ = true;
    if (!file.empty()) sources_.push_back({file, file});
    if (const auto own = logbookFile())
      sources_.push_back({"your logbook", own->string()});
    if (files)
      for (const std::string &path : files->paths())
        if (fileInfo(path, {}).kind == FileKind::PilotLog)
          sources_.push_back(
              {path.substr(path.find_last_of("/\\") + 1), path, true});
    std::string missing;
    if (files) try {
        pages_.emplace(*files);
      } catch (const std::exception &e) {
        missing = e.what();
      }
    if (!sources_.empty()) open(files, 0);
    if (problem_.empty()) problem_ = missing;
  }
  if (sources_.empty()) {
    ImGui::TextDisabled("there is no folder for a logbook");
    return;
  }
  ImGui::SetNextItemWidth(260);
  if (ImGui::BeginCombo("##source", sources_[source_].label.c_str())) {
    for (size_t i = 0; i < sources_.size(); ++i) {
      ImGui::PushID(int(i));
      if (ImGui::Selectable(sources_[i].label.c_str(), i == source_))
        open(files, i);
      ImGui::SetItemTooltip("%s", sources_[i].path.c_str());
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (ImGui::Button("read again")) open(files, source_);
  const int count = LogbookPages::count(entries_.size());
  if (pages_) {
    const auto turn = [&](const char *id, ImGuiDir way, int by) {
      ImGui::SameLine();
      ImGui::BeginDisabled(page_ + by < 0 || page_ + by >= count);
      if (ImGui::ArrowButton(id, way)) page_ += by, drawn_ = false;
      ImGui::EndDisabled();
    };
    turn("##previous", ImGuiDir_Left, -1);
    turn("##next", ImGuiDir_Right, 1);
    ImGui::SameLine();
    ImGui::Text("page %d of %d", page_ + 1, count);
  }
  ImGui::TextDisabled("%s", sources_[source_].path.c_str());
  if (!problem_.empty())
    ImGui::TextColored(ImVec4(1.f, 0.7f, 0.3f, 1.f), "%s", problem_.c_str());
  else if (entries_.empty())
    ImGui::TextDisabled("no flights in it yet");
  logbookTable(entries_, ImVec2(620, 240));
  if (!pages_) return;
  if (!drawn_) picture_.set(renderer, pages_->picture(entries_, page_));
  drawn_ = true;
  picture_.drawBesidePanel();
}

} // namespace fu::viewer
