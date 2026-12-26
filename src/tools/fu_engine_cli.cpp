// fu_engine_cli: the flight engines from the command line.
//
//   fu_engine_cli engines
//       the engines there are
//   fu_engine_cli fly [--engine ID] [--aircraft 0..4] [--seconds S]
//                     [--speed M/S] [--altitude M] [--throttle 0..1]
//                     [--pitch P] [--trim T] [--roll R] [--rudder R]
//                     [--switch T:ID]... [--out TRACK.csv]
//       flies straight ahead from level flight with the controls held, and
//       hands over to another engine at T seconds for each --switch. The
//       CSV has the columns of `fu_res export-track`.
//   fu_engine_cli validate RECORDING [--data DATA] [--engine ID]...
//                          [--horizon S] [--stride N]
//       scores engines against a flight recording (see Validation.h).
//       RECORDING is a file, or with --data (the game's folder or CD image)
//       a name in it, e.g. DEMO.03; --data also gives the area's ground.
//       Without --engine: every engine that takes controls.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>

#include "fuengine/EngineRegistry.h"
#include "fuengine/Fu1995Engine.h"
#include "fuengine/Simulation.h"
#include "fuengine/Validation.h"
#include "fuview/FuRecording.h"
#include "fuview/FuTerrain.h"
#include "fuview/GameData.h"

namespace fuengine {
namespace {

void usage() {
  std::fprintf(
      stderr,
      "usage:\n"
      "  fu_engine_cli engines\n"
      "  fu_engine_cli fly [--engine ID] [--aircraft 0..4] [--seconds S]\n"
      "                    [--speed M/S] [--altitude M] [--throttle 0..1]\n"
      "                    [--pitch P] [--trim T] [--roll R] [--rudder R]\n"
      "                    [--switch T:ID]... [--out TRACK.csv]\n"
      "  fu_engine_cli validate RECORDING [--data DATA] [--engine ID]...\n"
      "                         [--horizon S] [--stride N]\n");
}

// "--name value" pairs after the command; throws on anything else.
struct Args {
  std::vector<std::string> positional;
  std::vector<std::pair<std::string, std::string>> options;

