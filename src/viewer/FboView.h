#pragma once
// The FBO as a picture: a room (fu/FuFbo.h) with its furniture, seen by
// somebody who walks in it (fu/FboWalk.h). Draws with SceneRenderer; the window
// and the devices are FlightMenu's.

#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "SceneRenderer.h"
#include "fu/FboWalk.h"
#include "fu/FuArcade.h"
#include "fu/FuFbo.h"
#include "fu/FuModel.h"
#include "fu/GameData.h"

namespace fu {

class FboView {
public:
  // Throws if the game's models can't be read.
  explicit FboView(const GameFiles &files);

  // Into an area's room, at its start; stays where it is if that is the room
  // already. Throws if it can't be loaded, and is in the old one then.
  void enter(const GameFiles &files, int area);
  int area() const { return area_; } // -1: none yet
  const FboRoom &room() const { return room_; }

  FboWalk walk; // to be moved
  // Instead of the middle of the picture, what is at this place in it counts as
  // looked at: right and up from the middle, in halves of the picture's height.
  void aim(std::optional<glm::vec2> at) { aim_ = at; }
  // What is looked at now, or -1: its place in the scene's list.
  int pointedAt() const;
  // The same as of update().
  int target() const { return target_; }
  // After walking: what is looked at, and an airplane or the globe there turns.
  // The arcade cabinet's fight goes on.
  void update(float dt);

  void draw(int width, int height, bool tiled);
  void picture(Image &into) const { renderer_.image(into); }
  size_t triangleCount() const { return renderer_.triangleCount(); }

private:
  ModelLibrary models_;
  std::map<uint16_t, Mesh> meshes_; // loaded so far
  int area_ = -1;
  FboRoom room_;
  std::vector<float> turned_; // each object, radians
  // The globe turns in its stand: the mesh as it is, and how it moves.
  std::map<uint16_t, RiggedModel> rigged_;
  std::unique_ptr<ArcadeFight> arcade_; // null: the picture stands still
  std::shared_ptr<Image> arcadeScreen_;
  float arcadeStepIn_ = 0; // s
  int target_ = -1;
  std::optional<glm::vec2> aim_;
  SceneRenderer renderer_{1, 1};
};

} // namespace fu
