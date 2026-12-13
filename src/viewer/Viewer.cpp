#include "Viewer.h"

#include <cctype>

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "GameCatalog.h"
#ifdef FUVIEW_HAS_FIXES
#include "fuview/GameFixes.h"
#endif

namespace fuview {

namespace {

// Model space of the decoded aircraft (x right wing, y up, z towards the
// tail) to the world, for a sample's orientation.
glm::mat4 aircraftMatrix(const glm::vec3 &position, const glm::mat3 &axes,
                         float scale) {
  const glm::vec3 right = gameDirection(axes[0]),
                  forward = gameDirection(axes[1]), up = gameDirection(axes[2]);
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
  if (settings.fixes) return fixes::altimeter(*area);
#endif
  return area->altimeter;
}

void Viewer::startReplay(const std::string &name, float startTime) {
  if (!catalog) throw std::runtime_error("replays need the game data (--data)");
  auto source = catalog->recording(name);
  if (!source)
    throw std::runtime_error("no recording \"" + name +
                             "\" (fu_res recordings DATA lists them)");
  const std::string file = sceneryFileName(std::to_string(source->area));
  open(GameCatalog::areaKey(file),
       [&] { return catalog->area(file, settings.terrain); });

  stopSound();
  Replay r;
  r.name = source->name;
  r.track = *source;
  r.wraps = r.track.unwrap();
  if (const float dz =
          replayHeightOffset(r.name, catalog->scenery(file)->highestGround());
      dz != 0)
    for (RecordingSample &s : r.track.samples) s.position.z += dz;
  r.matchesArea = r.track.matches(*item().area);
  const Bounds b = r.track.bounds();
  const glm::vec3 o = r.track.origin(*item().area);
  const float w = item().area->columns * TerrainOptions::kGameTileSize,
              d = item().area->rows * TerrainOptions::kGameTileSize;
  r.leavesArea = b.min.x + o.x < 0 || b.max.x + o.x > w || b.max.y + o.y > 0 ||
                 b.min.y + o.y < -d;
  r.time = startTime >= 0 ? startTime : r.track.startTime();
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
  // DEMO.nn: lesson nn's demonstration (FLIGHT.EXE 0x75D54).
  if (r.name.size() == 7 && r.name.starts_with("DEMO.") &&
      std::isdigit(static_cast<unsigned char>(r.name[5])) &&
      std::isdigit(static_cast<unsigned char>(r.name[6]))) {
    const int n = std::stoi(r.name.substr(5));
    if (n < LessonLibrary::kLessons) {
      r.lesson = n;
      analyzeLesson(r);
    }
  }
  replay = std::move(r);

  renderer.clearOverlay();
  renderer.setActorInCockpit(false);
  camera.pose.reset();
  if (catalog->hasModels()) {
    const SceneItem plane =
        catalog->model(aircraftModel(replay->track.aircraft));
    renderer.setActor(plane.mesh);
    replay->rig = plane.rig;
    replay->actorRest = plane.mesh.positions;
    replay->actorMesh = plane.mesh;
    const SceneItem inside =
        catalog->model(cockpitModel(replay->track.aircraft));
    replay->cockpitMesh = inside.mesh;
    // The panel texture gets its own copy, to paint the needles into.
    if (const CockpitPanel *panel = cockpitPanel(replay->track.aircraft)) {
      char name[16];
      std::snprintf(name, sizeof name, "tex%04x", panel->texture);
      for (Material &m : replay->cockpitMesh.materials)
        if (m.name == name && m.texture) {
          replay->panel = panel;
          replay->panelClean = *m.texture;
          replay->panelImage = std::make_shared<Image>(*m.texture);
          m.texture = replay->panelImage;
        }
    }
    replay->cockpitRig = inside.rig;
    if (plane.rig && inside.rig)
      replay->eyeOffset =
          eyeOffset(*plane.rig, *inside.rig).value_or(glm::vec3{});
    replay->eyeHeight = cockpitEyeHeight(inside.mesh);
    replay->cockpitRest = replay->cockpitMesh.positions;
    if (plane.rig && inside.rig)
      replay->yawString =
          yawString(replay->track.aircraft, plane.mesh, *plane.rig, inside.mesh,
                    *inside.rig, replay->eyeOffset);
    if (replay->yawString) {
      // A ribbon of the most segments; laid out every frame.
      Mesh &m = replay->cockpitMesh;
      replay->stringVertex = m.positions.size();
      const int n = YawString::kMaxSegments;
      for (int i = 0; i <= n; ++i) {
        m.addVertex(replay->yawString->anchor);
        m.addVertex(replay->yawString->anchor);
      }
      const auto first = static_cast<uint32_t>(replay->stringVertex);
      for (uint32_t i = 0; i < static_cast<uint32_t>(n); ++i) {
        const uint32_t a = first + 2 * i;
        m.addQuad(a, a + 1, a + 3, a + 2, Rgba{200, 30, 30, 255});
      }
    }
  }
  // Close to the aircraft.
  camera.distance =
      45.f * item().area->tileSize / TerrainOptions::kGameTileSize;
  camera.pitch = kPitch;
  camera.yaw = kYaw;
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
      for (glm::vec3 &v : m.positions) v = gameToArea(area, v + r.origin);
      appendMesh(all, m);
    }
  }
  renderer.setProps(all);
}

