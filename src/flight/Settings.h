#pragma once
// What the player sets for every flight, in the menu's options or on the pause
// screen. A flight starts with it, and what was changed in the flight's own
// windows is taken back from it. It is kept in a file from one run to the next
// (SettingsFile).

#include <filesystem>
#include <map>
#include <set>
#include <string>

#include "HeadTracker.h"
#include "SceneRenderer.h"
#include "fu/ConfigFile.h"
#include "fuengine/Breakups.h"
#include "fuweather/Weather.h"

namespace fu {

struct Flight;
struct FlightArgs;
class Mixer;
enum class View;

// How many cells of terrain can be drawn on each side of the airplane's
// (RenderOptions::mirrorRadius).
inline constexpr int kMaxTerrainDistance = 32;

struct Settings {
  explicit Settings(const FlightArgs &a);

  // For the next flight only: a flight in the air has its own.
  std::string engine; // a flight engine's id; empty: defaultEngine()
  View view;          // the one to start in
  // The rest changes a flight in the air too.
  bool customContent = false; // the menu offers areas that aren't the game's
  bool fbo = true;            // the menu is the game's room to walk in
  bool fixBugs = true;        // the game's (src/fixes)
  bool sound = true;
  bool headMotion = true;
  bool headTracking = false; // by opentrack, at this port
  int headTrackingPort = HeadTracker::kDefaultPort;
  bool briefingFirst = true, demoFirst = true; // FlightLesson
  bool voice = true, captions = true, guide = true, retry = true;
  fuengine::Breakups breakups; // what wrecks the aircraft
  std::string human;           // the human factors' id
  std::string weather;         // as FlightArgs::weather
  fuweather::Conditions conditions;
  RenderOptions render;                      // and the lens flare
  int width, height;                         // of the picture, in pixels
  float volume = 1;                          // 0 ... 1, of everything
  float effectsVolume = 1, speechVolume = 1; // and of each on top of that
  float varioVolume = 1;                     // the glider's
  // The flight's windows (FlightPanel).
  bool panel = false, lessonWindow = false;
  bool trailInLesson = true, trailInFlight = false, notepad = true;
  // The mini-HUD in the cockpit view and in the others.
  bool hudInCockpit = false, hudElsewhere = true;
  // What a joystick does that isn't a gamepad (fuengine::stickText),
  // by the device (Pad::key). Only those the player has set up.
  std::map<std::string, std::string> joysticks;

  // From and to a flight that is loaded.
  void take(const Flight &f);
  void apply(Flight &f) const;
  void apply(Mixer &m) const; // the volumes
  // To the command line a flight is loaded with.
  void apply(FlightArgs &a) const;

  // As text, by name, for the file.
  ConfigValues values() const;
  // The other way. What makes no sense is reported and left as it is, and so
  // is what the command line has given (`given`: its options, "--engine").
  void read(const ConfigValues &values, const std::set<std::string> &given);

private:
  template <class S, class F> static void each(S &s, F f);
};

// The settings' file, settings.conf in configFolder(). Only what is changed
// while the program runs is written: the command line's options are for one run,
// and what was never touched follows the program's defaults.
class SettingsFile {
public:
  // Reads it into `s`. Without a folder, or if it can't be read, that is
  // reported and nothing is written later.
  void open(Settings &s, const std::set<std::string> &given);
  // Writes what is different since open() or the last save().
  void save(const Settings &s);

private:
  std::filesystem::path file_; // empty: none
  ConfigValues saved_;
};

} // namespace fu
