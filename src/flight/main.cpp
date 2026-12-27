// flight_unlimited: flies an aircraft over one of Flight Unlimited's areas
// with one of the flight engines (src/engine), drawn with gfx1993 as
// fu_viewer draws.
//
//   flight_unlimited [--data DATA] [--area AREA] [--aircraft AIRCRAFT]
//             [--engine ID] [--height M] [--speed M/S] [--view VIEW]
//             [--start PLACE] [--human ID] [--no-flare] [--head-tracking]
//             [--breaks LIMITS] [--no-ground-crash] [--no-fixes]
//             [--weather ID] [--wind STRENGTH[,TO]]
//             [--lesson N [--analyzer ID] [--no-briefing] [--no-demo]]
//             [--record] [--replay FILE]
//             [--fly] [--headless [--seconds S] [--out FILE]]
//
// It starts with a menu (FlightMenu.h); --lesson and --fly go straight into
// the air.
// The aircraft starts well above the terrain (over the area's highest
// ground), over the runway and along it, in level flight at its cruise speed
// and power; the keyboard flies it (fuengine's default layout). Without
// --data the game is a CD image next to the program (fu/FindGame.h); without
// that either, a placeholder flies over placeholder hills.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>

#include "Flight.h"
#include "fu/FindGame.h"
#include "fu/Mesh.h"
#include "fu/Version.h"
#include "fuengine/Fu1995Engine.h"

#ifdef FUVIEW_HAS_SDL
#include <SDL.h>
#include <imgui.h>

#include "FlightMenu.h"
#include "FlightPanel.h"
#include "FrameTimes.h"
#include "fuengine/SdlInput.h"
#endif

