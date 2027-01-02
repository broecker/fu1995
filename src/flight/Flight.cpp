#include "Flight.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <random>
#include <stdexcept>
#include <utility>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "fu/ConfigFile.h"
#include "fu/FuRecording.h"
#include "fu/FuScreens.h"
#include "fu/GameData.h"
#include "fuengine/AircraftState.h"
#include "fuengine/Fu1995Engine.h"
#include "fuengine/ReplayEngine.h"
#include "fuengine/SimpleEngine.h"
#include "fuhuman/NoHumanFactors.h"
#include "fuweather/CustomWeather.h"
#ifdef FUVIEW_HAS_FIXES
#include "fu/GameFixes.h"
#endif
#ifdef FUVIEW_HAS_AREAS
#include "fu/CustomAreas.h"
#endif

namespace fu {
namespace {

// The speeds the textbook engine rigs the aircraft for, hands off (m/s),
// and the throttle it rigs them at (SimpleEngine.cpp).
constexpr float kCruise[kAircraftCount] = {75, 55, 70, 80, 28};
constexpr float kCruiseThrottle = 0.6f;

constexpr float kEyeHeight = 0.35f; // without a cockpit model

// Whether a view is from the pilot's eye.
constexpr bool fromPilot(View v) {
  return v == View::Cockpit || v == View::Forward;
}
constexpr double kInWreck = 0.5;   // s the pilot sees a crash from inside
constexpr int kStringSegments = 5; // of the glider's yaw string

// Model space of a decoded aircraft (x right wing, y up, z towards the tail)
// to the area, for a position and axes (columns: right, forward, up).
glm::mat4 aircraftMatrix(const glm::vec3 &position, const glm::mat3 &axes,
                         float scale) {
  glm::mat4 m(1.f);
  m[0] = glm::vec4(gameDirection(axes[0]) * scale, 0.f);
  m[1] = glm::vec4(gameDirection(axes[2]) * scale, 0.f);
  m[2] = glm::vec4(-gameDirection(axes[1]) * scale, 0.f);
  m[3] = glm::vec4(position, 1.f);
  return m;
}

std::string lower(std::string s) {
  for (char &c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// Placeholder terrain, plainly not the game's: 6 x 6 tiles of rolling hills
// in a checker pattern, built the way Scenery::area() builds an area, so the
// renderer, the mirroring and TerrainArea::heightAt take it as one.
std::shared_ptr<TerrainArea> makeDemoArea() {
  auto a = std::make_shared<TerrainArea>();
  a->name = "placeholder hills (no game data)";
  a->columns = a->rows = 6;
  a->tileSize = TerrainOptions::kGameTileSize;
  a->heightUnit = 1.f;
  a->heightStep = 3.f; // one game metre per unit of height
  const float tile = a->tileSize, half = tile * a->columns * 0.5f;
  const auto hills = [](float x, float z) {
    return 160.f + 110.f * std::sin(x / 900.f) * std::cos(z / 1100.f) +
           45.f * std::sin((x + 2.f * z) / 430.f);
  };
  // 8 x 8 squares per tile, in two greens.
  auto texture = std::make_shared<Image>(64, 64);
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 64; ++x) {
      const bool dark = (x / 8 + y / 8) % 2 != 0;
      uint8_t *p = texture->pixel(x, y);
      p[0] = dark ? 86 : 118;
      p[1] = dark ? 120 : 150;
      p[2] = dark ? 64 : 82;
      p[3] = 255;
    }
  const int tiles = a->columns * a->rows;
  for (int index = 0; index < tiles; ++index) {
    const int column = index % a->columns, row = index / a->columns;
    TileSource t;
    t.areaName = a->name;
    t.index = index;
    t.photo = [&](int) { return texture; };
    constexpr float step = 1.f / (kTileSamples - 1);
    for (int j = 0; j < kTileSamples; ++j)
      for (int i = 0; i < kTileSamples; ++i)
        t.heights.push_back(hills(-half + (column + i * step) * tile,
                                  -half + (row + j * step) * tile));
    a->addTile(t, TerrainOptions{}.lodCount, 0.f);
  }
  return a;
}

// The area `args` names: one of the game's, whose names come first, or a custom
// one, whether or not the menu shows those. Without the game its own areas are
// the placeholder hills, for which `terrain` is null. Throws if there is none.
LoadedArea findArea(const FlightArgs &args, const GameFiles *files) {
  const std::string file = sceneryFileName(args.area);
  if (files && files->find(file))
    return loadArea(Scenery(files->openRes(file)));
  const bool known = !sceneryDisplayName(file).empty();
#ifdef FUVIEW_HAS_AREAS
  const auto folders = areas::areaFolders(args.areas);
  if (!known)
    if (const auto custom = areas::findArea(folders, args.area)) {
      LoadedArea area = areas::loadArea(*custom);
      std::printf("%s\n", areas::describe(*custom).c_str());
      return area;
    }
#endif
  if (!files && known) return {};
#ifdef FUVIEW_HAS_AREAS
  std::string places;
  for (const auto &folder : folders)
    places += (places.empty() ? " in " : " or ") + folder.string();
#endif
  throw std::runtime_error(
      "no area \"" + args.area + "\"" +
      (files ? " (" + file + " is not in the data; " : " (") +
      "areas: denali, sugarloaf, sedona, springfield, skybryce, dinan or 0..5; "
      "with the Windows 95 disc also frontroyal, glacier, newhampshire, "
      "bordeaux, california or 6..10"
#ifdef FUVIEW_HAS_AREAS
      "; or a custom area" +
      places
#endif
      + ")");
}

} // namespace

Aircraft parseAircraft(const std::string &arg) {
  const bool number =
      !arg.empty() && std::all_of(arg.begin(), arg.end(), [](char c) {
        return std::isdigit(static_cast<unsigned char>(c));
      });
  if (number && arg.size() < 3) {
    if (const auto a = aircraftFromIndex(std::stoi(arg))) return *a;
  } else if (!arg.empty()) {
    for (Aircraft a : kAllAircraft)
      if (lower(aircraftName(a)).find(lower(arg)) != std::string::npos)
        return a;
  }
  throw std::runtime_error("no aircraft \"" + arg +
                           "\" (0..4, or extra, decathlon, pitts, sukhoi, "
                           "grob)");
}

View parseView(const std::string &arg) {
  for (View v : kAllViews)
    if (lower(arg) == viewName(v)) return v;
  throw std::runtime_error("no view \"" + arg +
                           "\" (chase, orbit, cockpit or forward)");
}

bool hasWheels(const std::string &engine) {
  return engine == fuengine::SimpleEngine::kId ||
         engine == fuengine::Fu1995Engine::kId;
}

std::string defaultEngine(Aircraft a) {
  fuengine::fu1995::Parameters<fufixed::Fixed16> params;
  return fuengine::Fu1995Engine::findParameters(a, params, nullptr)
             ? fuengine::Fu1995Engine::kId
             : fuengine::SimpleEngine::kId;
}

RenderOptions flightRendering() {
  RenderOptions r;
  r.mirror = true; // the ground goes on, as in the game
  r.mirrorRadius = 8;
  r.sun = true;
  return r;
}

const char *viewName(View v) {
  switch (v) {
  case View::Chase:
    return "chase";
  case View::Orbit:
    return "orbit";
  case View::Forward:
    return "forward";
  case View::Cockpit:
    break;
  }
  return "cockpit";
}

const char *strengthName(fuengine::Breakups::Air a) {
  using Air = fuengine::Breakups::Air;
  return a == Air::Strict ? "strict" : a == Air::Normal ? "normal" : "never";
}

fuengine::Breakups::Air parseStrength(const std::string &arg) {
  using Air = fuengine::Breakups::Air;
  for (const Air a : {Air::Strict, Air::Normal, Air::Never})
    if (arg == strengthName(a)) return a;
  throw std::runtime_error("the limits in the air: strict, normal or never, "
                           "not " +
                           arg);
}

Physics::Physics(const fuengine::EngineRegistry &engines,
                 fuengine::AircraftSetup setup)
    : engines_(engines), setup_(setup), sim_(engines, std::move(setup)) {
  sim_.keepSteps(true);
}

void Physics::start(const std::string &engine,
                    const fuengine::AircraftState &s) {
  if (thread_)
    thread_->start(engine, s);
  else
    sim_.start(engine, s);
}

void Physics::switchEngine(const std::string &engine) {
  if (thread_)
    thread_->switchEngine(engine);
  else
    sim_.switchEngine(engine);
}

void Physics::setThreaded(bool on) {
  if (on == threaded()) return;
  const std::string id = engine().id;
  const fuengine::AircraftState s = state();
  if (on) {
    thread_ = std::make_unique<fuengine::SimulationThread>(engines_, setup_);
    thread_->setPaused(paused);
    thread_->setTimeScale(timeScale);
    thread_->keepSteps(true);
    thread_->setBreakups(sim_.breakups());
    thread_->setWeather(sim_.weather());
    thread_->setTow(sim_.tow());
    thread_->start(id, s);
  } else {
    thread_.reset();
    sim_.start(id, s);
  }
}

void Physics::setBreakups(const fuengine::Breakups &b) {
  if (b == sim_.breakups()) return;
  sim_.setBreakups(b);
  if (thread_) thread_->setBreakups(b);
}

void Physics::setWeather(std::shared_ptr<const fuweather::Weather> weather) {
  sim_.setWeather(weather);
  if (thread_) thread_->setWeather(std::move(weather));
}

void Physics::setTow(std::shared_ptr<const Recording> plane) {
  sim_.setTow(plane);
  if (thread_) thread_->setTow(std::move(plane));
}

int Physics::update(const fuengine::Controls &controls, double seconds) {
  timeScale = std::clamp(timeScale, 0.0, 8.0);
  if (thread_) {
    thread_->setControls(controls);
    thread_->setPaused(paused);
    thread_->setTimeScale(timeScale);
    return 0;
  }
  return paused ? 0 : sim_.advance(controls, seconds * timeScale);
}

void Physics::hold() {
  if (thread_) thread_->setPaused(true);
}

fuengine::AircraftState Physics::state() const {
  return thread_ ? thread_->state() : sim_.state();
}

std::vector<fuengine::FlownStep> Physics::takeSteps() {
  return thread_ ? thread_->takeSteps() : sim_.takeSteps();
}

fuengine::EngineInfo Physics::engine() const {
  return thread_ ? thread_->engine() : sim_.engine();
}

Flight::Flight(FlightArgs a)
    : args(std::move(a)), renderer(a.resolution_w, a.resolution_h) {
  render = flightRendering();
  render.lensFlare = args.lensFlare;
  breakups = args.breakups;
  fuengine::registerBuiltinEngines(engines);
  fuhuman::registerBuiltinHumanFactors(humans);
  fuweather::registerBuiltinWeather(weathers);
  setHuman(fuhuman::NoHumanFactors::kId); // until load() has the one asked for
}

Flight::~Flight() {
  stopRecording();
  closeLog();
}

void Flight::setHuman(const std::string &id) {
  human = humans.create(id);
  human->reset();
}

void Flight::setFixes(bool on) {
#ifdef FUVIEW_HAS_FIXES
  fixBugs = on;
  lesson.noteHeading = on;
  altimeter = on ? fixes::altimeter(*area) : area->altimeter;
#else
  (void)on;
  altimeter = area->altimeter;
#endif
}

void Flight::setWeather(const std::string &id, const fuweather::Conditions &c) {
  std::unique_ptr<fuweather::Weather> next =
      weathers.create(!id.empty()   ? id
                      : customArea_ ? fuweather::CustomWeather::kId
                                    : fuweather::Fu1995Weather::kId);
  next->reset(place_, c);
  weather = std::move(next);
  weatherChoice = id;
  conditions = c;
  // The student's, not the recording of a demo.
  if (Physics *p = demonstrating() ? student_.physics.get() : physics.get())
    p->setWeather(weather);
}

glm::vec3 Flight::air() const {
  if (demonstrating()) return glm::vec3(0.f); // recordings don't tell
  return world->wind + weather->air(now.position);
}

void Flight::setResolution(int width, int height) {
  if (width == renderer.width() && height == renderer.height()) return;
  args.resolution_w = width;
  args.resolution_h = height;
  renderer.resize(width, height);
}

void Flight::rest() {
  human->reset();
  feltTime_ = now.time;
}

void Flight::draw() {
  // Set for every picture: `render` is also what the settings keep.
  const RenderOptions usual = flightRendering();
  render.sunDirection = photoSun.value_or(usual.sunDirection);
  render.lightDirection = photoSun.value_or(usual.lightDirection);
  renderer.render(camera, render);
  // Real time, also while paused: it helps to look around.
  const SunView &sun = renderer.sun();
  const float passed = std::exchange(unseen_, 0.f);
  if (!previewing()) human->see({sun.cosine, sun.visible}, passed);
}

Image Flight::picture() const {
  Image image;
  picture(image);
  return image;
}

void Flight::picture(Image &into) const {
  const fuhuman::Vision vision =
      previewing() ? fuhuman::Vision{} : human->vision();
  if (vision.clear())
    renderer.image(into);
  else
    renderer.image(into, [&vision](Image &picture, const glm::ivec2 &first,
                                   const glm::ivec2 &last) {
      fuhuman::applyVision(picture, vision, first, last);
    });
}

void Flight::loadAircraft(const GameFiles &files, Aircraft which) {
  const ModelLibrary models(files.openRes("MODELRES.RES"));
  RiggedModel outside = models.loadRigged(aircraftModel(which));
  exterior = std::move(outside.mesh);
  exteriorRest = exterior.positions;
  wheels = DrawnWheels(exteriorRest);
  rig = std::make_shared<const ModelRig>(std::move(outside.rig));
  parts.clear();
  pieces = {};
  try {
    parts = models.parts(which);
    for (const ModelPart &p : parts) appendMesh(pieces, p.mesh);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "no pieces for a crash: %s\n", e.what());
    parts.clear();
  }
  eyeOffset = glm::vec3(0.f);
  eyeHeight = kEyeHeight;
  try {
    RiggedModel inside = models.loadRigged(cockpitModel(which));
    cockpit = std::move(inside.mesh);
    cockpitRig = std::make_shared<const ModelRig>(std::move(inside.rig));
    eyeOffset = fu::eyeOffset(*rig, *cockpitRig).value_or(glm::vec3(0.f));
    eyeHeight = cockpitEyeHeight(cockpit);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "no cockpit model: %s\n", e.what());
    cockpit = {};
    cockpitRig.reset();
  }
  cockpitRest = cockpit.positions;
  yawString.reset();
  if (cockpitRig)
    yawString =
        fu::yawString(which, exterior, *rig, cockpit, *cockpitRig, eyeOffset);
  if (yawString) yawString->addRibbon(cockpit);
  // The panel's texture gets a copy of its own to paint the needles into.
  panelImage.reset();
  panel = nullptr;
  const CockpitPanel &its = cockpitPanel(which);
  char name[16];
  std::snprintf(name, sizeof name, "tex%04x", its.texture);
  for (Material &m : cockpit.materials)
    if (m.name == name && m.texture) {
      panel = &its;
      panelClean = *m.texture;
      panelImage = std::make_shared<Image>(*m.texture);
      m.texture = panelImage;
    }
}

