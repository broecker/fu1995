#pragma once
// The logbook's entries as a plain table, in an ImGui window: what is in the
// file, and all there is without the game's page (fu/LogbookPage.h).

#include <vector>

#include <imgui.h>

#include "fu/Logbook.h"

namespace fu {

inline void logbookTable(const std::vector<LogEntry> &entries,
                         const ImVec2 &size) {
  constexpr ImGuiTableFlags kFlags =
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
  if (!ImGui::BeginTable("##logbook", 6, kFlags, size)) return;
  ImGui::TableSetupScrollFreeze(0, 1);
  for (const char *name : {"date", "type", "ident", "airport"})
    ImGui::TableSetupColumn(name);
  ImGui::TableSetupColumn("remarks", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableSetupColumn("minutes");
  ImGui::TableHeadersRow();
  for (const LogEntry &e : entries) {
    for (const std::string *s : {&e.date, &e.aircraft, &e.ident, &e.airport}) {
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(s->c_str());
    }
    ImGui::TableNextColumn();
    ImGui::TextWrapped("%s", e.remarks.c_str());
    ImGui::TableNextColumn();
    ImGui::Text("%d", e.minutes);
  }
  ImGui::EndTable();
}

} // namespace fu