void Viewer::stopReplay() {
  stopSound();
  replay.reset();
  renderer.clearOverlay();
  renderer.setActorInCockpit(false);
  camera.pose.reset();
}

void Viewer::setCockpit(bool on) {
  if (!replay) return;
  Replay &r = *replay;
  if (on && r.cockpitMesh.positions.empty()) on = false;
  r.cockpit = on;
  if (r.cockpitShown != on) {
    // The track runs through the eye: off in the cockpit, back afterwards.
    if (on) r.trackOutside = r.showTrack;
    r.showTrack = on ? false : r.trackOutside;
    renderer.setActor(on ? r.cockpitMesh : r.actorMesh);
    r.cockpitShown = on;
    r.head = r.headVelocity = glm::vec3(0.f);
    r.headRoll = r.headRollVelocity = 0;
  }
  renderer.setActorInCockpit(on);
  if (!on) camera.pose.reset();
}

CameraMode Viewer::cameraMode() const {
  if (!replay) return CameraMode::Orbit;
  if (replay->cockpit) return CameraMode::Cockpit;
  if (!replay->follow) return CameraMode::Orbit;
  return replay->chase ? CameraMode::Chase : CameraMode::Follow;
}

void Viewer::setCameraMode(CameraMode mode) {
  if (!replay) return;
  setCockpit(mode == CameraMode::Cockpit);
  if (mode == CameraMode::Cockpit) return; // follow and chase kept for later
  replay->follow = mode != CameraMode::Orbit;
  replay->chase = mode == CameraMode::Chase;
}

void Viewer::look(float dyaw, float dpitch) {
  if (!replay) return;
  replay->lookYaw = std::clamp(replay->lookYaw + dyaw, -180.f, 180.f);
  replay->lookPitch = std::clamp(replay->lookPitch + dpitch, -90.f, 90.f);
}

namespace {

// A critically damped spring pulling x toward target (rate omega, 1/s).
template <typename T>
void spring(T &x, T &velocity, const T &target, float omega, float dt) {
  if (dt <= 0) return;
  for (float left = dt; left > 0;) {
    const float h = std::min(left, 1.f / 240.f);
    velocity += (omega * omega * (target - x) - 2.f * omega * velocity) * h;
    x += velocity * h;
    left -= h;
  }
}

} // namespace

void Viewer::updateTelltales(Replay &r) {
  auto g = [](float load) {
    return std::clamp(load / kGameGravity, -10.f, 10.f);
  };
  if (r.telltaleTime < 0 || r.time < r.telltaleTime) {
    const float from = r.telltaleTime < 0 ? r.track.startTime() : r.time;
    r.loadMin = r.loadMax = g(r.track.at(from).load);
    r.telltaleTime = from;
  }
  for (const auto &s : r.track.samples)
    if (s.time > r.telltaleTime && s.time <= r.time) {
      r.loadMin = std::min(r.loadMin, g(s.load));
      r.loadMax = std::max(r.loadMax, g(s.load));
    }
  r.loadMin = std::min(r.loadMin, g(r.now.load));
  r.loadMax = std::max(r.loadMax, g(r.now.load));
  r.telltaleTime = r.time;
}