void Flight::showAircraft(Aircraft which) {
  if (which == aircraft) return;
  aircraft = which;
  if (demo) return; // one placeholder for all
  try {
    loadAircraft(GameFiles(args.data), which);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "no model of the %s: %s\n", aircraftName(which),
                 e.what());
    return;
  }
  // The renderer has the old ones.
  showModel(true);
  renderer.setOutside(exterior);
}

void Flight::showModel(bool again) {
  // The forward view hides the cockpit (place()).
  const Shown want = wrecked()         ? Shown::Pieces
                     : fromPilot(view) ? Shown::Cockpit
                                       : Shown::Exterior;
  if (want == shown_ && !again) return;
  shown_ = want;
  renderer.setActor(want == Shown::Pieces ? pieces
                    : want == Shown::Cockpit && !cockpit.positions.empty()
                        ? cockpit
                        : exterior);
  renderer.setActorInCockpit(want == Shown::Cockpit);
}

void Flight::load() {
  // The lesson may decide which.
  const auto pickAircraft = [this] {
    aircraft = Aircraft::Extra;
    for (const FlightLesson::Choice &c : lesson.lessons)
      if (c.number == args.lesson) aircraft = c.aircraft();
    if (!args.aircraft.empty()) aircraft = parseAircraft(args.aircraft);
  };
  const View startView = parseView(args.view);
  setHuman(args.human); // throws, naming those there are
  glm::vec2 startPoint{0.f}, heading{0.f, 1.f}; // game metres; north
  bool overRunway = false;
  const bool onField = args.startAt != StartAt::Air && args.lesson < 0;
  if (onField && !args.engine.empty() && !hasWheels(args.engine))
    throw std::runtime_error("the " + args.engine +
                             " engine has no wheels: it can't start on the "
                             "ground");
  const auto t0 = std::chrono::steady_clock::now();
  std::unique_ptr<const GameFiles> data;
  if (!args.data.empty()) data = std::make_unique<GameFiles>(args.data);
  LoadedArea loaded = args.loaded ? *args.loaded : findArea(args, data.get());
  args.loaded.reset(); // the flight has what it needs of it
  if (onField && !loaded.terrain)
    throw std::runtime_error("the placeholder hills have no airfield");
  if (onField && !loaded.airfield)
    throw std::runtime_error("this area doesn't say where its airfield is");
  area = loaded.terrain ? std::move(loaded.terrain) : makeDemoArea();
  highestGround = loaded.highestGround; // as the game takes it
  if (!data) {
    demo = true;
    exterior = makeDemoAircraftModel();
    lesson.loadPlaceholders();
    pickAircraft();
  } else {
    const GameFiles &files = *data;
    // Whatever engine flies first: the panel can switch to fu1995 later.
    try {
      fuengine::Fu1995Engine::setGame(files);
    } catch (const std::exception &e) {
      std::fprintf(stderr, "no parameters for the fu1995 engine: %s\n",
                   e.what());
    }
    lesson.load(files);
    pickAircraft();
    loadAircraft(files, aircraft);
    try {
      stickPictures = fu::stickPictures(files);
    } catch (const std::exception &e) {
      std::fprintf(stderr, "%s: drawing our own\n", e.what());
    }
    try {
      const ResFile screens = files.openRes(kScreensFile);
      for (Aircraft a : kAllAircraft)
        notepads[aircraftIndex(a)] = notepadPicture(screens, a);
    } catch (const std::exception &e) {
      std::fprintf(stderr, "%s: drawing our own\n", e.what());
    }
    // The sounds; the flight goes on without them.
    sound = args.sound;
    try {
      if (files.find(SoundLibrary::kFile))
        sounds =
            std::make_unique<SoundLibrary>(files.openRes(SoundLibrary::kFile));
    } catch (const std::exception &e) {
      std::fprintf(stderr, "no sounds: %s\n", e.what());
    }
    try {
      if (const auto path =
              files.find(kInstructorLanguages[0].folder, kInstructorFile))
        instructor = std::make_unique<SoundLibrary>(
            ResFile::fromBytes(files.read(*path), *path));
    } catch (const std::exception &e) {
      std::fprintf(stderr, "no instructor's voice: %s\n", e.what());
    }
  }
  customArea_ = loaded.custom;
  const char *ownLog = std::getenv("FU1995_LOGBOOK");
  logs_ = !args.headless || (ownLog && *ownLog);
  // "SEZ (AZ)", from the game's text for its areas; else the area's name.
  constexpr uint16_t kShortNames = 0x22c, kFirstAirport = 5;
  if (const int n = areaNumber(); n >= 0 && n < kSceneryCount)
    logAirport_ =
        lesson.gameText(kShortNames, static_cast<uint16_t>(kFirstAirport + n));
  if (logAirport_.empty() && (customArea_ || !demo))
    logAirport_ = area->name.substr(0, area->name.find(','));
  if (onField && isGlider(aircraft)) {
    if (args.startAt != StartAt::Runway)
      throw std::runtime_error("the glider can only be towed from the runway");
    loadTowplane(data.get(), loaded);
  }
  // Over the first start position on the runway, along the runway: towards the
  // second, which is at its other end.
  if (loaded.airfield) {
    const StartPosition &a = loaded.airfield->starts[0],
                        &b = loaded.airfield->starts[1];
    startPoint = {a.x, a.y};
    airfield = glm::vec2(a.x + b.x, a.y + b.y) * 0.5f;
    overRunway = true;
    const glm::vec2 along(b.x - a.x, b.y - a.y);
    if (glm::length(along) > 1.f) heading = glm::normalize(along);
    runwayStart_ = b;
    if (onField) { // the game's places (0x60908)
      const StartPosition &p = args.startAt == StartAt::Taxiway ? a : b;
      startPoint = {p.x, p.y};
      const glm::vec2 faces(p.headingX, p.headingY);
      if (glm::length(faces) > 0.5f) heading = glm::normalize(faces);
    }
  }
  exteriorRest = exterior.positions;
  wheels = DrawnWheels(exteriorRest);
  setFixes(args.fixBugs);
  if (!overRunway)
    startPoint = {area->columns * TerrainOptions::kGameTileSize * 0.5f,
                  -area->rows * TerrainOptions::kGameTileSize * 0.5f};

  // Well above the terrain: over the highest ground of the whole area.
  float highest = -1e30f;
  for (const TerrainTile &t : area->tiles)
    for (const float h : t.heights) highest = std::max(highest, h);
  highest *= area->gameHeightScale();
  if (highestGround == 0) highestGround = highest; // the placeholder hills

  const glm::vec3 forward(heading, 0.f), up(0.f, 0.f, 1.f);
  const float speed =
      args.speed > 0 ? args.speed : kCruise[aircraftIndex(aircraft)];
  startThrottle = isGlider(aircraft) ? 1.f : kCruiseThrottle;
  const fuengine::ControlScaling &scaling = fuengine::controlScaling(aircraft);
  start = {};
  start.position = glm::dvec3(startPoint, highest + args.height);
  start.axes = glm::mat3(glm::cross(forward, up), forward, up);
  start.velocity = forward * speed;
  start.airspeed = speed;
  start.rpm = isGlider(aircraft)
                  ? startThrottle * fuengine::ControlScaling::kLeverMax
                  : scaling.idleRpm +
                        (scaling.fullRpm - scaling.idleRpm) * startThrottle;

  const auto ground = fuengine::worldFromArea(area);
  photoSun = loaded.sunDirection;
  ground->anyRunwayDirection = loaded.custom;
  world = ground;
  if (onField) {
    const glm::vec2 p = startPoint;
    start = fuengine::standing(aircraft, {p, world->ground(p.x, p.y)}, forward);
    startThrottle = 0;
  }
  if (onField && args.startAt == StartAt::Towplane) {
    if (const std::string problem = towplaneProblem(); !problem.empty())
      throw std::runtime_error(problem);
    start = towplaneStart();
  }
  physics = std::make_unique<Physics>(engines,
                                      fuengine::AircraftSetup{aircraft, world});
  if (args.engine.empty()) args.engine = defaultEngine(aircraft);
  place_.groundHeight = [ground](double x, double y) {
    return ground->ground(x, y);
  };
  place_.size = glm::dvec2(area->columns, area->rows) *
                double(TerrainOptions::kGameTileSize);
  if (loaded.airfield)
    for (const ThermalPlace &t : loaded.airfield->thermals)
      place_.sites.push_back({{t.x, t.y}, t.core, t.strength});
  place_.glider = isGlider(aircraft);
  // The same picture each time without a window; else another day.
  place_.seed = args.headless ? 1 : std::random_device{}();
  if (!loaded.lakes.water.empty())
    place_.water = [lakes = std::make_shared<const WaterMask>(loaded.lakes)](
                       double x, double y) { return lakes->at(x, y); };
  const glm::vec3 sun = photoSun.value_or(flightRendering().sunDirection);
  place_.sun = {sun.x, -sun.z, sun.y};       // from world space
  setWeather(args.weather, args.conditions); // throws, naming those there are
  physics->start(args.engine, start);        // throws for an unknown engine
  engineError = engineProblem(args.engine);
  if (!engineError.empty())
    std::fprintf(stderr, "flight_unlimited: %s\n", engineError.c_str());

  renderer.setTerrain(area);
  renderer.setActor(exterior);
  renderer.setOutside(exterior);
  renderer.setMarker(lessonArrow());
  shown_ = Shown::Exterior;
  camera.sceneRadius = std::max(area->bounds().radius(), 1.f);
  setView(startView);
  restart();
  if (!lesson.analyzers.contains(args.analyzer))
    lesson.analyzers.create(args.analyzer); // throws, naming those there are
  lesson.analyzer = args.analyzer;
  lesson.demoFirst = args.demo;
  lesson.briefingFirst = args.briefing;
  lesson.greeted = args.greeted;
  lesson.groundAt = [this](const glm::dvec3 &at) { return lessonGround(at); };
  for (FlightLesson::Choice &c : lesson.lessons) {
    c.demoSeen = args.demosSeen.count(c.number) > 0;
    c.tried = args.lessonsTried.count(c.number) > 0;
  }
  if (args.record) startRecording();
  if (!args.replay.empty()) replay(args.replay);
  if (args.lesson >= 0) {
    const auto it =
        std::find_if(lesson.lessons.begin(), lesson.lessons.end(),
                     [&](const auto &c) { return c.number == args.lesson; });
    if (it == lesson.lessons.end())
      throw std::runtime_error("no lesson " + std::to_string(args.lesson));
    lesson.selected = static_cast<int>(it - lesson.lessons.begin());
    // There is no flight to go on from yet.
    startOver(static_cast<float>(it->script->minAltitude));
    startLesson();
  }
  std::string from = overRunway ? "over the runway" : "over the middle";
  if (onField)
    from = args.startAt == StartAt::Taxiway    ? "on the taxiway"
           : args.startAt == StartAt::Towplane ? "on the runway, as the tow "
                                                 "plane"
           : towplane_.track ? "on the runway, behind the tow plane"
                             : "on the runway";
  else
    from += ", " + std::to_string(std::lround(args.height)) +
            " m above the highest ground (" +
            std::to_string(std::lround(highest)) + " m)";
  std::printf("%s: %d x %d tiles; %s; loaded in %.0f ms\n", title().c_str(),
              area->columns, area->rows, from.c_str(),
              std::chrono::duration<double, std::milli>(
                  std::chrono::steady_clock::now() - t0)
                  .count());
}

