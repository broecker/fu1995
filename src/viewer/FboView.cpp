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
constexpr float kBright = 1.35f;                           // what is looked at
constexpr uint16_t kCabinet = 0x1abb;
constexpr const char *kCabinetScreen = "tex1bcb";          // its material
constexpr float kArcadeStep = 1.f / 15;                    // s; a guess
constexpr float kTurnRate = std::numbers::pi_v<float> / 2; // radians per second

} // namespace

FboView::FboView(const GameFiles &files)
    : models_(files.openRes("MODELRES.RES")) {
  try {
    const auto exe = files.find("FLIGHT.EXE");
    if (!exe) return;
    arcade_ = std::make_unique<ArcadeFight>(
        arcadeMoves(files.read(*exe)), arcadePictures(files),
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

void FboView::enter(const GameFiles &files, int area) {
  if (area == area_) return;
  FboRoom room = loadFboRoom(files, area);
  std::vector<Bounds> bounds;
  for (const FboObject &o : room.scene.objects) {
    const auto [it, added] = meshes_.try_emplace(o.model);
    if (added) try {
        RiggedModel model = models_.loadRigged(o.model);
        removeDoubles(model.mesh);
        if (o.model == kCabinet && arcade_)
          for (Material &m : model.mesh.materials)
            if (m.name == kCabinetScreen) m.texture = arcadeScreen_;
        it->second = model.mesh;
        if (!model.rig.empty()) rigged_[o.model] = std::move(model);
      } catch (...) {
        meshes_.erase(it);
        throw;
      }
    bounds.push_back(it->second.bounds());
  }
  tidyFboScene(room.scene, area, bounds);
  walk = FboWalk(room.scene, bounds);
  room_ = std::move(room);
  area_ = area;
  turned_.assign(room_.scene.objects.size(), 0.f);
  target_ = -1;
  renderer_.setMesh(fboRoomMesh(room_));
  for (size_t i = 0; i < room_.scene.objects.size(); ++i) {
    const FboObject &o = room_.scene.objects[i];
    renderer_.addModel(meshes_.at(o.model), o.lit,
                       fboAction(i).kind == FboAction::Kind::Aircraft);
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
                     rigged_.count(o.model);
  if (!o.turns && !globe) return;
  float &turned = turned_[size_t(target_)];
  turned =
      std::remainder(turned + kTurnRate * dt, 2 * std::numbers::pi_v<float>);
  if (!globe) return;
  const RiggedModel &model = rigged_.at(o.model);
  const float degrees[] = {glm::degrees(turned)};
  renderer_.setModelPositions(size_t(target_),
                              model.rig.posed(model.mesh.positions, degrees));
}

void FboView::draw(int width, int height, bool tiled) {
  if (width != renderer_.width() || height != renderer_.height())
    renderer_.resize(width, height);
  for (size_t i = 0; i < turned_.size(); ++i) {
    const FboObject &o = room_.scene.objects[i];
    renderer_.placeModel(i, fboObjectMatrix(o, o.turns ? turned_[i] : 0.f),
                         int(i) == target_ ? kBright : 1.f);
  }
  OrbitCamera camera;
  OrbitCamera::Pose pose;
  pose.eye = fboToViewer(walk.eye());
  const glm::vec3 back = -fboToViewer(walk.direction()),
                  right = glm::normalize(glm::cross(glm::vec3(0, 1, 0), back));
  pose.axes = glm::mat3(right, glm::cross(back, right), back);
  pose.fovY = kFovY;
  pose.nearPlane = 0.02f;
  pose.farPlane = 150.f; // the view outside
  camera.pose = pose;
  RenderOptions options;
  options.lighting = false; // it is painted into the pictures
  options.lightDirection = glm::normalize(glm::vec3(0.35f, 1.f, 0.2f));
  options.sky = false;
  options.cutout = true;
  options.tiled = tiled;
  renderer_.render(camera, options);
}

} // namespace fu