namespace fu {
namespace {

void usage() {
  std::printf(
      "usage: flight_unlimited [--data DATA] [--area AREA] [--areas FOLDER]\n"
      "                 [--aircraft AIRCRAFT]\n"
      "                 [--engine ID] [--params FILE] [--height M]\n"
      "                 [--start PLACE] [--speed M/S] [--view V]\n"
      "                 [--human ID] [--no-flare] [--head-tracking]\n"
      "                 [--breaks LIMITS] [--no-ground-crash] [--no-fixes]\n"
      "                 [--weather ID] [--wind STRENGTH[,TO]]\n"
      "                 [--lesson N [--analyzer ID] [--no-briefing] "
      "[--no-demo]]\n"
      "                 [--record] [--replay FILE]\n"
      "                 [--fly] [--headless [--seconds S] [--out FILE]]\n"
      "                 [--resolution WIDTHxHEIGHT] [--scale N]\n"
      "\n"
      "  --data DATA    the game: its CD image or a folder with the CD's "
      "files\n"
      "                 (default: a CD image, *.iso or *.bin, in this "
      "program's\n"
      "                 folder, the Windows 95 disc's first), or none: a\n"
      "                 placeholder over placeholder hills, as without an "
      "image\n"
      "  --area AREA    denali, sugarloaf, sedona, springfield,\n"
      "                 skybryce, dinan, or 0..5; with the Windows 95 disc\n"
      "                 also frontroyal, glacier, newhampshire, bordeaux,\n"
      "                 california, or 6..10; or a custom area's name;\n"
      "                 otherwise the one picked last, at first sedona\n"
#ifdef FUVIEW_HAS_AREAS
      "  --areas FOLDER custom areas are here, not in the current folder, "
      "this\n"
      "                 program's, or\n"
#ifdef _WIN32
      "                 %%LOCALAPPDATA%%\\fu1995\\areas\n"
#else
      "                 $XDG_DATA_HOME/fu1995/areas (~/.local/share if that\n"
      "                 isn't set)\n"
#endif
#endif
      "  --aircraft A   extra, decathlon, pitts, sukhoi, grob, or 0..4 "
      "(default:\n"
      "                 the lesson's, else extra)\n"
      "  --engine ID    the flight engine: fu1995 (the game's own, ported; "
      "the\n"
      "                 default with the game), simple (the default without, "
      "and "
      "on\n"
      "                 the ground) or ballistic\n"
      "  --params FILE  parameters for fu1995 from a file (or "
      "$FU1995_PARAMS)\n"
      "                 instead of the game's FLIGHT.EXE\n"
      "  --height M     start this high above the area's highest ground\n"
      "                 (default 300), over the runway and along it\n"
      "  --start PLACE  air (default), runway or taxiway, standing there "
      "(engine\n"
      "                 fu1995 or simple, not in a lesson); the glider "
      "starts on\n"
      "                 the runway, behind its tow plane;\n"
      "                 towplane: on the runway, where the glider's tow plane "
      "waits\n"
      "  --speed M/S    the speed to start at (default: the aircraft's "
      "cruise)\n"
      "  --view V       cockpit (default), forward (the same without the "
      "cockpit),\n"
      "                 chase or orbit\n"
      "  --human ID     what the g and the sun do to your sight: fu1995 "
      "(default,\n"
      "                 the game's own) or none\n"
      "  --no-flare     no lens flare\n"
      "  --head-tracking  the cockpit view follows your head, tracked by\n"
      "                 opentrack (its output \"UDP over network\" to "
      "127.0.0.1,\n"
      "                 port 4242)\n"
      "  --breaks L     what breaks the airplane in the air (engine fu1995):\n"
      "                 strict (default, 1.5 times its limits), normal (1.8\n"
      "                 times, as the game starts) or never\n"
      "  --no-ground-crash  hitting the ground doesn't break it\n"
#ifdef FUVIEW_HAS_FIXES
      "  --no-fixes     show the game's own bugs as they are\n"
#endif
      "  --weather ID   how the air moves: fu1995 (the game's own thermals "
      "and\n"
      "                 wind), custom (thermals in any area, more on sunny\n"
      "                 slopes) or none; without it fu1995 in the game's "
      "areas\n"
      "                 and custom in others; only the glider has thermals\n"
      "  --wind S[,TO]  calm (default), breeze, moderate, strong or full, and "
      "where\n"
      "                 it blows to: north (default), northeast, east, ...\n"
      "  --lesson N     fly the game's lesson N (0..34), judged as it is "
      "flown;\n"
      "                 without the game, 0 (level), 2 (the level game) or 6 "
      "(a "
      "loop),\n"
      "                 placeholders\n"
      "  --analyzer ID  the grading engine: fu1995 (default, the game's own)\n"
      "  --no-briefing  without the lesson's whiteboard first\n"
      "  --no-demo      without the instructor's demonstration first\n"
      "  --fly          straight into the air, without the menu first (so does "
      "--lesson)\n"
      "  --record       record the flight from the start, as F5 does\n"
      "  --replay FILE  fly a recording made over this area first\n"
      "  --version      print the version and quit\n"
      "  --headless     fly without a window, hands off, then render one "
      "image\n"
      "  --seconds S    for this long (default 3)\n"
      "  --out FILE     that image (.png or .ppm; default "
      "flight_unlimited.png)\n"
      "\n"
      "  --silent       do not play sounds by default\n"
      "  --resolution   renders at the given resolution\n"
      "  --scale N      window pixels per rendered pixel at the start "
      "(default\n"
      "                 1, more for a small picture: the menu needs 800x500)\n"
      "What you change in the options is kept for the next time, in\n"
#ifdef _WIN32
      "%%APPDATA%%\\fu1995\\settings.conf; "
#else
      "$XDG_CONFIG_HOME/fu1995/settings.conf (~/.config if that isn't set); "
#endif
      "the\n"
      "options above count for this run. --headless leaves it alone.\n"
      "The location picked last in the menu is kept too, in location.conf "
      "there.\n"
      "\n"
      "Keys: arrows/WASD = stick (up pushes forward), Z / X = rudder, = / - =\n"
      "throttle (the glider's airbrakes), 1 ... 9, 0 = throttle 10 ... 100 "
      "%%,\n"
      "PgUp / PgDn = trim nose up / down (it stays), B = brakes (, / . = the\n"
      "left / right one), I J K L = look while\n"
      "held, C = view, R = restart, P = pause, M = sound, PrtSc = screenshot,\n"
      "T = start the lesson over, or take over from its demo, F1 = panel, F2 = "
      "lesson, F3 = flight path, F4 = notepad, F5 = record the flight, Esc = "
      "pause: settings, the "
      "controls, back to the menu. Mouse: "
      "drag to look or turn the camera, wheel\n"
      "to zoom, double-click to look ahead. With the game's data and a sound\n"
      "device: the engine and the wind, as the game plays them.\n");
}

bool parse(int argc, char **argv, FlightArgs &a) {
  for (int i = 1; i < argc; ++i) {
    const std::string s = argv[i];
    a.given.insert(s);
    auto next = [&]() -> std::string {
      if (i + 1 >= argc) throw std::runtime_error("missing value for " + s);
      return argv[++i];
    };
    auto number = [&]() {
      const std::string v = next();
      char *end = nullptr;
      const float f = std::strtof(v.c_str(), &end);
      if (end == v.c_str() || *end || !std::isfinite(f))
        throw std::runtime_error(s + ": not a number: " + v);
      return f;
    };
    if (s == "--help" || s == "-h")
      return false;
    else if (s == "--data")
      a.data = next();
    else if (s == "--area")
      a.area = next();
#ifdef FUVIEW_HAS_AREAS
    else if (s == "--areas")
      a.areas = next();
#endif
    else if (s == "--aircraft")
      a.aircraft = next();
    else if (s == "--engine")
      a.engine = next();
    else if (s == "--params")
      fuengine::Fu1995Engine::setParametersFile(next());
    else if (s == "--height")
      a.height = number();
    else if (s == "--speed")
      a.speed = number();
    else if (s == "--start") {
      const std::string place = next();
      if (place == "air")
        a.startAt = StartAt::Air;
      else if (place == "runway")
        a.startAt = StartAt::Runway;
      else if (place == "taxiway")
        a.startAt = StartAt::Taxiway;
      else if (place == "towplane")
        a.startAt = StartAt::Towplane;
      else
        throw std::runtime_error("--start: air, runway, taxiway or towplane");
    } else if (s == "--view")
      a.view = next();
    else if (s == "--human")
      a.human = next();
    else if (s == "--breaks")
      a.breakups.air = parseStrength(next());
    else if (s == "--no-ground-crash")
      a.breakups.ground = false;
#ifdef FUVIEW_HAS_FIXES
    else if (s == "--no-fixes")
      a.fixBugs = false;
#endif
    else if (s == "--weather")
      a.weather = next();
    else if (s == "--wind") {
      const std::string wind = next();
      const size_t comma = wind.find(',');
      a.conditions.wind = fuweather::parseWindStrength(wind.substr(0, comma));
      if (comma != std::string::npos)
        a.conditions.windTo =
            fuweather::parseWindDirection(wind.substr(comma + 1));
    } else if (s == "--no-flare")
      a.lensFlare = false;
    else if (s == "--head-tracking")
      a.headTracking = true;
    else if (s == "--lesson") {
      const float n = number();
      if (n < 0 || n > 34 || n != std::floor(n))
        throw std::runtime_error("--lesson: 0 to 34");
      a.lesson = static_cast<int>(n);
      a.menu = false;
    } else if (s == "--analyzer")
      a.analyzer = next();
    else if (s == "--no-briefing")
      a.briefing = false;
    else if (s == "--no-demo")
      a.demo = false;
    else if (s == "--fly")
      a.menu = false;
    else if (s == "--record")
      a.record = true;
    else if (s == "--replay") {
      a.replay = next();
      a.menu = false;
    } else if (s == "--headless")
      a.headless = true;
    else if (s == "--seconds")
      a.seconds = std::clamp(number(), 0.f, 3600.f);
    else if (s == "--out")
      a.out = next();
    else if (s == "--silent")
      a.sound = false;
    else if (s == "--resolution") {
      int width = 0, height = 0;
      const std::string res = next();
      if (sscanf(res.c_str(), "%dx%d", &width, &height) != 2 || width < 1 ||
          height < 1) {
        throw std::runtime_error("Unable to parse --resolution " + res);
      }
      a.resolution_w = width;
      a.resolution_h = height;
    } else if (s == "--scale") {
      a.scale = static_cast<int>(number());
      if (a.scale <= 0) {
        throw std::runtime_error("--scale must be positive and greate than 1");
      }
    } else
      throw std::runtime_error("unknown argument " + s);
  }
  return true;
}

// Without --data: the CD image next to the program, if there is one.
void findGame(FlightArgs &a) {
  if (a.given.count("--data")) {
    if (a.data == "none") a.data.clear();
    return;
  }
  if (const auto image = findGameImage(programFolders())) {
    a.data = image->path;
    std::printf("the game: %s (the %s disc)\n", image->path.c_str(),
                image->windows95 ? "Windows 95" : "DOS");
  }
}

// How the lesson went, for a run without a window.
void printLesson(const FlightLesson &l) {
  const auto &p = l.follower().progress();
  std::printf("lesson %d, %s, judged by %s\n", l.lesson().number,
              l.lesson().name.c_str(), l.follower().analyzer().name.c_str());
  if (l.demonstrating()) std::printf("  the instructor flies\n");
  for (const FlightLesson::Step &s : l.steps())
    std::printf("  %6.2f s  step %2d  %s, penalty %.1f\n", s.time, s.step,
                l.stepName(s.step).c_str(), s.penalty);
  for (const FlightLesson::Line &line : l.log())
    std::printf("  %6.2f s  %s\n", line.time, line.text.c_str());
  if (const std::string hint = l.restartHint(); !hint.empty())
    std::printf("  %s\n", hint.c_str());
  if (!l.following()) return;
  std::printf("  now: %s", l.phase().c_str());
  for (const auto &h : p.hints)
    std::printf("; %s (%.0f)", h.text.c_str(), h.error);
  std::printf("\n");
}

int runHeadless(Flight &f) {
  const float frame = 1.f / 60.f; // as a window's frames would come
  const long frames = std::lround(f.args.seconds / frame);
  for (long i = 0; i < frames; ++i) f.update(frame);
  const auto t0 = std::chrono::steady_clock::now();
  f.stopRecording();
  f.draw();
  const double ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
  writeImage(f.picture(), f.args.out);
  std::printf("wrote %s (%s view, %dx%d, %zu triangles, %.1f ms)\n",
              f.args.out.c_str(), viewName(f.view), f.renderer.width(),
              f.renderer.height(), f.renderer.stats().triangles, ms);
  const Readout r = f.readout();
  std::printf("after %.1f s, %s: %.0f m above the ground, %.1f m/s, "
              "heading %03.0f, pitch %+.0f, bank %+.0f, %.2f g%s%s\n",
              f.now.time, f.physics->engine().name.c_str(), r.aboveGround,
              r.airspeed, r.heading, r.pitch, r.bank, r.load,
              f.now.crashed ? ", " : "",
              f.now.crashed ? fuengine::crashText(f.now.cause) : "");
  if (r.wind != glm::vec3(0.f))
    std::printf("the air moves %+.1f m/s east, %+.1f north, %+.1f up\n",
                r.wind.x, r.wind.y, r.wind.z);
  if (f.lesson.active()) printLesson(f.lesson);
  return 0;
}

#ifdef FUVIEW_HAS_SDL
// The window opens at the picture's size, unless the menu doesn't fit in that:
// then at the first multiple of it that is large enough.
int windowScale(int width, int height) {
  constexpr int kLeastWidth = 800, kLeastHeight = 500;
  int scale = 1;
  while (width * scale < kLeastWidth || height * scale < kLeastHeight) ++scale;
  return scale;
}

// The window, with the menu and one flight after the other.
class Window {
public:
  explicit Window(const FlightArgs &args) : args_(args), context_(args) {
    file_.open(context_.settings, args.given);
    context_.location.open(args_, context_.settings);
  }
  int run();

private:
  // Loads a flight and starts it. Throws.
  void begin(const FlightArgs &a);
  // The flight is over: back to the menu.
  void end();
  void saveSettings();
  void openSound();
  void addPad(int deviceIndex);
  void bindStick(const Pad &pad);
  void updateSticks();
  void removePad(SDL_JoystickID id);
  void event(const SDL_Event &e);
  void flightEvent(const SDL_Event &e, const fuengine::StickButtons &pressed);
  void key(const SDL_KeyboardEvent &e);
  fuengine::StickButtons stickPressed(const SDL_Event &e);
  void perform(fuengine::ButtonAction action);
  void act(PauseScreen::Action action);
  void drawFlight(float dt);
  void drawMenu(float dt);

