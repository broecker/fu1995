#pragma once
// Dear ImGui control panel for the viewer window: scene selection (objects,
// terrain areas and flight recordings, one tab each; sounds, the instructor,
// the lessons' scripts and their briefings; every file on the CD), performance and
// level-of-detail statistics, and the render, camera and terrain settings.

#include <array>
#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include <SDL.h>

#include "FilesTab.h"
#include "LogbookTab.h"
#include "fu/FuAudio.h"
#include "fu/FuBriefing.h"
#include "fu/FuInstructor.h"
#include "fu/FuStrings.h"

namespace fu::viewer {

struct Viewer;

class ViewerPanel {
public:
  ViewerPanel(SDL_Window *window, SDL_Renderer *renderer);
  ~ViewerPanel();
  ViewerPanel(const ViewerPanel &) = delete;
  ViewerPanel &operator=(const ViewerPanel &) = delete;

  // Passes an event to ImGui.
  void processEvent(const SDL_Event &e);
  // True while the pointer is over the panel or a widget is being dragged /
  // typed into: the viewer then ignores the mouse / keyboard itself.
  bool wantsMouse() const;
  bool wantsKeyboard() const;

  // Builds this frame's UI. renderMs is gfx1993's time for the frame,
  // frameMs the time between frames (including presenting).
  void build(Viewer &v, double renderMs, double frameMs);
  // Draws the UI on top of the frame already copied to the renderer.
  void present();

  bool visible = true;

private:
  void scene(Viewer &v);
  void gameData(Viewer &v);
  void recordings(Viewer &v);
  void sounds(Viewer &v);
  void language(Viewer &v); // the instructor's language, for both tabs
  void instructor(Viewer &v);
  void instructorText(Viewer &v);
  void lessons(Viewer &v);
  void lessonDemo(Viewer &v);  // a lesson's demo replaying: steps, lines
  void lessonVoice(Viewer &v); // speaks its lines as the replay passes them
  void lessonScript(Viewer &v);
  void briefings(Viewer &v); // the lessons' whiteboards, drawn beside the panel
  // Plays an instructor clip and selects its line.
  void playClip(Viewer &v, uint16_t id);
  void controlSurfaces(Viewer &v);
  void performance(Viewer &v, double renderMs, double frameMs);
  void rendering(Viewer &v);
  void camera(Viewer &v);
  void terrain(Viewer &v);
  void gameBugs(Viewer &v);

  SDL_Renderer *renderer_;
  static constexpr size_t kHistory = 240;
  std::array<float, kHistory> renderHistory_{};
  size_t frames_ = 0;
  std::string status_;
  std::string fboProblem_; // why the one picked can't be shown
  std::string shownKey_;   // what the game data tabs last followed
  // The Sounds tab: the sound picked and the voice playing it.
  uint16_t sound_ = 0;
  Mixer::VoiceId soundVoice_ = Mixer::kNoVoice;
  float soundRate_ = 1.f;
  bool soundLoop_ = false;
  // The Instructor tab: language, the clip playing, and whether to go on to
  // the next when it ends.
  size_t language_ = 0;
  uint16_t clip_ = 0;
  Mixer::VoiceId clipVoice_ = Mixer::kNoVoice;
  bool playOn_ = false;
  uint16_t textTable_ = kFirstLessonLines; // the text shown under the clips
  std::optional<TextLine> line_;           // the line selected there
  bool scrollToClip_ = false, scrollToLine_ = false;
  int lesson_ = 0, sayRun_ = 0; // the lesson script shown, and which run
  // The Briefings tab: the movie decoded (for which language and lesson),
  // the step shown, and the texture holding it.
  std::optional<Movie> briefing_;
  std::string briefingKey_, briefingError_;
  std::vector<int> briefingPages_;
  int briefingStep_ = 0, briefingDrawn_ = -1;
  bool briefingPlaying_ = false;
  float briefingTime_ = 0;
  PanelPicture briefingPicture_;
  FilesTab files_;
  LogbookTab logbook_;
  bool logbookShown_ = false; // the one that the command line names was
  // The demo's voice: the replay it follows, up to when its lines were
  // queued, and the clips still to say (one after another, as the game does).
  std::string voiceReplay_;
  float voiceHeard_ = 0;
  std::deque<uint16_t> sayQueue_;
  bool demoVoice_ = true;
  bool sweep_ = false; // move the control surfaces by themselves
  double sweepTime_ = 0;
};

} // namespace fu::viewer
