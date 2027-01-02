#pragma once
// The viewer's state: command-line arguments, settings, the loaded scene items
// and the camera, shared by the headless renderer, the window and its control panel.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "FboView.h"
#include "OrbitCamera.h"
#include "SceneRenderer.h"
#include "fu/FuAudio.h"
#include "fu/FuCockpit.h"
#include "fu/FuHoops.h"
#include "fu/FuLessons.h"
#include "fu/FuModel.h"
#include "fu/FuRecording.h"
#include "fu/FuSmoke.h"
#include "fu/FuTerrain.h"
#include "fu/Mesh.h"
#include "fu/MeshIO.h"
#include "fuinstructor/AnalyzerRegistry.h"

namespace fu::viewer {

class GameCatalog;

// The command line (main.cpp's usage() describes it).
struct Args {
  std::string data;      // game folder or CD image
  std::string areas;     // the custom areas' folder; empty: areaFolders()
  std::string area, fbo; // the areas to open first: the ground, and the FBO
  std::string replay;    // and the recording to play
  std::string logbook;   // the one to open; empty: the player's own
  bool headless = false;
  std::string out = "fu_viewer.png"; // the image --headless writes
};

// What the window's panel changes.
struct Settings {
  int width = 640, height = 400; // render resolution
  int scale = 2;                 // window pixels per rendered pixel
  TerrainOptions terrain;
  RenderOptions render;
  // Control surfaces of a model shown on its own: elevator, aileron, rudder
  // (as recorded: aileron > 0 rolls left) and the glider's airbrakes (0..1).
  std::array<float, 3> controls{};
  float airbrakes = 0;
  float gLoad = 0; // the glider's wing bend, in g (0: as modelled)
  // Fix the game's known bugs (src/fixes), if fuview was built with them.
  bool fixes = true;
};

// A flight recording being replayed over its area.
struct Replay {
  std::string name;
  std::string source;      // what startReplay() was given
  std::string areaKey;     // the scene item it is flown over
  Recording track;         // unwrapped against its area
  int wraps = 0;           // jumps the game made at the world's edge
  bool leavesArea = false; // flies over the mirrored copies
  bool matchesArea = true; // recorded on today's layout of the area
  float time = 0;          // current, in the recording's seconds
  bool playing = true;
  float speed = 1;
  bool follow = true; // keep the orbit point on the aircraft
  bool chase = false; // and look along its heading
  bool showTrack = true, showAircraft = true;
  bool animate = true; // move the control surfaces as recorded
  bool sound = true;   // the engine, as the game plays it
  std::shared_ptr<const ModelRig> rig;
  std::vector<glm::vec3> actorRest; // the aircraft's vertices, surfaces neutral
  Mesh actorMesh;                   // the exterior model, to switch back to

  // First person: the camera at the pilot's eye, the cockpit model (0x1a95 +
  // aircraft) drawn around it instead of the aircraft.
  bool cockpit = false;
  bool cockpitShown = false; // which model the renderer has
  bool trackOutside = true;  // showTrack before entering the cockpit
  Mesh cockpitMesh;
  std::shared_ptr<const ModelRig> cockpitRig;
  glm::vec3 eyeOffset{
      0.f}; // the cockpit model's origin in the exterior (viewer axes)
  float eyeHeight = 0.35f; // the eye above that origin (m); estimated
  // The instrument panel: its texture in the cockpit mesh, repainted with the
  // needles every frame from a clean copy.
  const CockpitPanel *panel = nullptr;
  std::shared_ptr<Image> panelImage;
  Image panelClean;
  bool needles = true;
  // The g-meter's telltales (g): the lowest and highest load since they were
  // reset (to the load then, as the game does at 0x6CDF8), as of telltaleTime
  // (-1: not yet, so from the recording's start).
  float loadMin = 1, loadMax = 1, telltaleTime = -1;
  // The glider's slip string, drawn as a ribbon at the end of the cockpit
  // mesh (from stringVertex on), laid along the airflow at it, damped.
  std::optional<YawString> yawString;
  bool showString = true;
  int stringSegments = 5;             // 1: a straight line, as in the game
  std::vector<glm::vec3> cockpitRest; // the cockpit model's own vertices
  size_t stringVertex = 0;
  StringFlow stringFlow;
  float slip = 0; // degrees: the airflow at the string from the right
  // Looking around, in degrees: > 0 right and up; 0, 0 along the nose.
  // Right round to straight back (+-180), and straight up or down (+-90).
  float lookYaw = 0, lookPitch = 0;
  float fov = 70.f; // vertical, degrees
  // Head motion: forces push the head (0 = rigid, 1 = about 4 cm per g),
  // damped like a spring; and the head rolls back toward level against the
  // bank (0 = with the aircraft, 1 = fully level, at most 30 degrees).
  float headMotion = 0.5f, headLevel = 0.3f;
  glm::vec3 head{0.f}, headVelocity{0.f};   // aircraft axes: right, up, back
  float headRoll = 0, headRollVelocity = 0; // degrees
  // Updated by Viewer::updateReplay for the panel.
  RecordingSample now;
  std::optional<float> clearance; // above the ground under it (m)
  // The area the track's world points were made for.
  const TerrainArea *builtFor = nullptr;
  glm::vec3 origin{0.f}; // of the recording in the area (game metres)
  std::vector<glm::vec3> world;