fuengine::AircraftState Flight::towplaneStart() const {
  // The rope's length in the game (0x11B89); its own tow planes wait 24 to 41 m
  // ahead of the glider.
  constexpr float kRope = 50.f;
  const StartPosition &p = *runwayStart_;
  const glm::vec2 along = glm::normalize(glm::vec2(p.headingX, p.headingY));
  const glm::vec2 at = glm::vec2(p.x, p.y) + kRope * along;
  return fuengine::standing(aircraft, {at, world->ground(at.x, at.y)},
                            glm::vec3(along, 0.f));
}

std::string Flight::towplaneProblem() const {
  if (!runwayStart_ || glm::length(glm::vec2(runwayStart_->headingX,
                                             runwayStart_->headingY)) < 0.5f)
    return "this area doesn't say where its runway is";
  if (isGlider(aircraft)) return "the glider can't tow";
  const std::string engine = physics ? physics->engine().id : args.engine;
  if (!demonstrating() && !engine.empty() && !hasWheels(engine))
    return "the " + engine + " engine has no wheels";
  return "";
}

void Flight::loadTowplane(const GameFiles *files, const LoadedArea &loaded) {
  auto &t = towplane_;
  t.track = loaded.towplane;
  if (!t.track && files && !customArea_) {
    const std::string name = "TOWPLANE." + std::to_string(areaNumber());
    if (const auto path = files->find("RECORD", name)) {
      auto r = std::make_shared<Recording>(
          Recording::parse(files->read(*path), name));
      r->unwrap();
      t.track = std::move(r);
    }
  }
  if (!t.track)
    throw std::runtime_error("the glider needs a tow from the ground, and this "
                             "area has no tow plane's flight (towplane.rec)");
  if (files) {
    RiggedModel m = ModelLibrary(files->openRes("MODELRES.RES"))
                        .loadRigged(aircraftModel(t.track->aircraft));
    t.mesh = std::move(m.mesh);
    t.rig = std::make_shared<const ModelRig>(std::move(m.rig));
  } else {
    t.mesh = makeDemoAircraftModel();
  }
  t.rest = t.mesh.positions;
  t.wheels = DrawnWheels(t.rest);
  // The lowest point of the tail's end.
  const float end = t.mesh.bounds().max.z;
  t.tail = {0.f, 1e30f, end};
  for (const glm::vec3 &p : t.rest)
    if (p.z > end - 0.5f && p.y < t.tail.y) t.tail = {0.f, p.y, p.z};
}

