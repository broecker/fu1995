#pragma once
// The viewer's state: command-line arguments, the loaded scene items and the
// camera, shared by the headless renderer, the window and its control panel.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "OrbitCamera.h"
#include "SceneRenderer.h"
#include "fuview/FuCockpit.h"
#include "fuview/FuHoops.h"
#include "fuview/FuModel.h"
#include "fuview/FuRecording.h"
#include "fuview/FuTerrain.h"
#include "fuview/Mesh.h"
#include "fuview/MeshIO.h"

namespace fu93::fuview {

class GameCatalog;

struct Args {
  std::vector<std::string> files;
  std::string data;                // game folder or CD image
  std::vector<std::string> models; // ids, names, "aircraft" or "all"
  std::string scenery = "0";
  std::vector<std::string> tiles; // tile numbers or "all"
  std::vector<std::string> areas; // whole scenery areas
  TerrainOptions terrain;
  std::optional<glm::vec3> lookAt; // y may be NaN: ground height there
  bool lookAtAirfield = false;     // --look-at airfield
  bool headless = false;
  bool demoPlane = false, demoTerrain = false;
  std::string out = "fu_viewer.png";
  std::string exportDir;
  int width = 640, height = 400, scale = 2;
  int turntable = 0;
  int maxFrames = 0;
  float yaw = 35, pitch = 18, zoom = 1;
  RenderOptions render;
  // Control surfaces of a model shown on its own: elevator, aileron, rudder
  // (as recorded: aileron > 0 rolls left) and the glider's airbrakes (0..1).
  std::array<float, 3> controls{};
  float airbrakes = 0;
  float gLoad = 0;       // the glider's wing bend, in g (0: as modelled)
  std::string replay;    // a recording to replay (DEMO.03, ...)
  float replayTime = -1; // start there (s); < 0: the beginning
  bool chase = false;    // camera behind the aircraft
  bool cockpit = false;  // first person: from the pilot's eye
  float lookYaw = 0, lookPitch = 0; // first person: where the pilot looks
  // Fix the game's known bugs (src/fixes), if fuview was built with them.
  bool fixes = true;
};

// A flight recording being replayed over its area.
struct Replay {
  std::string name;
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
  std::shared_ptr<const ModelRig> rig;
  std::vector<Vec3> actorRest; // the aircraft's vertices, surfaces neutral
  Mesh actorMesh;              // the exterior model, to switch back to

  // First person: the camera at the pilot's eye, the cockpit model (0x1a95 +
  // aircraft) drawn around it instead of the aircraft.
  bool cockpit = false;
  bool cockpitShown = false; // which model the renderer has
  bool trackOutside = true;  // showTrack before entering the cockpit
  Mesh cockpitMesh;
  std::shared_ptr<const ModelRig> cockpitRig;
  Vec3 eyeOffset; // the cockpit model's origin in the exterior (viewer axes)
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
  int stringSegments = 5;        // 1: a straight line, as in the game
  std::vector<Vec3> cockpitRest; // the cockpit model's own vertices
  size_t stringVertex = 0;
  glm::vec3 stringFlow{0, 0, 1}, stringFlowVelocity{0.f};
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
  Vec3 origin; // of the recording in the area (game metres)
  std::vector<glm::vec3> world;

  // The hoop course a ghost flies (HOOPnnnG.REC), aligned with the track.
  std::optional<HoopCourse> course;
  std::vector<float> hoopTimes; // when the ghost passes each hoop (s)
  Palette palette{};            // the area's: hoop colours
  bool showHoops = true;
  int nextHoop = 0; // the first hoop not yet passed (hoops.size(): done)
  // What the hoops were last built with: highlight, area, shown.
  std::array<int, 3> hoopsKey{-1, -1, -1};
  const TerrainArea *hoopsFor = nullptr;
};

// One thing to look at: a mesh, or a whole terrain area.
struct SceneItem {
  Mesh mesh;
  std::shared_ptr<const TerrainArea> area;
  // Terrain (tiles and areas) can be rebuilt with other TerrainOptions; empty
  // for models and mesh files.
  std::function<SceneItem(const TerrainOptions &)> rebuild;
  TerrainOptions builtWith;
  // Identifies game data loaded through GameCatalog ("model:6802",
  // "area:CAT02LG.RES"); empty for files and demo content.
  std::string key;
  // Moving parts (game models), and which aircraft it is (0..4, else -1).
  std::shared_ptr<const ModelRig> rig;
  int aircraft = -1;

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

struct Viewer {
  std::vector<SceneItem> items;
  std::optional<Replay> replay;
  std::shared_ptr<GameCatalog> catalog; // set when --data is given
  size_t current = 0;
  SceneRenderer renderer;
  OrbitCamera camera;
  Args args;