  // The hoop course a ghost flies (HOOPnnnG.REC), aligned with the track.
  std::optional<HoopCourse> course;
  std::vector<float> hoopTimes; // when the ghost passes each hoop (s)
  Palette palette{};            // the area's: hoop colours
  // A lesson's demonstration (DEMO.nn is lesson nn's): its script followed
  // along the recording by a lesson analyzer (Viewer::analyzer), for the
  // instructor's lines and the steps, and where the analyzer stopped.
  int lesson = -1;
  std::vector<fuinstructor::LessonEvent> lessonEvents;
  fuinstructor::LessonProgress lessonEnd;
  bool showHoops = true;
  int nextHoop = 0; // the first hoop not yet passed (hoops.size(): done)
  // What the hoops were last built with: highlight, area, shown.
  std::array<int, 3> hoopsKey{-1, -1, -1};
  const TerrainArea *hoopsFor = nullptr;

  // If true, emits smoke along the flightpath.
  bool smoke = false;
};

// One thing to look at: a mesh, a whole terrain area, or an FBO to walk in.
struct SceneItem {
  Mesh mesh; // of an FBO, only its name
  std::shared_ptr<const TerrainArea> area;
  std::optional<glm::vec3> sun; // in a custom area's photos
  std::shared_ptr<FboView> fbo; // draws itself
  // Terrain (tiles and areas) can be rebuilt with other TerrainOptions; empty
  // for models and mesh files.
  std::function<SceneItem(const TerrainOptions &)> rebuild;
  TerrainOptions builtWith;
  // Identifies game data loaded through GameCatalog ("model:6802",
  // "area:CAT02LG.RES"); empty for files and demo content.
  std::string key;
  // Moving parts (game models), and which aircraft it is, if one.
  std::shared_ptr<const ModelRig> rig;
  std::optional<Aircraft> aircraft;

  const std::string &name() const { return area ? area->name : mesh.name; }
  Bounds bounds() const { return area ? area->bounds() : mesh.bounds(); }
  bool isTerrain() const { return static_cast<bool>(rebuild); }

  static SceneItem of(Mesh m) {
    SceneItem item;
    item.mesh = std::move(m);
    return item;
  }
};

inline bool sameTerrainOptions(const TerrainOptions &a,
                               const TerrainOptions &b) {
  return a.tileSize == b.tileSize && a.heightScale == b.heightScale &&
         a.lod == b.lod && a.lodCount == b.lodCount && a.skirts == b.skirts;
}

// How the camera moves during a replay.
enum class CameraMode {
  Orbit,   // free: the orbit point stays where it is
  Follow,  // orbit around the aircraft
  Chase,   // behind the aircraft, along its heading
  Cockpit, // first person, from the pilot's eye
};

struct Viewer {
  // The initial view of an item: from front left and a little above.
  static constexpr float kYaw = 35, kPitch = 18;

  Args args;
  Settings settings;
  std::vector<SceneItem> items;
  std::optional<Replay> replay;
  std::shared_ptr<GameCatalog> catalog; // set when --data is given
  std::shared_ptr<Mixer> mixer;         // set when sound could be opened
  size_t current = 0;
  SceneRenderer renderer;
  OrbitCamera camera;

  ParticleSystem particles;
  SmokeTrail smoke;

  // The lesson analyzers, and the one that follows a demo's script.
  fuinstructor::AnalyzerRegistry analyzers;
  std::string analyzer = "fu1995";

  explicit Viewer(Args a)
      : args(std::move(a)), renderer(settings.width, settings.height) {
    fuinstructor::registerBuiltinAnalyzers(analyzers);
  }

