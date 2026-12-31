#pragma once
// The FBO as a picture: a room (fu/FuFbo.h) with its furniture, seen by
// somebody who walks in it (fu/FboWalk.h), and what is outside. Draws with SceneRenderer; the window
// and the devices are FlightMenu's.

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "SceneRenderer.h"
#include "fu/FboWalk.h"
#include "fu/FuArcade.h"
#include "fu/FuFbo.h"
#include "fu/FuModel.h"
#include "fu/FuTerrain.h"
#include "fu/GameData.h"

namespace fu {

class FboView {
public:
  // Null: without the game's data, for custom rooms with models of their own.
  // Throws if the game's models can't be read.
  explicit FboView(const GameFiles *files);

  // Into an area's room, at its start; stays where it is if that is the room
  // already. Throws if it can't be loaded, and is in the old one then.
  void enter(const GameFiles &files, int area);
  // The same for one that isn't the game's, as it was loaded; `id` is its name
  // here. At its anchors it gets what the room of area `usual` has.
  void enter(const GameFiles *files, const std::string &id, FboRoom room,
             int usual);
  // Which room it is: a game's area's number, or the id.
  const std::string &id() const { return id_; }
  const FboRoom &room() const { return room_; }

  // What is outside its windows: the game's picture, as it is at first; or an
  // area's terrain around the place where the room stands; or, for a null area,
  // the sky alone, while that loads.
  void showPicture();
  void showTerrain(std::shared_ptr<const LoadedArea> area,
                   const FboPlace &place);
  // Of the last showTerrain(); null: none.
  const std::shared_ptr<const LoadedArea> &outside() const { return outside_; }

  FboWalk walk;                                           // to be moved
  void restart() { walk = FboWalk(room_.scene, boxes_); } // to the start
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

  // `options`: of the terrain outside. The room itself has its light painted
  // on, or its own.
  void draw(int width, int height, const RenderOptions &options);
  void picture(Image &into) const { renderer_.image(into); }
  size_t triangleCount() const { return renderer_.triangleCount(); }

private:
  enum class Outside { Picture, Sky, Terrain };

  // Loaded on first use.
  const Mesh &model(uint16_t id);
  // Its objects' boxes, in their order; those of missing ones are empty.
  std::vector<Bounds> bounds(const FboRoom &room);
  void enter(FboRoom room, std::string id, std::vector<Bounds> boxes);
  // Gives the renderer the room and what is outside.
  void build();

  std::optional<ModelLibrary> models_;
  std::map<uint16_t, Mesh> meshes_; // loaded so far
  std::string id_;                  // empty: none yet
  FboRoom room_;
  std::vector<Bounds> boxes_; // its objects'
  Outside shows_ = Outside::Picture;
  std::shared_ptr<const LoadedArea> outside_;
  FboPlace place_;
  // The room's axes to the renderer's: the area's, or the same.
  glm::mat4 inArea_{1.f};
  float size_ = 1;            // of the room, in the renderer's units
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