  Viewer(const Args &a) : renderer(a.width, a.height), args(a) {}

  const SceneItem &item() const { return items[current]; }

  void select(size_t index) {
    current = index % items.size();
    SceneItem &it = items[current];
    if (it.isTerrain() && !sameTerrainOptions(it.builtWith, args.terrain))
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
  static std::vector<float> partParameters(int aircraft,
                                           const std::array<float, 3> &c,
                                           float lastField, float load) {
    return aircraftParameters(aircraft, std::span<const float, 3>(c), lastField,
                              load);
  }

  // Poses the shown model's control surfaces from args.controls.
  void applyControls() {
    const SceneItem &it = item();
    if (!it.rig || it.rig->empty() || it.aircraft < 0) return;
    // The glider's lever: 127 closed, 0 fully open.
    const float lever = 127.f * (1.f - std::clamp(args.airbrakes, 0.f, 1.f));
    const auto p = partParameters(it.aircraft, args.controls, lever,
                                  args.gLoad * kGameGravity);
    renderer.setMeshPositions(it.rig->posed(it.mesh.positions, p));
  }

  void resetView() {
    camera = OrbitCamera{};
    camera.yaw = args.yaw;
    camera.pitch = args.pitch;
    camera.frame(item().bounds(), static_cast<float>(args.width) /
                                      static_cast<float>(args.height));
    if (args.lookAtAirfield && item().area && item().area->airfieldTile >= 0) {
      const Vec3 c =
          item().area->tiles[item().area->airfieldTile].bounds.center();
      camera.target = {c.x, groundAt({c.x, 0, c.z}).value_or(c.y), c.z};
    } else if (args.lookAt) {
      camera.target = *args.lookAt;
      if (std::isnan(camera.target.y))
        camera.target.y =
            groundAt(camera.target).value_or(item().bounds().center().y);
    } else if (item().area) {
      camera.target.y = groundAt(camera.target).value_or(camera.target.y);
    }
    camera.zoom(1.f / args.zoom);
  }

  // The current area's altimeter: the game's, with its bugs fixed if
  // args.fixes is set and fuview was built with FUVIEW_WITH_FIXES.
  std::optional<Altimeter> altimeter() const;
  // True if this build has the fixes library.
  static bool hasFixes();

  std::optional<float> groundAt(const glm::vec3 &p) const {
    if (!item().area) return std::nullopt;
    return args.render.mirror ? item().area->heightAtMirrored(p.x, p.z)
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

  // The item rebuilt with args.terrain (keeping its rebuild function).
  SceneItem rebuilt(const SceneItem &it) const {
    SceneItem out = it.rebuild(args.terrain);
    out.rebuild = it.rebuild;
    out.key = it.key;
    return out;
  }

  // Rebuilds the current terrain item with args.terrain, keeping the view.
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

  // Replays a recording from the catalog: opens its area and puts the
  // aircraft there (Viewer.cpp). Throws if there is no such recording.
  void startReplay(const std::string &name, float startTime = -1);
  void stopReplay();
  // First person on or off (needs a replay with the cockpit model).
  void setCockpit(bool on);
  bool inCockpit() const { return replay && replay->cockpit; }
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
                    std::vector<Vec3> &positions);
  // Builds the course's hoops in the area, the next one marked as the game
  // does; only when that changes (or a hoop pulses).
  void updateHoops(Replay &r, const TerrainArea &area);
  // Advances the replay by dt real seconds and places the aircraft, track and
  // camera; does nothing without one.
  void updateReplay(float dt);

  void render() {
    // Mirrored terrain reaches past the area: keep the window's far corner
    // in front of the far plane.
    const SceneItem &it = item();
    camera.viewRange =
        args.render.mirror && it.area
            ? (args.render.mirrorRadius + 1) * it.area->tileSize * 1.5f
            : 0.f;
    renderer.render(camera, args.render);
  }

  // Writes the last rendered frame to fu_viewer_shot_NNN.png; returns the name.
  std::string screenshot() {
    char name[64];
    std::snprintf(name, sizeof name, "fu_viewer_shot_%03d.png", shots++);
    writePng(renderer.image(), name);
    std::printf("wrote %s\n", name);
    return name;
  }
  int shots = 0;

  std::string statusLine() const {
    char buf[200];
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
                    std::sqrt(replay->now.velocity.x * replay->now.velocity.x +
                              replay->now.velocity.y * replay->now.velocity.y +
                              replay->now.velocity.z * replay->now.velocity.z) *
                        3.6f);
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

} // namespace fu93::fuview
