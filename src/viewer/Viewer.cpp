#include "Viewer.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "GameCatalog.h"
#ifdef FUVIEW_HAS_FIXES
#include "fuview/GameFixes.h"
#endif

namespace fu93::fuview {

namespace {

glm::vec3 toGlm(const Vec3 &v) { return {v.x, v.y, v.z}; }
Vec3 add(const Vec3 &a, const Vec3 &b) {
  return {a.x + b.x, a.y + b.y, a.z + b.z};
}

// Model space of the decoded aircraft (x right wing, y up, z towards the
// tail) to the world, for a sample's orientation.
glm::mat4 aircraftMatrix(const glm::vec3 &position,
                         const std::array<Vec3, 3> &axes, float scale) {
  const glm::vec3 right = toGlm(gameDirection(axes[0])),
                  forward = toGlm(gameDirection(axes[1])),
                  up = toGlm(gameDirection(axes[2]));
  glm::mat4 m(1.f);
  m[0] = glm::vec4(right * scale, 0.f);
  m[1] = glm::vec4(up * scale, 0.f);
  m[2] = glm::vec4(-forward * scale, 0.f);
  m[3] = glm::vec4(position, 1.f);
  return m;
}

} // namespace

bool Viewer::hasFixes() {
#ifdef FUVIEW_HAS_FIXES
  return true;
#else
  return false;
#endif
}

std::optional<Altimeter> Viewer::altimeter() const {
  const auto &area = item().area;
  if (!area) return std::nullopt;
#ifdef FUVIEW_HAS_FIXES
  if (args.fixes) return fixes::altimeter(*area);
#endif
  return area->altimeter;
}

void Viewer::startReplay(const std::string &name, float startTime) {
  if (!catalog) throw std::runtime_error("--replay needs --data");
  auto source = catalog->recording(name);
  if (!source)
    throw std::runtime_error("no recording \"" + name +
                             "\" (fu_res recordings DATA lists them)");
  const std::string file = sceneryFileName(std::to_string(source->area));
  open(GameCatalog::areaKey(file),
       [&] { return catalog->area(file, args.terrain); });

  Replay r;
  r.name = source->name;
  r.track = *source;
  r.wraps = r.track.unwrap();
  r.matchesArea = r.track.matches(*item().area);
  const Bounds b = r.track.bounds();
  const Vec3 o = r.track.origin(*item().area);
  const float w = item().area->columns * TerrainOptions::kGameTileSize,
              d = item().area->rows * TerrainOptions::kGameTileSize;
  r.leavesArea = b.min.x + o.x < 0 || b.max.x + o.x > w || b.max.y + o.y > 0 ||
                 b.min.y + o.y < -d;
  r.time = startTime >= 0 ? startTime : r.track.startTime();
  r.chase = args.chase;
  if (auto course = catalog->hoopCourse(r.name);
      course && !r.track.samples.empty()) {
    course->alignTo(r.track.samples.front().position);
    // The ghost passes a hoop where it comes closest.
    for (const Hoop &h : course->hoops) {
      float best = 1e30f, when = 0;
      for (const auto &smp : r.track.samples) {
        const float dx = smp.position.x - h.position.x,
                    dy = smp.position.y - h.position.y,
                    dz = smp.position.z - h.position.z,
                    d = dx * dx + dy * dy + dz * dz;
        if (d < best) best = d, when = smp.time;
      }
      r.hoopTimes.push_back(when);
    }
    r.course = std::move(course);
    r.palette = catalog->scenery(file)->palette();
  }
  replay = std::move(r);

  renderer.clearOverlay();
  if (catalog->hasModels()) {
    const SceneItem plane =
        catalog->model(aircraftModel(replay->track.aircraft));
    renderer.setActor(plane.mesh);
    replay->rig = plane.rig;
    replay->actorRest = plane.mesh.positions;
  }
  // Close to the aircraft (--zoom brings it closer, --pitch from above).
  camera.distance = 45.f * item().area->tileSize /
                    TerrainOptions::kGameTileSize / std::max(args.zoom, 0.01f);
  camera.pitch = args.pitch;
  camera.yaw = args.yaw;
  updateReplay(0.f);
}

void Viewer::updateHoops(Replay &r, const TerrainArea &area) {
  if (!r.course) return;
  const auto &hoops = r.course->hoops;
  r.nextHoop =
      static_cast<int>(std::find_if(r.hoopTimes.begin(), r.hoopTimes.end(),
                                    [&](float t) { return t > r.time; }) -
                       r.hoopTimes.begin());
  // 0x497AC: one pyramid of the next hoop is marked, moving on every quarter
  // second.
  const int step = static_cast<int>(std::floor(r.time * 4.f));
  const int highlight = 5 - ((step % 6) + 6) % 6;
  const bool pulsing = std::any_of(hoops.begin(), hoops.end(),
                                   [](const Hoop &h) { return h.pulsing; });
  const std::array<int, 3> key{r.nextHoop * 8 + highlight, r.showHoops ? 1 : 0,
                               pulsing ? step : 0};
  if (key == r.hoopsKey && r.hoopsFor == &area && !pulsing) return;
  r.hoopsKey = key;
  r.hoopsFor = &area;
  Mesh all;
  if (r.showHoops) {
    for (size_t k = 0; k < hoops.size(); ++k) {
      const int i = static_cast<int>(k);
      Mesh m = hoopMesh(
          hoops[k], r.palette, hoopColour(hoops[k], i, r.nextHoop),
          i == r.nextHoop ? highlight : -1, hoopPulse(hoops[k], i, r.time));
      for (Vec3 &v : m.positions) v = gameToArea(area, add(v, r.origin));
      appendMesh(all, m);
    }
  }
  renderer.setProps(all);
}

void Viewer::stopReplay() {
  replay.reset();
  renderer.clearOverlay();
}

void Viewer::updateReplay(float dt) {
  if (!replay) return;
  Replay &r = *replay;
  const TerrainArea *area = item().area.get();
  if (!area || area->index != r.track.area) {
    // Another item is shown: keep the replay for when its area returns.
    renderer.setActorTransform(glm::mat4(1.f), false);
    renderer.setTrack({});
    renderer.setDropLine(std::nullopt);
    renderer.setProps({});
    r.builtFor = r.hoopsFor = nullptr;
    return;
  }
  if (r.builtFor != area) { // new area mesh (or other tile size / heights)
    r.world.clear();
    r.origin = r.track.origin(*area);
    for (const auto &s : r.track.samples)
      r.world.push_back(toGlm(gameToArea(*area, add(s.position, r.origin))));
    r.builtFor = area;
  }
  renderer.setTrack(r.showTrack ? r.world : std::vector<glm::vec3>{});

  const float start = r.track.startTime(), end = r.track.endTime();
  if (r.playing) {
    r.time += dt * r.speed;
    if (r.time > end) r.time = start; // loop
    if (r.time < start) r.time = end;
  }
  r.time = std::clamp(r.time, start, end);
  r.now = r.track.at(r.time);

  const glm::vec3 p = toGlm(gameToArea(*area, add(r.now.position, r.origin)));
  const float k = area->tileSize / TerrainOptions::kGameTileSize;
  renderer.setActorTransform(aircraftMatrix(p, r.now.axes, k), r.showAircraft);
  if (r.rig && !r.rig->empty() && r.showAircraft) {
    // Control surfaces as recorded (the last field is the glider's airbrake
    // lever, or engine RPM).
    const std::array<float, 3> c =
        r.animate ? r.now.controls : std::array<float, 3>{};
    renderer.setActorPositions(r.rig->posed(
        r.actorRest,
        partParameters(r.track.aircraft, c, r.animate ? r.now.rpm : 127.f,
                       r.animate ? r.now.load : 0.f)));
  }
  const auto done = std::upper_bound(
      r.track.samples.begin(), r.track.samples.end(), r.time,
      [](float t, const RecordingSample &s) { return t < s.time; });
  renderer.setTrackProgress(static_cast<size_t>(
      std::max<ptrdiff_t>(0, done - r.track.samples.begin() - 1)));

  updateHoops(r, *area);

  const auto ground = groundAt(p);
  r.clearance =
      ground ? std::optional<float>((p.y - *ground) / k) : std::nullopt;
  if (ground && r.showTrack)
    renderer.setDropLine(std::make_pair(p, glm::vec3(p.x, *ground, p.z)));
  else
    renderer.setDropLine(std::nullopt);

  if (r.follow) {
    camera.target = p;
    if (r.chase) {
      // Behind the aircraft: orbit yaw along its heading, eased.
      const glm::vec3 f = toGlm(gameDirection(r.now.axes[1]));
      if (f.x * f.x + f.z * f.z > 1e-4f) {
        const float want = glm::degrees(std::atan2(-f.x, -f.z));
        float diff = std::fmod(want - camera.yaw + 540.f, 360.f) - 180.f;
        const float ease = dt > 0 ? std::min(1.f, dt * 3.f) : 1.f;
        camera.yaw += diff * ease;
      }
    }
  }
}

} // namespace fu93::fuview
