#include "GameCatalog.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <functional>
#include <stdexcept>

#ifdef FUVIEW_HAS_AREAS
#include "fu/CustomAreas.h"
#endif

namespace fu::viewer {

GameCatalog::GameCatalog(const std::string &data) : files_(data) {
  if (files_.find("MODELRES.RES"))
    models_ = std::make_unique<ModelLibrary>(files_.openRes("MODELRES.RES"));
  for (int i = 0; i < kSceneryCount; ++i) {
    const std::string file = sceneryFileName(std::to_string(i));
    if (!files_.find(file)) continue;
    areas_.push_back({i, file, sceneryDisplayName(file)});
  }
#ifdef FUVIEW_HAS_AREAS
  if (const auto folder = areas::defaultFolder()) {
    std::vector<std::string> problems;
    for (const areas::AreaInfo &a : areas::findAreas(*folder, &problems))
      areas_.push_back({-1, a.id, a.displayName()});
    for (const std::string &p : problems)
      std::fprintf(stderr, "custom area left out: %s\n", p.c_str());
  }
#endif
}

const std::vector<ModelInfo> &GameCatalog::models() const {
  static const std::vector<ModelInfo> none;
  return models_ ? models_->models() : none;
}

std::optional<uint16_t>
GameCatalog::lookupModel(const std::string &idOrName) const {
  return models_ ? models_->lookup(idOrName) : std::nullopt;
}

const SoundLibrary *GameCatalog::sounds() const {
  if (!sounds_) {
    sounds_.emplace();
    if (files_.find(SoundLibrary::kFile))
      *sounds_ =
          std::make_unique<SoundLibrary>(files_.openRes(SoundLibrary::kFile));
  }
  return sounds_->get();
}

const SoundLibrary *GameCatalog::instructor(size_t language) const {
  if (language >= std::size(kInstructorLanguages)) return nullptr;
  auto it = instructor_.find(language);
  if (it == instructor_.end()) {
    std::unique_ptr<SoundLibrary> lib;
    if (const auto path =
            files_.find(kInstructorLanguages[language].folder, kInstructorFile))
      try {
        lib = std::make_unique<SoundLibrary>(
            ResFile::fromBytes(files_.read(*path), *path));
      } catch (const FormatError &e) {
        // The German speech on the Windows 95 edition's CD is cut short.
        std::fprintf(stderr, "no speech from %s: %s\n", path->c_str(),
                     e.what());
      }
    it = instructor_.emplace(language, std::move(lib)).first;
  }
  return it->second.get();
}

const StringLibrary *GameCatalog::strings(size_t language) const {
  if (language >= std::size(kInstructorLanguages)) return nullptr;
  auto it = strings_.find(language);
  if (it == strings_.end()) {
    std::unique_ptr<StringLibrary> lib;
    if (const auto path = files_.find(kInstructorLanguages[language].folder,
                                      StringLibrary::kFile))
      lib = std::make_unique<StringLibrary>(
          ResFile::fromBytes(files_.read(*path), *path));
    it = strings_.emplace(language, std::move(lib)).first;
  }
  return it->second.get();
}

const InstructorScript *GameCatalog::instructorScript() const {
  if (!script_) {
    script_.emplace();
    try {
      if (const auto path = files_.find(InstructorScript::kFile))
        *script_ = std::make_unique<InstructorScript>(
            InstructorScript::fromExe(files_.read(*path)));
    } catch (const std::exception &) {
      // another build: no links between clips and lines
    }
  }
  return script_->get();
}

const LessonLibrary *GameCatalog::lessons() const {
  if (!lessons_) {
    lessons_.emplace();
    if (const auto path = files_.find(LessonLibrary::kFile))
      *lessons_ = std::make_unique<LessonLibrary>(
          ResFile::fromBytes(files_.read(*path), *path));
  }
  return lessons_->get();
}

const BriefingLibrary *GameCatalog::briefings(size_t language) const {
  if (language >= std::size(kInstructorLanguages)) return nullptr;
  auto it = briefings_.find(language);
  if (it == briefings_.end()) {
    std::unique_ptr<BriefingLibrary> lib;
    if (const auto path = files_.find(kInstructorLanguages[language].folder,
                                      BriefingLibrary::kFile))
      lib = std::make_unique<BriefingLibrary>(
          ResFile::fromBytes(files_.read(*path), *path));
    it = briefings_.emplace(language, std::move(lib)).first;
  }
  return it->second.get();
}

std::string GameCatalog::modelKey(uint16_t id) {
  return "model:" + std::to_string(id);
}

std::string GameCatalog::areaKey(const std::string &file) {
  return "area:" + file;
}

SceneItem GameCatalog::model(uint16_t id) const {
  if (!models_) throw std::runtime_error("MODELRES.RES not found");
  RiggedModel m = models_->loadRigged(id);
  SceneItem item = SceneItem::of(std::move(m.mesh));
  item.rig = std::make_shared<const ModelRig>(std::move(m.rig));
  item.aircraft = aircraftOfModel(id);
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
#ifdef FUVIEW_HAS_AREAS
  const bool custom =
      std::any_of(areas_.begin(), areas_.end(),
                  [&](const Area &a) { return a.index < 0 && a.file == file; });
  const auto folder = areas::defaultFolder();
  if (custom && folder) { // built one way only: `o` is for the game's
    const auto info = areas::findArea(*folder, file);
    if (!info) throw std::runtime_error("the area " + file + " is gone");
    SceneItem item;
    item.area = areas::loadArea(*info).terrain;
    item.key = areaKey(file);
    std::printf("%s: photos and heights: %s\n", info->displayName().c_str(),
                info->credit.empty() ? "source not named"
                                     : info->credit.c_str());
    return item;
  }
#endif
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

const std::vector<GameCatalog::RecordingInfo> &GameCatalog::recordings() const {
  if (recordingList_) return *recordingList_;
  recordingList_.emplace();
  for (const std::string &path : recordingPaths(files_)) {
    const auto slash = path.find_last_of("/\\");
    const std::string name =
        slash == std::string::npos ? path : path.substr(slash + 1);
    try {
      auto r = std::make_shared<const Recording>(
          Recording::parse(files_.read(path), name));
      recordingList_->push_back(
          {name, r->area, r->aircraft, r->endTime() - r->startTime()});
      recordings_[name] = std::move(r);
    } catch (const FormatError &e) {
      std::fprintf(stderr, "%s\n", e.what());
    }
  }
  return *recordingList_;
}

std::shared_ptr<const Recording>
GameCatalog::recording(const std::string &name) const {
  recordings();
  std::string upper = name;
  for (auto &c : upper)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  for (const auto &[key, r] : recordings_) {
    std::string k = key;
    for (auto &c : k)
      c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (k == upper) return r;
  }
  return nullptr;
}

std::optional<HoopCourse>
GameCatalog::hoopCourse(const std::string &recording) const {
  const int number = HoopCourse::numberFromName(recording);
  if (number < 0) return std::nullopt;
  const auto path = files_.find(HoopCourse::fileName(number));
  if (!path) return std::nullopt;
  return HoopCourse::parse(files_.read(*path), number);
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

} // namespace fu::viewer
