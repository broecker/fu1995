#include "GameCatalog.h"

#include <chrono>
#include <cstdio>
#include <functional>
#include <stdexcept>

namespace fu93::fuview {

GameCatalog::GameCatalog(const std::string &data) : files_(data) {
  if (files_.find("MODELRES.RES"))
    models_ = std::make_unique<ModelLibrary>(files_.openRes("MODELRES.RES"));
  for (int i = 0; i < kSceneryCount; ++i) {
    const std::string file = sceneryFileName(std::to_string(i));
    if (!files_.find(file)) continue;
    const SceneryLocation &l = sceneryLocation(i);
    areas_.push_back({i, file, std::string(l.name) + ", " + l.region});
  }
}

const std::vector<ModelInfo> &GameCatalog::models() const {
  static const std::vector<ModelInfo> none;
  return models_ ? models_->models() : none;
}

std::optional<uint16_t>
GameCatalog::lookupModel(const std::string &idOrName) const {
  return models_ ? models_->lookup(idOrName) : std::nullopt;
}

std::string GameCatalog::modelKey(uint16_t id) {
  return "model:" + std::to_string(id);
}

std::string GameCatalog::areaKey(const std::string &file) {
  return "area:" + file;
}

SceneItem GameCatalog::model(uint16_t id) const {
  if (!models_) throw std::runtime_error("MODELRES.RES not found");
  SceneItem item = SceneItem::of(models_->load(id));
  item.key = modelKey(id);
  return item;
}

std::shared_ptr<Scenery> GameCatalog::scenery(const std::string &file) const {
  auto &slot = scenery_[file];
  if (!slot) slot = std::make_shared<Scenery>(files_.openRes(file));
  return slot;
}

SceneItem GameCatalog::area(const std::string &file,
                            const TerrainOptions &o) const {
  std::shared_ptr<Scenery> sc = scenery(file);
  std::function<SceneItem(const TerrainOptions &)> build =
      [sc](const TerrainOptions &opts) {
        const auto t0 = std::chrono::steady_clock::now();
        auto a = std::make_shared<TerrainArea>(sc->area(opts));
        const double ms = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - t0)
                              .count();
        std::printf("%s: %d x %d tiles, %zu levels each, built in %.0f ms\n",
                    a->name.c_str(), a->columns, a->rows, a->lodCount(), ms);
        SceneItem item;
        item.area = std::move(a);
        item.builtWith = opts;
        return item;
      };
  SceneItem item = build(o);
  item.rebuild = build;
  item.key = areaKey(file);
  return item;
}

SceneItem GameCatalog::tile(const std::string &file, int t,
                            const TerrainOptions &o) const {
  std::shared_ptr<Scenery> sc = scenery(file);
  std::function<SceneItem(const TerrainOptions &)> build =
      [sc, t](const TerrainOptions &opts) {
        SceneItem item = SceneItem::of(sc->tileMesh(t, opts));
        item.builtWith = opts;
        return item;
      };
  SceneItem item = build(o);
  item.rebuild = build;
  item.key = "tile:" + file + ":" + std::to_string(t);
  return item;
}

} // namespace fu93::fuview