  const SceneItem &item() const { return items[current]; }

  void select(size_t index) {
    current = index % items.size();
    SceneItem &it = items[current];
    if (it.isTerrain() && !sameTerrainOptions(it.builtWith, settings.terrain))
      it = rebuilt(it); // terrain options changed meanwhile
    if (item().area)
      renderer.setTerrain(item().area);
    else
      renderer.setMesh(item().mesh);
    applyControls();
    resetView();
  }

  // The parameters for an aircraft's moving parts from control values (the
  // last as recorded: engine RPM, or the glider's airbrake lever).
  static std::vector<float> partParameters(Aircraft aircraft,
                                           const std::array<float, 3> &c,
                                           float lastField, float load) {
    return aircraftParameters(aircraft, std::span<const float, 3>(c), lastField,
                              load);
  }

  // Poses the shown model's control surfaces from settings.controls.
  void applyControls() {
    const SceneItem &it = item();
    if (!it.rig || it.rig->empty() || !it.aircraft) return;
    // The glider's lever: 127 closed, 0 fully open.
    const float lever =
        127.f * (1.f - std::clamp(settings.airbrakes, 0.f, 1.f));
    const auto p = partParameters(*it.aircraft, settings.controls, lever,
                                  settings.gLoad * kGameGravity);
    renderer.setMeshPositions(it.rig->posed(it.mesh.positions, p));
  }

  void resetView() {
    if (item().fbo) {
      item().fbo->restart();
      return;
    }
    camera = OrbitCamera{};
    camera.yaw = kYaw;
    camera.pitch = kPitch;
    camera.frame(item().bounds(), static_cast<float>(settings.width) /
                                      static_cast<float>(settings.height));
    if (item().area)
      camera.target.y = groundAt(camera.target).value_or(camera.target.y);
  }

  // The current area's altimeter: the game's, with its bugs fixed if
  // settings.fixes is set and fuview was built with FUVIEW_WITH_FIXES.
  std::optional<Altimeter> altimeter() const;
  // True if this build has the fixes library.
  static bool hasFixes();

  std::optional<float> groundAt(const glm::vec3 &p) const {
    if (!item().area) return std::nullopt;
    return settings.render.mirror ? item().area->heightAtMirrored(p.x, p.z)
                                  : item().area->heightAt(p.x, p.z);
  }

  // Moves the orbit point across the ground, keeping it on the terrain for
  // areas.
  void pan(float right, float forward) {
    const float y = glm::radians(camera.yaw);
    const glm::vec3 r(std::cos(y), 0, -std::sin(y)),
        f(-std::sin(y), 0, -std::cos(y));
    camera.target += (r * right + f * forward) * camera.distance;
    if (auto h = groundAt(camera.target)) camera.target.y = *h;
  }

  // Shows the item with this key, loading it first if needed.
  void open(const std::string &key, const std::function<SceneItem()> &load) {
    for (size_t i = 0; i < items.size(); ++i) {
      if (!key.empty() && items[i].key == key) {
        if (i != current) select(i);
        return;
      }
    }
    items.push_back(load());
    select(items.size() - 1);
  }

  // The item rebuilt with settings.terrain (keeping its rebuild function).
  SceneItem rebuilt(const SceneItem &it) const {
    SceneItem out = it.rebuild(settings.terrain);
    out.rebuild = it.rebuild;
    out.key = it.key;
    return out;
  }

  // Rebuilds the current terrain item with settings.terrain, keeping the view.
  void rebuildTerrain() {
    SceneItem &it = items[current];
    if (!it.isTerrain()) return;
    it = rebuilt(it);
    if (it.area)
      renderer.setTerrain(it.area);
    else
      renderer.setMesh(it.mesh);
    camera.sceneRadius = std::max(it.bounds().radius(), 0.01f);
    if (auto h = groundAt(camera.target)) camera.target.y = *h;
  }

