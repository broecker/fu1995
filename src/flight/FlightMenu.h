#pragma once
// flight_unlimited's screens outside the flight: the menu it starts with, and
// the pause screen.
//
//   logo    for a moment, at the program's start
//   loading the title before the first FBO, "Greetings from ..." before that of
//           another area
//   FBO     the game's room to walk around in: what is in it opens the screens
//           below. Without the game's data, or switched off: a list instead
//   list    free flight   the magazine's page about an aircraft, a flight
//           lessons       the boards with the lessons, the lesson's own
//                         whiteboard, the lesson
//           map           the area to fly over
//           logbook       the flights flown, page by page
//           options       settings and controls
//           credits       whose game, photos and heights are loaded
//
// The magazine, the boards and the maps are the game's, or ours without its data. The
// FBO sign on any screen goes back to the top. Both are drawn inside an
// ImGui frame, over the whole window.

#include <array>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <SDL.h>

#include "BoardView.h"
#include "ControlsPage.h"
#include "FboView.h"
#include "Flight.h"
#include "GraphicsPreview.h"
#include "LastLocation.h"
#include "LayoutView.h"
#include "Settings.h"
#include "fu/FuSound.h"
#include "fu/GameData.h"
#include "fu/Logbook.h"
#include "fu/LogbookPage.h"
#include "fu/ResFile.h"
#ifdef FUVIEW_HAS_AREAS
#include "fu/CustomAreas.h"
#endif

namespace fu {

// What the screens show and change; the window owns it.
struct MenuContext {
  explicit MenuContext(const FlightArgs &a) : settings(a) {
    fuhuman::registerBuiltinHumanFactors(humans);
    fuweather::registerBuiltinWeather(weathers);
  }

  Settings settings;
  LastLocation location;
  fuhuman::HumanFactorsRegistry humans; // to pick from
  fuweather::WeatherRegistry weathers;
  fuengine::ControlMapper input = fuengine::ControlMapper::defaultKeyboard();
  Pads pads;
  std::shared_ptr<Mixer> mixer; // null without sound
  HeadTracker headTracker;      // the window keeps it going
};

// The switch for head tracking, and how it is doing.
void headTrackingSetting(Settings &s, const HeadTracker &t);

struct Selection; // a layout and notes about its buttons

class FlightMenu {
public:
  // `args`: the game's data, and what is picked at first. With args.menu the
  // program starts here: its logo and sound come first. Throws if the data
  // isn't there.
  FlightMenu(SDL_Renderer *renderer, const FlightArgs &args, MenuContext &c);
  ~FlightMenu();
  FlightMenu(const FlightMenu &) = delete;
  FlightMenu &operator=(const FlightMenu &) = delete;

  void event(const SDL_Event &e);
  void build(float dt); // seconds since the last

  // Back at the top, e.g. after a flight; `problem` says why one didn't start.
  // That is the FBO, or the list if there is none or it is switched off.
  void open(const std::string &problem = "");
  // At the logbook's last page, after a flight that is in it; `problem` says why
  // it isn't. With the game's jingle if a lesson was `mastered`.
  void openLogbook(const std::string &problem, bool mastered);
  // A flight was picked: what to load. Once, and only after "loading" has been
  // on the screen for a frame.
  std::optional<FlightArgs> takeLaunch();
  bool quit() const { return quit_; }
  // Lessons whose demo was flown, and those tried; the next flight is told.
  std::set<int> demosSeen, lessonsTried;
  bool greeted = false; // likewise: FlightLesson::greeted

private:
  enum class Screen {
    Logo,
    Loading,
    Fbo,
    Top, // the list
    Aircraft,
    Lessons,
    Map,
    Board,
    Logbook,
    Options,
    Credits
  };

  void go(Screen s);
  void back();         // one screen up
  Screen home() const; // the FBO or the list
  void top();
  void loadFbo(const GameFiles &files);
  bool enterFbo();    // the room of the area; false if there is none
  void showLoading(); // the picture of the area
  void loading(float dt);
  bool outsideLoads() const; // the terrain outside the FBO
  // A custom area's: what is outside is its terrain, which loads meanwhile.
  void enterCustomFbo();
  // Shows what has loaded; `wait`: until the picked one has.
  void updateOutside(bool wait = false);
  // The one picked, if its FBO shows it, for a flight there; else null.
  std::shared_ptr<const LoadedArea> loadedArea();
  void fbo(float dt);
  void walkFbo(float dt);        // as the keys and sticks are held
  void aimFbo(float x, float y); // at a place in the window
  void clickFbo();
  bool againFbo(const SDL_Event &e); // the second click of a double click
  void fboSounds(float dt);
  std::string fboLabel(int place) const;
  // Drops the library if it can't.
  Mixer::VoiceId play(std::unique_ptr<SoundLibrary> &from, uint16_t sound,
                      float gain = 1);
  void holdMouse(bool hold); // hidden, and it turns the head
  void layoutScreen(float bar);
  template <class Theirs, class Ours>
  Selection select(Theirs theirs, Ours ours);
  void logo(float dt);
  void aircraftPage();
  void lessonBoard();
  void map();
  void options(float dt);
  void logbook();
  void readFlights(); // and the logbook's last page
  void showLogbook(); // the page
  void credits();
  void preview(float dt);            // beside the graphics settings
  void flightChoices(bool lesson);   // the aircraft (a lesson's), area, view
  void turn(int by);                 // to another aircraft, or lesson board
  void showAircraft(int focus = -1); // -1: on "fly now"
  void showLessons();
  void showMap();
  void pickArea(const std::string &area); // also for the next time
  int area() const;                       // 0 ... 10; -1: none of the game's
  std::string areaName() const;           // of the one picked
  bool hasAirfield() const;
  bool hasTowplane()
      const; // for the glider's start on the runway     // that one, to start on
  // Looks for custom areas, or forgets them, as the options say.
  void updateAreas();
  void customAreaCombo();
  void addCustomAreas(Selection &s);        // to the map that shows
  void customAreaNote();                    // about the one picked, on the map
  std::optional<int> customAreaMap() const; // the map it is on
  bool mapDue() const;                      // there is something to pick on it
  int lessonIndex(int number) const;        // -1: not there
  void press(int button);                   // of the layout that shows
  void quiet();                             // the start's sound
  void openLesson(int index);
  void act(BoardView::Action action);
  void launch(int lesson, StartAt at = StartAt::Air); // -1: a free flight
  SDL_Texture *texture(const Image &img);

