// fu_viewer: software-rendered (gfx1993) viewer for meshes extracted from Flight Unlimited.
//
//   fu_viewer [options] [mesh.ply|mesh.obj ...]
//   fu_viewer --data FlightU.iso [--model pitts] [--tile 15]
//
// With no files or game data it shows placeholder demo content. See --help for options and
// controls.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "OrbitCamera.h"
#include "SceneRenderer.h"
#include "fuview/FuModel.h"
#include "fuview/FuTerrain.h"
#include "fuview/GameData.h"
#include "fuview/MeshIO.h"

#ifdef FUVIEW_HAS_SDL
#include <SDL.h>
#endif

namespace fu93::fuview {
namespace {

struct Args {
    std::vector<std::string> files;
    std::string data;                 // game folder or CD image
    std::vector<std::string> models;  // ids, names, "aircraft" or "all"
    std::string scenery = "0";
    std::vector<std::string> tiles;   // tile numbers or "all"
    TerrainOptions terrain;
    bool headless = false;
    bool demoPlane = false, demoTerrain = false;
    std::string out = "fu_viewer.png";
    std::string exportDir;
    int width = 640, height = 400, scale = 2;
    int turntable = 0;
    int maxFrames = 0;
    float yaw = 35, pitch = 18, zoom = 1;
    RenderOptions render;
};

void usage() {
    std::printf(
        "usage: fu_viewer [options] [mesh.ply|mesh.obj ...]\n"
        "\n"
        "game data (DATA = the CD image or a folder with the CD's files):\n"
        "  --data DATA        load models and terrain from the game; shows the five aircraft\n"
        "                     unless --model or --tile is given\n"
        "  --model M          a model by id (0x1a92) or name (pitts); also 'aircraft' or 'all'\n"
        "  --scenery S        scenery file for --tile: 0..5 or CATnnLG/CATnnSM (default 0)\n"
        "  --tile T           a terrain tile (0..76) or 'all'; repeatable\n"
        "  --tile-size M      tile edge in metres (default 2048; real scale not yet known)\n"
        "  --height-scale M   metres per height step (default 4; not yet known)\n"
        "  --lod N            terrain detail: 0 = 65x65 samples (default) ... 6 = 2x2\n"
        "\n"
        "  --size WxH         render resolution (default 640x400)\n"
        "  --scale N          window pixels per rendered pixel (default 2)\n"
        "  --headless         render without a window and write --out\n"
        "  --out FILE         image for --headless (.png or .ppm)\n"
        "  --turntable N      with --headless: N images around the model (FILE_000.png ...)\n"
        "  --yaw D --pitch D  initial view angles in degrees\n"
        "  --zoom F           initial zoom factor (>1 = closer)\n"
        "  --wireframe        draw triangle edges\n"
        "  --unlit            flat colours without lighting\n"
        "  --no-textures      material colours instead of textures\n"
        "  --no-sky           plain background\n"
        "  --demo-plane       add the placeholder demo aircraft\n"
        "  --demo-terrain     add the placeholder demo terrain\n"
        "  --export DIR       also write every loaded mesh to DIR as .ply and .obj\n"
        "  --frames N         quit the window after N frames (testing)\n"
        "\n"
        "window controls: drag = orbit, wheel = zoom, arrows = orbit, Tab/Right = next mesh,\n"
        "  Left = previous mesh, W = wireframe, L = lighting, T = textures, B = sky, R = reset view,\n"
        "  S = screenshot, Esc/Q = quit\n");
}

bool parse(int argc, char **argv, Args &a) {
    for (int i = 1; i < argc; ++i) {
        std::string s = argv[i];
        auto next = [&]() -> const char * {
            if (i + 1 >= argc) throw std::runtime_error("missing value for " + s);
            return argv[++i];
        };
        if (s == "--help" || s == "-h") return false;
        else if (s == "--headless") a.headless = true;
        else if (s == "--out") a.out = next();
        else if (s == "--size") {
            if (std::sscanf(next(), "%dx%d", &a.width, &a.height) != 2 || a.width < 16 || a.height < 16)
                throw std::runtime_error("bad --size, expected WxH");
        } else if (s == "--scale") a.scale = std::max(1, std::atoi(next()));
        else if (s == "--turntable") a.turntable = std::max(1, std::atoi(next()));
        else if (s == "--yaw") a.yaw = std::stof(next());
        else if (s == "--pitch") a.pitch = std::stof(next());
        else if (s == "--zoom") a.zoom = std::max(0.01f, std::stof(next()));
        else if (s == "--wireframe") a.render.wireframe = true;
        else if (s == "--unlit") a.render.lighting = false;
        else if (s == "--no-textures") a.render.textures = false;
        else if (s == "--data") a.data = next();
        else if (s == "--model") a.models.push_back(next());
        else if (s == "--scenery") a.scenery = next();
        else if (s == "--tile") a.tiles.push_back(next());
        else if (s == "--tile-size") a.terrain.tileSize = std::max(1.f, std::stof(next()));
        else if (s == "--height-scale") a.terrain.heightScale = std::stof(next());
        else if (s == "--lod") a.terrain.lod = std::clamp(std::atoi(next()), 0, Scenery::kLods - 1);
        else if (s == "--no-sky") a.render.sky = false;
        else if (s == "--demo-plane") a.demoPlane = true;
        else if (s == "--demo-terrain") a.demoTerrain = true;
        else if (s == "--export") a.exportDir = next();
        else if (s == "--frames") a.maxFrames = std::max(1, std::atoi(next()));
        else if (!s.empty() && s[0] == '-') throw std::runtime_error("unknown option " + s);
        else a.files.push_back(s);
    }
    return true;
}

struct Viewer {
    std::vector<Mesh> meshes;
    size_t current = 0;
    SceneRenderer renderer;
    OrbitCamera camera;
    Args args;