  // Replays a recording from the catalog (GameCatalog::recording()): opens its
  // area and puts the aircraft there (Viewer.cpp). Throws if there is no such
  // recording, or its area isn't here.
  void startReplay(const std::string &name, float startTime = -1);
  // Follows the replayed demo's lesson with `analyzer` (again).
  void analyzeLesson(Replay &r);
  void stopReplay();
  // Whether its area is on screen.
  bool replayShown() const {
    return replay && item().area && item().key == replay->areaKey;
  }
  // The engine's two loops and the wind, playing while a replay runs on
  // screen (and there is a sound device). The glider has only the wind.
  Mixer::VoiceId engineLow = Mixer::kNoVoice, engineHigh = Mixer::kNoVoice,
                 wind = Mixer::kNoVoice;
  void updateSound();
  void stopSound();
  // First person on or off (needs a replay with the cockpit model).
  void setCockpit(bool on);
  bool inCockpit() const { return replay && replay->cockpit; }
  // The replay's camera mode (Orbit without a replay), and switching it.
  // Leaving the cockpit returns to the mode it was entered from.
  CameraMode cameraMode() const;
  void setCameraMode(CameraMode mode);
  // Turns the head by these degrees (> 0 right, up), within the limits.
  void look(float dyaw, float dpitch);
  // Places the cockpit model and the first-person camera for this frame
  // (dt: seconds of the recording that passed, 0 when paused).
  void updateCockpit(Replay &r, const glm::mat4 &aircraft, float k, float dt);
  // Paints the panel's needles for the current sample.
  void updateInstruments(Replay &r);
  // Follows the g-meter's telltales over the samples flown since the last
  // frame; reset when the replay starts or starts over (looped or moved back).
  void updateTelltales(Replay &r);
  // Resets the telltales to the current load.
  void resetTelltales();
  // Lays the slip string along the airflow at it (damped over dt) and adds
  // its ribbon, facing the eye (cockpit model coordinates), to positions.
  void appendString(Replay &r, float dt, const glm::vec3 &eye,
                    std::vector<glm::vec3> &positions);
  // Builds the course's hoops in the area, the next one marked as the game
  // does; only when that changes (or a hoop pulses).
  void updateHoops(Replay &r, const TerrainArea &area);
  // Advances the replay by dt real seconds and places the aircraft, track and
  // camera; does nothing without one.
  void updateReplay(float dt);

  // The FBO shown, or null.
  FboView *fbo() const { return item().fbo.get(); }

  void render() {
    if (FboView *room = fbo()) {
      RenderOptions outside = settings.render;
      outside.sun = true;
      room->draw(settings.width, settings.height, outside);
      return;
    }
    // Mirrored terrain reaches past the area: keep the window's far corner
    // in front of the far plane.
    const SceneItem &it = item();
    camera.viewRange =
        settings.render.mirror && it.area
            ? (settings.render.mirrorRadius + 1) * it.area->tileSize * 1.5f
            : 0.f;
    RenderOptions options = settings.render;
    if (it.sun) options.sunDirection = options.lightDirection = *it.sun;
    renderer.render(camera, options);
  }
  // What render() has drawn.
  void picture(Image &into) const {
    if (const FboView *room = fbo())
      room->picture(into);
    else
      renderer.image(into);
  }

  // Writes the last rendered frame to fu_viewer_shot_NNN.png; returns the name.
  std::string screenshot() {
    char name[64];
    std::snprintf(name, sizeof name, "fu_viewer_shot_%03d.png", shots++);
    Image shot;
    picture(shot);
    writePng(shot, name);
    std::printf("wrote %s\n", name);
    return name;
  }
  int shots = 0;

  std::string statusLine() const {
    char buf[200];
    if (const FboView *room = fbo()) {
      std::snprintf(buf, sizeof buf, "%zu triangles", room->triangleCount());
      return buf;
    }
    const FrameStats &st = renderer.stats();
    if (item().area) {
      std::snprintf(
          buf, sizeof buf,
          "%zu triangles, %d tiles (L0 %d, L1 %d, L2 %d, L3 %d), %d culled",
          st.triangles, st.tilesDrawn, st.tilesPerLod[0], st.tilesPerLod[1],
          st.tilesPerLod[2], st.tilesPerLod[3], st.tilesCulled);
    } else {
      std::snprintf(buf, sizeof buf, "%zu triangles", st.triangles);
    }
    std::string line = buf;
    if (replay) {
      std::snprintf(buf, sizeof buf, "; %s at %.1f s: %.0f m up, %.0f km/h",
                    replay->name.c_str(), replay->time,
                    replay->clearance.value_or(replay->now.position.z),
                    glm::length(replay->now.velocity) * 3.6f);
      line += buf;
      if (replay->course) {
        const int n = static_cast<int>(replay->course->hoops.size());
        std::snprintf(buf, sizeof buf, ", hoop %d of %d",
                      std::min(replay->nextHoop + 1, n), n);
        line += buf;
      }
    }
    return line;
  }
};

} // namespace fu::viewer
