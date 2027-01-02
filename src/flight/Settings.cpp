#include "Settings.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <type_traits>

#include "Flight.h"
#include "fu/FuAudio.h"
#include "fuengine/Fu1995Engine.h"
#include "fuengine/StickSetup.h"

namespace fu {

namespace {
// Before the device, in the file.
const std::string kJoystick = "joystick_";
} // namespace

Settings::Settings(const FlightArgs &a)
    : engine(a.engine), view(parseView(a.view)), sound(a.sound),
      headTracking(a.headTracking), briefingFirst(a.briefing),
      demoFirst(a.demo), breakups(a.breakups), human(a.human),
      weather(a.weather), conditions(a.conditions), render(flightRendering()),
      width(a.resolution_w), height(a.resolution_h) {
  render.lensFlare = a.lensFlare;
  fixBugs = a.fixBugs;
}

void Settings::take(const Flight &f) {
  sound = f.sound;
  headMotion = f.headMotion;
  breakups = f.breakups;
  briefingFirst = f.lesson.briefingFirst;
  demoFirst = f.lesson.demoFirst;
  voice = f.lesson.voice;
  captions = f.lesson.captions;
  guide = f.lesson.guide;
  retry = f.lesson.retry;
  human = f.human->info().id;
  weather = f.weatherChoice;
  conditions = f.conditions;
  render = f.render;
  width = f.renderer.width();
  height = f.renderer.height();
}

void Settings::apply(Flight &f) const {
  f.sound = sound;
  f.headMotion = headMotion;
  f.breakups = breakups;
  f.lesson.briefingFirst = briefingFirst;
  f.lesson.demoFirst = demoFirst;
  f.lesson.voice = voice;
  f.lesson.captions = captions;
  f.lesson.guide = guide;
  f.lesson.retry = retry;
  if (f.fixBugs != fixBugs) f.setFixes(fixBugs);
  if (f.human->info().id != human) f.setHuman(human);
  if (f.weatherChoice != weather || f.conditions != conditions)
    f.setWeather(weather, conditions);
  f.render = render;
  f.setResolution(width, height);
}

void Settings::apply(Mixer &m) const {
  m.setMasterGain(volume);
  m.setGroupGain(SoundGroup::Effects, effectsVolume);
  m.setGroupGain(SoundGroup::Speech, speechVolume);
  m.setGroupGain(SoundGroup::Vario, varioVolume);
}

void Settings::apply(FlightArgs &a) const {
  a.engine = engine;
  a.view = viewName(view);
  a.sound = sound;
  a.briefing = briefingFirst;
  a.demo = demoFirst;
  a.human = human;
  a.weather = weather;
  a.conditions = conditions;
  a.breakups = breakups;
  a.fixBugs = fixBugs;
  a.lensFlare = render.lensFlare;
  a.resolution_w = width;
  a.resolution_h = height;
}

// Every one that is stored: its name in the file, the command line's option for
// it, and for a number its range.
template <class S, class F> void Settings::each(S &s, F f) {
  f("engine", "--engine", s.engine, 0, 0);
  f("view", "--view", s.view, 0, 0);
  f("custom_content", "", s.customContent, 0, 0);
  f("fbo", "", s.fbo, 0, 0);
  f("fix_game_bugs", "--no-fixes", s.fixBugs, 0, 0);
  f("sound", "--silent", s.sound, 0, 0);
  f("volume", "", s.volume, 0, 1);
  f("effects_volume", "", s.effectsVolume, 0, 1);
  f("speech_volume", "", s.speechVolume, 0, 1);
  f("vario_volume", "", s.varioVolume, 0, 1);
  f("whiteboard_first", "--no-briefing", s.briefingFirst, 0, 0);
  f("demo_first", "--no-demo", s.demoFirst, 0, 0);
  f("instructor_voice", "", s.voice, 0, 0);
  f("captions", "", s.captions, 0, 0);
  f("arrow_and_symbols", "", s.guide, 0, 0);
  f("try_again", "", s.retry, 0, 0);
  f("human_factors", "--human", s.human, 0, 0);
  f("head_motion", "", s.headMotion, 0, 0);
  f("head_tracking", "--head-tracking", s.headTracking, 0, 0);
  f("head_tracking_port", "", s.headTrackingPort, 1, 65535);
  f("weather", "--weather", s.weather, 0, 0);
  f("wind_direction", "--wind", s.conditions.windTo, 0, 0);
  f("wind_strength", "--wind", s.conditions.wind, 0, 0);
  f("breaks_in_air", "--breaks", s.breakups.air, 0, 0);
  f("breaks_on_ground", "--no-ground-crash", s.breakups.ground, 0, 0);
  f("lens_flare", "--no-flare", s.render.lensFlare, 0, 0);
  f("picture_width", "--resolution", s.width, 64, 7680);
  f("picture_height", "--resolution", s.height, 40, 4320);
  f("textures", "", s.render.textures, 0, 0);
  f("lighting", "", s.render.lighting, 0, 0);
  f("smooth_terrain", "", s.render.smoothTerrain, 0, 0);
  f("shadow_on_airplane", "", s.render.shadowOnAirplane, 0, 0);
  f("shadow_on_ground", "", s.render.shadowOnGround, 0, 0);
  f("fluffy_smoke", "", s.render.smokePuffs, 0, 0);
  f("terrain_detail", "", s.render.lodDistance, 0.05f, 16);
  f("terrain_beyond_area", "", s.render.mirror, 0, 0);
  f("terrain_distance", "", s.render.mirrorRadius, 1, kMaxTerrainDistance);
  f("haze", "", s.render.haze, 0, 0);
  f("window_panel", "", s.panel, 0, 0);
  f("window_lesson", "", s.lessonWindow, 0, 0);
  f("window_path_in_lessons", "", s.trailInLesson, 0, 0);
  f("window_path_in_free_flight", "", s.trailInFlight, 0, 0);
  f("window_notepad", "", s.notepad, 0, 0);
  f("mini_hud", "", s.hudElsewhere, 0, 0);
  f("mini_hud_in_cockpit", "", s.hudInCockpit, 0, 0);
}

ConfigValues Settings::values() const {
  ConfigValues out;
  each(*this, [&](const char *name, const char *, const auto &value, float,
                  float) {
    using T = std::decay_t<decltype(value)>;
    if constexpr (std::is_same_v<T, std::string>) {
      out[name] = value;
    } else if constexpr (std::is_same_v<T, View>) {
      out[name] = viewName(value);
    } else if constexpr (std::is_same_v<T, fuengine::Breakups::Air>) {
      out[name] = strengthName(value);
    } else if constexpr (std::is_same_v<T, fuweather::WindDirection> ||
                         std::is_same_v<T, fuweather::WindStrength>) {
      out[name] = fuweather::windName(value);
    } else if constexpr (std::is_same_v<T, bool>) {
      out[name] = value ? "yes" : "no";
    } else { // the same in every locale
      char text[32];
      out[name] =
          std::string(text, std::to_chars(text, text + sizeof text, value).ptr);
    }
  });
  for (const auto &[device, text] : joysticks) out[kJoystick + device] = text;
  return out;
}

void Settings::read(const ConfigValues &values,
                    const std::set<std::string> &given) {
  fuengine::EngineRegistry engines;
  fuengine::registerBuiltinEngines(engines);
  fuhuman::HumanFactorsRegistry humans;
  fuhuman::registerBuiltinHumanFactors(humans);
  fuweather::WeatherRegistry weathers;
  fuweather::registerBuiltinWeather(weathers);
  const auto known = [](const auto &infos, const std::string &id) {
    for (const auto &info : infos)
      if (info.id == id) return true;
    return false;
  };
  each(*this, [&](const std::string &name, const char *option, auto &value,
                  float least, float most) {
    const auto found = values.find(name);
    if (found == values.end() || given.count(option)) return;
    const std::string &text = found->second;
    using T = std::decay_t<decltype(value)>;
    bool good = true;
    if constexpr (std::is_same_v<T, std::string>) {
      if (&value == &engine)
        good = text.empty() || known(engines.engines(), text);
      else if (&value == &weather)
        good = text.empty() || known(weathers.weathers(), text);
      else
        good = known(humans.models(), text);
      if (good) value = text;
    } else if constexpr (std::is_same_v<T, View>) {
      try {
        value = parseView(text);
      } catch (const std::exception &) {
        good = false;
      }
    } else if constexpr (std::is_same_v<T, fuengine::Breakups::Air>) {
      try {
        value = parseStrength(text);
      } catch (const std::exception &) {
        good = false;
      }
    } else if constexpr (std::is_same_v<T, fuweather::WindDirection> ||
                         std::is_same_v<T, fuweather::WindStrength>) {
      try {
        if constexpr (std::is_same_v<T, fuweather::WindDirection>)
          value = fuweather::parseWindDirection(text);
        else
          value = fuweather::parseWindStrength(text);
      } catch (const std::exception &) {
        good = false;
      }
    } else if constexpr (std::is_same_v<T, bool>) {
      good = text == "yes" || text == "no";
      if (good) value = text == "yes";
    } else {
      std::istringstream in(text);
      in.imbue(std::locale::classic());
      T number{};
      good = in >> number && in.eof() && float(number) >= least &&
             float(number) <= most;
      if (good) value = number;
    }
    if (!good)
      std::fprintf(stderr, "settings: %s can't be \"%s\"\n", name.c_str(),
                   text.c_str());
  });
  for (const auto &[name, text] : values) {
    if (!name.starts_with(kJoystick)) continue;
    if (fuengine::parseStickSetup(text, {}))
      joysticks[name.substr(kJoystick.size())] = text;
    else
      std::fprintf(stderr, "settings: %s can't be \"%s\"\n", name.c_str(),
                   text.c_str());
  }
  // The default where it can fly; without the game's data another is.
  if (!given.count("--engine") && engine == fuengine::Fu1995Engine::kId)
    engine.clear();
}

void SettingsFile::open(Settings &s, const std::set<std::string> &given) {
  try {
    const auto folder = configFolder();
    if (!folder) throw std::runtime_error("the system has no folder for them");
    const std::filesystem::path file = *folder / "settings.conf";
    s.read(readConfig(file), given);
    file_ = file;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "the settings won't be kept: %s\n", e.what());
  }
  saved_ = s.values();
}

void SettingsFile::save(const Settings &s) {
  if (file_.empty()) return;
  ConfigValues now = s.values(), changes;
  for (const auto &[name, value] : now) {
    const auto before = saved_.find(name); // a joystick may be new
    if (before == saved_.end() || before->second != value)
      changes[name] = value;
  }
  if (changes.empty()) return;
  saved_ = std::move(now);
  try {
    updateConfig(file_, changes);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "the settings aren't kept: %s\n", e.what());
    file_.clear(); // once is enough
  }
}

} // namespace fu