  Args(int argc, char **argv, int first) {
    for (int i = first; i < argc; ++i) {
      const std::string a = argv[i];
      if (a.rfind("--", 0) != 0) {
        positional.push_back(a);
      } else if (i + 1 < argc) {
        options.emplace_back(a.substr(2), argv[++i]);
      } else {
        throw std::runtime_error(a + " needs a value");
      }
    }
  }
  std::vector<std::string> all(const std::string &name) const {
    std::vector<std::string> out;
    for (const auto &[k, v] : options)
      if (k == name) out.push_back(v);
    return out;
  }
  std::string get(const std::string &name, const std::string &fallback) const {
    const auto v = all(name);
    return v.empty() ? fallback : v.back();
  }
  float number(const std::string &name, float fallback) const {
    const auto v = all(name);
    if (v.empty()) return fallback;
    char *end = nullptr;
    const float f = std::strtof(v.back().c_str(), &end);
    if (end == v.back().c_str() || *end)
      throw std::runtime_error("--" + name + ": not a number: " + v.back());
    return f;
  }
  void allow(std::initializer_list<const char *> names) const {
    for (const auto &[k, v] : options)
      if (std::none_of(names.begin(), names.end(),
                       [&k = k](const char *n) { return k == n; }))
        throw std::runtime_error("unknown option --" + k);
  }
};

int cmdEngines() {
  EngineRegistry engines;
  registerBuiltinEngines(engines);
  for (const EngineInfo &e : engines.engines()) {
    std::printf("%-10s %s\n", e.id.c_str(), e.name.c_str());
    std::printf("           %s\n", e.description.c_str());
    if (e.step > 0)
      std::printf("           fixed step: 1/%.0f s\n", 1.f / e.step);
  }
  std::printf("%-10s %s\n", "replay", "Recording playback");
  std::printf("           needs a recording: the program registers it with "
              "registerReplayEngine().\n");
  return 0;
}

int cmdFly(const Args &args) {
  args.allow({"engine", "aircraft", "seconds", "speed", "altitude", "throttle",
              "pitch", "trim", "roll", "rudder", "switch", "out"});
  if (!args.positional.empty()) throw std::runtime_error("fly takes options");
  EngineRegistry engines;
  registerBuiltinEngines(engines);

  AircraftSetup setup;
  setup.aircraft = *fuview::aircraftFromIndex(
      std::clamp(static_cast<int>(args.number("aircraft", 0)), 0,
                 static_cast<int>(fuview::kAircraftCount) - 1));
  const bool glider = isGlider(setup.aircraft);
  const float seconds = std::clamp(args.number("seconds", 30), 0.f, 3600.f);

  Controls controls;
  controls.throttle = args.number("throttle", glider ? 1.f : 0.6f);
  controls.pitch = args.number("pitch", 0);
  controls.trim = args.number("trim", 0);
  controls.roll = args.number("roll", 0);
  controls.rudder = args.number("rudder", 0);
  controls = clamped(controls);

  // Level, heading north.
  AircraftState start;
  start.position = {0.0, 0.0, args.number("altitude", 1000)};
  start.velocity = {0.f, args.number("speed", glider ? 28.f : 70.f), 0.f};
  const ControlScaling &scale = controlScaling(setup.aircraft);
  start.rpm = glider ? controls.throttle * ControlScaling::kLeverMax
                     : scale.idleRpm +
                           (scale.fullRpm - scale.idleRpm) * controls.throttle;

  // "--switch 10:ballistic": at 10 s, hand over to that engine.
  std::vector<std::pair<float, std::string>> switches;
  for (const std::string &s : args.all("switch")) {
    const size_t colon = s.find(':');
    char *end = nullptr;
    const float t = std::strtof(s.c_str(), &end);
    if (colon == std::string::npos || end != s.c_str() + colon)
      throw std::runtime_error("--switch wants TIME:ENGINE, got " + s);
    switches.emplace_back(t, s.substr(colon + 1));
  }
  std::stable_sort(
      switches.begin(), switches.end(),
      [](const auto &a, const auto &b) { return a.first < b.first; });

  FILE *out = nullptr;
  const std::string outPath = args.get("out", "");
  if (!outPath.empty()) {
    out = std::fopen(outPath.c_str(), "w");
    if (!out) throw std::runtime_error("cannot write " + outPath);
    std::fprintf(out, "# fu_engine_cli fly: aircraft %d (%s)\n",
                 aircraftIndex(setup.aircraft),
                 fuview::aircraftName(setup.aircraft));
    std::fprintf(out, "time,x,y,z,vx,vy,vz,right_x,right_y,right_z,forward_x,"
                      "forward_y,forward_z,up_x,up_y,up_z,elevator,aileron,"
                      "rudder,rpm\n");
  }

  Simulation sim(engines, setup);
  sim.start(args.get("engine", "simple"), start);
  std::printf(
      "%s, %s; throttle %.2f pitch %.2f trim %.2f roll %.2f rudder %.2f\n",
      fuview::aircraftName(setup.aircraft), sim.engine().name.c_str(),
      controls.throttle, controls.pitch, controls.trim, controls.roll,
      controls.rudder);
  std::printf("  time  engine      east   north  height  speed  climb    g  "
              "pitch   bank\n");

  const double frame = 1.0 / 60.0; // as a program's frames would arrive
  const long frames = std::lround(seconds / frame);
  size_t next = 0;
  for (long f = 0; f <= frames; ++f) {
    const AircraftState &s = sim.state();
    if (out) {
      std::fprintf(out, "%.4f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f", s.time,
                   s.position.x, s.position.y, s.position.z, s.velocity.x,
                   s.velocity.y, s.velocity.z);
      for (int a = 0; a < 3; ++a)
        std::fprintf(out, ",%.5f,%.5f,%.5f", s.axes[a].x, s.axes[a].y,
                     s.axes[a].z);
      std::fprintf(out, ",%.4f,%.4f,%.4f,%.1f\n", s.elevator, s.aileron,
                   s.rudder, s.rpm);
    }
    if (f % 120 == 0 || f == frames) {
      const float pitch =
          glm::degrees(std::asin(std::clamp(s.axes[1].z, -1.f, 1.f)));
      const float bank =
          glm::degrees(std::atan2(-s.axes[0].z, s.axes[2].z)) + 0.f;
      std::printf("%6.1f  %-9s %6.0f  %6.0f  %6.0f  %5.1f  %5.1f %5.2f  %5.1f  "
                  "%5.1f%s\n",
                  s.time, sim.engine().id.c_str(), s.position.x, s.position.y,
                  s.position.z, glm::length(s.velocity), s.velocity.z,
                  s.load / 9.8f, pitch, bank,
                  s.crashed    ? "  crashed"
                  : s.onGround ? "  on ground"
                               : "");
    }
    // s refers to the engine that is about to be replaced.
    const double now = s.time;
    while (next < switches.size() && now >= switches[next].first) {
      sim.switchEngine(switches[next].second);
      std::printf("%6.1f  -> %s\n", sim.state().time,
                  sim.engine().name.c_str());
      ++next;
    }
    sim.advance(controls, frame);
  }
  if (out) {
    std::fclose(out);
    std::printf("track -> %s\n", outPath.c_str());
  }
  return 0;
}

// The area a recording flew over, for its ground; null (flat) if the data
// doesn't have it or the recording was made on another layout.
std::shared_ptr<const World> worldFor(const fuview::GameFiles &files,
                                      const fuview::Recording &rec) {
  try {
    const std::string name = fuview::sceneryFileName(std::to_string(rec.area));
    fuview::TerrainOptions options;
    options.lodCount = 1; // only the heights are needed
    options.skirts = false;
    auto area = std::make_shared<fuview::TerrainArea>(
        fuview::Scenery(files.openRes(name)).area(options));
    if (!rec.matches(*area)) {
      std::printf("note: recorded on another terrain layout than today's %s; "
                  "no ground.\n",
                  name.c_str());
      return nullptr;
    }
    return worldFromArea(area);
  } catch (const std::exception &ex) {
    std::printf("note: no ground (%s).\n", ex.what());
    return nullptr;
  }
}

int cmdValidate(const Args &args) {
  args.allow({"data", "engine", "horizon", "stride"});
  if (args.positional.size() != 1)
    throw std::runtime_error("validate takes one RECORDING");
  const std::string &file = args.positional[0];
  const std::string data = args.get("data", "");

  std::shared_ptr<const World> world;
  fuview::Recording rec;
  if (data.empty()) {
    rec = fuview::Recording::parse(
        fuview::readFile(file),
        std::filesystem::path(file).filename().string());
  } else {
    const fuview::GameFiles files(data);
    const auto path = files.find(file);
    if (!path) throw std::runtime_error(file + " not found in " + data);
    rec = fuview::Recording::parse(files.read(*path), file);
    world = worldFor(files, rec);
    try {
      Fu1995Engine::setGame(files);
    } catch (const std::exception &e) {
      std::fprintf(stderr, "no parameters for the fu1995 engine: %s\n",
                   e.what());
    }
  }
  rec.unwrap();
  std::printf("%s: %s, %.0f s, %zu samples%s\n", rec.name.c_str(),
              fuview::aircraftName(rec.aircraft),
              rec.endTime() - rec.startTime(), rec.samples.size(),
              world ? "" : "; flat ground at 0 (airborne parts only)");

  EngineRegistry engines;
  registerBuiltinEngines(engines);
  std::vector<std::string> ids = args.all("engine");
  if (ids.empty())
    for (const EngineInfo &e : engines.engines()) ids.push_back(e.id);

  ValidationOptions options;
  options.horizon = std::clamp(args.number("horizon", 1), 0.05f, 60.f);
  options.stride = std::max(1, static_cast<int>(args.number("stride", 4)));
  std::printf("engine      runs  horizon  position (rms, worst)   velocity   "
              "attitude\n");
  for (const std::string &id : ids) {
    const std::unique_ptr<FlightEngine> engine = engines.create(id);
    const ValidationResult r = validate(*engine, rec, world, options);
    std::printf("%-10s %5zu  %5.2f s  %7.2f m %8.2f m  %6.2f m/s  %6.2f deg\n",
                r.engine.c_str(), r.runs.size(), r.horizon, r.position,
                r.worstPosition, r.velocity, r.attitude);
  }
  return 0;
}

} // namespace
} // namespace fuengine

int main(int argc, char **argv) {
  using namespace fuengine;
  try {
    if (argc >= 2) {
      const Args args(argc, argv, 2);
      if (std::strcmp(argv[1], "engines") == 0 && argc == 2)
        return cmdEngines();
      if (std::strcmp(argv[1], "fly") == 0) return cmdFly(args);
      if (std::strcmp(argv[1], "validate") == 0) return cmdValidate(args);
    }
  } catch (const std::exception &ex) {
    std::fprintf(stderr, "error: %s\n", ex.what());
    return 1;
  }
  usage();
  return 2;
}