void Flight::releaseTow() {
  if (!now.towed || demonstrating()) return;
  letGo_ = true;
  physics->setTow(nullptr);
}

float Flight::ropeLength() const {
  if (!towplane_.track) return 0.f;
  const glm::dvec3 plane =
      towplane_.track->at(static_cast<float>(towplane_.time)).position;
  return static_cast<float>(glm::length(plane - now.position));
}

void Flight::updateTow(float dt, bool wasTowed) {
  auto &t = towplane_;
  if (!t.flies || demonstrating()) return;
  // A wreck's time stands still, the tow plane doesn't.
  if (!now.crashed)
    t.time = now.time;
  else if (!physics->paused)
    t.time += dt * physics->timeScale;
  if (t.time >= t.track->endTime()) t.flies = false;
  if (!wasTowed || now.towed) return;
  ropeGone_ = true;
  towNote = letGo_        ? "you let go of the rope"
            : now.crashed ? ""
            : t.flies     ? "the rope broke"
                          : "the tow plane is gone: the tow is over";
}

void Flight::placeTowplane(float k) {
  auto &t = towplane_;
  if (!t.flies || demonstrating()) {
    if (std::exchange(t.shown, false)) renderer.setProps({});
    return;
  }
  const RecordingSample s = t.track->at(static_cast<float>(t.time));
  const auto ground = [this](double x, double y) {
    return world->ground(x, y);
  };
  glm::dvec3 position = s.position;
  glm::mat3 axes = s.axes;
  t.wheels.stand(position, axes, ground);
  const glm::mat4 place =
      aircraftMatrix(glm::vec3(gameToAreaPrecise(*area, position)), axes, k);
  Mesh seen = t.mesh;
  if (t.rig && !t.rig->empty())
    seen.positions =
        t.rig->posed(t.rest, aircraftParameters(t.track->aircraft, s.controls,
                                                s.rpm, s.load));
  for (glm::vec3 &p : seen.positions) p = glm::vec3(place * glm::vec4(p, 1.f));
  if (now.towed) {
    // Straight, in eight pieces, from the glider's nose, as the game draws it
    // (the pieces: 0x7B1A4).
    constexpr int kPieces = 8;
    const fuengine::AircraftState own = drawn();
    const glm::vec3 from(
        aircraftMatrix(glm::vec3(gameToAreaPrecise(*area, own.position)),
                       own.axes, k) *
        glm::vec4(0.f, -0.2f, -3.1f, 1.f)),
        to(place * glm::vec4(t.tail, 1.f));
    uint32_t last = seen.addVertex(from);
    for (int i = 1; i <= kPieces; ++i) {
      const uint32_t next =
          seen.addVertex(glm::mix(from, to, float(i) / kPieces));
      seen.lines.push_back({{last, next}, {225, 220, 205}});
      last = next;
    }
  }
  renderer.setProps(seen);
  t.shown = true;
}

void Flight::startAsTowplane() {
  if (demonstrating()) stopLesson();
  if (const std::string problem = towplaneProblem(); !problem.empty())
    throw std::runtime_error(problem);
  lesson.stop();
  start = towplaneStart();
  startThrottle = 0;
  startOver(0.f);
}

int Flight::areaNumber() const {
  int number = Recording::kOtherArea;
  if (!demo && !customArea_)
    std::sscanf(sceneryFileName(args.area).c_str(), "CAT%2d", &number);
  return number;
}

std::string Flight::areaId() const {
  return demo && !customArea_ ? "placeholder" : lower(args.area);
}

void Flight::keepLog() {
  const std::vector<int> scores = lesson.takeScores();
  // What the instructor or a recording flies isn't the pilot's, but for the
  // lessons that are only to be watched.
  const bool watched = demonstrating() && !replaying() && lesson.active() &&
                       !lesson.lesson().flyable;
  if (!logs_ || (demonstrating() && !watched) || previewing() ||
      !engineError.empty())
    return;
  const int flown = lesson.active() ? lesson.lesson().number : -1;
  const bool fresh = std::exchange(logFresh_, false);
  if (!log.running() || flown != logLesson_ || (fresh && flown < 0)) {
    closeLog();
    FlightLog::About about;
    const std::time_t t = std::time(nullptr);
    char day[16];
    std::strftime(day, sizeof day, "%Y-%m-%d", std::localtime(&t));
    about.entry.date = day;
    about.entry.aircraft = aircraftType(aircraft);
    about.entry.airport = logAirport_;
    // "Sedona, Arizona"; the area's own name also has its file's.
    about.place =
        customArea_ ? area->name
        : demo
            ? "the placeholder hills"
            : sceneryDisplayName(sceneryFileName(std::to_string(areaNumber())));
    about.glider = isGlider(aircraft);
    if (flown >= 0) {
      about.lesson = lesson.lesson().name;
      // Our placeholders aren't the game's lessons.
      if (!args.data.empty()) about.entry.lesson = flown;
      about.lesson[0] = static_cast<char>(
          std::toupper(static_cast<unsigned char>(about.lesson[0])));
    }
    log.begin(std::move(about));
    logLesson_ = flown;
    logTime_ = now.time;
  } else if (fresh) { // another try
    logTime_ = now.time;
  }
  if (!now.crashed)
    log.fly(std::max(now.time - logTime_, 0.), altitudeFeet(), now.towed);
  if (watched) log.watched();
  log.crashed(now.crashed);
  logTime_ = now.time;
  for (const int s : scores) log.score(s);
}

void Flight::closeLog() {
  std::optional<LogEntry> entry = log.end();
  const auto file = logbookFile();
  if (!entry) return;
  try {
    if (!file) throw std::runtime_error("there is no folder for it");
    std::random_device random;
    const std::vector<LogEntry> before = readLogbook(*file);
    entry->ident = identFor(before, entry->aircraft, entry->airport,
                            [&] { return static_cast<int>(random() >> 1); });
    appendLogEntry(*file, *entry);
    logged = true;
    // Not for the show at the end, which is only watched (0x4EA3C).
    constexpr int kShow = 34;
    if (entry->lesson >= 0 && entry->lesson != kShow &&
        lessonMark(entry->score) == LessonMark::Star &&
        lessonMark(bestScore(before, entry->lesson)) != LessonMark::Star)
      mastered = true;
  } catch (const std::exception &e) {
    logProblem = std::string("The logbook isn't written: ") + e.what();
    std::fprintf(stderr, "flight_unlimited: %s\n", logProblem.c_str());
  }
}

void Flight::startRecording() {
  if (recorder.recording() || demonstrating()) return;
  if (now.crashed || !engineError.empty()) {
    recordingNote = "nothing is flying to be recorded";
    return;
  }
  Recording about;
  about.aircraft = aircraft;
  about.area = areaNumber();
  const auto units = [](int tiles) {
    return static_cast<int>(std::lround(tiles * TerrainOptions::kGameTileSize /
                                        Recording::kSizeUnit));
  };
  about.width = units(area->columns);
  about.depth = units(area->rows);
  recorder.start(std::move(about));
  recorder.add(now);
  recordingNote.clear();
}

