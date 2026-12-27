#pragma once
// flight_unlimited's Dear ImGui overlay, smaller than the viewer's panel: the
// flight (engine, restart, pause, time, sound), what the physics engine reports, the
// camera, performance and the graphics settings. F1 shows it; a crash or a
// pause is announced over the picture either way. A second window (F2) has the
// lesson: which one, who judges it, and what they say while it is flown. A
// third (F3) has the game's view of the path flown. A lesson's whiteboard takes
// the whole window while it is read. The mini-HUD (F6, MiniHud.h) is at the
// bottom.

#include <array>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include <SDL.h>

#include "BoardView.h"
#include "CpuLoad.h"
#include "FrameTimes.h"
#include "GraphicsPreview.h"
#include "MemoryUse.h"
#include "Settings.h"
#include "fu/FuLessonArrow.h"
#include "fuweather/WeatherRegistry.h"

namespace fu {

struct Flight;

// What wrecks the aircraft: the options page and the panel have it.
void breakupControls(fuengine::Breakups &b);
// The same for the weather (an empty id: automatic) and its conditions; whether
// one was changed.
bool weatherControls(const fuweather::WeatherRegistry &weathers,
                     std::string &id, fuweather::Conditions &c);

class FlightPanel {
public:
  // `settings` and `tracker` must outlive this.
  FlightPanel(SDL_Window *window, SDL_Renderer *renderer, Settings &settings,
              const HeadTracker &tracker);
  ~FlightPanel();
  FlightPanel(const FlightPanel &) = delete;
  FlightPanel &operator=(const FlightPanel &) = delete;

  // Passes an event to ImGui.
  void processEvent(const SDL_Event &e);
  // True while the pointer is over the panel or a widget is being dragged /
  // typed into: the flight then leaves the mouse / keyboard to it.
  bool wantsMouse() const;
  bool wantsKeyboard() const;

  // Starts an ImGui frame, for whatever is drawn instead of the flight's
  // windows: the menu, the pause screen.
  void newFrame();
  // Builds this frame's UI; `times` are the last frames'.
  void build(Flight &f, const FrameTimes &times);
  // Draws the UI on top of the frame already copied to the renderer.
  void present();

  // Starts the selected lesson; says so in the Lesson window if it can't.
  void startLesson(Flight &f);
  void startDemo(Flight &f);    // the same for the instructor's demo of it
  void showBriefing(Flight &f); // and for its whiteboard
  // The keys and clicks while the whiteboard shows (BoardView). True if the
  // event was for it.
  bool briefingEvent(Flight &f, const SDL_Event &e);
  // The same for the notes on a lesson: any key puts them away.
  bool notesEvent(Flight &f, const SDL_Event &e);
  // The whiteboard's FBO sign was clicked: the flight is to end.
  bool menuWanted() const { return menuWanted_; }
  // The flight shown is over; the next is another one.
  void endFlight();

  // The windows, which `settings` switches on and off. The Lesson window also
  // shows while it has to say why a lesson didn't start.
  void toggleLesson();
  // The setting for the view of the path flown: in a lesson, or a free flight.
  bool &trailVisible(const Flight &f);
  // The setting for the mini-HUD: in the cockpit view, or the others.
  bool &hudVisible(const Flight &f);

private:
  void act(Flight &f, BoardView::Action action);
  void lesson(Flight &f);
  void lessonCaption(const Flight &f);
  void levelGame(const Flight &f);
  void notepad(const Flight &f);
  void stickSymbols(const Flight &f);
  void trail(const Flight &f);
  void flight(Flight &f);
  void recordings(Flight &f);
  void sound(Flight &f);
  void controls(const Flight &f);
  void physics(Flight &f);
  void camera(Flight &f);
  void human(Flight &f);
  void weather(Flight &f);
  void performance(Flight &f, const FrameTimes &times);
  void stages(const FrameTimes &times);
  void memory();
  void graphics(Flight &f);

  bool lessonShown() const {
    return settings_.lessonWindow || !lessonError_.empty();
  }

  Settings &settings_;
  const HeadTracker &tracker_;
  SDL_Renderer *renderer_;
  std::array<SDL_Texture *, kStickSymbols> stickTextures_{}; // made when used
  SDL_Texture *trailTexture_ = nullptr;
  std::array<SDL_Texture *, kAircraftCount> notepadTextures_{}; // likewise
  BoardView board_;      // the lesson's whiteboard
  PictureTexture notes_; // and the notes on it
  bool menuWanted_ = false;
  std::vector<std::filesystem::path> recorded_; // over this area
  bool recordedListed_ = false, recordedWas_ = false;
  static constexpr size_t kHistory = 240;
  std::array<float, kHistory> renderHistory_{}, loadHistory_{};
  size_t frames_ = 0;
  // The CPU figures are deltas between samples, so they are taken a few times
  // a second rather than per frame: cheaper, and the numbers sit still enough
  // to read.
  CpuLoad cpu_;
  CpuSample cpuNow_;
  std::array<float, kHistory> cpuHistory_{};
  size_t cpuSamples_ = 0;
  double cpuDue_ = 0;
  // Once a second, whether or not it shows, so that the graph has the flight's
  // last minutes when it is opened.
  struct MemoryPoint {
    std::array<size_t, kMemoryParts> parts{};
    size_t other = 0;
  };
  MemorySample memoryNow_, memoryFirst_; // the first: as the flight began
  std::array<MemoryPoint, kHistory> memoryHistory_{};
  size_t memorySamples_ = 0;
  double memoryDue_ = 0;
  std::string status_;
  std::string lessonError_;
  size_t logShown_ = 0; // lines of the lesson's log, to scroll to a new one
};

} // namespace fu
