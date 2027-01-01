#include "GameCatalog.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <functional>
#include <stdexcept>

#include "fu/ConfigFile.h"

namespace fu::viewer {

GameCatalog::GameCatalog(const std::string &data, const std::string &areas)
    : folder_(areas) {
  if (!data.empty()) files_ = std::make_unique<GameFiles>(data);
  if (find("MODELRES.RES"))
    models_ = std::make_unique<ModelLibrary>(files().openRes("MODELRES.RES"));
  for (int i = 0; i < kSceneryCount; ++i) {
    const std::string file = sceneryFileName(std::to_string(i));
    if (!find(file)) continue;
    areas_.push_back({i, file, sceneryDisplayName(file)});
  }
#ifdef FUVIEW_HAS_AREAS
  if (folder_.empty())
    folder_ = areas::defaultFolder().value_or(std::filesystem::path());
  if (!folder_.empty()) {
    std::vector<std::string> problems;
    for (const areas::AreaInfo &a : areas::findAreas(folder_, &problems))
      areas_.push_back({-1, a.id, a.displayName()});
    for (const std::string &p : problems)
      std::fprintf(stderr, "custom area left out: %s\n", p.c_str());
  }
#endif
}

const GameFiles &GameCatalog::files() const {
  if (!files_) throw std::runtime_error("this needs the game data (--data)");
  return *files_;
}

std::optional<std::string> GameCatalog::find(const std::string &name) const {
  return files_ ? files_->find(name) : std::nullopt;
}

std::optional<std::string> GameCatalog::find(const std::string &folder,
                                             const std::string &name) const {
  return files_ ? files_->find(folder, name) : std::nullopt;
}

const GameCatalog::Area *
GameCatalog::lookupArea(const std::string &name) const {
  const auto lower = [](std::string s) {
    for (char &c : s)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
  };
  // The game's names come first, as in flight_unlimited.
  const std::string file = sceneryFileName(name);
  for (const Area &a : areas_)
    if (a.index >= 0 && a.file == file) return &a;
  for (const Area &a : areas_)
    if (a.index < 0 && lower(a.file) == lower(name)) return &a;
  return nullptr;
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
    if (find(SoundLibrary::kFile))
      *sounds_ =
          std::make_unique<SoundLibrary>(files().openRes(SoundLibrary::kFile));
  }
  return sounds_->get();
}

