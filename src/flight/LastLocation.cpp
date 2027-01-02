#include "LastLocation.h"

#include <cstdio>
#include <stdexcept>

#include "Flight.h"
#include "Settings.h"
#include "fu/ConfigFile.h"
#include "fu/FuTerrain.h"
#include "fu/GameData.h"
#ifdef FUVIEW_HAS_AREAS
#include "fu/CustomAreas.h"
#endif

namespace fu {
namespace {

const std::string kArea = "area";

// The game's by name, which can be read in the file; a custom one's id.
std::string nameOf(const std::string &area) {
  const std::string file = sceneryFileName(area);
  for (int i = 0; i < kSceneryCount; ++i)
    if (sceneryFileName(std::to_string(i)) == file) return sceneryName(i);
  return area;
}

// The area as FlightArgs has it; empty if it can't be flown over now. Throws
// if it is there and can't be read.
std::string available(const std::string &area, const FlightArgs &a,
                      const Settings &s) {
  const std::string file = sceneryFileName(area);
  if (!sceneryDisplayName(file).empty())
    // The DOS discs have fewer than the Windows 95 one.
    return a.data.empty() || GameFiles(a.data).find(file) ? area : "";
#ifdef FUVIEW_HAS_AREAS
  if (s.customContent)
    if (const auto info = areas::findArea(areas::areaFolders(a.areas), area))
      return info->id;
#else
  (void)s;
#endif
  return "";
}

} // namespace

void LastLocation::open(FlightArgs &a, const Settings &s) {
  try {
    const auto folder = configFolder();
    if (!folder) throw std::runtime_error("the system has no folder for it");
    const std::filesystem::path file = *folder / "location.conf";
    const ConfigValues values = readConfig(file);
    file_ = file;
    if (const auto it = values.find(kArea); it != values.end())
      saved_ = it->second;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "the location won't be kept: %s\n", e.what());
  }
  // A recording is of one area, which the last one needn't be.
  if (saved_.empty() || a.given.count("--area") || !a.replay.empty()) return;
  try {
    if (const std::string area = available(saved_, a, s); !area.empty())
      a.area = area;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "the last location: %s\n", e.what());
  }
}

void LastLocation::save(const std::string &area) {
  const std::string name = nameOf(area);
  if (file_.empty() || name == saved_) return;
  try {
    updateConfig(file_, {{kArea, name}});
    saved_ = name;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "the location isn't kept: %s\n", e.what());
    file_.clear(); // once is enough
  }
}

} // namespace fu