void Flight::stopRecording() {
  if (!recorder.recording()) return;
  Recording flown = recorder.stop();
  if (flown.samples.size() < 2) {
    recordingNote = "too short to be saved";
    return;
  }
  try {
    const auto folder = flightsFolder();
    if (!folder) throw std::runtime_error("there is no folder for it");
    std::filesystem::create_directories(*folder);
    const std::time_t t = std::time(nullptr);
    char when[32];
    std::strftime(when, sizeof when, "%Y%m%d-%H%M%S", std::localtime(&t));
    const std::string stem = areaId() + "-" + when;
    std::filesystem::path file = *folder / (stem + ".rec");
    for (int n = 2; std::filesystem::exists(file); ++n)
      file = *folder / (stem + "-" + std::to_string(n) + ".rec");
    flown.name = file.filename().string();
    writeFile(file.string(), flown.write());
    char length[32];
    std::snprintf(length, sizeof length, " (%.0f s)", flown.endTime());
    recordingNote = "saved as " + file.string() + length;
    std::printf("recorded %s%s\n", file.string().c_str(), length);
  } catch (const std::exception &e) {
    recordingNote = std::string("not saved: ") + e.what();
    std::fprintf(stderr, "flight_unlimited: the recording is %s\n",
                 recordingNote.c_str());
  }
}

std::vector<std::filesystem::path> Flight::recordedFlights() const {
  std::vector<std::filesystem::path> files;
  for (const std::filesystem::path &p : flightFiles()) try {
      if (Recording::parse(readFile(p.string()), p.filename().string())
              .belongsTo(*area, areaNumber(), areaId()))
        files.push_back(p);
    } catch (const std::exception &) { // not a recording
    }
  std::sort(files.rbegin(), files.rend()); // the names end with the time
  return files;
}

void Flight::replay(const std::filesystem::path &file) {
  Recording r =
      Recording::parse(readFile(file.string()), file.filename().string());
  if (!r.belongsTo(*area, areaNumber(), areaId()))
    throw std::runtime_error(r.name + " was not recorded over this area");
  r.unwrap();
  stopLesson();
  stopRecording();
  const Aircraft plane = r.aircraft;
  fly(std::make_shared<const Recording>(std::move(r)), plane);
}

void Flight::stopReplay() {
  if (replaying()) endDemo();
}

void Flight::restart() {
  if (!lesson.active()) {
    startOver(0.f);
    return;
  }
  startOver(static_cast<float>(lesson.lesson().script->minAltitude));
  lesson.restart(demonstrating() ? lesson.follower().setup().highestGround
                                 : lessonGround(now.position));
}

std::string Flight::engineProblem(const std::string &id) const {
  if (id != fuengine::Fu1995Engine::kId) return "";
  std::string error;
  auto params =
      std::make_unique<fuengine::fu1995::Parameters<fufixed::Fixed16>>();
  if (fuengine::Fu1995Engine::findParameters(aircraft, *params, &error))
    return "";
  return "the fu1995 engine can't fly without its parameters: " + error;
}

std::string Flight::switchEngine(const std::string &id) {
  if (const std::string problem = engineProblem(id); !problem.empty())
    return problem;
  physics->switchEngine(id);
  if (!engineError.empty()) restart(); // it never flew
  return "";
}

void Flight::startLesson() {
  // Cutting the demo of the same lesson short is asking for the controls.
  const bool skip = demonstrating() && lesson.demonstrating() &&
                    &lesson.lesson() == &lesson.lessons[lesson.selected] &&
                    lesson.lesson().flyable;
  if (briefing) {
    briefing.reset(); // read
  } else if (!skip && lesson.briefingDue()) {
    // Say so now, not once it has been read.
    if (lesson.lessons[lesson.selected].flyable) {
      const Physics &students = demonstrating() ? *student_.physics : *physics;
      const std::string problem = engineProblem(students.engine().id);
      if (!problem.empty()) {
        if (!demonstrating()) engineError = problem;
        throw std::runtime_error(problem);
      }
    }
    try {
      showBriefing();
      briefingStarts_ = true;
      return;
    } catch (const std::exception &e) {
      std::fprintf(stderr, "flight_unlimited: %s\n", e.what()); // without, then
    }
  }
  // The introduction on entering a lesson, or a "welcome back" if it was tried
  // before. Flying it again goes on at once.
  using Opening = FlightLesson::Opening;
  const bool again =
      lesson.active() && &lesson.lesson() == &lesson.lessons[lesson.selected];
  const bool welcome = !again && lesson.hasWelcome();
  if (!skip && !welcome && lesson.demoDue())
    startDemo();
  else
    startTry(true, welcome ? Opening::Welcome : Opening::None);
  if (!again && !args.headless)
    lessonNotes = readLessonNotes(args.data, lesson.lesson().number);
}

float Flight::lessonGround(const glm::dvec3 &at) const {
  if (!customArea_) return highestGround;
  constexpr int kAround = 2; // tiles to each side: 5 x 5
  const float k = area->tileSize / TerrainOptions::kGameTileSize;
  const float h = area->highestAround(
      static_cast<float>(at.x) * k - area->columns * area->tileSize * 0.5f,
      static_cast<float>(-at.y) * k - area->rows * area->tileSize * 0.5f,
      kAround);
  return std::floor(h * area->gameHeightScale()); // whole, as highestGround
}

void Flight::showBriefing() {
  briefing = lesson.briefing();
  briefingStarts_ = false;
  physics->hold();
}

void Flight::flyFromBriefing() {
  const bool flying =
      lesson.active() && &lesson.lesson() == &lesson.lessons[lesson.selected];
  if (flying && !briefingStarts_)
    briefing.reset();
  else
    startLesson();
}

void Flight::startTry(bool hush, FlightLesson::Opening opening) {
  if (demonstrating()) stopLesson();
  engineError = engineProblem(physics->engine().id);
  if (!engineError.empty()) throw std::runtime_error(engineError);
  const bool back = lesson.atAltitude || now.crashed; // not from a wreck
  lesson.start(aircraft, lessonGround(back ? start.position : now.position),
               altimeter ? altimeter->offset() : 0.f,
               FlightLesson::Flyer::Student, opening);
  if (back)
    startOver(static_cast<float>(lesson.lesson().script->minAltitude), hush);
  else
    physics->takeSteps(); // flown before it
  if (mixer && hush) instructorVoice.clear(*mixer);
}

void Flight::startDemo() {
  if (lesson.selected < 0 ||
      lesson.selected >= static_cast<int>(lesson.lessons.size()))
    throw std::runtime_error("no such lesson");
  const FlightLesson::Choice &c = lesson.lessons[lesson.selected];
  if (!c.demo)
    throw std::runtime_error("\"" + c.name + "\" has no demonstration");
  if (demonstrating()) stopLesson();
  stopRecording();
  // Say so now, not once the demo has been watched.
  if (c.flyable) {
    engineError = engineProblem(physics->engine().id);
    if (!engineError.empty()) throw std::runtime_error(engineError);
  }
  const bool ownArea =
      !demo && sceneryFileName(args.area) ==
                   sceneryFileName(std::to_string(c.demo->area));
  const float ground = lessonGround(start.position);
  auto track = std::make_shared<const Recording>(placedDemo(
      *c.demo, *area, ownArea, ground,
      static_cast<float>(c.script->minAltitude), glm::vec3(start.position)));
  // The placeholders' demos are flown by whatever is flying.
  const Aircraft plane = demo ? aircraft : track->aircraft;
  lesson.start(plane, ground, altimeter ? altimeter->offset() : 0.f,
               FlightLesson::Flyer::Instructor);

  fly(track, plane);
}

void Flight::fly(std::shared_ptr<const Recording> track, Aircraft plane) {
  // The student's flight stops where it is.
  physics->setThreaded(false);
  fuengine::registerReplayEngine(replays_, track);
  auto replay = std::make_unique<Physics>(
      replays_, fuengine::AircraftSetup{plane, world});
  replay->start(fuengine::ReplayEngine::kId, {});
  replay->paused = physics->paused;
  replay->timeScale = physics->timeScale;
  student_.aircraft = aircraft;
  student_.physics = std::exchange(physics, std::move(replay));
  demoEnd_ = track->endTime();
  engineError.clear();
  showAircraft(plane);
  if (mixer) instructorVoice.clear(*mixer);
  now = physics->state();
  steps = 0;
  loadMin = loadMax = 1;
  rest();
  snap_ = true;
  clearSmoke();
  trail.clear();
  place(0.f);
}

void Flight::endDemo() {
  student_.physics->paused = physics->paused;
  student_.physics->timeScale = physics->timeScale;
  physics = std::move(student_.physics);
  showAircraft(student_.aircraft);
  physics->setThreaded(threaded_); // once the models are there
  controls = input.update(0.f);
  now = physics->state();
  steps = 0;
  loadMin = loadMax = 1;
  rest();
  snap_ = true;
  clearSmoke();
  trail.clear();
  place(0.f);
}