    Viewer(const Args &a) : renderer(a.width, a.height), args(a) {}

    void select(size_t index) {
        current = index % meshes.size();
        renderer.setMesh(meshes[current]);
        resetView();
    }

    void resetView() {
        camera = OrbitCamera{};
        camera.yaw = args.yaw;
        camera.pitch = args.pitch;
        camera.frame(meshes[current].bounds(), static_cast<float>(args.width) / static_cast<float>(args.height));
        camera.zoom(1.f / args.zoom);
    }

    void render() { renderer.render(camera, args.render); }
};

// Models and terrain tiles from the game data, as selected by --model / --tile.
void loadGameData(const Args &a, std::vector<Mesh> &out) {
    GameFiles files(a.data);
    std::vector<std::string> models = a.models;
    if (models.empty() && a.tiles.empty()) models.push_back("aircraft");
    if (!models.empty()) {
        ModelLibrary lib(files.openRes("MODELRES.RES"));
        std::vector<uint16_t> ids;
        for (const auto &m : models) {
            if (m == "aircraft") {
                for (uint16_t k = 0; k < ModelLibrary::kAircraftCount; ++k) ids.push_back(ModelLibrary::kFirstModel + k);
            } else if (m == "all") {
                for (const auto &info : lib.models()) ids.push_back(info.id);
            } else if (auto id = lib.lookup(m)) {
                ids.push_back(*id);
            } else {
                throw std::runtime_error("no model \"" + m + "\" (fu_res models DATA lists them)");
            }
        }
        for (uint16_t id : ids) out.push_back(lib.load(id));
    }
    if (!a.tiles.empty()) {
        Scenery scenery(files.openRes(sceneryFileName(a.scenery)));
        for (const auto &t : a.tiles) {
            if (t == "all") {
                for (int k = 0; k < scenery.tileCount(); ++k) out.push_back(scenery.tileMesh(k, a.terrain));
            } else {
                out.push_back(scenery.tileMesh(std::stoi(t), a.terrain));
            }
        }
    }
}

std::string numbered(const std::string &path, int n) {
    std::filesystem::path p(path);
    char suffix[16];
    std::snprintf(suffix, sizeof suffix, "_%03d", n);
    return (p.parent_path() / (p.stem().string() + suffix + p.extension().string())).string();
}

int runHeadless(Viewer &v) {
    const int frames = v.args.turntable > 0 ? v.args.turntable : 1;
    for (int f = 0; f < frames; ++f) {
        if (v.args.turntable > 0) v.camera.yaw = v.args.yaw + 360.f * f / frames;
        const auto t0 = std::chrono::steady_clock::now();
        v.render();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const std::string path = v.args.turntable > 0 ? numbered(v.args.out, f) : v.args.out;
        writeImage(v.renderer.image(), path);
        std::printf("wrote %s (%s, %zu triangles, %dx%d, %.1f ms)\n", path.c_str(), v.meshes[v.current].name.c_str(),
                    v.renderer.triangleCount(), v.renderer.width(), v.renderer.height(), ms);
    }
    return 0;
}

#ifdef FUVIEW_HAS_SDL
int runWindow(Viewer &v) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n(use --headless to render without a display)\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); // nearest-neighbour upscaling: keep the pixels
    SDL_Window *window = SDL_CreateWindow("fu_viewer", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          v.args.width * v.args.scale, v.args.height * v.args.scale,
                                          SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    SDL_Renderer *sdl = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : nullptr;
    if (window && !sdl) sdl = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!window || !sdl) {
        std::fprintf(stderr, "could not open a window: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_RenderSetLogicalSize(sdl, v.args.width, v.args.height);
    SDL_Texture *texture = SDL_CreateTexture(sdl, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                             v.args.width, v.args.height);

    bool running = true, dragging = false;
    int frame = 0, shot = 0;
    double renderMs = 0;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_QUIT: running = false; break;
            case SDL_MOUSEBUTTONDOWN: if (e.button.button == SDL_BUTTON_LEFT) dragging = true; break;
            case SDL_MOUSEBUTTONUP: if (e.button.button == SDL_BUTTON_LEFT) dragging = false; break;
            case SDL_MOUSEMOTION:
                if (dragging) v.camera.rotate(-e.motion.xrel * 0.4f, e.motion.yrel * 0.4f);
                break;
            case SDL_MOUSEWHEEL: v.camera.zoom(e.wheel.y > 0 ? 0.9f : 1.f / 0.9f); break;
            case SDL_KEYDOWN:
                switch (e.key.keysym.sym) {
                case SDLK_ESCAPE: case SDLK_q: running = false; break;
                case SDLK_TAB: case SDLK_RIGHT: v.select(v.current + 1); break;
                case SDLK_LEFT: v.select(v.current + v.meshes.size() - 1); break;
                case SDLK_UP: v.camera.rotate(0, 5); break;
                case SDLK_DOWN: v.camera.rotate(0, -5); break;
                case SDLK_a: v.camera.rotate(-10, 0); break;
                case SDLK_d: v.camera.rotate(10, 0); break;
                case SDLK_w: v.args.render.wireframe = !v.args.render.wireframe; break;
                case SDLK_l: v.args.render.lighting = !v.args.render.lighting; break;
                case SDLK_t: v.args.render.textures = !v.args.render.textures; break;
                case SDLK_b: v.args.render.sky = !v.args.render.sky; break;
                case SDLK_r: v.resetView(); break;
                case SDLK_s: {
                    char name[64];
                    std::snprintf(name, sizeof name, "fu_viewer_shot_%03d.png", shot++);
                    writePng(v.renderer.image(), name);
                    std::printf("wrote %s\n", name);
                    break;
                }
                default: break;
                }
                break;
            default: break;
            }
        }