const SoundLibrary *GameCatalog::instructor(size_t language) const {
  if (language >= std::size(kInstructorLanguages)) return nullptr;
  auto it = instructor_.find(language);
  if (it == instructor_.end()) {
    std::unique_ptr<SoundLibrary> lib;
    if (const auto path =
            find(kInstructorLanguages[language].folder, kInstructorFile))
      try {
        lib = std::make_unique<SoundLibrary>(
            ResFile::fromBytes(files().read(*path), *path));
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
    if (const auto path =
            find(kInstructorLanguages[language].folder, StringLibrary::kFile))
      lib = std::make_unique<StringLibrary>(
          ResFile::fromBytes(files().read(*path), *path));
    it = strings_.emplace(language, std::move(lib)).first;
  }
  return it->second.get();
}

const InstructorScript *GameCatalog::instructorScript() const {
  if (!script_) {
    script_.emplace();
    try {
      if (const auto path = find(InstructorScript::kFile))
        *script_ = std::make_unique<InstructorScript>(
            InstructorScript::fromExe(files().read(*path)));
    } catch (const std::exception &) {
      // another build: no links between clips and lines
    }
  }
  return script_->get();
}

const LessonLibrary *GameCatalog::lessons() const {
  if (!lessons_) {
    lessons_.emplace();
    if (const auto path = find(LessonLibrary::kFile))
      *lessons_ = std::make_unique<LessonLibrary>(
          ResFile::fromBytes(files().read(*path), *path));
  }
  return lessons_->get();
}

const BriefingLibrary *GameCatalog::briefings(size_t language) const {
  if (language >= std::size(kInstructorLanguages)) return nullptr;
  auto it = briefings_.find(language);
  if (it == briefings_.end()) {
    std::unique_ptr<BriefingLibrary> lib;
    if (const auto path =
            find(kInstructorLanguages[language].folder, BriefingLibrary::kFile))
      lib = std::make_unique<BriefingLibrary>(
          ResFile::fromBytes(files().read(*path), *path));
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
  if (!slot) slot = std::make_shared<Scenery>(files().openRes(file));
  return slot;
}

#ifdef FUVIEW_HAS_AREAS
areas::AreaInfo GameCatalog::customInfo(const std::string &id) const {
  const auto info = areas::findArea(folder_, id);
  if (!info) throw std::runtime_error("the area " + id + " is gone");
  return *info;
}

std::shared_ptr<const LoadedArea>
GameCatalog::customArea(const areas::AreaInfo &info) const {
  auto loaded = custom_[info.id].lock();
  if (loaded) return loaded;
  loaded = std::make_shared<const LoadedArea>(areas::loadArea(info));
  custom_[info.id] = loaded;
  std::printf("%s: photos and heights: %s\n", info.displayName().c_str(),
              info.credit.empty() ? "source not named" : info.credit.c_str());
  return loaded;
}
#endif

bool GameCatalog::isCustom(const std::string &file) const {
  return std::any_of(areas_.begin(), areas_.end(), [&](const Area &a) {
    return a.index < 0 && a.file == file;
  });
}

std::string GameCatalog::fboKey(const std::string &file) {
  return "fbo:" + file;
}

bool GameCatalog::hasFbo(const Area &area) const {
  return area.index < 0 || (models_ && find(fboFileName(area.index)));
}

SceneItem GameCatalog::fbo(const std::string &file) const {
  const auto it = std::find_if(areas_.begin(), areas_.end(),
                               [&](const Area &a) { return a.file == file; });
  if (it == areas_.end()) throw std::runtime_error("no area " + file);
  const GameFiles *data = models_ ? files_.get() : nullptr;
  auto view = std::make_shared<FboView>(data);
  if (it->index >= 0) {
    view->enter(files(), it->index);
  } else {
#ifdef FUVIEW_HAS_AREAS
    constexpr int kUsual = 2; // Sedona's, as in flight_unlimited
    const areas::AreaInfo info = customInfo(file);
    if (auto room = areas::loadFbo(info))
      view->enter(data, info.id, std::move(*room), kUsual);
    else if (data)
      view->enter(*data, kUsual);
    else
      throw std::runtime_error(it->name + " has no FBO of its own, and "
                                          "Sedona's needs the game data");
    view->showTerrain(customArea(info), areas::fboPlace(info));
#endif
  }
  SceneItem item;
  item.fbo = std::move(view);
  item.mesh.name = it->name + ": FBO";
  item.key = fboKey(file);
  return item;
}

SceneItem GameCatalog::area(const std::string &file,
                            const TerrainOptions &o) const {
#ifdef FUVIEW_HAS_AREAS
  if (isCustom(file)) { // built one way only: `o` is for the game's
    const auto loaded = customArea(customInfo(file));
    SceneItem item;
    item.area = loaded->terrain;
    item.sun = loaded->sunDirection;
    item.key = areaKey(file);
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
  if (!files_) return *recordingList_;
  for (const std::string &path : recordingPaths(*files_)) {
    const auto slash = path.find_last_of("/\\");
    const std::string name =
        slash == std::string::npos ? path : path.substr(slash + 1);
    try {
      auto r = std::make_shared<const Recording>(
          Recording::parse(files().read(path), name));
      recordingList_->push_back({name, sceneryName(r->area), r->aircraft,
                                 r->endTime() - r->startTime(), ""});
      recordings_[name] = std::move(r);
    } catch (const FormatError &e) {
      std::fprintf(stderr, "%s\n", e.what());
    }
  }
  return *recordingList_;
}

const std::vector<GameCatalog::RecordingInfo> &GameCatalog::towplanes() const {
  if (towplanes_) return *towplanes_;
  towplanes_.emplace();
#ifdef FUVIEW_HAS_AREAS
  for (const Area &a : areas_) {
    if (a.index >= 0) continue;
    try {
      auto r = areas::readTowplane(customInfo(a.file));
      if (!r) continue;
      towplanes_->push_back(
          {r->name, a.name, r->aircraft, r->endTime() - r->startTime(), ""});
      recordings_[r->name] = std::move(r);
    } catch (const std::exception &e) {
      std::fprintf(stderr, "tow plane left out: %s\n", e.what());
    }
  }
#endif
  return *towplanes_;
}

const std::vector<GameCatalog::RecordingInfo> &GameCatalog::flights() const {
  if (!flights_) refreshFlights();
  return *flights_;
}

void GameCatalog::refreshFlights() const {
  namespace fs = std::filesystem;
  std::map<fs::path, FlightFile> files;
  for (const fs::path &path : flightFiles()) {
    std::error_code noTime, noSize;
    FlightFile f;
    f.written = fs::last_write_time(path, noTime);
    f.size = fs::file_size(path, noSize);
    if (noTime || noSize) continue; // gone again
    const auto known = flightFiles_.find(path);
    if (known != flightFiles_.end() && known->second.written == f.written &&
        known->second.size == f.size) {
      f.info = known->second.info;
    } else {
      try {
        const Recording r =
            Recording::parse(readFile(path.string()), path.filename().string());
        const Area *area = areaOf(r);
        const std::string where =
            area ? area->name
            : r.area == Recording::kOtherArea
                ? "(not here)"
                : std::string(sceneryName(r.area)) + " (not here)";
        f.info = RecordingInfo{r.name, where, r.aircraft,
                               r.endTime() - r.startTime(), path.string()};
      } catch (const std::exception &e) {
        std::fprintf(stderr, "flight left out: %s\n", e.what());
      }
    }
    files.emplace(path, std::move(f));
  }
  flightFiles_ = std::move(files);

  std::vector<const FlightFile *> sorted;
  for (const auto &[path, f] : flightFiles_)
    if (f.info) sorted.push_back(&f);
  std::stable_sort(sorted.begin(), sorted.end(),
                   [](const FlightFile *a, const FlightFile *b) {
                     return a->written > b->written;
                   });
  flights_.emplace();
  for (const FlightFile *f : sorted) flights_->push_back(*f->info);
}

const GameCatalog::Area *GameCatalog::areaOf(const Recording &r) const {
  const Area *found = nullptr;
  for (const Area &a : areas_) {
    if (r.area != Recording::kOtherArea) {
      if (a.index == r.area) return &a;
    } else if (a.index < 0 && r.isNamedAfter(a.file) &&
               (!found || a.file.size() > found->file.size())) {
      found = &a; // the longest: an id may have a '-' itself
    }
  }
  return found;
}

std::shared_ptr<const Recording>
GameCatalog::recording(const std::string &name) const {
  recordings();
  towplanes();
  std::string upper = name;
  for (auto &c : upper)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  for (const auto &[key, r] : recordings_) {
    std::string k = key;
    for (auto &c : k)
      c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (k == upper) return r;
  }
  std::filesystem::path file = name;
  std::error_code error;
  if (!std::filesystem::is_regular_file(file, error)) {
    const auto folder = flightsFolder();
    if (!folder) return nullptr;
    file = *folder / name;
    if (!std::filesystem::is_regular_file(file, error)) return nullptr;
  }
  return std::make_shared<const Recording>(
      Recording::parse(readFile(file.string()), file.filename().string()));
}

std::optional<HoopCourse>
GameCatalog::hoopCourse(const std::string &recording) const {
  const int number = HoopCourse::numberFromName(recording);
  if (number < 0) return std::nullopt;
  const auto path = find(HoopCourse::fileName(number));
  if (!path) return std::nullopt;
  return HoopCourse::parse(files().read(*path), number);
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
