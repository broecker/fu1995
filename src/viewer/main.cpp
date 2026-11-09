// fu_viewer: software-rendered (gfx1993) viewer for meshes extracted from
// Flight Unlimited.
//
//   fu_viewer [options] [mesh.ply|mesh.obj ...]
//   fu_viewer --data FlightU.iso [--model pitts] [--tile 15] [--area 0]
//
// With no files or game data it shows placeholder demo content. See --help for
// options and controls.

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "GameCatalog.h"
#include "Viewer.h"
#include "fuview/FuModel.h"
#include "fuview/FuTerrain.h"
#include "fuview/GameData.h"
#include "fuview/MeshIO.h"

#ifdef FUVIEW_HAS_SDL
#include <SDL.h>

#include "ViewerPanel.h"
#endif

namespace fu93::fuview {
namespace {

void usage() {
  std::printf(
      "usage: fu_viewer [options] [mesh.ply|mesh.obj ...]\n"
      "\n"
      "game data (DATA = the CD image or a folder with the CD's files):\n"
      "  --data DATA        load models and terrain from the game; shows the\n"
      "                     five aircraft unless --model, --tile or --area is\n"
      "                     given\n"
      "  --model M          a model by id (0x1a92) or name (pitts); also\n"
      "                     'aircraft' or 'all'\n"
      "  --area S           a whole scenery area, tiles in place: 0..5,\n"
      "                     denali, sugarloaf, sedona, springfield, skybryce,\n"
      "                     dinan, or CATnnLG / CATnnSM\n"
      "  --tile T           a terrain tile (0..76) or 'all'; repeatable\n"
      "  --scenery S        area for --tile (as for --area; default 0)\n"
      "  --tile-size M      tile edge in metres (default 768: 3 m per\n"
      "                     texel, as in the game)\n"
      "  --height-scale M   metres per height step (default: the game's, s\n"
      "                     texels with s from the area: 3 to 6 m)\n"
      "  --lod N            --tile detail: 0 = 65x65 samples (default) ... 6\n"
      "                     = 2x2\n"
      "  --terrain-lods N   --area detail levels per tile, each halving the\n"
      "                     resolution (1..4, default 3: 65x65, 33x33, 17x17)\n"
      "  --lod-distance F   full detail within F tile sizes, one level\n"
      "                     coarser each time the distance doubles (default\n"
      "                     1)\n"
      "  --no-culling       draw every tile, also those outside the view\n"
      "  --no-skirts        no strips under tile edges (shows cracks between\n"
      "                     levels)\n"
      "  --show-lods        tint tiles by detail level: full, blue, red,\n"
      "                     yellow\n"
      "  --mirror [N]       continue the area mirrored beyond its edges, as\n"
      "                     the game does, N cells around the orbit point\n"
      "                     (default 6)\n"
      "  --show-mirrors     darken the mirrored copies\n"
      "  --replay R         replay a flight recording over its area (DEMO.03,\n"
      "                     TOWPLANE.2, ...; fu_res recordings lists them)\n"
      "  --replay-time S    start the replay at S seconds\n"
      "  --chase            camera behind the replayed aircraft\n"
      "  --cockpit          first person: from the pilot's eye (F)\n"
      "  --look YAW,PITCH   where the pilot looks, degrees (> 0 right,\n"
      "                     up); 0,0 along the nose\n"
      "  --controls E,A,R   deflect an aircraft's control surfaces:\n"
      "                     elevator, aileron (> 0 rolls left), rudder, as\n"
      "                     recorded (about -0.7..0.7, -0.25..0.25, "
      "-0.9..0.9)\n"
      "  --airbrakes F      the glider's airbrakes, 0 (in) .. 1 (out)\n"
      "  --g-load G         bend the glider's wings as for G g of load\n"
      "  --no-haze          let mirrored terrain end at the window's edge\n"
      "  --no-fixes         show the game's bugs as they ship (with\n"
      "                     FUVIEW_WITH_FIXES; see the panel's Game bugs)\n"
      "  --look-at P        orbit around a point: X,Z in metres (X,Y,Z to\n"
      "                     set the height too), or 'airfield'\n"
      "\n"
      "  --size WxH         render resolution (default 640x400)\n"
      "  --scale N          window pixels per rendered pixel (default 2)\n"
      "  --headless         render without a window and write --out\n"
      "  --out FILE         image for --headless (.png or .ppm)\n"
      "  --turntable N      with --headless: N images around the model\n"
      "                     (FILE_000.png ...)\n"
      "  --yaw D --pitch D  initial view angles in degrees\n"
      "  --zoom F           initial zoom factor (>1 = closer)\n"
      "  --wireframe        draw triangle edges\n"
      "  --unlit            flat colours without lighting\n"
      "  --no-textures      material colours instead of textures\n"
      "  --no-sky           plain background\n"
      "  --demo-plane       add the placeholder demo aircraft\n"
      "  --demo-terrain     add the placeholder demo terrain\n"
      "  --export DIR       also write every loaded mesh to DIR as .ply and\n"
      "                     .obj\n"
      "  --frames N         quit the window after N frames (testing)\n"
      "\n"
      "window: a control panel (F1 hides it) shows performance and terrain\n"
      "  detail statistics and has the render, camera and terrain settings.\n"
      "  drag = orbit, wheel = zoom, right-drag = pan (areas), arrows =\n"
      "  orbit, Tab/Right = next item, Left = previous item, W = wireframe, L\n"
      "  = lighting, T = textures, B = sky, C = culling, V = tint tiles by\n"
      "  detail level, M = mirror the terrain beyond its edges, [ ] = terrain\n"
      "  detail distance, Space = pause the replay, R = reset view, S =\n"
      "  screenshot, Esc/Q = quit\n"
      "  replays: F = first person (cockpit view); then drag, arrows and A/D\n"
      "  look around (straight back, up and down), wheel = field of view,\n"
      "  double-click or Home = look along the nose\n");
}

bool parse(int argc, char **argv, Args &a) {
  for (int i = 1; i < argc; ++i) {
    std::string s = argv[i];
    auto next = [&]() -> const char * {
      if (i + 1 >= argc) throw std::runtime_error("missing value for " + s);
      return argv[++i];
    };
    if (s == "--help" || s == "-h")
      return false;
    else if (s == "--headless")
      a.headless = true;
    else if (s == "--out")
      a.out = next();
    else if (s == "--size") {
      if (std::sscanf(next(), "%dx%d", &a.width, &a.height) != 2 ||
          a.width < 16 || a.height < 16)
        throw std::runtime_error("bad --size, expected WxH");
    } else if (s == "--scale")
      a.scale = std::max(1, std::atoi(next()));
    else if (s == "--turntable")
      a.turntable = std::max(1, std::atoi(next()));
    else if (s == "--yaw")
      a.yaw = std::stof(next());
    else if (s == "--pitch")
      a.pitch = std::stof(next());
    else if (s == "--zoom")
      a.zoom = std::max(0.01f, std::stof(next()));
    else if (s == "--wireframe")
      a.render.wireframe = true;
    else if (s == "--unlit")
      a.render.lighting = false;
    else if (s == "--no-textures")
      a.render.textures = false;
    else if (s == "--data")
      a.data = next();
    else if (s == "--model")
      a.models.push_back(next());
    else if (s == "--scenery")
      a.scenery = next();
    else if (s == "--tile")
      a.tiles.push_back(next());
    else if (s == "--tile-size")
      a.terrain.tileSize = std::max(1.f, std::stof(next()));
    else if (s == "--height-scale")
      a.terrain.heightScale = std::stof(next());
    else if (s == "--lod")
      a.terrain.lod = std::clamp(std::atoi(next()), 0, Scenery::kLods - 1);
    else if (s == "--area")
      a.areas.push_back(next());
    else if (s == "--terrain-lods")
      a.terrain.lodCount =
          std::clamp(std::atoi(next()), 1, Scenery::kMaxAreaLods);
    else if (s == "--lod-distance")
      a.render.lodDistance = std::max(0.f, std::stof(next()));
    else if (s == "--no-culling")
      a.render.culling = false;
    else if (s == "--no-skirts")
      a.terrain.skirts = false;
    else if (s == "--show-lods")
      a.render.showLods = true;
    else if (s == "--mirror") {
      a.render.mirror = true;
      if (i + 1 < argc &&
          std::isdigit(static_cast<unsigned char>(argv[i + 1][0])))
        a.render.mirrorRadius = std::clamp(std::atoi(argv[++i]), 1, 32);
    } else if (s == "--show-mirrors")
      a.render.showMirrors = true;
    else if (s == "--replay")
      a.replay = next();
    else if (s == "--replay-time")
      a.replayTime = std::stof(next());
    else if (s == "--chase")
      a.chase = true;
    else if (s == "--cockpit")
      a.cockpit = true;
    else if (s == "--look") {
      const std::string v = next();
      const auto comma = v.find(',');
      a.lookYaw = std::stof(v.substr(0, comma));
      if (comma != std::string::npos)
        a.lookPitch = std::stof(v.substr(comma + 1));
    } else if (s == "--no-fixes")
      a.fixes = false;
    else if (s == "--controls") {
      const char *v = next();
      if (std::sscanf(v, "%f,%f,%f", &a.controls[0], &a.controls[1],
                      &a.controls[2]) != 3)
        throw std::runtime_error("bad --controls, expected E,A,R");
    } else if (s == "--airbrakes")
      a.airbrakes = std::clamp(std::stof(next()), 0.f, 1.f);
    else if (s == "--g-load")
      a.gLoad = std::clamp(std::stof(next()), -10.f, 10.f);
    else if (s == "--no-haze")
      a.render.haze = false;
    else if (s == "--look-at") {
      float x = 0, y = 0, z = 0;
      const char *v = next();
      if (std::string(v) == "airfield")
        a.lookAtAirfield = true;
      else if (std::sscanf(v, "%f,%f,%f", &x, &y, &z) == 3)
        a.lookAt = glm::vec3(x, y, z);
      else if (std::sscanf(v, "%f,%f", &x, &z) == 2)
        a.lookAt = glm::vec3(x, std::nanf(""), z);
      else
        throw std::runtime_error("bad --look-at, expected X,Z or X,Y,Z");
    } else if (s == "--no-sky")
      a.render.sky = false;
    else if (s == "--demo-plane")
      a.demoPlane = true;
    else if (s == "--demo-terrain")
      a.demoTerrain = true;
    else if (s == "--export")
      a.exportDir = next();
    else if (s == "--frames")
      a.maxFrames = std::max(1, std::atoi(next()));
    else if (!s.empty() && s[0] == '-')
      throw std::runtime_error("unknown option " + s);
    else
      a.files.push_back(s);
  }
  return true;
}

// Models, terrain tiles and areas from the game data, as selected by --model /
// --tile / --area. The catalog stays with the viewer so the panel can load
// more.
void loadGameData(const Args &a, Viewer &v) {
  v.catalog = std::make_shared<GameCatalog>(a.data);
  const GameCatalog &cat = *v.catalog;
  std::vector<std::string> models = a.models;
  if (models.empty() && a.tiles.empty() && a.areas.empty() && a.replay.empty())
    models.push_back("aircraft");
  std::vector<uint16_t> ids;
  for (const auto &m : models) {
    if (!cat.hasModels()) throw std::runtime_error("MODELRES.RES not found");
    if (m == "aircraft") {
      for (uint16_t k = 0; k < ModelLibrary::kAircraftCount; ++k)
        ids.push_back(ModelLibrary::kFirstModel + k);
    } else if (m == "all") {
      for (const auto &info : cat.models()) ids.push_back(info.id);
    } else if (auto id = cat.lookupModel(m)) {
      ids.push_back(*id);
    } else {
      throw std::runtime_error("no model \"" + m +
                               "\" (fu_res models DATA lists them)");
    }
  }
  for (uint16_t id : ids) v.items.push_back(cat.model(id));
  if (!a.tiles.empty()) {
    const std::string file = sceneryFileName(a.scenery);
    std::vector<int> tiles;
    for (const auto &t : a.tiles) {
      if (t == "all")
        for (int k = 0; k < cat.scenery(file)->tileCount(); ++k)
          tiles.push_back(k);
      else
        tiles.push_back(std::stoi(t));
    }
    for (int t : tiles) v.items.push_back(cat.tile(file, t, a.terrain));
  }
  for (const auto &name : a.areas)
    v.items.push_back(cat.area(sceneryFileName(name), a.terrain));
}

std::string numbered(const std::string &path, int n) {
  std::filesystem::path p(path);
  char suffix[16];
  std::snprintf(suffix, sizeof suffix, "_%03d", n);
  return (p.parent_path() /
          (p.stem().string() + suffix + p.extension().string()))
      .string();
}

int runHeadless(Viewer &v) {
  const int frames = v.args.turntable > 0 ? v.args.turntable : 1;
  for (int f = 0; f < frames; ++f) {
    v.updateReplay(0.f);
    if (v.args.turntable > 0) v.camera.yaw = v.args.yaw + 360.f * f / frames;
    const auto t0 = std::chrono::steady_clock::now();
    v.render();
    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - t0)
                          .count();
    const std::string path =
        v.args.turntable > 0 ? numbered(v.args.out, f) : v.args.out;
    writeImage(v.renderer.image(), path);
    std::printf("wrote %s (%s, %s, %dx%d, %.1f ms)\n", path.c_str(),
                v.item().name().c_str(), v.statusLine().c_str(),
                v.renderer.width(), v.renderer.height(), ms);
  }
  if (const auto alt = v.altimeter()) {
    const float z = v.replay
                        ? v.replay->now.position.z
                        : v.camera.target.y * v.item().area->gameHeightScale();
    std::printf("altimeter %.0f ft at the %s (field elevation %d ft%s)\n",
                alt->feet(z), v.replay ? "aircraft" : "orbit point",
                alt->fieldElevationFeet,
                Viewer::hasFixes() && v.args.fixes ? ", game bugs fixed" : "");
  }
  return 0;
}

#ifdef FUVIEW_HAS_SDL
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
      v.args.width * v.args.scale, v.args.height * v.args.scale,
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
                                           v.args.width, v.args.height);

  ViewerPanel panel(window, sdl);

  bool running = true, dragging = false, panning = false;
  int frame = 0;
  double renderMs = 0, frameMs = 0;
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
        if (dragging && v.inCockpit()) // look: right and up
          v.look(e.motion.xrel * 0.3f, -e.motion.yrel * 0.3f);
        else if (dragging)
          v.camera.rotate(-e.motion.xrel * 0.4f, e.motion.yrel * 0.4f);
        else if (panning) {
          if (v.replay) v.replay->follow = false; // the user takes over
          v.pan(-e.motion.xrel * 0.002f, e.motion.yrel * 0.002f);
        }
        break;
      case SDL_MOUSEWHEEL:
        if (v.inCockpit()) // zoom by the field of view
          v.replay->fov = std::clamp(
              v.replay->fov * (e.wheel.y > 0 ? 0.9f : 1.f / 0.9f), 20.f, 110.f);
        else
          v.camera.zoom(e.wheel.y > 0 ? 0.9f : 1.f / 0.9f);
        break;
      case SDL_KEYDOWN:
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
          v.args.render.wireframe = !v.args.render.wireframe;
          break;
        case SDLK_l:
          v.args.render.lighting = !v.args.render.lighting;
          break;
        case SDLK_t:
          v.args.render.textures = !v.args.render.textures;
          break;
        case SDLK_c:
          v.args.render.culling = !v.args.render.culling;
          break;
        case SDLK_v:
          v.args.render.showLods = !v.args.render.showLods;
          break;
        case SDLK_m:
          v.args.render.mirror = !v.args.render.mirror;
          break;
        case SDLK_SPACE:
          if (v.replay) v.replay->playing = !v.replay->playing;
          break;
        case SDLK_LEFTBRACKET:
          v.args.render.lodDistance *= 0.8f;
          break;
        case SDLK_RIGHTBRACKET:
          v.args.render.lodDistance *= 1.25f;
          break;
        case SDLK_b:
          v.args.render.sky = !v.args.render.sky;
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
    v.updateReplay(
        std::min(0.25f, std::chrono::duration<float>(t0 - lastUpdate).count()));
    lastUpdate = t0;
    v.render();
    renderMs = 0.9 * renderMs + 0.1 * std::chrono::duration<double, std::milli>(
                                          std::chrono::steady_clock::now() - t0)
                                          .count();
    const Image img = v.renderer.image();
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
    if (v.args.maxFrames && ++frame >= v.args.maxFrames)
      running = false;
    else if (!v.args.maxFrames)
      ++frame;
  }
  std::printf("closed after %d frames (%.1f ms/frame render)\n", frame,
              renderMs);
  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(sdl);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
