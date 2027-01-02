#pragma once
// The game's models, terrain and flight recordings, loaded on demand: what
// the viewer's panel offers to switch between.

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Viewer.h"
#include "fu/FuBriefing.h"
#include "fu/FuHoops.h"
#include "fu/FuInstructor.h"
#include "fu/FuLessons.h"
#include "fu/FuModel.h"
#include "fu/FuRecording.h"
#include "fu/FuSound.h"
#include "fu/FuStrings.h"
#include "fu/FuTerrain.h"
#include "fu/GameData.h"
#ifdef FUVIEW_HAS_AREAS
#include "fu/CustomAreas.h"
#endif

namespace fu::viewer {

class GameCatalog {
public:
  // DATA: the CD image or a folder with the CD's files. Throws if it can't be
  // opened; a missing MODELRES.RES or scenery file just leaves that part out.
  // Empty: only the custom areas. Those are in the folder `areas`, or the usual
  // ones if that is empty (areas::areaFolders()).
  explicit GameCatalog(const std::string &data, const std::string &areas = "");

  struct Area {
    int index = 0;    // 0..10; -1: a custom one
    std::string file; // CATnnLG.RES, or the custom one's id
    std::string name; // "Sedona, Arizona"
  };

  bool hasModels() const { return models_ != nullptr; }
  const std::vector<ModelInfo> &models() const;
  std::optional<uint16_t> lookupModel(const std::string &idOrName) const;
  // Everything on the CD; null without the game.
  const GameFiles *gameFiles() const { return files_.get(); }
  // The game's, then the custom ones, if there are any (src/areas).
  const std::vector<Area> &areas() const { return areas_; }
  // By name, number or id; null if there is none.
  const Area *lookupArea(const std::string &name) const;
  // Whether it has an FBO. A custom area without its own gets Sedona's, if the
  // game is there.
  bool hasFbo(const Area &area) const;

  // Scene items with a key ("model:6802", "area:CAT02LG.RES",
  // "tile:CAT02LG.RES:26") so the viewer can tell what is loaded already.
  SceneItem model(uint16_t id) const;
  SceneItem area(const std::string &file, const TerrainOptions &o) const;
  // To walk around in; a custom area's has its terrain outside.
  SceneItem fbo(const std::string &file) const;
  SceneItem tile(const std::string &file, int tile,
                 const TerrainOptions &o) const;
  std::shared_ptr<Scenery> scenery(const std::string &file) const;

  // Every recording in RECORD that decodes and the hoop
  // ghosts (GENPILE/HOOP*.REC), by name; read on first use. Positions are as
  // stored (wrapped): see Recording::unwrap().
  struct RecordingInfo {
    std::string name; // DEMO.03
    std::string area; // its name, or that it isn't here
    Aircraft aircraft = Aircraft::Extra;
    float duration = 0;
    std::string path; // of a flight of the user's; empty: the game's
  };
  const std::vector<RecordingInfo> &recordings() const;
  // The flights recorded in flight_unlimited (flightsFolder()), the newest
  // first; read on first use and by refreshFlights(), which only opens the
  // files that are new or changed.
  const std::vector<RecordingInfo> &flights() const;
  void refreshFlights() const;
  // The tow planes' flights in the custom areas, "<id>-towplane.rec"; read on
  // first use.
  const std::vector<RecordingInfo> &towplanes() const;
  // One of the game's or of those by its name, or else a file: its path, or the name of one
  // in the flights folder. Null if there is none; throws FormatError if the
  // file isn't a recording.
  std::shared_ptr<const Recording> recording(const std::string &name) const;
  // The area it was flown over: the game's by number, a custom one by the
  // file's name. Null if that isn't here.
  const Area *areaOf(const Recording &r) const;
  // The hoop course a ghost flies (HOOPnnnG.REC -> HOOPnnn.DAT), if any.
  std::optional<HoopCourse> hoopCourse(const std::string &recording) const;

  // The sound effects (SOUNDFX.RES), opened on first use; null if missing.
  const SoundLibrary *sounds() const;
  // The instructor's voice in one of kInstructorLanguages (0..2), opened on
  // first use; null if missing.
  const SoundLibrary *instructor(size_t language) const;
  // The game's text in that language (STRINGS.RES), likewise.
  const StringLibrary *strings(size_t language) const;
  // Which instructor clip speaks which line, from FLIGHT.EXE; null if it is
  // missing or another build.
  const InstructorScript *instructorScript() const;
  // The lessons' scripts (LESSRES.RES), likewise; null if missing.
  const LessonLibrary *lessons() const;
  // The lessons' briefings in a language (GRSCHOOL.RES); null if missing.
  const BriefingLibrary *briefings(size_t language) const;

  static std::string modelKey(uint16_t id);
  static std::string areaKey(const std::string &file);
  static std::string fboKey(const std::string &file);

private:
  // As GameFiles::find(); nothing without the game.
  std::optional<std::string> find(const std::string &name) const;
  std::optional<std::string> find(const std::string &folder,
                                  const std::string &name) const;
  const GameFiles &files() const; // throws without them
  bool isCustom(const std::string &file) const;
#ifdef FUVIEW_HAS_AREAS
  areas::AreaInfo customInfo(const std::string &id) const;
  // Shared by the area and its FBO.
  std::shared_ptr<const LoadedArea>
  customArea(const areas::AreaInfo &info) const;
  mutable std::map<std::string, std::weak_ptr<const LoadedArea>> custom_;
#endif

  std::unique_ptr<GameFiles> files_;           // null: without the game
  std::vector<std::filesystem::path> folders_; // the custom areas'
  std::unique_ptr<ModelLibrary> models_;
  std::vector<Area> areas_;
  mutable std::map<std::string, std::shared_ptr<Scenery>> scenery_;
  mutable std::optional<std::vector<RecordingInfo>> recordingList_;
  mutable std::optional<std::vector<RecordingInfo>> towplanes_;
  // Those of both lists.
  mutable std::map<std::string, std::shared_ptr<const Recording>> recordings_;
  struct FlightFile { // as it was when it was read
    std::filesystem::file_time_type written;
    std::uintmax_t size = 0;
    std::optional<RecordingInfo> info; // nothing: not a recording
  };
  mutable std::map<std::filesystem::path, FlightFile> flightFiles_;
  mutable std::optional<std::vector<RecordingInfo>> flights_;
  mutable std::optional<std::unique_ptr<SoundLibrary>> sounds_;
  mutable std::map<size_t, std::unique_ptr<SoundLibrary>> instructor_;
  mutable std::map<size_t, std::unique_ptr<StringLibrary>> strings_;
  mutable std::optional<std::unique_ptr<InstructorScript>> script_;
  mutable std::optional<std::unique_ptr<LessonLibrary>> lessons_;
  mutable std::map<size_t, std::unique_ptr<BriefingLibrary>> briefings_;
};

} // namespace fu::viewer