        const auto t0 = std::chrono::steady_clock::now();
        v.render();
        renderMs = 0.9 * renderMs + 0.1 * std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const Image img = v.renderer.image();
        SDL_UpdateTexture(texture, nullptr, img.rgba.data(), img.width * 4);
        SDL_RenderClear(sdl);
        SDL_RenderCopy(sdl, texture, nullptr, nullptr);
        SDL_RenderPresent(sdl);

        if (frame % 15 == 0) {
            char title[256];
            std::snprintf(title, sizeof title, "fu_viewer - %s [%zu/%zu] - %zu tris - %.1f ms/frame",
                          v.meshes[v.current].name.c_str(), v.current + 1, v.meshes.size(),
                          v.renderer.triangleCount(), renderMs);
            SDL_SetWindowTitle(window, title);
        }
        if (v.args.maxFrames && ++frame >= v.args.maxFrames) running = false;
        else if (!v.args.maxFrames) ++frame;
    }
    std::printf("closed after %d frames (%.1f ms/frame render)\n", frame, renderMs);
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
        for (const auto &f : args.files) viewer.meshes.push_back(readMesh(f));
        if (!args.data.empty()) loadGameData(args, viewer.meshes);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    const bool demoDefault = args.files.empty() && args.data.empty() && !args.demoPlane && !args.demoTerrain;
    if (args.demoPlane || demoDefault) viewer.meshes.push_back(makeDemoAircraft());
    if (args.demoTerrain || demoDefault) viewer.meshes.push_back(makeDemoTerrain());

    if (!args.exportDir.empty()) {
        std::filesystem::create_directories(args.exportDir);
        for (size_t i = 0; i < viewer.meshes.size(); ++i) {
            const auto base = std::filesystem::path(args.exportDir) / ("mesh_" + std::to_string(i));
            writePly(viewer.meshes[i], base.string() + ".ply");
            writeObj(viewer.meshes[i], base.string() + ".obj");
            std::printf("exported %s -> %s.{ply,obj}\n", viewer.meshes[i].name.c_str(), base.string().c_str());
        }
    }

    try {
        viewer.select(0);
#ifdef FUVIEW_HAS_SDL
        if (!args.headless) return runWindow(viewer);
#else
        if (!args.headless) std::fprintf(stderr, "built without SDL2: rendering headless\n");
#endif
        return runHeadless(viewer);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