#endif

} // namespace
} // namespace fu93::fuview

int main(int argc, char **argv) {
  using namespace fu93::fuview;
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
    for (const auto &f : args.files)
      viewer.items.push_back(SceneItem::of(readMesh(f)));
    if (!args.data.empty()) loadGameData(args, viewer);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
  const bool demoDefault = args.files.empty() && args.data.empty() &&
                           !args.demoPlane && !args.demoTerrain;
  if (args.demoPlane || demoDefault)
    viewer.items.push_back(SceneItem::of(makeDemoAircraft()));
  if (args.demoTerrain || demoDefault)
    viewer.items.push_back(SceneItem::of(makeDemoTerrain()));

  if (!args.exportDir.empty()) {
    std::filesystem::create_directories(args.exportDir);
    for (size_t i = 0; i < viewer.items.size(); ++i) {
      const Mesh &mesh = viewer.items[i].mesh;
      if (viewer.items[i].area) {
        std::printf("not exporting area %s (use fu_res export-area)\n",
                    viewer.items[i].name().c_str());
        continue;
      }
      const auto base =
          std::filesystem::path(args.exportDir) / ("mesh_" + std::to_string(i));
      writePly(mesh, base.string() + ".ply");
      writeObj(mesh, base.string() + ".obj");
      std::printf("exported %s -> %s.{ply,obj}\n", mesh.name.c_str(),
                  base.string().c_str());
    }
  }

  try {
    if (!viewer.items.empty()) viewer.select(0);
    if (!args.replay.empty()) viewer.startReplay(args.replay, args.replayTime);
    if (viewer.items.empty()) throw std::runtime_error("nothing to show");
#ifdef FUVIEW_HAS_SDL
    if (!args.headless) return runWindow(viewer);
#else
    if (!args.headless)
      std::fprintf(stderr, "built without SDL2: rendering headless\n");
#endif
    return runHeadless(viewer);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}