  FlightArgs args_;
  MenuContext context_;
  SettingsFile file_;
  std::chrono::steady_clock::time_point saved_{}; // the settings, last
  SDL_Window *window_ = nullptr;
  SDL_Renderer *sdl_ = nullptr;
  Image image_;            // the flight's picture
  PictureTexture picture_; // and on the graphics card
  SDL_AudioDeviceID audio_ = 0;
  std::unique_ptr<FlightPanel> panel_;
  std::unique_ptr<FlightMenu> menu_; // made when it is first needed
  std::unique_ptr<Flight> flight_;   // null: the menu shows
  PauseScreen pause_;
  bool running_ = true, dragging_ = false;
  FrameTimes times_;
};

// Sound, if there is a device; it flies without. The game's sounds are the
// flight's, the mixer is there for all of them.
void Window::openSound() {
  if (args_.data.empty() || SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return;
  SDL_AudioSpec want{}, have{};
  want.freq = 44100;
  want.format = AUDIO_F32SYS;
  want.channels = 2;
  want.samples = 1024; // about 23 ms
  want.callback = [](void *mixer, Uint8 *stream, int bytes) {
    static_cast<Mixer *>(mixer)->mix(reinterpret_cast<float *>(stream),
                                     bytes / (2 * sizeof(float)));
  };
  auto mixer = std::make_shared<Mixer>(want.freq);
  want.userdata = mixer.get();
  // SDL converts if the device wants another rate; the format stays ours.
  audio_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
  if (!audio_) {
    std::fprintf(stderr, "no sound: %s\n", SDL_GetError());
    return;
  }
  context_.settings.apply(*mixer);
  context_.mixer = std::move(mixer);
  SDL_PauseAudioDevice(audio_, 0);
}

void Window::begin(const FlightArgs &a) {
  auto f = std::make_unique<Flight>(a);
  // Other targets every time.
  f->lesson.seed = std::random_device{}();
  f->mixer = context_.mixer;
  f->load();
  context_.settings.apply(*f);
  if (a.lesson >= 0 && !a.briefing) // read in the menu, or not wanted
    f->lesson.lessons[f->lesson.selected].briefingSeen = true;
  // The physics keeps its fixed step on a thread of its own, so a slow frame
  // cannot stretch it. Only here: runHeadless advances the flight by a fixed
  // 1/60 s per call as fast as it can, and a thread following the clock
  // instead would make that neither fixed nor repeatable.
  f->setThreaded(true);
  // The joysticks, as they are held now; the levers as load() set them.
  for (const fuengine::AxisBinding &b : context_.input.axisBindings())
    f->input.bind(b);
  for (const fuengine::KeyBinding &b : context_.input.keyBindings())
    if (fuengine::keys::keySource(b.key).device >= 0) f->input.bind(b);
  for (const auto &[id, pad] : context_.pads)
    fuengine::readAxes(f->input, pad.joystick);
  flight_ = std::move(f);
  // The arrows fly now.
  ImGui::GetIO().ConfigFlags &=
      ~(ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad);
  ImGui::GetIO().ConfigNavCursorVisibleAlways = false;
}

// What was changed since the last time, also in the flight's own windows.
void Window::saveSettings() {
  if (flight_) context_.settings.take(*flight_);
  file_.save(context_.settings);
  saved_ = std::chrono::steady_clock::now();
}

void Window::end() {
  bool logged = false, mastered = false;
  std::string problem;
  if (flight_) {
    flight_->closeLog();
    logged = flight_->logged;
    mastered = flight_->mastered;
    problem = flight_->logProblem;
    pause_.close(*flight_);
    context_.settings.take(*flight_);
    flight_->stopSound();
    if (flight_->mixer) flight_->instructorVoice.clear(*flight_->mixer);
  }
  if (!menu_) menu_ = std::make_unique<FlightMenu>(sdl_, args_, context_);
  if (flight_) {
    for (const FlightLesson::Choice &c : flight_->lesson.lessons) {
      if (c.demoSeen) menu_->demosSeen.insert(c.number);
      if (c.tried) menu_->lessonsTried.insert(c.number);
    }
    menu_->greeted |= flight_->lesson.greeted;
  }
  panel_->endFlight();
  flight_.reset();
  dragging_ = false;
  if (logged || !problem.empty())
    menu_->openLogbook(problem, mastered);
  else
    menu_->open();
}

// The name a joystick's set-up is stored under: its GUID, which is the
// model's, and a number for the second of the same.
std::string joystickKey(SDL_Joystick *joystick, const Pads &others) {
  char guid[33];
  SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(joystick), guid, sizeof guid);
  std::string key = guid;
  for (int n = 2;
       std::any_of(others.begin(), others.end(),
                   [&](const auto &o) { return o.second.key == key; });
       ++n)
    key = std::string(guid) + "_" + std::to_string(n);
  return key;
}

// A gamepad gets the layout fu_joytest shows (SdlInput.h), another joystick
// what the player has picked for it, or what one like it usually does.
void Window::addPad(int deviceIndex) {
  Pad pad;
  pad.joystick = SDL_JoystickOpen(deviceIndex);
  if (!pad.joystick) return;
  const SDL_JoystickID id = SDL_JoystickInstanceID(pad.joystick);
  if (SDL_IsGameController(deviceIndex)) {
    pad.controller = SDL_GameControllerOpen(deviceIndex);
    const auto defaults = fuengine::gamepadDefaults(deviceIndex, id);
    context_.input.bind(defaults);
    if (flight_) flight_->input.bind(defaults);
  } else {
    pad.key = joystickKey(pad.joystick, context_.pads);
    pad.setup = fuengine::stickDefaults(fuengine::stickKind(pad.joystick),
                                        pad.joystick);
    for (int i = 0; i < SDL_JoystickNumHats(pad.joystick); ++i)
      pad.hats.push_back(SDL_JoystickGetHat(pad.joystick, i));
    const auto &picked = context_.settings.joysticks;
    if (const auto it = picked.find(pad.key); it != picked.end())
      if (auto setup = fuengine::parseStickSetup(it->second, pad.setup))
        pad.setup = std::move(*setup);
    bindStick(pad);
  }
  context_.pads[id] = pad;
}

void Window::bindStick(const Pad &pad) {
  const auto bindings =
      fuengine::stickBindings(SDL_JoystickInstanceID(pad.joystick), pad.setup);
  for (auto *input : {&context_.input, flight_ ? &flight_->input : nullptr}) {
    if (!input) continue;
    input->unbindDevice(SDL_JoystickInstanceID(pad.joystick));
    input->bind(bindings);
    fuengine::readAxes(*input, pad.joystick);
  }
}

// Those the controls page has changed.
void Window::updateSticks() {
  for (auto &[id, pad] : context_.pads) {
    if (!pad.changed) continue;
    pad.changed = false;
    context_.settings.joysticks[pad.key] = fuengine::stickText(pad.setup);
    bindStick(pad);
    // A lever whose ends were set is in use already.
    if (const int axis = std::exchange(pad.ranged, -1); axis >= 0 && flight_)
      flight_->input.setAxis(id, axis,
                             SDL_JoystickGetAxis(pad.joystick, axis) / 32767.f);
  }
}

void Window::removePad(SDL_JoystickID id) {
  auto it = context_.pads.find(id);
  if (it == context_.pads.end()) return;
  // Before closing, so its last reading stops holding a control over.
  context_.input.unbindDevice(id);
  if (flight_) flight_->input.unbindDevice(id);
  if (it->second.controller) SDL_GameControllerClose(it->second.controller);
  SDL_JoystickClose(it->second.joystick);
  context_.pads.erase(it);
}

void Window::event(const SDL_Event &e) {
  panel_->processEvent(e);
  switch (e.type) {
  case SDL_QUIT:
    running_ = false;
    return;
  // Sticks plugged in or pulled out are picked up; those present at the start
  // arrive as SDL_JOYDEVICEADDED too, so opening happens here only.
  case SDL_JOYDEVICEADDED:
    addPad(e.jdevice.which); // a device index here
    return;
  case SDL_JOYDEVICEREMOVED:
    removePad(e.jdevice.which); // an instance id here
    return;
  default:
    break;
  }
  const fuengine::StickButtons pressed = stickPressed(e);
  if (flight_)
    flightEvent(e, pressed);
  else
    menu_->event(e);
}

// What the buttons and hats of a joystick that isn't a gamepad are to do, of
// those this event presses.
fuengine::StickButtons Window::stickPressed(const SDL_Event &e) {
  fuengine::StickButtons out;
  if (e.type == SDL_JOYBUTTONDOWN) {
    const auto it = context_.pads.find(e.jbutton.which);
    if (it == context_.pads.end()) return out;
    const auto &buttons = it->second.setup.buttons;
    if (e.jbutton.button < buttons.size())
      out.push_back(buttons[e.jbutton.button]);
  } else if (e.type == SDL_JOYHATMOTION) {
    const auto it = context_.pads.find(e.jhat.which);
    if (it == context_.pads.end() || e.jhat.hat >= it->second.hats.size())
      return out;
    Pad &pad = it->second;
    const Uint8 before = std::exchange(pad.hats[e.jhat.hat], e.jhat.value);
    for (int d = 0; d < 4; ++d)
      if (e.jhat.value & ~before & fuengine::hatMask(d))
        out.push_back(pad.setup.hats[e.jhat.hat * 4 + d]);
  }
  return out;
}

void Window::flightEvent(const SDL_Event &e,
                         const fuengine::StickButtons &pressed) {
  using fuengine::ButtonAction;
  Flight &f = *flight_;
  if (pause_.isOpen()) {
    fuengine::handleSdlRelease(f.input, e);
    if (e.type == SDL_MOUSEBUTTONUP) dragging_ = false;
    act(std::ranges::count(pressed, ButtonAction::Pause)
            ? PauseScreen::Action::Resume
            : pause_.event(e));
    return;
  }
  if (panel_->briefingEvent(f, e) || panel_->notesEvent(f, e)) return;
  if (!f.reading())
    for (const ButtonAction action : pressed) perform(action);
  switch (e.type) {
  case SDL_WINDOWEVENT: // focus lost: every key let go
  case SDL_KEYUP:       // always, so that no key sticks
  case SDL_JOYAXISMOTION:
  case SDL_JOYBUTTONDOWN:
  case SDL_JOYBUTTONUP:
  case SDL_JOYHATMOTION:
    fuengine::handleSdlEvent(f.input, e); // the flight controls
    break;
  case SDL_KEYDOWN:
    if (panel_->wantsKeyboard()) break;
    fuengine::handleSdlEvent(f.input, e); // the flight controls again
    if (!e.key.repeat) key(e.key);
    break;
  case SDL_CONTROLLERBUTTONDOWN:
    // The program's own buttons; ControlsPage.cpp shows them.
    if (e.cbutton.button == SDL_CONTROLLER_BUTTON_START) pause_.open(f);
    if (e.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSTICK) f.nextView();
    break;
  case SDL_MOUSEBUTTONDOWN:
    if (panel_->wantsMouse() || e.button.button != SDL_BUTTON_LEFT) break;
    dragging_ = true;
    if (e.button.clicks == 2) f.lookAhead();
    break;
  case SDL_MOUSEBUTTONUP:
    if (e.button.button == SDL_BUTTON_LEFT) dragging_ = false;
    break;
  case SDL_MOUSEMOTION:
    if (dragging_)
      f.turn(static_cast<float>(e.motion.xrel),
             static_cast<float>(e.motion.yrel));
    break;
  case SDL_MOUSEWHEEL:
    if (!panel_->wantsMouse()) f.zoom(e.wheel.y > 0 ? 0.9f : 1.f / 0.9f);
    break;
  default:
    break;
  }
}

// The program's own keys; ControlsPage.cpp shows them.
// What the keys and a joystick's buttons both can do.
void Window::perform(fuengine::ButtonAction action) {
  using fuengine::ButtonAction;
  Flight &f = *flight_;
  switch (action) {
  case ButtonAction::Pause:
    pause_.open(f);
    break;
  case ButtonAction::View:
    f.nextView();
    break;
  case ButtonAction::LookAhead:
    f.lookAhead();
    break;
  case ButtonAction::ReleaseTow:
    f.releaseTow();
    break;
  case ButtonAction::Smoke:
    f.emitSmoke = !f.emitSmoke;
    break;
  case ButtonAction::Lesson:
    panel_->startLesson(f);
    break;
  case ButtonAction::Restart:
    f.restart();
    break;
  case ButtonAction::Record:
    if (f.recorder.recording())
      f.stopRecording();
    else
      f.startRecording();
    break;
  case ButtonAction::Screenshot:
    f.screenshot();
    break;
  case ButtonAction::Sound:
    f.sound = !f.sound;
    break;
  default: // the ControlMapper's
    break;
  }
}

void Window::key(const SDL_KeyboardEvent &e) {
  using fuengine::ButtonAction;
  Flight &f = *flight_;
  switch (e.keysym.sym) {
  case SDLK_ESCAPE:
    perform(ButtonAction::Pause);
    break;
  case SDLK_F1:
    context_.settings.panel = !context_.settings.panel;
    break;
  case SDLK_F2:
    panel_->toggleLesson();
    break;
  case SDLK_F3:
    panel_->trailVisible(f) = !panel_->trailVisible(f);
    break;
  case SDLK_F4:
    if (f.lesson.active()) // the only time it shows
      context_.settings.notepad = !context_.settings.notepad;
    break;
  case SDLK_F6:
    panel_->hudVisible(f) = !panel_->hudVisible(f);
    break;
  case SDLK_F5:
    perform(ButtonAction::Record);
    break;
  case SDLK_SPACE:
    perform(ButtonAction::ReleaseTow);
    break;
  case SDLK_t:
    perform(ButtonAction::Lesson);
    break;
  case SDLK_c:
    perform(ButtonAction::View);
    break;
  case SDLK_r:
    perform(ButtonAction::Restart);
    break;
  case SDLK_o:
    perform(ButtonAction::Smoke);
    break;
  case SDLK_p:
    f.physics->paused = !f.physics->paused;
    break;
  case SDLK_PRINTSCREEN:
    perform(ButtonAction::Screenshot);
    break;
  case SDLK_m:
    perform(ButtonAction::Sound);
    break;
  case SDLK_HOME:
    perform(ButtonAction::LookAhead);
    break;
  default:
    break;
  }
}

void Window::act(PauseScreen::Action action) {
  switch (action) {
  case PauseScreen::Action::None:
    break;
  case PauseScreen::Action::Resume:
    pause_.close(*flight_);
    break;
  case PauseScreen::Action::Restart:
    pause_.close(*flight_);
    flight_->restart();
    break;
  case PauseScreen::Action::Menu:
    end();
    break;
  case PauseScreen::Action::Quit:
    running_ = false;
    break;
  }
}

void Window::drawFlight(float dt) {
  Flight &f = *flight_;
  f.tracked = context_.headTracker.pose();
  f.update(dt);
  times_.add(FrameStage::Fly);
  if (!f.reading()) f.draw(); // else it is all behind what is read
  times_.add(FrameStage::Draw);
  const double drawMs =
      times_.nowMs(FrameStage::Fly) + times_.nowMs(FrameStage::Draw);
  f.picture(image_);
  const Image &img = image_;
  times_.add(FrameStage::Convert);
  picture_.update(sdl_, img);

  // The frame keeps its aspect ratio in the window (black bars if needed);
  // the panel is drawn on top at window resolution.
  int windowW = 0, windowH = 0;
  SDL_GetRendererOutputSize(sdl_, &windowW, &windowH);
  const float fit = std::min(static_cast<float>(windowW) / img.width,
                             static_cast<float>(windowH) / img.height);
  const int w = static_cast<int>(img.width * fit),
            h = static_cast<int>(img.height * fit);
  const SDL_Rect dst{(windowW - w) / 2, (windowH - h) / 2, w, h};
  // The graphics page has a place of its own for it.
  if (!f.previewing()) SDL_RenderCopy(sdl_, picture_.get(), nullptr, &dst);
  // SDL only collects what to draw until now: apart from Dear ImGui's.
  SDL_RenderFlush(sdl_);
  times_.add(FrameStage::Upload);
  PauseScreen::Action action = PauseScreen::Action::None;
  if (pause_.isOpen()) {
    panel_->newFrame();
    action = pause_.build(f, context_, picture_.get(), drawMs);
    ImGui::Render();
  } else {
    panel_->build(f, times_);
  }
  times_.add(FrameStage::ImguiBuild);
  panel_->present();
  times_.add(FrameStage::ImguiDraw);
  // They may end the flight.
  if (panel_->menuWanted())
    end();
  else
    act(action);
}

void Window::drawMenu(float dt) {
  panel_->newFrame();
  menu_->build(dt);
  ImGui::Render();
  times_.add(FrameStage::ImguiBuild);
  panel_->present();
  times_.add(FrameStage::ImguiDraw);
  if (menu_->quit()) running_ = false;
}

int Window::run() {
  // The gamepad subsystem reads a pad's mapping; the sticks themselves are
  // read through the joystick API.
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) !=
      0) {
    std::fprintf(
        stderr,
        "SDL_Init failed: %s\n(use --headless to fly without a display)\n",
        SDL_GetError());
    return 1;
  }
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); // keep the pixels
  // The settings' size: the file's, unless the command line has another.
  const int width = context_.settings.width, height = context_.settings.height;
  const int scale = args_.scale > 0 ? args_.scale : windowScale(width, height);
  window_ = SDL_CreateWindow(
      "flight_unlimited", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
      width * scale, height * scale, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
  sdl_ = window_ ? SDL_CreateRenderer(window_, -1,
                                      SDL_RENDERER_ACCELERATED |
                                          SDL_RENDERER_PRESENTVSYNC)
                 : nullptr;
  if (window_ && !sdl_)
    sdl_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
  if (!window_ || !sdl_) {
    std::fprintf(stderr, "could not open a window: %s\n", SDL_GetError());
    SDL_Quit();
    return 1;
  }
  openSound();
  panel_ = std::make_unique<FlightPanel>(window_, sdl_, context_.settings,
                                         context_.headTracker);

  long frames = 0;
  // FLIGHT_UNLIMITED_FRAMES=n closes the window after n frames (for testing).
  const char *limit = std::getenv("FLIGHT_UNLIMITED_FRAMES");
  const long maxFrames = limit ? std::atol(limit) : 0;
  int result = 0;
  try {
    if (args_.menu)
      end();
    else {
      FlightArgs a = args_;
      context_.settings.apply(a);
      begin(a);
    }
    auto last = std::chrono::steady_clock::now();
    times_.restart();
    while (running_) {
      SDL_Event e;
      while (SDL_PollEvent(&e)) event(e);

      if (!flight_)
        if (const auto a = menu_->takeLaunch()) {
          try {
            begin(*a);
          } catch (const std::exception &x) {
            std::fprintf(stderr, "flight_unlimited: %s\n", x.what());
            menu_->open(x.what());
          }
          last = std::chrono::steady_clock::now(); // loading took a while
          times_.restart();
        }
      // A demo may be flown in another aircraft.
      if (const std::string title =
              flight_ ? "flight_unlimited - " + flight_->title()
                      : "flight_unlimited";
          title != SDL_GetWindowTitle(window_))
        SDL_SetWindowTitle(window_, title.c_str());

      const auto now = std::chrono::steady_clock::now();
      const float passed = std::chrono::duration<float>(now - last).count();
      last = now;
      const float dt = std::min(0.25f, passed);
      SDL_SetRenderDrawColor(sdl_, 0, 0, 0, 255);
      SDL_RenderClear(sdl_);
      const Settings &s = context_.settings;
      context_.headTracker.update(s.headTracking ? s.headTrackingPort : 0, dt);
      times_.add(FrameStage::Events);
      if (flight_)
        drawFlight(dt);
      else
        drawMenu(dt);
      updateSticks();
      times_.add(FrameStage::Events);
      SDL_RenderPresent(sdl_);
      times_.add(FrameStage::Present);
      times_.endFrame();
      if (++frames == maxFrames) running_ = false;
      // Soon, in case the program doesn't end well.
      if (now - saved_ > std::chrono::seconds(1)) saveSettings();
    }
    saveSettings();
    std::printf("closed after %ld frames (%.1f ms/frame render)\n", frames,
                times_.render());
    if (maxFrames)
      for (size_t i = 0; i < kFrameStages; ++i) {
        const auto s = static_cast<FrameStage>(i);
        std::printf("  %-17s %6.2f ms\n", frameStageName(s),
                    times_.averageMs(s));
      }
  } catch (const std::exception &e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    result = 1;
  }
  if (flight_) flight_->stopSound();
  if (audio_) SDL_CloseAudioDevice(audio_); // before the mixer goes
  flight_.reset();
  menu_.reset();
  panel_.reset();
  picture_.reset();
  SDL_DestroyRenderer(sdl_);
  for (auto &[id, pad] : context_.pads) {
    if (pad.controller) SDL_GameControllerClose(pad.controller);
    SDL_JoystickClose(pad.joystick);
  }
  SDL_DestroyWindow(window_);
  SDL_Quit();
  return result;
}
#endif

} // namespace
} // namespace fu

int main(int argc, char **argv) {
  using namespace fu;
  for (int i = 1; i < argc; ++i)
    if (std::string(argv[i]) == "--version") {
      std::printf("flight_unlimited %s\n", version());
      return 0;
    }
  FlightArgs args;
  try {
    if (!parse(argc, argv, args)) {
      usage();
      return 0;
    }
  } catch (const std::exception &e) {
    std::fprintf(stderr, "error: %s\n\n", e.what());
    usage();
    return 2;
  }
  findGame(args);

#ifdef FUVIEW_HAS_SDL
  if (!args.headless) try {
      return Window(args).run();
    } catch (const std::exception &e) { // an argument that names nothing
      std::fprintf(stderr, "error: %s\n", e.what());
      return 1;
    }
#else
  if (!args.headless)
    std::fprintf(stderr, "built without SDL2: flying headless\n");
#endif
  args.briefing = false; // nobody reads it
  try {
    Flight flight(args);
    flight.load();
    return runHeadless(flight);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}
