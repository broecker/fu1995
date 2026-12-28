#include "FboView.h"

#include <cmath>
#include <numbers>
#include <utility>

namespace fu {
namespace {

// The game's 70 degrees across a picture of 4 : 3; wider ones show more.
const float kFovY =
    glm::degrees(2.f * std::atan(std::tan(glm::radians(35.f)) * 0.75f));
constexpr float kBright = 1.35f;                           // what is looked at
constexpr float kTurnRate = std::numbers::pi_v<float> / 2; // radians per second

} // namespace

FboView::FboView(const GameFiles &files)
    : models_(files.openRes("MODELRES.RES")) {}

void FboView::enter(const GameFiles &files, int area) {
  if (area == area_) return;
  FboRoom room = loadFboRoom(files, area);
  std::vector<Bounds> bounds;
  for (const FboObject &o : room.scene.objects) {
    const auto [it, added] = meshes_.try_emplace(o.model);
    if (added) try {
        it->second = models_.load(o.model);
      } catch (...) {
        meshes_.erase(it);
        throw;
      }
    bounds.push_back(it->second.bounds());
  }
  walk = FboWalk(room.scene, bounds);
  room_ = std::move(room);
  area_ = area;
  turned_.assign(room_.scene.objects.size(), 0.f);
  target_ = -1;
  renderer_.setMesh(fboRoomMesh(room_));
  for (const FboObject &o : room_.scene.objects)
    renderer_.addModel(meshes_.at(o.model), o.lit);
}

void FboView::update(float dt) {
  target_ = walk.lookedAt();
  if (target_ < 0 || !room_.scene.objects[size_t(target_)].turns) return;
  float &turned = turned_[size_t(target_)];
  turned =
      std::remainder(turned + kTurnRate * dt, 2 * std::numbers::pi_v<float>);
}

void FboView::draw(int width, int height, bool tiled) {
  if (width != renderer_.width() || height != renderer_.height())
    renderer_.resize(width, height);
  for (size_t i = 0; i < turned_.size(); ++i)
    renderer_.placeModel(i, fboObjectMatrix(room_.scene.objects[i], turned_[i]),
                         int(i) == target_ ? kBright : 1.f);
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