void Flight::stopLesson() {
  if (demonstrating()) endDemo();
  lesson.stop();
}

void Flight::setThreaded(bool on) {
  threaded_ = on;
  if (!demonstrating()) physics->setThreaded(on);
  if (reading()) physics->hold();
}

void Flight::startOver(float above, bool hush) {
  stopRecording();
  logFresh_ = true;
  // A little higher than the lesson asks, not to sink back under it.
  constexpr float kMargin = 30.f;
  fuengine::AircraftState from = start;
  if (above > 0) {
    const double z = lessonGround(from.position) + above + kMargin;
    // A flight starts over the whole area's highest ground, which can be too
    // high for a lesson in a custom one.
    from.position.z = customArea_ ? z : std::max(from.position.z, z);
  }
  if (mixer && hush) instructorVoice.clear(*mixer); // of the try before
  engineError = engineProblem(physics->engine().id);
  towplane_.flies = from.towed = towplane_.track && above <= 0;
  towplane_.time = 0;
  letGo_ = ropeGone_ = false;
  towNote.clear();
  physics->setTow(from.towed ? towplane_.track : nullptr);
  physics->start(physics->engine().id, from);
  input.releaseAll();
  using fuengine::ControlAxis;
  for (ControlAxis a :
       {ControlAxis::Roll, ControlAxis::Pitch, ControlAxis::Rudder,
        ControlAxis::ViewYaw, ControlAxis::ViewPitch, ControlAxis::BrakeLeft,
        ControlAxis::BrakeRight})
    input.set(a, 0.f);
  input.set(ControlAxis::Throttle, startThrottle);
  controls = input.update(0.f);
  now = physics->state();
  wreck.clear();
  crashHeard_ = false;
  stress = {};
  tires = {};
  steps = 0;
  loadMin = loadMax = 1;
  rest();
  snap_ = true;
  trail.clear();
  place(0.f);
}

void Flight::update(float dt) {
  if (reading()) {
    if (briefing) briefing->update(dt);
    physics->hold();
    stopSound();
    if (mixer && instructor)
      instructorVoice.update(
          *mixer, [this](uint16_t id) { return instructor->sound(id); }, true);
    return;
  }
  controls = input.update(dt);
  physics->setBreakups(breakups);
  steps = physics->update(controls, dt);
  const bool wasTowed = now.towed;
  now = physics->state();
  updateTow(dt, wasTowed);
  std::vector<fuengine::FlownStep> flown = physics->takeSteps();
  if (demonstrating()) { // the stick is the instructor's, the look ours
    const auto instructors = [this](const fuengine::AircraftState &s) {
      fuengine::Controls c =
          fuengine::controlsFromSample(fuengine::sampleFromState(s), aircraft);
      c.viewYaw = controls.viewYaw;
      c.viewPitch = controls.viewPitch;
      return c;
    };
    for (fuengine::FlownStep &s : flown) s.controls = instructors(s.state);
    controls = instructors(now);
  }
  lesson.feed(flown, instructorVoice.busy());
  keepLog();
  if (lesson.takeFresh()) trail.clear();
  for (const fuengine::FlownStep &s : flown) {
    if (recorder.recording()) {
      if (s.state.crashed)
        stopRecording();
      else
        recorder.add(s.state);
    }
    trail.add(s.state.position, s.state.time, lesson.onCourse());
    human->feel(s.state.load, static_cast<float>(s.state.time - feltTime_));
    feltTime_ = s.state.time;
  }
  updateWreck(dt);
  unseen_ += dt;
  // Real time, also while paused: it helps to look around.
  trailTurn = std::fmod(trailTurn + dt, glm::two_pi<float>());
  if (!now.crashed)
    lesson.watchGround(now.position.z -
                           world->ground(now.position.x, now.position.y),
                       now.velocity.z);
  if (!physics->paused) {
    const float g = now.load / kGameGravity;
    loadMin = std::min(loadMin, g);
    loadMax = std::max(loadMax, g);
  }
  if (previewing()) orbitYaw = std::fmod(orbitYaw + 15.f * dt, 360.f);
  updateParticles(dt); // before place(), which hands the particles over
  place(dt);
  updateSound();
  updateVoice();
  if (demonstrating())
    handOver();
  else if (lesson.takeDemo())
    goOn([this] { startDemo(); });
}

void Flight::updateWreck(float dt) {
  const double seconds = physics->paused ? 0.0 : dt * physics->timeScale;
  stressed_ += static_cast<float>(seconds);
  // One that never flew, for want of parameters, isn't there to break.
  if (!now.crashed || demonstrating() || !engineError.empty()) return;
  if (!wreck.empty()) {
    knocked_ += wreck.advance(seconds);
    return;
  }
  std::vector<fuengine::Wreckage::Part> boxes;
  for (const ModelPart &p : parts) boxes.push_back({p.halfSize, p.center});
  wreck.start(boxes, now, world);
}

void Flight::handOver() {
  // A demo to be judged after is over with its script and the words to it;
  // one there is nothing to fly after (or that ran on), with its recording.
  if (replaying()) {
    if (now.time >= demoEnd_) stopReplay();
    return;
  }
  const bool flyable = lesson.lesson().flyable;
  const bool said = flyable && lesson.demoSaid() && !instructorVoice.busy();
  if (!said && now.time < demoEnd_) return;
  if (!flyable) {
    stopLesson();
    return;
  }
  // The instructor may finish the sentence.
  goOn([this] { startTry(false, FlightLesson::Opening::YourTurn); });
}

void Flight::goOn(const std::function<void()> &start) {
  const int picked = lesson.selected;
  lesson.selected = static_cast<int>(&lesson.lesson() - lesson.lessons.data());
  try {
    start();
  } catch (const std::exception &e) {
    std::fprintf(stderr, "flight_unlimited: %s\n", e.what());
    stopLesson();
  }
  lesson.selected = picked;
}

void Flight::updateVoice() {
  const std::vector<uint16_t> said = lesson.takeClips();
  if (!mixer || !instructor || !sound || !lesson.voice || !lesson.active()) {
    if (mixer) instructorVoice.clear(*mixer);
    lesson.write(0);
    return;
  }
  if (lesson.takeHush()) instructorVoice.clear(*mixer);
  for (uint16_t clip : said) instructorVoice.say(clip);
  instructorVoice.update(
      *mixer, [this](uint16_t id) { return instructor->sound(id); },
      physics->paused);
  if (!physics->paused) lesson.write(instructorVoice.clip());
}

void Flight::updateSound() {
  if (!mixer || !sounds || !sound || physics->paused) {
    stopSound();
    return;
  }
  // Keeps a looped voice going with these settings, starting it if needed.
  auto drive = [&](Mixer::VoiceId &voice, uint16_t id, float rate, float gain) {
    const VoiceSettings settings{rate, gain, 0.f, true};
    if (voice && mixer->set(voice, settings)) return;
    try {
      voice = mixer->play(sounds->sound(id), settings);
    } catch (const std::exception &) {
      voice = Mixer::kNoVoice; // a sound that doesn't decode: silence
    }
  };
  // The glider has no engine; a wreck's has stopped (0 RPM).
  if (!isGlider(aircraft) && now.rpm > 0) {
    // Time compression pitches the engine, as in the game.
    engineLoops =
        engineMix(aircraft, now.rpm, static_cast<float>(physics->timeScale));
    drive(engineLow_, engineSound(aircraft, EngineSound::LowLoop),
          engineLoops.lowRate, engineLoops.lowGain);
    drive(engineHigh_, engineSound(aircraft, EngineSound::HighLoop),
          engineLoops.highRate, engineLoops.highGain);
  } else {
    mixer->stop(engineLow_);
    mixer->stop(engineHigh_);
    engineLow_ = engineHigh_ = Mixer::kNoVoice;
    engineLoops = {};
  }
  wind = windMix(aircraft, now.airspeed); // along the nose
  drive(wind_, kWindSound, wind.rate, wind.gain);

  // Heard once, over the time compression too.
  auto once = [&](Mixer::VoiceId &voice, uint16_t id, float rate, float gain) {
    mixer->stop(voice);
    try {
      voice = mixer->play(sounds->sound(id), {rate, gain, 0.f, false});
    } catch (const std::exception &) {
      voice = Mixer::kNoVoice;
    }
  };
  const float passed = std::exchange(stressed_, 0.f);
  if (isGlider(aircraft) && !now.crashed && !wrecked()) {
    vario.update(now.velocity.z, passed,
                 passed / std::max(float(physics->timeScale), 0.01f));
    const VoiceSettings tone{vario.rate, vario.gain, 0.f, true,
                             SoundGroup::Vario};
    if (!mixer->set(varioVoice_, tone))
      varioVoice_ = mixer->play(varioTone(), tone);
  } else {
    mixer->stop(varioVoice_);
    varioVoice_ = Mixer::kNoVoice;
    vario = {};
  }
  if (now.crashed)
    stress = {};
  else
    stress.update(aircraft, now.loadShare, now.speedShare, passed);
  if (stress.creak)
    once(creak_, kLoadSound, 1.f, stress.load);
  else if (stress.load > 0)
    mixer->set(creak_, {1.f, stress.load, 0.f, false});
  else
    mixer->stop(creak_);
  if (stress.speed > 0) {
    drive(rattle_, kSpeedSound, 1.f, stress.speed);
  } else {
    mixer->stop(rattle_);
    rattle_ = Mixer::kNoVoice;
  }
  if (now.crashed)
    tires = {};
  else
    tires.update(now.wheelsDown, now.wheelsMoving,
                 glm::length(glm::vec2(now.velocity)), passed);
  for (size_t i = 0; i < squeals_.size(); ++i)
    if (tires.squeal[i] > 0)
      once(squeals_[i], kSquealSound, 1.f, tires.squeal[i]);
  if (tires.rollGain > 0) {
    drive(roll_, kRollSound, tires.rollRate, tires.rollGain);
  } else {
    mixer->stop(roll_);
    roll_ = Mixer::kNoVoice;
  }
  if (std::exchange(ropeGone_, false)) once(rope_, kRopeSound, 1.f, 1.f);
  const bool crashed = now.crashed && engineError.empty() && !demonstrating();
  if (crashed && !crashHeard_) once(crash_, kCrashSound, 1.f, 1.f);
  crashHeard_ = crashed;
  // The game's ten, each a little higher now and then (0x2f73c).
  for (int hard = std::exchange(knocked_, 0); hard > 0; --hard)
    for (Mixer::VoiceId &voice : knocks_) {
      if (mixer->playing(voice)) continue;
      const uint16_t id = kKnockSounds[chance_() % kKnockSounds.size()];
      once(voice, id, 1.f + 0.05f * static_cast<float>(chance_() % 10), 1.f);
      break;
    }
}

