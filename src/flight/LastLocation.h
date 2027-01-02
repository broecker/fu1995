#pragma once
// The location picked last in the menu, on the map or from the list of custom
// areas, and so the FBO it starts in the next time. Not a setting: it has a
// file of its own, location.conf in configFolder().

#include <filesystem>
#include <string>

namespace fu {

struct FlightArgs;
struct Settings;

class LastLocation {
public:
  // The one of the last run into `a`, if the command line names none and it is
  // still there; a custom area only with custom content on. A file that can't
  // be read is reported.
  void open(FlightArgs &a, const Settings &s);
  // `area` was picked, as FlightArgs::area has it. Written at once.
  void save(const std::string &area);

private:
  std::filesystem::path file_; // empty: none
  std::string saved_;
};

} // namespace fu