void Viewer::resetTelltales() {
  if (!replay) return;
  replay->loadMin = replay->loadMax =
      std::clamp(replay->now.load / kGameGravity, -10.f, 10.f);
  replay->telltaleTime = replay->time;
}

void Viewer::updateInstruments(Replay &r) {
  if (!r.panel || !r.panelImage) return;
  InstrumentReadings in;
  const glm::vec3 &v = r.now.velocity;
  in.airspeed = glm::dot(v, r.now.axes[1]); // along the nose
  in.verticalSpeed = v.z;
  in.load = r.now.load / kGameGravity;
  in.telltales = true;
  in.loadMin = r.loadMin;
  in.loadMax = r.loadMax;
  in.rpm = r.now.rpm;
  const auto alt = altimeter();
  in.altitude = alt ? alt->feet(r.now.position.z)
                    : r.now.position.z * Altimeter::kFeetPerMetre;
  // The game's unit slips, unless fixed (fixes library).
  in.asGame = !(hasFixes() && settings.fixes);
  if (r.needles)
    paintNeedles(*r.panelImage, r.panelClean, *r.panel, in);
  else
    *r.panelImage = r.panelClean;
  renderer.refreshTexture(r.panelImage);
}

void Viewer::appendString(Replay &r, float dt, const glm::vec3 &eye,
                          std::vector<glm::vec3> &positions) {
  // The air at the string, relative to the aircraft: its velocity and its
  // turning (omega x r, r from the exterior model's origin), in the cockpit
  // model's axes (x right, y up, z aft).
  const glm::mat3 &ax = r.now.axes;
  const glm::mat3 toBody = glm::transpose(ax); // right, forward, up
  auto local = [&](const glm::vec3 &w) {
    const glm::vec3 b = toBody * w;
    return glm::vec3(b.x, b.z, -b.y);
  };
  const float h = 0.1f;
  const glm::mat3 before = r.track.at(r.time - h).axes,
                  after = r.track.at(r.time + h).axes;
  glm::vec3 omega(0.f); // world: half the sum of axis x d(axis)/dt
  for (int i = 0; i < 3; ++i)
    omega += 0.5f * glm::cross(ax[i], (after[i] - before[i]) / (2 * h));
  const glm::vec3 spin = local(omega);
  const glm::vec3 at = r.yawString->anchor + r.eyeOffset;
  const glm::vec3 air = -(local(r.now.velocity) + glm::cross(spin, at));
  r.slip = glm::degrees(std::atan2(-air.x, air.z));
  // Below a walking pace the string just lies aft.
  const glm::vec3 target =
      glm::length(air) > 2.f ? glm::normalize(air) : glm::vec3(0, 0, 1);
  if (dt > 0)
    spring(r.stringFlow, r.stringFlowVelocity, target, 12.f, dt);
  else
    r.stringFlow = target;

  const auto points = r.yawString->lay(r.stringFlow, r.stringSegments);
  // A ribbon 3 mm wide, turned to face the eye; unused segments collapse
  // onto the end, and a hidden string onto the anchor.
  const float half = 0.0015f;
  for (int i = 0; i <= YawString::kMaxSegments; ++i) {
    const size_t k = std::min(static_cast<size_t>(i), points.size() - 1);
    const glm::vec3 p = r.showString ? points[k] : points[0];
    const glm::vec3 along =
        points[std::min(k + 1, points.size() - 1)] - points[k > 0 ? k - 1 : 0];
    glm::vec3 side = glm::cross(along, eye - p);
    side = glm::length(side) > 1e-9f ? glm::normalize(side) * half
                                     : glm::vec3(half, 0, 0);
    positions.push_back(p - side);
    positions.push_back(p + side);
  }
}