  SDL_Renderer *renderer_;
  MenuContext &c_;
  FlightArgs args_; // of the next flight
  fuengine::EngineRegistry engines_;
  // The one that flies if none was picked.
  std::string defaultEngine_;
  const std::string &engine() const {
    return c_.settings.engine.empty() ? defaultEngine_ : c_.settings.engine;
  }
  std::unique_ptr<ResFile> layouts_; // null: placeholders
  std::string layoutProblem_;        // why the game's screen isn't shown
  SDL_Texture *logo_ = nullptr, *title_ = nullptr; // may be missing
  float logoLeft_ = 0;                             // s
  Mixer::VoiceId sound_ = Mixer::kNoVoice;         // the start's
  LayoutView layout_; // of the aircraft's page and the lesson board
  Aircraft aircraft_; // of a free flight
  std::optional<Aircraft> lessonPlane_; // null: each lesson's own
  int group_ = 0;                       // of the lessons
  int map_ = 0;                         // of the areas
#ifdef FUVIEW_HAS_AREAS
  std::vector<areas::AreaInfo> areas_;       // the custom ones
  std::string areasListed_;                  // in the terminal, last
  const areas::AreaInfo *customArea() const; // the one picked; null: another
  // The same, also one that only the command line named. Throws FormatError.
  std::optional<areas::AreaInfo> pickedArea() const;
#endif
  std::optional<LogbookPages> logbook_; // nothing: a plain table
  std::vector<LogEntry> flights_;       // in the logbook
  int logPage_ = 0;
  std::string logProblem_;       // why it can't be read or written
  Screen mapFrom_ = Screen::Top; // where the map goes back to
  FlightLesson lessons_;         // the list and the whiteboards; none is flown
  std::optional<BriefingPlayer> board_;
  BoardView boardView_;
  Screen screen_ = Screen::Top;
  std::unique_ptr<FboView> fbo_; // null: only the list
  std::unique_ptr<GameFiles> fboFiles_;
  std::unique_ptr<SoundLibrary> effects_, outside_; // null: none
  std::vector<std::string> fboLabels_;
#ifdef FUVIEW_HAS_AREAS
  struct AreaLoad {
    std::string id;
    std::future<std::shared_ptr<const LoadedArea>> area;
  };
  std::vector<AreaLoad> loads_; // also of areas picked before, until they end
  std::string outsideId_;       // the area that is outside, or loads
  FboPlace outsidePlace_;
  std::filesystem::file_time_type outsideWritten_; // its file, as it was read
#endif
  std::string fboArea_; // the area whose FBO was entered last; empty: none
  PictureTexture loadingPicture_;
  bool loadingTitle_ = false;   // the title instead
  int loadingShown_ = 0;        // frames
  bool loadingEntered_ = false; // the room is there
  float loadingLeft_ = 0;       // s that it shows at least
  Image fboImage_;
  PictureTexture fboPicture_;
  std::string fboMessage_;   // about what can't be opened
  float fboMessageLeft_ = 0; // s
  float fboHelpLeft_ = 12;   // s; the keys are shown
  // The arcade cabinet's noise and what is heard from outside, and the seconds
  // to the next after they end.
  Mixer::VoiceId fboArcadeVoice_ = Mixer::kNoVoice;
  Mixer::VoiceId fboOutsideVoice_ = Mixer::kNoVoice;
  float fboArcadeIn_ = 0, fboOutsideIn_ = 4;
  std::array<uint16_t, 2> fboHeard_{};         // the last from outside
  int fboClicked_ = -1;                        // the object, for a double click
  Uint32 fboClickedAt_ = 0;                    // SDL's ms
  bool mouseHeld_ = false, mouseFree_ = false; // free: asked for with Esc
  bool fresh_ = true;                          // the menu was just opened
  std::string problem_;
  std::optional<FlightArgs> launch_;
  int launchShown_ = 0;        // frames
  PictureTexture lessonNotes_; // instead of the menu, while a lesson loads
  // The area and the aircraft picked, for the graphics page only.
  std::unique_ptr<Flight> preview_;
  std::string previewOf_, previewProblem_;
  bool previewDue_ = false; // it was said that it loads
  Image previewImage_;
  PictureTexture previewPicture_;
  FrameRate previewRate_;
  bool quit_ = false;
};

// Over a flight that stands still behind it.
class PauseScreen {
public:
  enum class Action { None, Resume, Restart, Menu, Quit };

  bool isOpen() const { return open_; }
  // Stops the flight, and lets it go on unless it was paused before (P).
  void open(Flight &f);
  void close(Flight &f);
  Action event(const SDL_Event &e);
  // `picture`: the flight's, as last drawn, which took `drawMs`.
  Action build(Flight &f, MenuContext &c, SDL_Texture *picture, double drawMs);

private:
  bool open_ = false, fresh_ = false;
  bool wasPaused_ = false;
  FrameRate rate_; // of the graphics page's preview
  std::string status_;
};

} // namespace fu
