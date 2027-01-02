// fu_viewer: software-rendered (gfx1993) viewer for Flight Unlimited's
// models, scenery and flight recordings.
//
//   fu_viewer [--data DATA] [--areas FOLDER] [--area AREA] [--fbo AREA]
//             [--replay RECORDING] [--logbook FILE]
//             [--headless [--out FILE]]
//
// With game data it opens on the five aircraft; everything else is chosen in
// the window's panel. Without it, it shows placeholder demo content.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

#include "GameCatalog.h"
#include "Viewer.h"
#include "fu/FuModel.h"
#include "fu/LogbookPage.h"
#include "fu/Mesh.h"

#ifdef FUVIEW_HAS_SDL
#include <SDL.h>

#include "ViewerPanel.h"
#endif

namespace fu::viewer {
namespace {

void usage() {
  std::printf(
      "usage: fu_viewer [--data DATA] [--areas FOLDER] [--area AREA]\n"
      "                 [--fbo AREA] [--replay RECORDING] [--logbook FILE]\n"
      "                 [--headless [--out FILE]]\n"
      "\n"
      "  --data DATA   the game: its CD image or a folder with the CD's "
      "files;\n"
      "                without it, placeholder demo content\n"
      "  --area AREA   open this area: sedona, 2, or a custom one's name\n"
      "  --fbo AREA    open the FBO of this area\n"
      "  --replay RECORDING  play this one: a file, one of the flights you\n"
      "                recorded in flight_unlimited, one of the game's "
      "(DEMO.03),\n"
      "                or a custom area's tow plane (boulder-towplane.rec)\n"
      "  --logbook FILE  open this logbook (.csv, .LOG) instead of "
      "flight_unlimited's;\n"
      "                with --headless, the image is its last page\n"
#ifdef FUVIEW_HAS_AREAS
      "  --areas FOLDER  custom areas are here, not in the current folder, "
      "this\n"
      "                program's, or where flight_unlimited has them\n"
#endif
      "  --headless    render one image without a window\n"
      "  --out FILE    that image (.png or .ppm; default fu_viewer.png)\n"
      "\n"
      "The window's panel (F1 hides it) picks models, areas and recordings "
      "and\n"
      "has the render, camera, terrain and replay settings.\n"
      "  drag = orbit, wheel = zoom, right-drag = pan (areas), arrows = "
      "orbit,\n"
      "  Tab/Right = next item, Left = previous item, W = wireframe, L =\n"
      "  lighting, T = textures, B = sky, V = tint tiles by detail\n"
      "  level, M = mirror the terrain beyond its edges, [ ] = terrain detail\n"
      "  distance, Space = pause the replay, R = reset view, S = screenshot,\n"
      "  Esc/Q = quit\n"
      "  replays: F = first person (cockpit view); then drag, arrows and A/D\n"
      "  look around (straight back, up and down), wheel = field of view,\n"
      "  double-click or Home = look along the nose\n"
      "  FBOs: Up / Down = walk, Left / Right = turn, drag = look around\n");
}

bool parse(int argc, char **argv, Args &a) {
  for (int i = 1; i < argc; ++i) {
    const std::string s = argv[i];
    auto next = [&]() -> const char * {
      if (i + 1 >= argc) throw std::runtime_error("missing value for " + s);
      return argv[++i];
    };
    if (s == "--help" || s == "-h")
      return false;
    else if (s == "--data")
      a.data = next();
    else if (s == "--area")
      a.area = next();
    else if (s == "--fbo")
      a.fbo = next();
    else if (s == "--replay")
      a.replay = next();
    else if (s == "--logbook")
      a.logbook = next();
#ifdef FUVIEW_HAS_AREAS
    else if (s == "--areas")
      a.areas = next();
#endif
    else if (s == "--headless")
      a.headless = true;
    else if (s == "--out")
      a.out = next();
    else
      throw std::runtime_error("unknown argument " + s);
  }
  return true;
}

// The five aircraft from the game data. The catalog stays with the viewer so
// the panel can load more.
void loadGameData(Viewer &v) {
  v.catalog = std::make_shared<GameCatalog>(v.args.data, v.args.areas);
  if (!v.catalog->hasModels())
    throw std::runtime_error("MODELRES.RES not found");
  for (Aircraft a : kAllAircraft)
    v.items.push_back(v.catalog->model(aircraftModel(a)));
}

// Without the game: the custom areas, if there are any.
void loadCustomAreas(Viewer &v) {
  auto catalog = std::make_shared<GameCatalog>("", v.args.areas);
  if (!catalog->areas().empty() || !v.args.logbook.empty())
    v.catalog = std::move(catalog);
}

// What the command line asks for.
void openWanted(Viewer &v) {
  const auto find = [&](const std::string &name) {
    const GameCatalog::Area *a =
        v.catalog ? v.catalog->lookupArea(name) : nullptr;
    if (!a) throw std::runtime_error("no area \"" + name + "\"");
    return a->file;
  };
  if (!v.args.area.empty()) {
    const std::string file = find(v.args.area);
    v.open(GameCatalog::areaKey(file),
           [&] { return v.catalog->area(file, v.settings.terrain); });
  }
  if (!v.args.fbo.empty()) {
    const std::string file = find(v.args.fbo);
    v.open(GameCatalog::fboKey(file), [&] { return v.catalog->fbo(file); });
  }
  if (!v.args.replay.empty()) {
    v.settings.render.mirror = true; // as the panel does
    v.startReplay(v.args.replay);
  }
}

int runHeadless(Viewer &v) {
  if (!v.args.logbook.empty()) {
    const auto entries = readLogbook(v.args.logbook);
    if (!v.catalog->gameFiles())
      throw std::runtime_error("the logbook's pages need the game (--data)");
    const int page = LogbookPages::count(entries.size()) - 1;
    writeImage(LogbookPages(*v.catalog->gameFiles()).picture(entries, page),
               v.args.out);
    std::printf("wrote %s (%s, %zu flights, page %d)\n", v.args.out.c_str(),
                v.args.logbook.c_str(), entries.size(), page + 1);
    return 0;
  }
  v.updateReplay(0.f);
  if (v.fbo()) v.fbo()->update(0.f);
  const auto t0 = std::chrono::steady_clock::now();
  v.render();
  const double ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
  Image picture;
  v.picture(picture);
  writeImage(picture, v.args.out);
  std::printf("wrote %s (%s, %s, %dx%d, %.1f ms)\n", v.args.out.c_str(),
              v.item().name().c_str(), v.statusLine().c_str(), picture.width,
              picture.height, ms);
  if (const auto alt = v.altimeter()) {
    const float z = v.replay
                        ? v.replay->now.position.z
                        : v.camera.target.y * v.item().area->gameHeightScale();
    std::printf(
        "altimeter %.0f ft at the %s (field elevation %d ft%s)\n", alt->feet(z),
        v.replay ? "aircraft" : "orbit point", alt->fieldElevationFeet,
        Viewer::hasFixes() && v.settings.fixes ? ", game bugs fixed" : "");
  }
  return 0;
}

#ifdef FUVIEW_HAS_SDL
constexpr float kDragTurn = 0.004f; // radians per pixel: the room is dragged

bool walkKey(SDL_Keycode key) {
  return key == SDLK_UP || key == SDLK_DOWN || key == SDLK_LEFT ||
         key == SDLK_RIGHT;
}

// The arrows: the letters are the viewer's.
void walkFbo(FboView &room, float dt, bool keyboard) {
  constexpr float kTurn = 1.8f; // radians per second
  const Uint8 *keys = SDL_GetKeyboardState(nullptr);
  const auto held = [&](SDL_Scancode key) {
    return keyboard && keys[key] ? 1.f : 0.f;
  };
  room.walk.look(
      kTurn * dt * (held(SDL_SCANCODE_LEFT) - held(SDL_SCANCODE_RIGHT)), 0.f);
  room.walk.walk(held(SDL_SCANCODE_UP) - held(SDL_SCANCODE_DOWN), 0.f, dt);
  room.update(dt);
}

int runWindow(Viewer &v) {
  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    std::fprintf(
        stderr,
        "SDL_Init failed: %s\n(use --headless to render without a display)\n",
        SDL_GetError());
    return 1;
  }
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,
              "0"); // nearest-neighbour upscaling: keep the pixels
  SDL_Window *window = SDL_CreateWindow(
      "fu_viewer", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
      v.settings.width * v.settings.scale, v.settings.height * v.settings.scale,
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
  SDL_Texture *texture = SDL_CreateTexture(sdl, SDL_PIXELFORMAT_RGBA32,
                                           SDL_TEXTUREACCESS_STREAMING,
                                           v.settings.width, v.settings.height);

  // Sound, if there is a device; the viewer works without.
  SDL_AudioDeviceID audio = 0;
  if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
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
      v.mixer = std::move(mixer);
      SDL_PauseAudioDevice(audio, 0);
    }
  }
  if (!audio) std::fprintf(stderr, "no sound: %s\n", SDL_GetError());

  std::optional<ViewerPanel> ownPanel(std::in_place, window, sdl);
  ViewerPanel &panel = *ownPanel;

  bool running = true, dragging = false, panning = false;
  int frame = 0;
  double renderMs = 0, frameMs = 0;
  Image img; // the picture, used again every frame
  auto lastFrame = std::chrono::steady_clock::now();
  auto lastUpdate = lastFrame;
  size_t titleItem = SIZE_MAX;
  while (running) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      panel.processEvent(e);
      const bool mouseEvent = e.type == SDL_MOUSEBUTTONDOWN ||
                              e.type == SDL_MOUSEMOTION ||
                              e.type == SDL_MOUSEWHEEL;
      if ((mouseEvent && panel.wantsMouse() && !dragging && !panning) ||
          (e.type == SDL_KEYDOWN && panel.wantsKeyboard()))
        continue;
      switch (e.type) {
      case SDL_QUIT:
        running = false;
        break;
      case SDL_MOUSEBUTTONDOWN:
        if (e.button.button == SDL_BUTTON_LEFT && e.button.clicks == 2 &&
            v.inCockpit())
          v.replay->lookYaw = v.replay->lookPitch = 0; // along the nose
        if (e.button.button == SDL_BUTTON_LEFT)
          dragging = true;
        else
          panning = true;
        break;
      case SDL_MOUSEBUTTONUP:
        if (e.button.button == SDL_BUTTON_LEFT)
          dragging = false;
        else
          panning = false;
        break;
      case SDL_MOUSEMOTION:
        if (dragging && v.fbo())
          v.fbo()->walk.look(e.motion.xrel * kDragTurn,
                             e.motion.yrel * kDragTurn);
        else if (v.fbo())
          break;
        else if (dragging && v.inCockpit()) // look: right and up
          v.look(e.motion.xrel * 0.3f, -e.motion.yrel * 0.3f);
        else if (dragging)
          v.camera.rotate(-e.motion.xrel * 0.4f, e.motion.yrel * 0.4f);
        else if (panning) {
          if (v.replay) v.replay->follow = false; // the user takes over
          v.pan(-e.motion.xrel * 0.002f, e.motion.yrel * 0.002f);
        }
        break;
      case SDL_MOUSEWHEEL:
        if (v.fbo()) break;
        if (v.inCockpit()) // zoom by the field of view
          v.replay->fov = std::clamp(
              v.replay->fov * (e.wheel.y > 0 ? 0.9f : 1.f / 0.9f), 20.f, 110.f);
        else
          v.camera.zoom(e.wheel.y > 0 ? 0.9f : 1.f / 0.9f);
        break;
      case SDL_KEYDOWN:
        if (v.fbo() && walkKey(e.key.keysym.sym)) break; // while it is held
        switch (e.key.keysym.sym) {
        case SDLK_ESCAPE:
        case SDLK_q:
          running = false;
          break;
        case SDLK_TAB:
        case SDLK_RIGHT:
          v.select(v.current + 1);
          break;
        case SDLK_LEFT:
          v.select(v.current + v.items.size() - 1);
          break;
        case SDLK_UP:
          if (v.inCockpit())
            v.look(0, 10);
          else
            v.camera.rotate(0, 5);
          break;
        case SDLK_DOWN:
          if (v.inCockpit())
            v.look(0, -10);
          else
            v.camera.rotate(0, -5);
          break;
        case SDLK_a:
          if (v.inCockpit())
            v.look(-15, 0);
          else
            v.camera.rotate(-10, 0);
          break;
        case SDLK_d:
          if (v.inCockpit())
            v.look(15, 0);
          else
            v.camera.rotate(10, 0);
          break;
        case SDLK_f:
          v.setCockpit(!v.inCockpit());
          break;
        case SDLK_HOME:
          if (v.replay) v.replay->lookYaw = v.replay->lookPitch = 0;
          break;
        case SDLK_w:
          v.settings.render.wireframe = !v.settings.render.wireframe;
          break;
        case SDLK_l:
          v.settings.render.lighting = !v.settings.render.lighting;
          break;
        case SDLK_t:
          v.settings.render.textures = !v.settings.render.textures;
          break;
        case SDLK_v:
          v.settings.render.showLods = !v.settings.render.showLods;
          break;
        case SDLK_m:
          v.settings.render.mirror = !v.settings.render.mirror;
          break;
        case SDLK_SPACE:
          if (v.replay) v.replay->playing = !v.replay->playing;
          break;
        case SDLK_LEFTBRACKET:
          v.settings.render.lodDistance *= 0.8f;
          break;
        case SDLK_RIGHTBRACKET:
          v.settings.render.lodDistance *= 1.25f;
          break;
        case SDLK_b:
          v.settings.render.sky = !v.settings.render.sky;
          break;
        case SDLK_r:
          v.resetView();
          break;
        case SDLK_s:
          v.screenshot();
          break;
        case SDLK_F1:
          panel.visible = !panel.visible;
          break;
        default:
          break;
        }
        break;
      default:
        break;
      }
    }

    const auto t0 = std::chrono::steady_clock::now();
    const float dt =
        std::min(0.25f, std::chrono::duration<float>(t0 - lastUpdate).count());
    v.updateReplay(dt);
    if (v.fbo()) walkFbo(*v.fbo(), dt, !panel.wantsKeyboard());
    lastUpdate = t0;
    v.render();
    renderMs = 0.9 * renderMs + 0.1 * std::chrono::duration<double, std::milli>(
                                          std::chrono::steady_clock::now() - t0)
                                          .count();
    v.picture(img);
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
    panel.build(v, renderMs, frameMs);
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
    if (titleItem != v.current) {
      titleItem = v.current;
      SDL_SetWindowTitle(window, ("fu_viewer - " + v.item().name()).c_str());
    }
    ++frame;
  }
  std::printf("closed after %d frames (%.1f ms/frame render)\n", frame,
              renderMs);
  if (audio) SDL_CloseAudioDevice(audio); // before the mixer goes
  v.mixer.reset();
  ownPanel.reset(); // its pictures go before the renderer
  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(sdl);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
#endif

} // namespace
} // namespace fu::viewer

int main(int argc, char **argv) {
  using namespace fu;
  using namespace fu::viewer;
  Args args;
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

  Viewer viewer(args);
  try {
    if (!viewer.args.data.empty())
      loadGameData(viewer);
    else
      loadCustomAreas(viewer);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
  if (viewer.items.empty()) {
    viewer.items.push_back(SceneItem::of(makeDemoAircraft()));
    viewer.items.push_back(SceneItem::of(makeDemoTerrain()));
  }

  try {
    viewer.select(0);
    openWanted(viewer);
#ifdef FUVIEW_HAS_SDL
    if (!viewer.args.headless) return runWindow(viewer);
#else
    if (!viewer.args.headless)
      std::fprintf(stderr, "built without SDL2: rendering headless\n");
#endif
    return runHeadless(viewer);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}