void Flight::stopSound() {
  if (mixer) {
    mixer->stop(engineLow_);
    mixer->stop(engineHigh_);
    mixer->stop(wind_);
    mixer->stop(creak_);
    mixer->stop(rattle_);
    mixer->stop(crash_);
    mixer->stop(roll_);
    mixer->stop(varioVoice_);
    for (const Mixer::VoiceId voice : squeals_) mixer->stop(voice);
    for (const Mixer::VoiceId voice : knocks_) mixer->stop(voice);
  }
  engineLow_ = engineHigh_ = wind_ = Mixer::kNoVoice;
  creak_ = rattle_ = crash_ = roll_ = varioVoice_ = Mixer::kNoVoice;
  squeals_.fill(Mixer::kNoVoice);
  knocks_.fill(Mixer::kNoVoice);
}

fuengine::AircraftState Flight::drawn() const {
  fuengine::AircraftState s = now;
  if (!s.crashed && world)
    wheels.stand(s.position, s.axes,
                 [this](double x, double y) { return world->ground(x, y); });
  return s;
}

void Flight::clearSmoke() {
  particles.clear(SmokeTrail::kKind);
  smoke.restart();
}

void Flight::updateParticles(float dt) {
  const float k = area->tileSize / TerrainOptions::kGameTileSize;
  const fuengine::AircraftState shown = drawn();
  const glm::vec3 p = gameToArea(*area, glm::vec3(shown.position));
  const glm::mat4 m = aircraftMatrix(p, shown.axes, k);

  std::vector<glm::vec3> emitters;
  if (rig && !rig->empty())
    for (const auto &emitter : rig->specials)
      emitters.push_back(m * glm::vec4(emitter.position, 1.f));
  const float power = exhaustPower(aircraft, now.rpm);
  // In simulated time: frozen while paused, faster under time compression.
  const float simDt =
      physics->paused ? 0.f : dt * static_cast<float>(physics->timeScale);
  particles.update(simDt);
  smoke.update(particles, simDt, emitters, emitSmoke && !wrecked(), power,
               gameDirection(air()));

  std::vector<ThermalPlumes::Source> sources;
  for (const fuweather::Thermal &t :
       weather->reflections(glm::dvec2(now.position))) {
    const glm::dvec3 foot(t.position, t.base);
    sources.push_back({glm::vec3(gameToAreaPrecise(*area, foot)),
                       gameDirection(world->wind + weather->air(foot))});
  }
  plumes.update(particles, simDt, sources);
}

void Flight::placeWreck(float k) {
  std::vector<glm::vec3> positions;
  positions.reserve(pieces.positions.size());
  for (size_t i = 0; i < parts.size() && i < wreck.pieces().size(); ++i) {
    const fuengine::Wreckage::Piece &piece = wreck.pieces()[i];
    const glm::vec3 p(gameToAreaPrecise(*area, piece.position) -
                      glm::dvec3(camera.origin));
    const glm::mat4 m = aircraftMatrix(p, piece.axes, k);
    for (const glm::vec3 &v : parts[i].mesh.positions)
      positions.push_back(glm::vec3(m * glm::vec4(v, 1.f)));
  }
  positions.resize(pieces.positions.size());
  renderer.setActorTransform(glm::mat4(1.f), true);
  renderer.setActorPositions(positions);
}

