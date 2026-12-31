#include "FboView.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <utility>

namespace fu {
namespace {

// The game's 70 degrees across a picture of 4 : 3; wider ones show more.
const float kFovY =
    glm::degrees(2.f * std::atan(std::tan(glm::radians(35.f)) * 0.75f));
constexpr float kBright = 1.35f; // what is looked at
constexpr size_t kShell = 2;     // models that are the room: painted and lit
constexpr uint16_t kCabinet = 0x1abb;
constexpr const char *kCabinetScreen = "tex1bcb";          // its material
constexpr float kArcadeStep = 1.f / 15;                    // s; a guess
constexpr float kTurnRate = std::numbers::pi_v<float> / 2; // radians per second

} // namespace

FboView::FboView(const GameFiles *files) {
  if (!files) return;
  models_.emplace(files->openRes("MODELRES.RES"));
  try {
    const auto exe = files->find("FLIGHT.EXE");
    if (!exe) return;
    arcade_ = std::make_unique<ArcadeFight>(
        arcadeMoves(files->read(*exe)), arcadePictures(*files),
        [random = std::minstd_rand(std::random_device{}())]() mutable {
          return static_cast<int>(random() >> 8);
        });
    arcadeScreen_ = std::make_shared<Image>();
    arcade_->draw(*arcadeScreen_);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "the arcade cabinet: %s\n", e.what());
    arcade_.reset();
  }
}

const Mesh &FboView::model(uint16_t id) {
  const auto it = meshes_.find(id);
  if (it != meshes_.end()) return it->second;
  RiggedModel model = models_.value().loadRigged(id);
  removeDoubles(model.mesh);
  if (id == kCabinet && arcade_)
    for (Material &m : model.mesh.materials)
      if (m.name == kCabinetScreen) m.texture = arcadeScreen_;
  const Mesh &mesh = meshes_.emplace(id, model.mesh).first->second;
  if (!model.rig.empty()) rigged_[id] = std::move(model);
  return mesh;
}

std::vector<Bounds> FboView::bounds(const FboRoom &room) {
  std::vector<Bounds> out;
  for (size_t i = 0; i < room.scene.objects.size(); ++i) {
    const FboObject &o = room.scene.objects[i];
    const Mesh *own = room.ownModel(i);
    out.push_back(o.missing ? Bounds{}
                  : own     ? own->bounds()
                            : model(o.model).bounds());
  }
  return out;
}

void FboView::enter(const GameFiles &files, int area) {
  const std::string id = std::to_string(area);
  if (id == id_) return;
  FboRoom room = loadFboRoom(files, area);
  std::vector<Bounds> boxes = bounds(room);
  tidyFboScene(room.scene, area, boxes);
  enter(std::move(room), id, std::move(boxes));
}

void FboView::enter(const GameFiles *files, const std::string &id, FboRoom room,
                    int usual) {
  if (id == id_) return;
  FboScene scene;
  if (files) scene = loadFboRoom(*files, usual).scene;
  furnishFbo(room, files ? &scene : nullptr);
  std::vector<Bounds> boxes = bounds(room);
  placeOnAnchors(room, boxes);
  enter(std::move(room), id, std::move(boxes));
}

void FboView::enter(FboRoom room, std::string id, std::vector<Bounds> boxes) {
  room_ = std::move(room);
  boxes_ = std::move(boxes);
  restart();
  id_ = std::move(id);
  turned_.assign(room_.scene.objects.size(), 0.f);
  target_ = -1;
  build();
}

void FboView::showPicture() {
  if (shows_ == Outside::Picture) return;
  shows_ = Outside::Picture;
  outside_.reset();
  build();
}

void FboView::showTerrain(std::shared_ptr<const LoadedArea> area,
                          const FboPlace &place) {
  const Outside shows = area && area->terrain ? Outside::Terrain : Outside::Sky;
  if (shows == shows_ && area == outside_ && place == place_) return;
  shows_ = shows;
  outside_ = std::move(area);
  place_ = place;
  build();
}

void FboView::build() {
  if (id_.empty()) return;
  using Shadow = SceneRenderer::ModelShadow;
  if (shows_ == Outside::Terrain) {
    renderer_.setTerrain(outside_->terrain);
    inArea_ = fboInArea(room_, *outside_->terrain, place_);
  } else {
    renderer_.setTerrain(nullptr);
    inArea_ = glm::mat4(1.f);
  }
  size_ = 2 * fboExtent(room_).radius * glm::length(glm::vec3(inArea_[0]));

  // The first kShell models, then the objects.
  renderer_.addModel(fboRoomMesh(room_, shows_ == Outside::Picture), false,
                     Shadow::None);
  renderer_.addModel(room_.lit, true, Shadow::None);
  for (size_t i = 0; i < room_.scene.objects.size(); ++i) {
    const FboObject &o = room_.scene.objects[i];
    const Mesh *own = room_.ownModel(i);
    renderer_.addModel(o.missing ? Mesh{}
                       : own     ? *own
                                 : model(o.model),
                       o.lit,
                       fboAction(i).kind == FboAction::Kind::Aircraft
                           ? Shadow::Casts
                           : Shadow::Receives);
  }
}

