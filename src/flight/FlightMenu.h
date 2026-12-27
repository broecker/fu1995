#pragma once
// fu_flight's screens outside the flight: the menu it starts with, until the
// game's hangar (its FBO) takes over that job, and the pause screen.
//
//   menu    free flight   the book of aircraft, a flight with the open page's
//           lessons       the list, then the lesson's whiteboard, the lesson
//           options       settings and controls
//
// The FBO sign on any screen goes back to the top. Both are drawn inside an
// ImGui frame, over the whole window.

#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <SDL.h>

#include "BoardView.h"
#include "ControlsPage.h"
#include "Flight.h"
#include "Settings.h"
#include "fuview/ResFile.h"

namespace fuview {

class FlightPanel;

// What the screens show and change; the window owns it.
struct MenuContext {
  explicit MenuContext(const FlightArgs &a) : settings(a) {}

  Settings settings;
  fuengine::ControlMapper input = fuengine::ControlMapper::defaultKeyboard();
  Pads pads;
  std::shared_ptr<Mixer> mixer; // null without sound
  FlightPanel *panel = nullptr; // its windows are switched on and off
};

class FlightMenu {
public:
  // `args`: the game's data, and what is picked at first. Throws if the data
  // isn't there.
  FlightMenu(SDL_Renderer *renderer, const FlightArgs &args, MenuContext &c);
  ~FlightMenu();
  FlightMenu(const FlightMenu &) = delete;
  FlightMenu &operator=(const FlightMenu &) = delete;

  void event(const SDL_Event &e);
  void build(float dt); // seconds since the last

  // Back at the top, e.g. after a flight; `problem` says why one didn't start.
  void open(const std::string &problem = "");
  // A flight was picked: what to load. Once, and only after "loading" has been
  // on the screen for a frame.
  std::optional<FlightArgs> takeLaunch();
  bool quit() const { return quit_; }
  // Lessons whose demo was flown; the next flight is told.
  std::set<int> demosSeen;

private:
  enum class Screen { Top, Book, Lessons, Board, Options };
  struct Page {
    Aircraft aircraft;
    int number, count;                 // of the aircraft's
    std::optional<uint16_t> picture{}; // in SCRNRES.RES; none: our own
    SDL_Texture *texture = nullptr;    // made when it is first shown
  };

  void go(Screen s);
  void back(); // one screen up
  void top();
  void book(float dt);
  void lessonList();
  void options();
  void flightChoices(bool aircraft); // area, engine, view, height
  void flip(int by);                 // pages
  void flipAircraft(int by);
  void openLesson(int index);
  void act(BoardView::Action action);
  void launch(int lesson); // -1: a free flight
  SDL_Texture *texture(const Image &img);
  SDL_Texture *pageTexture(Page &p);
  Aircraft aircraft() const { return pages_[page_].aircraft; }

  SDL_Renderer *renderer_;
  MenuContext &c_;
  FlightArgs args_; // of the next flight
  fuengine::EngineRegistry engines_;
  std::unique_ptr<ResFile> screens_; // null: placeholders
  SDL_Texture *background_ = nullptr;
  std::vector<Page> pages_;
  int page_ = 0, from_ = 0; // open, and the one being turned over
  float turned_ = 1;        // how far, 0 ... 1
  FlightLesson lessons_;    // the list and the whiteboards; none is flown
  std::optional<BriefingPlayer> board_;
  BoardView boardView_;
  Screen screen_ = Screen::Top;
  bool fresh_ = true; // the screen was just opened
  std::string problem_;
  std::optional<FlightArgs> launch_;
  int launchShown_ = 0; // frames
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
  Action build(Flight &f, MenuContext &c);

private:
  bool open_ = false, fresh_ = false;
  bool wasPaused_ = false;
  std::string status_;
};

} // namespace fuview