void Flight::place(float dt) {
  if (wrecked()) { // as the game does (0x138EF4)
    const fuengine::Wreckage::Piece pilots = wreck.pilots();
    now.position = pilots.position;
    now.axes = pilots.axes;
    now.velocity = now.angularVelocity = glm::vec3(0.f);
    now.load = now.airspeed = now.rpm = 0.f;
    if (isGlider(aircraft)) now.rpm = fuengine::ControlScaling::kLeverMax;
  }
  showModel();
  const float k = area->tileSize / TerrainOptions::kGameTileSize;
  // Everything around the airplane is placed from the whole metre next to it:
  // far out in a large area a float is too coarse, and the cockpit shook.
  const glm::vec3 lastEye = camera.origin + camera.eye(); // in the area
  const fuengine::AircraftState shown = drawn();
  const glm::dvec3 at = gameToAreaPrecise(*area, shown.position);
  camera.origin = glm::vec3(glm::round(at));
  const glm::vec3 p(at - glm::dvec3(camera.origin));
  const glm::mat4 m = aircraftMatrix(p, shown.axes, k);
  // The control surfaces as the game draws them for these values.
  const std::array<float, 3> surfaces{now.elevator, now.aileron, now.rudder};
  const std::vector<float> moved = aircraftParameters(
      aircraft, std::span<const float, 3>(surfaces), now.rpm, now.load);
  // Mirrored terrain reaches past the area: keep the window in view.
  camera.viewRange =
      render.mirror ? (render.mirrorRadius + 1) * area->tileSize * 1.5f : 0.f;
  // The look keys (I, J, K, L) turn the view while they are held.
  const float keyYaw = controls.viewYaw * 135.f,
              keyPitch = controls.viewPitch * 60.f;

  // The lesson's arrow, before the pilot's eye in every view. Without a
  // cockpit model the eye is where the game has it.
  const auto errors = lesson.guidance();
  glm::mat4 arrow(1.f);
  if (errors) {
    const glm::vec3 eye = cockpit.positions.empty()
                              ? glm::vec3(0.f, 1.f, 0.f)
                              : eyeOffset + glm::vec3(0.f, eyeHeight, 0.f);
    arrow = m *
            glm::translate(glm::mat4(1.f), eye + lessonArrowPlace(aircraft)) *
            glm::mat4(lessonArrowTurn(errors->noseHigh, errors->rolledRight,
                                      errors->noseRight));
  }
  renderer.setMarkerTransform(arrow, errors.has_value());
  placeTowplane(k);

  renderer.setParticles(
      particles.mesh(lastEye, glm::vec3(0, 1, 0), render.smokePuffs));

  if (wrecked()) placeWreck(k);
  if (fromPilot(seenFrom())) {
    const bool fixed = view == View::Forward;
    const bool model = !cockpit.positions.empty() && !wrecked() && !fixed;
    if (!wrecked())
      renderer.setActorTransform(m * glm::translate(glm::mat4(1.f), eyeOffset),
                                 model);
    if (render.shadowOnGround && !wrecked())
      renderer.setOutsideTransform(m, rig && !rig->empty()
                                          ? rig->posed(exteriorRest, moved)
                                          : exteriorRest);
    // The pilot's real head; the forward view stays straight ahead.
    const HeadPose real = fixed ? HeadPose{} : tracked;
    // The head as the engine swings it, in the model's axes (right, up, back).
    const glm::vec3 sway = headMotion && !fixed
                               ? glm::vec3(now.head.x, now.head.z, -now.head.y)
                               : glm::vec3(0.f);
    const glm::vec3 eye = glm::vec3(0, eyeHeight, 0) + sway + real.offset;
    if (model) {
      std::vector<glm::vec3> positions =
          cockpitRig && !cockpitRig->empty()
              ? cockpitRig->posed(cockpitRest, moved)
              : cockpitRest;
      if (yawString) {
        // From the aircraft's axes (right, forward, up) to the model's.
        const auto local = [](const glm::vec3 &b) {
          return glm::vec3(b.x, b.z, -b.y);
        };
        const glm::vec3 speed =
            glm::transpose(now.axes) * (now.velocity - air());
        stringFlow.follow(yawString->airflow(local(speed),
                                             local(now.angularVelocity),
                                             eyeOffset),
                          dt);
        yawString->appendRibbon(stringFlow.direction, kStringSegments, eye,
                                pixelSize(fov, renderer.height()), positions);
      }
      renderer.setActorPositions(positions);
    }
    if (model && panel && panelImage) {
      InstrumentReadings in;
      in.airspeed = now.airspeed;
      in.verticalSpeed = now.velocity.z;
      in.load = now.load / kGameGravity;
      in.telltales = true;
      in.loadMin = loadMin;
      in.loadMax = loadMax;
      in.rpm = now.rpm;
      in.altitude = altitudeFeet();
      in.asGame = !fixBugs; // the game's unit slips, unless fixed
      if (needles)
        paintNeedles(*panelImage, panelClean, *panel, in);
      else
        *panelImage = panelClean;
      renderer.refreshTexture(panelImage);
    }
    // The eye, looking along the nose turned by the mouse and the keys, and
    // from there by the pilot's real head.
    const glm::vec3 wing = glm::normalize(glm::vec3(m[0])),
                    top = glm::normalize(glm::vec3(m[1])),
                    back = glm::normalize(glm::vec3(m[2]));
    const float yaw = fixed ? 0.f
                            : std::clamp(lookYaw + keyYaw, -180.f, 180.f) +
                                  real.yaw,
                pitch = fixed ? 0.f
                              : std::clamp(lookPitch + keyPitch + real.pitch,
                                           -90.f, 90.f);
    const glm::mat4 head =
        glm::rotate(glm::mat4(1.f), glm::radians(-yaw), {0, 1, 0}) *
        glm::rotate(glm::mat4(1.f), glm::radians(pitch), {1, 0, 0}) *
        glm::rotate(glm::mat4(1.f), glm::radians(real.roll), {0, 0, 1});
    OrbitCamera::Pose pose;
    pose.eye = glm::vec3(m * glm::vec4(eyeOffset + eye, 1.f));
    pose.axes = glm::mat3(wing, top, back) * glm::mat3(head);
    pose.fovY = fov;
    pose.nearPlane = 1.f * k;
    pose.farPlane = std::max(camera.sceneRadius * 3.f, camera.viewRange);
    pose.cockpitNear = 0.05f * k;
    pose.cockpitFar = 30.f * k;
    camera.pose = pose;
    camera.target = pose.eye; // the mirrored window follows the eye
    snap_ = true;
    return;
  }

  if (!wrecked()) renderer.setActorTransform(m, true);
  if (rig && !rig->empty() && !wrecked())
    renderer.setActorPositions(rig->posed(exteriorRest, moved));
  camera.pose.reset();
  camera.target = p;
  // All the pieces in the picture, from wherever it was seen last.
  float clear = 0.f;
  if (wrecked()) {
    camera.target = glm::vec3(gameToAreaPrecise(*area, wreck.middle()) -
                              glm::dvec3(camera.origin));
    clear = std::max(5.f, 2.5f * wreck.spread());
  }
  if (view != View::Orbit) {
    // Behind the aircraft: along its heading, eased (kept while it points
    // straight up or down).
    const glm::vec3 f = gameDirection(now.axes[1]);
    if ((!wrecked() || snap_) && f.x * f.x + f.z * f.z > 1e-4f) {
      const float want = glm::degrees(std::atan2(-f.x, -f.z));
      const float diff = std::fmod(want - chaseYaw + 540.f, 360.f) - 180.f;
      chaseYaw += snap_ || dt <= 0 ? diff : diff * std::min(1.f, dt * 3.f);
      chaseYaw = std::fmod(chaseYaw, 360.f);
    }
    camera.yaw = chaseYaw + chaseLook - keyYaw;
    camera.pitch = std::clamp(chasePitch - keyPitch, -89.f, 89.f);
    camera.distance = std::max(chaseDistance, clear) * k;
  } else {
    camera.yaw = orbitYaw - keyYaw;
    camera.pitch = std::clamp(orbitPitch - keyPitch, -89.f, 89.f);
    camera.distance = std::max(orbitDistance, clear) * k;
  }
  if (wrecked()) { // it ends low: over the hills around, not under them
    const glm::dvec3 middle = wreck.middle();
    const auto buried = [&] { // the area's z runs south
      const glm::vec3 from = (camera.eye() - camera.target) / k;
      const double x = middle.x + from.x, y = middle.y - from.z;
      return middle.z + from.y < world->ground(x, y) + 2.0;
    };
    while (camera.pitch < 85.f && buried()) camera.pitch += 2.f;
  }
  snap_ = false;
}

void Flight::nextView() {
  setView(kAllViews[(static_cast<size_t>(view) + 1) % kAllViews.size()]);
}

void Flight::setView(View v) {
  view = v;
  showModel();
  if (!fromPilot(v)) camera.pose.reset();
  snap_ = true;
}

void Flight::setPreview(bool on) {
  if (on == previewing()) return;
  if (on) {
    previewed_ = {view, orbitYaw, orbitPitch, orbitDistance};
    setView(View::Orbit);
    orbitPitch = 12.f;
    orbitDistance = 40.f;
    return;
  }
  orbitYaw = previewed_->yaw;
  orbitPitch = previewed_->pitch;
  orbitDistance = previewed_->distance;
  setView(previewed_->view);
  previewed_.reset();
}

View Flight::seenFrom() const {
  return fromPilot(view) && wrecked() && wreck.time() >= kInWreck ? View::Chase
                                                                  : view;
}

void Flight::turn(float dx, float dy) {
  switch (seenFrom()) {
  case View::Cockpit: // drag right: look right; down: look down
    lookYaw = std::clamp(lookYaw + dx * 0.3f, -180.f, 180.f);
    lookPitch = std::clamp(lookPitch - dy * 0.3f, -90.f, 90.f);
    break;
  case View::Forward: // fixed
    break;
  case View::Chase:
    chaseLook = std::fmod(chaseLook - dx * 0.4f, 360.f);
    chasePitch = std::clamp(chasePitch + dy * 0.4f, -89.f, 89.f);
    break;
  case View::Orbit:
    orbitYaw = std::fmod(orbitYaw - dx * 0.4f, 360.f);
    orbitPitch = std::clamp(orbitPitch + dy * 0.4f, -89.f, 89.f);
    break;
  }
}

void Flight::zoom(float factor) {
  switch (seenFrom()) {
  case View::Cockpit:
  case View::Forward:
    fov = std::clamp(fov * factor, 20.f, 110.f);
    break;
  case View::Chase:
    chaseDistance = std::clamp(chaseDistance * factor, 6.f, 500.f);
    break;
  case View::Orbit:
    orbitDistance = std::clamp(orbitDistance * factor, 6.f, 5000.f);
    break;
  }
}

void Flight::lookAhead() {
  lookYaw = lookPitch = 0;
  chaseLook = 0;
  chasePitch = 12.f;
}

float Flight::altitudeFeet() const {
  const auto z = static_cast<float>(now.position.z);
  return altimeter ? altimeter->feet(z) : z * Altimeter::kFeetPerMetre;
}

Readout Flight::readout() const {
  Readout r;
  const glm::mat3 &ax = now.axes;
  r.wind = this->air();
  const glm::vec3 air = glm::transpose(ax) * (now.velocity - r.wind);
  const float speed = glm::length(air);
  const auto z = static_cast<float>(now.position.z);
  r.aboveGround = z - world->ground(now.position.x, now.position.y);
  if (altimeter) r.altimeterFeet = altimeter->feet(z);
  r.airspeed = speed;
  r.groundSpeed = glm::length(glm::vec2(now.velocity));
  r.climb = now.velocity.z;
  r.heading = glm::degrees(std::atan2(ax[1].x, ax[1].y));
  if (r.heading < 0) r.heading += 360.f;
  if (r.heading >= 359.5f) r.heading = 0; // shown as 000, not 360
  r.pitch = glm::degrees(std::asin(std::clamp(ax[1].z, -1.f, 1.f)));
  r.bank = glm::degrees(std::atan2(-ax[0].z, ax[2].z));
  if (speed > 0.5f) {
    r.alpha = glm::degrees(std::atan2(-air.z, air.y));
    r.beta = glm::degrees(std::asin(std::clamp(air.x / speed, -1.f, 1.f)));
  }
  r.load = now.load / kGameGravity;
  r.rates = glm::degrees(now.angularVelocity);
  return r;
}

std::string Flight::title() const {
  std::string plane = aircraftName(aircraft);
  if (demo) plane = "placeholder aircraft (flies as the " + plane + ")";
  return plane + " over " + (area ? area->name : std::string("nothing"));
}

std::string Flight::screenshot() {
  char name[64];
  std::snprintf(name, sizeof name, "flight_unlimited_shot_%03d.png", shots++);
  writePng(picture(), name);
  std::printf("wrote %s\n", name);
  return name;
}

} // namespace fu
