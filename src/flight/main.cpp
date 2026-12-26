// fu_flight: flies an aircraft over one of Flight Unlimited's areas with one
// of the flight engines (src/engine), drawn with gfx1993 as fu_viewer draws.
//
//   fu_flight [--data DATA] [--area AREA] [--aircraft AIRCRAFT] [--engine ID]
//             [--height M] [--speed M/S] [--view VIEW]
//             [--lesson N [--analyzer ID] [--no-briefing] [--no-demo]]
//             [--headless [--seconds S] [--out FILE]]
//
// The aircraft starts well above the terrain (over the area's highest
// ground), over the runway and along it, in level flight at its cruise speed
// and power; the keyboard flies it (fuengine's default layout). Without
// --data a placeholder flies over placeholder hills.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <stdexcept>
#include <string>

#include "Flight.h"
#include "fuengine/Fu1995Engine.h"
#include "fuview/Mesh.h"

#ifdef FUVIEW_HAS_SDL
#include <SDL.h>

#include "FlightPanel.h"
#include "fuengine/SdlInput.h"
#endif

namespace fuview {
namespace {

void usage() {
  std::printf(
      "usage: fu_flight [--data DATA] [--area AREA] [--aircraft AIRCRAFT]\n"
      "                 [--engine ID] [--params FILE] [--height M]\n"
      "                 [--speed M/S] [--view V] [--lesson N [--analyzer "
      "ID]\n"
      "                 [--no-briefing] [--no-demo]]\n"
      "                 [--headless [--seconds S] [--out FILE]]\n"
      "                 [--resolution WIDTHxHEIGHT] [--scale N]\n"
      "\n"
      "  --data DATA    the game: its CD image or a folder with the CD's "
      "files;\n"
      "                 without it, a placeholder over placeholder hills\n"
      "  --area AREA    denali, sugarloaf, sedona (default), springfield,\n"
      "                 skybryce, dinan, or 0..5\n"
      "  --aircraft A   extra (default), decathlon, pitts, sukhoi, grob, or "
      "0..4\n"
      "  --engine ID    the flight engine: simple (default), ballistic or\n"
      "                 fu1995 (the game's own, ported; needs --params)\n"
      "  --params FILE  fu1995's parameters, made from your own game by\n"
      "                 research/oracle (default $FU1995_PARAMS, else\n"
      "                 fu1995.params)\n"
      "  --height M     start this high above the area's highest ground\n"
      "                 (default 300), over the runway and along it\n"
      "  --speed M/S    the speed to start at (default: the aircraft's "
      "cruise)\n"
      "  --view V       chase (default), orbit or cockpit\n"
      "  --lesson N     fly the game's lesson N (0..34), judged as it is "
      "flown;\n"
      "                 without --data, 0 (level), 2 (the level game) or 6 (a "
      "loop),\n"
      "                 placeholders\n"
      "  --analyzer ID  the grading engine: fu1995 (default, the game's own)\n"
      "  --no-briefing  without the lesson's whiteboard first\n"
      "  --no-demo      without the instructor's demonstration first\n"
      "  --headless     fly without a window, hands off, then render one "
      "image\n"
      "  --seconds S    for this long (default 3)\n"
      "  --out FILE     that image (.png or .ppm; default fu_flight.png)\n"
      "\n"
      "  --silent       do not play sounds by default\n"
      "  --resolution   renders at the given resolution\n"
      "  --scale        per pixel render to window scale\n"
      "Keys: arrows/WASD = stick (up pushes forward), Z / X = rudder, = / - =\n"
      "throttle (the glider's airbrakes), 1 ... 9, 0 = throttle 10 ... 100 "
      "%%,\n"
      "PgUp / PgDn = trim nose up / down (it stays), I J K L = look while\n"
      "held, C = view, R = restart, P = pause, M = sound, S = screenshot,\n"
      "T = start the lesson over, or take over from its demo, F1 = panel, F2 = "
      "lesson, F3 = flight path, F4 = notepad, Esc = quit. Mouse: "
      "drag to look or turn the camera, wheel\n"
      "to zoom, double-click to look ahead. With the game's data and a sound\n"
      "device: the engine and the wind, as the game plays them.\n");
}

bool parse(int argc, char **argv, FlightArgs &a) {
  for (int i = 1; i < argc; ++i) {
    const std::string s = argv[i];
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
    else if (s == "--view")
      a.view = next();
    else if (s == "--lesson") {
      const float n = number();
      if (n < 0 || n > 34 || n != std::floor(n))
        throw std::runtime_error("--lesson: 0 to 34");
      a.lesson = static_cast<int>(n);
    } else if (s == "--analyzer")
      a.analyzer = next();
    else if (s == "--no-briefing")
      a.briefing = false;
    else if (s == "--no-demo")
      a.demo = false;
    else if (s == "--headless")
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
      if (sscanf(res.c_str(), "%dx%d", &width, &height) != 2) {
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
  f.draw();
  const double ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
  writeImage(f.renderer.image(), f.args.out);
  std::printf("wrote %s (%s view, %dx%d, %zu triangles, %.1f ms)\n",
              f.args.out.c_str(), viewName(f.view), f.renderer.width(),
              f.renderer.height(), f.renderer.stats().triangles, ms);
  const Readout r = f.readout();
  std::printf("after %.1f s, %s: %.0f m above the ground, %.1f m/s, "
              "heading %03.0f, pitch %+.0f, bank %+.0f, %.2f g%s\n",
              f.now.time, f.physics->engine().name.c_str(), r.aboveGround,
              r.airspeed, r.heading, r.pitch, r.bank, r.load,
              f.now.crashed ? ", crashed" : "");
  if (f.lesson.active()) printLesson(f.lesson);
  return 0;
}

#ifdef FUVIEW_HAS_SDL
int runWindow(Flight &f) {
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
  // The physics keeps its fixed step on a thread of its own, so a slow frame
  // cannot stretch it. Only here: runHeadless advances the flight by a fixed
  // 1/60 s per call as fast as it can, and a thread following the clock
  // instead would make that neither fixed nor repeatable.
  f.setThreaded(true);

  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); // keep the pixels
  SDL_Window *window = SDL_CreateWindow(
      ("fu_flight - " + f.title()).c_str(), SDL_WINDOWPOS_CENTERED,
      SDL_WINDOWPOS_CENTERED, f.getWindowWidth(), f.getWindowHeight(),
      SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
  SDL_Renderer *sdl = window ? SDL_CreateRenderer(window, -1,
                                                  SDL_RENDERER_ACCELERATED |
                                                      SDL_RENDERER_PRESENTVSYNC)
                             : nullptr;
  if (window && !sdl)
    sdl = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
  if (!window || !sdl) {
    std::fprintf(stderr, "could not open a window: %s\n", SDL_GetError());
    SDL_Quit();
    return 1;
  }
  SDL_Texture *texture = SDL_CreateTexture(
      sdl, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
      f.getResolutionWidth(), f.getResolutionHeight());

  // Sound, if there is a device and the game's sounds; it flies without.
  SDL_AudioDeviceID audio = 0;
  if ((f.sounds || f.instructor) && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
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
    audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (audio) {
      f.mixer = std::move(mixer);
      SDL_PauseAudioDevice(audio, 0);
    }
  }
  if ((f.sounds || f.instructor) && !audio)
    std::fprintf(stderr, "no sound: %s\n", SDL_GetError());

  FlightPanel panel(window, sdl);

  bool running = true, dragging = false;
  long frames = 0;
  double renderMs = 0, frameMs = 0;
  // FU_FLIGHT_FRAMES=n closes the window after n frames (for testing).
  const char *limit = std::getenv("FU_FLIGHT_FRAMES");
  const long maxFrames = limit ? std::atol(limit) : 0;
  // Sticks plugged in or pulled out while flying are picked up; those present
  // at the start arrive as SDL_JOYDEVICEADDED too, so opening happens here
  // only. A gamepad gets the layout fu_joytest shows (SdlInput.h).
  std::map<SDL_JoystickID, SDL_Joystick *> pads;
  const auto addPad = [&](int deviceIndex) {
    SDL_Joystick *j = SDL_JoystickOpen(deviceIndex);
    if (!j) return;
    const SDL_JoystickID id = SDL_JoystickInstanceID(j);
    pads[id] = j;
    if (!SDL_IsGameController(deviceIndex)) return;
    const auto defaults = fuengine::gamepadDefaults(deviceIndex, id);
    for (const auto &b : defaults.axes) f.input.bind(b);
    for (const auto &b : defaults.keys) f.input.bind(b);
  };
  const auto removePad = [&](SDL_JoystickID id) {
    auto it = pads.find(id);
    if (it == pads.end()) return;
    // Before closing, so its last reading stops holding a control over.
    f.input.unbindDevice(id);
    SDL_JoystickClose(it->second);
    pads.erase(it);
  };

  auto lastFrame = std::chrono::steady_clock::now();
  auto lastUpdate = lastFrame;
  while (running) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      panel.processEvent(e);
      if (panel.briefingEvent(f, e)) continue;
      switch (e.type) {
      case SDL_QUIT:
        running = false;
        break;
      case SDL_WINDOWEVENT: // focus lost: every key let go
      case SDL_KEYUP:       // always, so that no key sticks
        fuengine::handleSdlEvent(f.input, e);
        break;
      case SDL_KEYDOWN:
        if (panel.wantsKeyboard()) break;
        fuengine::handleSdlEvent(f.input, e); // the flight controls
        if (e.key.repeat) break;
        switch (e.key.keysym.sym) {
        case SDLK_ESCAPE:
          running = false;
          break;
        case SDLK_F1:
          panel.visible = !panel.visible;
          break;
        case SDLK_F2:
          panel.lessonVisible = !panel.lessonVisible;
          break;
        case SDLK_F3:
          panel.trailVisible = !panel.trailVisible;
          break;
        case SDLK_F4:
          panel.notepadVisible = !panel.notepadVisible;
          break;
        case SDLK_t:
          panel.startLesson(f);
          break;
        case SDLK_c:
          f.setView(static_cast<View>((static_cast<int>(f.view) + 1) % 3));
          break;
        case SDLK_r:
          f.restart();
          break;
        case SDLK_o:
          f.emitSmoke = !f.emitSmoke;
          break;
        case SDLK_p:
          f.physics->paused = !f.physics->paused;
          break;
        case SDLK_PRINTSCREEN:
          f.screenshot();
          break;
        case SDLK_m:
          f.sound = !f.sound;
          break;
        case SDLK_HOME:
          f.lookAhead();
          break;
        default:
          break;
        }
        break;
      case SDL_MOUSEBUTTONDOWN:
        if (panel.wantsMouse() || e.button.button != SDL_BUTTON_LEFT) break;
        dragging = true;
        if (e.button.clicks == 2) f.lookAhead();
        break;
      case SDL_MOUSEBUTTONUP:
        if (e.button.button == SDL_BUTTON_LEFT) dragging = false;
        break;
      case SDL_MOUSEMOTION:
        if (dragging)
          f.turn(static_cast<float>(e.motion.xrel),
                 static_cast<float>(e.motion.yrel));
        break;
      case SDL_MOUSEWHEEL:
        if (!panel.wantsMouse()) f.zoom(e.wheel.y > 0 ? 0.9f : 1.f / 0.9f);
        break;
      case SDL_JOYDEVICEADDED:
        addPad(e.jdevice.which); // a device index here
        break;
      case SDL_JOYDEVICEREMOVED:
        removePad(e.jdevice.which); // an instance id here
        break;
      case SDL_JOYAXISMOTION:
      case SDL_JOYBUTTONDOWN:
      case SDL_JOYBUTTONUP:
      case SDL_JOYHATMOTION:
        fuengine::handleSdlEvent(f.input, e); // the flight controls again
        break;
      default:
        break;
      }
    }

    // A demo may be flown in another aircraft.
    if (const std::string title = "fu_flight - " + f.title();
        title != SDL_GetWindowTitle(window))
      SDL_SetWindowTitle(window, title.c_str());

    const auto t0 = std::chrono::steady_clock::now();
    f.update(
        std::min(0.25f, std::chrono::duration<float>(t0 - lastUpdate).count()));
    lastUpdate = t0;
    if (!f.briefing) f.draw(); // else it is all behind the whiteboard
    renderMs = 0.9 * renderMs + 0.1 * std::chrono::duration<double, std::milli>(
                                          std::chrono::steady_clock::now() - t0)
                                          .count();
    const Image img = f.renderer.image();
    SDL_UpdateTexture(texture, nullptr, img.rgba.data(), img.width * 4);

    // The frame keeps its aspect ratio in the window (black bars if needed);
    // the panel is drawn on top at window resolution.
    int windowW = 0, windowH = 0;
    SDL_GetRendererOutputSize(sdl, &windowW, &windowH);
    const float fit = std::min(static_cast<float>(windowW) / img.width,
                               static_cast<float>(windowH) / img.height);
    const int w = static_cast<int>(img.width * fit),
              h = static_cast<int>(img.height * fit);
    const SDL_Rect dst{(windowW - w) / 2, (windowH - h) / 2, w, h};
    panel.build(f, renderMs, frameMs);
    SDL_SetRenderDrawColor(sdl, 0, 0, 0, 255);
    SDL_RenderClear(sdl);
    SDL_RenderCopy(sdl, texture, nullptr, &dst);
    panel.present();
    SDL_RenderPresent(sdl);

    const auto now = std::chrono::steady_clock::now();
    frameMs =
        0.9 * frameMs +
        0.1 *
            std::chrono::duration<double, std::milli>(now - lastFrame).count();
    lastFrame = now;
    if (++frames == maxFrames) running = false;
  }
  std::printf("closed after %ld frames (%.1f ms/frame render)\n", frames,
              renderMs);
  f.stopSound();
  if (audio) SDL_CloseAudioDevice(audio); // before the mixer goes
  f.mixer.reset();
  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(sdl);
  for (auto &[id, pad] : pads) SDL_JoystickClose(pad);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
#endif

} // namespace
} // namespace fuview

int main(int argc, char **argv) {
  using namespace fuview;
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

  Flight flight(args);
  // Other targets every time; without a window the same, to be repeatable.
  if (!args.headless) flight.lesson.seed = std::random_device{}();
#ifndef FUVIEW_HAS_SDL
  flight.args.briefing = false;
#endif
  if (args.headless) flight.args.briefing = false; // nobody reads it
  try {
    flight.load();
#ifdef FUVIEW_HAS_SDL
    if (!flight.args.headless) return runWindow(flight);
#else
    if (!flight.args.headless)
      std::fprintf(stderr, "built without SDL2: flying headless\n");
#endif
    return runHeadless(flight);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}