void Viewer::updateCockpit(Replay &r, const glm::mat4 &aircraft, float k,
                           float dt) {
  updateInstruments(r);
  // Forces on the pilot: the specific force (acceleration less gravity) in
  // the aircraft's axes, from the recorded velocities.
  const float h = 0.1f;
  const glm::vec3 v0 = r.track.at(r.time - h).velocity,
                  v1 = r.track.at(r.time + h).velocity;
  const glm::vec3 f = (v1 - v0) / (2 * h) + glm::vec3(0, 0, kGameGravity);
  // In the aircraft's axes: right, forward, up.
  const glm::vec3 body = glm::transpose(r.now.axes) * f;
  const float right = body.x, forward = body.y, up = body.z;
  // The head is pushed against the force, about 4 cm per g at full motion,
  // at most 15 cm.
  const float c = r.headMotion * 0.04f / kGameGravity;
  const glm::vec3 target =
      glm::clamp(glm::vec3(-c * right, -c * (up - kGameGravity), c * forward),
                 -0.15f, 0.15f);

  // The bank, from the aircraft's right wing in the world (y up): the head
  // rolls back against it, toward level.
  const glm::vec3 wing = glm::normalize(glm::vec3(aircraft[0])),
                  top = glm::normalize(glm::vec3(aircraft[1]));
  // Only near level flight: faded out beyond 60 degrees of bank (inverted,
  // "level" would be a half turn) and as the nose points up or down (where
  // the bank is undefined).
  const float bank = glm::degrees(std::atan2(-wing.y, top.y));
  const float weight =
      std::clamp((120.f - std::abs(bank)) / 60.f, 0.f, 1.f) *
      std::clamp(2.f * glm::length(glm::vec2(wing.y, top.y)), 0.f, 1.f);
  const float roll = std::clamp(bank * r.headLevel * weight, -30.f, 30.f);

  if (dt > 0) {
    spring(r.head, r.headVelocity, target, 10.f, dt);
    spring(r.headRoll, r.headRollVelocity, roll, 4.f, dt);
  } else {
    // Paused or a single frame: where the head settles.
    r.head = target;
    r.headRoll = roll;
  }

  // The cockpit model is fixed to the aircraft; the eye is above its origin.
  const glm::vec3 eyeModel = r.eyeOffset;
  renderer.setActorTransform(
      aircraft * glm::translate(glm::mat4(1.f), eyeModel), r.showAircraft);
  if (r.showAircraft) {
    std::vector<glm::vec3> positions = r.cockpitRest;
    if (r.cockpitRig && !r.cockpitRig->empty()) {
      const std::array<float, 3> ctl =
          r.animate ? r.now.controls : std::array<float, 3>{};
      positions = r.cockpitRig->posed(
          r.cockpitRest,
          partParameters(r.track.aircraft, ctl, r.animate ? r.now.rpm : 127.f,
                         r.animate ? r.now.load : 0.f));
    }
    if (r.yawString) {
      const glm::vec3 eye = glm::vec3(0, r.eyeHeight, 0) + r.head;
      positions.resize(r.stringVertex);
      appendString(r, dt, eye, positions);
    }
    renderer.setActorPositions(positions);
  }

  // The camera: at the eye moved by the head, looking along the nose turned
  // by the head (yaw about the aircraft's up, then pitch, then roll).
  const glm::mat3 axes(wing, top, glm::normalize(glm::vec3(aircraft[2])));
  const glm::mat4 turn =
      glm::rotate(glm::mat4(1.f), glm::radians(-r.lookYaw), {0, 1, 0}) *
      glm::rotate(glm::mat4(1.f), glm::radians(r.lookPitch), {1, 0, 0}) *
      glm::rotate(glm::mat4(1.f), glm::radians(r.headRoll), {0, 0, 1});
  OrbitCamera::Pose pose;
  pose.eye = glm::vec3(
      aircraft *
      glm::vec4(eyeModel + r.head + glm::vec3(0, r.eyeHeight, 0), 1.f));
  pose.axes = axes * glm::mat3(turn);
  pose.fovY = r.fov;
  pose.nearPlane = 1.f * k;
  pose.farPlane = std::max(camera.sceneRadius * 3.f, camera.viewRange);
  pose.cockpitNear = 0.05f * k;
  pose.cockpitFar = 30.f * k;
  camera.pose = pose;
  camera.target = pose.eye;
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
    stopSound();
    return;
  }
  if (r.builtFor != area) { // new area mesh (or other tile size / heights)
    r.world.clear();
    r.origin = r.track.origin(*area);
    for (const auto &s : r.track.samples)
      r.world.push_back(gameToArea(*area, s.position + r.origin));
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
  updateTelltales(r);

  const glm::vec3 p = gameToArea(*area, r.now.position + r.origin);
  const float k = area->tileSize / TerrainOptions::kGameTileSize;
  const glm::mat4 aircraft = aircraftMatrix(p, r.now.axes, k);
  if (r.cockpit)
    updateCockpit(r, aircraft, k, r.playing ? dt * r.speed : 0.f);
  else
    renderer.setActorTransform(aircraft, r.showAircraft);
  if (!r.cockpit && r.rig && !r.rig->empty() && r.showAircraft) {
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

  if (r.follow && !r.cockpit) {
    camera.target = p;
    if (r.chase) {
      // Behind the aircraft: orbit yaw along its heading, eased.
      const glm::vec3 f = gameDirection(r.now.axes[1]);
      if (f.x * f.x + f.z * f.z > 1e-4f) {
        const float want = glm::degrees(std::atan2(-f.x, -f.z));
        float diff = std::fmod(want - camera.yaw + 540.f, 360.f) - 180.f;
        const float ease = dt > 0 ? std::min(1.f, dt * 3.f) : 1.f;
        camera.yaw += diff * ease;
      }
    }
  }
  updateSound();

  // Smoke, in replay time: it stands still while paused. The emitters are
  // the model's special points, carried into world space.
  std::vector<glm::vec3> emitters;
  if (r.rig)
    for (const auto &emitter : r.rig->specials)
      emitters.push_back(aircraft * glm::vec4(emitter.position, 1.f));
  smoke.update(r.playing ? dt * r.speed : 0.f, emitters, r.smoke,
               exhaustPower(r.track.aircraft, r.now.rpm));
  if (smoke.hasActiveParticles()) {
    renderer.setSmoke(smoke.getParticles(camera.eye(), glm::vec3(0, 1, 0),
                                         settings.render.smokePuffs));
  } else {
    renderer.setSmoke(std::nullopt);
  }
}

void Viewer::analyzeLesson(Replay &r) {
  r.lessonEvents.clear();
  r.lessonEnd = {};
  if (r.lesson < 0 || !catalog) return;
  try {
    const LessonLibrary *lessons = catalog->lessons();
    if (!lessons) return;
    fuinstructor::LessonSetup setup;
    setup.lesson = r.lesson;
    setup.script =
        std::make_shared<const LessonScript>(lessons->lessons()[r.lesson]);
    setup.aircraft = r.track.aircraft;
    // The game narrates its demos, but doesn't grade them.
    setup.flyer = fuinstructor::LessonSetup::Flyer::Instructor;
    const auto a = analyzers.create(analyzer);
    r.lessonEvents = fuinstructor::analyzeRecording(*a, setup, r.track.samples);
    r.lessonEnd = a->progress();
  } catch (const std::exception &e) {
    std::fprintf(stderr, "lesson %d: %s\n", r.lesson, e.what());
  }
}

void Viewer::updateSound() {
  const SoundLibrary *sounds = catalog ? catalog->sounds() : nullptr;
  const Replay *r = replay ? &*replay : nullptr;
  if (!mixer || !sounds || !r || !r->sound || !r->playing) {
    stopSound();
    return;
  }
  auto drive = [&](Mixer::VoiceId &voice, uint16_t id, float rate, float gain) {
    const VoiceSettings settings{rate, gain, 0.f, true};
    if (voice && mixer->set(voice, settings)) return;
    try {
      voice = mixer->play(sounds->sound(id), settings);
    } catch (const std::exception &) {
      voice = Mixer::kNoVoice; // a sound that doesn't decode: silence
    }
  };
  const int a = r->track.aircraft;
  // The glider has no engine; a recording at 0 RPM has it stopped.
  if (a <= 3 && r->now.rpm > 0) {
    const EngineMix m = engineMix(a, r->now.rpm, r->speed);
    drive(engineLow, engineSound(a, EngineSound::LowLoop), m.lowRate,
          m.lowGain);
    drive(engineHigh, engineSound(a, EngineSound::HighLoop), m.highRate,
          m.highGain);
  } else {
    mixer->stop(engineLow);
    mixer->stop(engineHigh);
    engineLow = engineHigh = Mixer::kNoVoice;
  }
  const WindMix w =
      windMix(a, glm::dot(r->now.velocity, r->now.axes[1])); // along the nose
  drive(wind, kWindSound, w.rate, w.gain);
}

void Viewer::stopSound() {
  if (mixer) {
    mixer->stop(engineLow);
    mixer->stop(engineHigh);
    mixer->stop(wind);
  }
  engineLow = engineHigh = wind = Mixer::kNoVoice;
}

} // namespace fuview