int FboView::pointedAt() const {
  if (!aim_) return walk.lookedAt();
  const glm::vec3 ahead = walk.direction(),
                  right = glm::normalize(glm::cross(ahead, glm::vec3(0, 0, 1))),
                  up = glm::cross(right, ahead);
  const glm::vec2 at = *aim_ * std::tan(glm::radians(kFovY) / 2);
  return walk.lookedAt(glm::normalize(ahead + right * at.x + up * at.y));
}

void FboView::update(float dt) {
  target_ = pointedAt();
  if (arcade_) {
    // Not all it missed, after a long frame.
    arcadeStepIn_ = std::max(arcadeStepIn_ - dt, -4 * kArcadeStep);
    const bool due = arcadeStepIn_ <= 0;
    for (; arcadeStepIn_ <= 0; arcadeStepIn_ += kArcadeStep) arcade_->step();
    if (due) {
      arcade_->draw(*arcadeScreen_);
      renderer_.refreshTexture(arcadeScreen_);
    }
  }
  if (target_ < 0) return;
  const FboObject &o = room_.scene.objects[size_t(target_)];
  const bool globe = fboAction(size_t(target_)).kind == FboAction::Kind::Map &&
                     !room_.ownModel(size_t(target_)) && rigged_.count(o.model);
  if (!o.turns && !globe) return;
  float &turned = turned_[size_t(target_)];
  turned =
      std::remainder(turned + kTurnRate * dt, 2 * std::numbers::pi_v<float>);
  if (!globe) return;
  const RiggedModel &model = rigged_.at(o.model);
  const float degrees[] = {glm::degrees(turned)};
  renderer_.setModelPositions(kShell + size_t(target_),
                              model.rig.posed(model.mesh.positions, degrees));
}

void FboView::draw(int width, int height, const RenderOptions &outside) {
  if (width != renderer_.width() || height != renderer_.height())
    renderer_.resize(width, height);
  for (size_t i = 0; i < kShell; ++i) renderer_.placeModel(i, inArea_);
  for (size_t i = 0; i < turned_.size(); ++i) {
    const FboObject &o = room_.scene.objects[i];
    renderer_.placeModel(
        kShell + i, inArea_ * fboObjectMatrix(o, o.turns ? turned_[i] : 0.f),
        int(i) == target_ ? kBright : 1.f);
  }

  const float unit = glm::length(glm::vec3(inArea_[0]));
  const glm::mat3 axes = glm::mat3(inArea_) / unit;
  const bool terrain = shows_ == Outside::Terrain;
  OrbitCamera camera;
  OrbitCamera::Pose pose;
  const glm::vec3 eye(inArea_ * glm::vec4(fboToViewer(walk.eye()), 1.f));
  // As in a flight: far out in an area a float is too coarse for a room.
  if (terrain) camera.origin = glm::round(eye);
  pose.eye = eye - camera.origin;
  camera.target = pose.eye; // the mirrored window follows the eye
  const glm::vec3 back = -(axes * fboToViewer(walk.direction())),
                  right = glm::normalize(glm::cross(glm::vec3(0, 1, 0), back));
  pose.axes = glm::mat3(right, glm::cross(back, right), back);
  pose.fovY = kFovY;
  pose.nearPlane = 0.02f;
  pose.farPlane = std::max(150.f, size_); // the view outside
  if (terrain) {
    const TerrainArea &area = *outside_->terrain;
    pose.cockpitNear = pose.nearPlane * unit;
    pose.cockpitFar = std::max(30.f * unit, size_);
    pose.nearPlane = 0.5f;
    pose.farPlane = std::max(area.bounds().radius() * 3,
                             outside.mirror ? (outside.mirrorRadius + 1) *
                                                  area.tileSize * 1.5f
                                            : 0.f);
  }
  camera.pose = pose;

  RenderOptions options = outside;
  options.sky = shows_ != Outside::Picture || !room_.outside;
  options.cutout = true;
  options.modelLight =
      axes * glm::normalize(glm::vec3(0.35f, 1.f, 0.2f)); // indoors
  if (terrain) {
    options.lensFlare = false;
    if (outside_->sunDirection)
      options.sunDirection = options.lightDirection = *outside_->sunDirection;
  } else {
    options.lighting = false; // it is painted into the pictures
  }
  renderer_.render(camera, options);
}

} // namespace fu
