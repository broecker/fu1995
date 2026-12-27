#pragma once
// flight_unlimited's state: an area and an aircraft from the game data (or
// placeholders without it), the flight engine flying the aircraft, the
// pilot's controls and the camera. Shared by the window, its overlay panel
// and the headless renderer.

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "FlightLesson.h"
#include "HeadTracker.h"
#include "OrbitCamera.h"
#include "SceneRenderer.h"
#include "fu/FuAudio.h"
#include "fu/FuCockpit.h"
#include "fu/FuFlightTrail.h"
#include "fu/FuLessonArrow.h"
#include "fu/FuModel.h"
#include "fu/FuNotepad.h"
#include "fu/FuParticles.h"
#include "fu/FuSmoke.h"
#include "fu/FuTerrain.h"
#include "fu/FuThermals.h"
#include "fu/FuWheels.h"
#include "fu/Logbook.h"
#include "fuengine/EngineRegistry.h"
#include "fuengine/FlightRecorder.h"
#include "fuengine/Input.h"
#include "fuengine/Simulation.h"
#include "fuengine/SimulationThread.h"
#include "fuengine/Wreckage.h"
#include "fuhuman/HumanFactorsRegistry.h"
#include "fuinstructor/InstructorVoice.h"
#include "fuweather/WeatherRegistry.h"

namespace fu {

// Where a free flight starts: at the height below, or standing on the field.
// Towplane: on the runway, where the glider's tow plane waits.
enum class StartAt { Air, Runway, Taxiway, Towplane };

// The command line (main.cpp's usage() describes it).
struct FlightArgs {
  std::set<std::string> given; // the options there were ("--engine")
  std::string data;            // CD image or folder; empty: placeholders
  // A name or 0..10, see sceneryFileName(), or a custom area's id.
  std::string area = "sedona";
  std::string areas; // the custom areas' folder; empty: areaFolders()
  // `area` if the menu has loaded it already: what is outside its FBO.
  std::shared_ptr<const LoadedArea> loaded;
  // A name or 0..4; empty: the lesson's (Choice::aircraft()), else the Extra.
  std::string aircraft;
  // A flight engine's id; empty: defaultEngine().
  std::string engine;
  float height = 300.f; // m above the area's highest ground at the start
  float speed = 0.f;    // m/s at the start; 0: the aircraft's cruise speed
  StartAt startAt = StartAt::Air;
  std::string view = "cockpit"; // viewName()
  std::string human = "fu1995"; // the human factors' id
  bool lensFlare = true;
  bool headTracking = false; // listen for opentrack (HeadTracker)
  // A weather's id; empty: the game's in its own areas, "custom" in others.
  std::string weather;
  // The wind. The thermals stay off here: only the glider has them, always.
  fuweather::Conditions conditions;
  fuengine::Breakups breakups; // what wrecks the aircraft
  bool fixBugs = true;         // the game's own (src/fixes)
  bool menu = true;            // the window opens with it, not with a flight
  bool headless = false;
  float seconds = 3.f; // headless: seconds flown before the picture
  std::string out = "flight_unlimited.png";
  bool sound = true;
  int lesson = -1; // start with this one, the game's numbering; -1: none
  std::string analyzer = "fu1995"; // the lesson analyzer's id
  bool record = false;             // records the flight from its start
  std::string replay;              // a recording's file to start with
  bool demo = true;           // the lesson starts with the instructor's demo
  bool briefing = true;       // and before that with its whiteboard
  std::set<int> demosSeen;    // lessons whose demo was flown since the start
  std::set<int> lessonsTried; // likewise, or flown by the student
  bool greeted = false;       // FlightLesson::greeted

  // Render args.
  int resolution_w = 640, resolution_h = 400; // VGA Resolution.
  int scale = 0; // window pixels per rendered pixel; 0: windowScale()
};

enum class View {
  Chase,   // behind the aircraft, along its heading
  Orbit,   // around the aircraft, turned with the mouse
  Cockpit, // from the pilot's eye, in the cockpit model
  Forward, // from there straight ahead, with nothing of the airplane in sight
};
inline constexpr std::array kAllViews{View::Chase, View::Orbit, View::Cockpit,
                                      View::Forward};
// "strict", "normal" or "never"; parse throws, naming them.
const char *strengthName(fuengine::Breakups::Air a);
fuengine::Breakups::Air parseStrength(const std::string &arg);
const char *viewName(View v);
View parseView(const std::string &arg); // throws, naming those there are
// 0..4, or a word of the aircraft's name ("pitts", "sukhoi"). Throws.
Aircraft parseAircraft(const std::string &arg);
// The game's own engine, or the textbook one while its parameters are missing
// (fuengine::Fu1995Engine::setGame()).
std::string defaultEngine(Aircraft a);
// Whether an engine (by id) can start on the ground, taxi and land.
bool hasWheels(const std::string &engine);
// How a flight is drawn unless it is set otherwise.
RenderOptions flightRendering();

// The flight's physics: a fuengine::Simulation stepped by the frame loop, or
// the same on a thread of its own (fuengine::SimulationThread). Either way
// the engine takes its own fixed steps; the two can be swapped in flight.
class Physics {
public:
  // The registry must outlive this.
  Physics(const fuengine::EngineRegistry &engines,
          fuengine::AircraftSetup setup);

  void start(const std::string &engine, const fuengine::AircraftState &s);
  // Throws std::out_of_range for an unknown engine (the flight goes on).
  void switchEngine(const std::string &engine);
  void setThreaded(bool on);
  void setBreakups(const fuengine::Breakups &b);
  void setWeather(std::shared_ptr<const fuweather::Weather> weather);
  void setTow(std::shared_ptr<const Recording> plane); // null: lets go
  bool threaded() const { return thread_ != nullptr; }
  // Hands over the controls and, unless the flight runs on its own thread
  // or is paused, advances it by seconds * timeScale. Returns the engine
  // steps taken here (0 on a thread).
  int update(const fuengine::Controls &controls, double seconds);
  // Nothing is flown until the next update(), on a thread either.
  void hold();
  fuengine::AircraftState state() const;
  fuengine::EngineInfo engine() const;
  // Simulation::takeSteps(): every step flown since the last call.
  std::vector<fuengine::FlownStep> takeSteps();

  bool paused = false;
  double timeScale = 1; // 0 ... 8
private:
  const fuengine::EngineRegistry &engines_;
  fuengine::AircraftSetup setup_;
  fuengine::Simulation sim_;
  std::unique_ptr<fuengine::SimulationThread> thread_;
};

// What the panel and the headless run report about the current state.
struct Readout {
  float aboveGround = 0;              // m
  std::optional<float> altimeterFeet; // as the game's altimeter shows it
  float airspeed = 0, groundSpeed = 0, climb = 0; // m/s
  glm::vec3 wind{0.f};       // the air's velocity over the ground, m/s
  float heading = 0;         // degrees clockwise from north
  float pitch = 0, bank = 0; // degrees: nose up, right wing down
  float alpha = 0, beta = 0; // angle of attack, sideslip (degrees)
  float load = 1;            // g
  glm::vec3 rates{0.f};      // deg/s: pitch up, roll right, yaw left
};

struct Flight {
  explicit Flight(FlightArgs a);
  ~Flight(); // saves what is being recorded, and writes the logbook

  FlightArgs args;
  // Towards the sun in the area's photos; nothing: the game's sun. The light
  // comes from there too, so that it goes with the photos' shadows.
  std::optional<glm::vec3> photoSun;
  RenderOptions render;

  // The scene.
  bool demo = false; // placeholders: no game data
  std::shared_ptr<const TerrainArea> area;
  std::optional<Altimeter> altimeter;
  // The middle of the airfield, in game metres; nothing if the area doesn't say.
  // `now.position` goes on past the area's edges, so this is the real one from
  // over the mirrored ground, too.
  std::optional<glm::vec2> airfield;
  bool fixBugs = false; // the game's; setFixes()
  Aircraft aircraft = Aircraft::Extra;
  Mesh exterior;
  std::shared_ptr<const ModelRig> rig;
  std::vector<glm::vec3> exteriorRest;
  DrawnWheels wheels; // in `exterior`
  // The cockpit model (0x1a95 + aircraft), its eye and instrument panel.
  Mesh cockpit;
  std::shared_ptr<const ModelRig> cockpitRig;
  std::vector<glm::vec3> cockpitRest;
  glm::vec3 eyeOffset{0.f}; // the cockpit model in the exterior's axes
  float eyeHeight = 0.35f;  // the eye above the cockpit model's origin
  const CockpitPanel *panel = nullptr;
  std::shared_ptr<Image> panelImage; // the needles are painted into this
  Image panelClean;
  bool needles = true;
  // The glider's yaw string, a ribbon after the cockpit model's own vertices
  // that trails in the air passing it.
  std::optional<YawString> yawString;
  StringFlow stringFlow;
  // The pieces the aircraft breaks into in a crash (0x1a9a + aircraft), and all
  // of them in one mesh; empty without the game's data: then it stays whole.
  std::vector<ModelPart> parts;
  Mesh pieces;

  // The flight.
  fuengine::EngineRegistry engines;
  std::shared_ptr<const fuengine::World> world;
  fuengine::AircraftState start;
  float startThrottle = 0.6f;
  std::unique_ptr<Physics> physics;
  fuengine::ControlMapper input = fuengine::ControlMapper::defaultKeyboard();
  fuengine::Controls controls;    // this frame's
  fuengine::AircraftState now;    // the state shown this frame
  int steps = 0;                  // engine steps taken for this frame
  float loadMin = 1, loadMax = 1; // g since the start
  // After a crash the aircraft falls in pieces, whatever engine flew it: `now`
  // goes on with the piece the pilot sits in.
  fuengine::Wreckage wreck;
  // What wrecks the aircraft, from the next frame on.
  fuengine::Breakups breakups;

  // How the air moves. Never null once loaded.
  fuweather::WeatherRegistry weathers;
  std::shared_ptr<const fuweather::Weather> weather;
  // The id that was asked for; empty: automatic, as FlightArgs::weather.
  std::string weatherChoice;
  fuweather::Conditions conditions; // what it was made for
  // Other weather, also in flight; each has its thermals where they stood
  // before. Throws std::out_of_range for an unknown id.
  // Fixes the game's bugs, if this build can, or shows them as they are.
  void setFixes(bool on);
  void setWeather(const std::string &id, const fuweather::Conditions &c);
  // The air's velocity where the aircraft is (m/s, over the ground).
  glm::vec3 air() const;

  // What the g and the sun do to the pilot's sight, in every view, as in the
  // game. Never null.
  fuhuman::HumanFactorsRegistry humans;
  std::unique_ptr<fuhuman::HumanFactors> human;
  // Another pilot, rested. Throws std::out_of_range for an unknown id.
  void setHuman(const std::string &id);
  // The size of the picture, in pixels.
  void setResolution(int width, int height);

  // The lesson, if one is flown.
  FlightLesson lesson;
  // The selected lesson's whiteboard, while it is read: a stage of its own,
  // before the lesson starts. The flight stands still behind it.
  std::optional<BriefingPlayer> briefing;
  // Its FLY sign: into the lesson, or, if it was only looked up again while
  // that lesson is flown, back to flying it. Throws as startLesson().
  void flyFromBriefing();
  // The game's notes on the lesson that was just entered, until a key is
  // pressed: the flight stands still behind them too.
  std::optional<Image> lessonNotes;
  // Something covers the flight, which waits.
  bool reading() const { return briefing || lessonNotes; }
  // The game's symbols of the stick and the pedals, for the window to draw.
  std::optional<std::array<Image, kStickSymbols>> stickPictures;
  // The game's notepads, by aircraft; empty without its data.
  std::array<Image, kAircraftCount> notepads;
  float highestGround = 0; // of the whole area; game metres
  // The path flown, for the window's view of it, and how far round its camera
  // is (radians).
  FlightTrail trail;
  float trailTurn = 0;

  // Flights recorded in the game's format, in the folder "flights" of
  // dataFolder(). Not while an instructor's demo or another recording is
  // replayed. A crash, a restart and the flight's end stop it, and it is saved.
  fuengine::FlightRecorder recorder;
  void startRecording();
  // Saves it. What became of it is in recordingNote, also if that fails.
  void stopRecording();
  std::string recordingNote;
  // The files of those made over this area, the newest first.
  std::vector<std::filesystem::path> recordedFlights() const;
  // Flies a recording over this area, while the flight waits, as in a demo.
  // Throws if it can't be read or is of another area.
  void replay(const std::filesystem::path &file);
  void stopReplay();
  bool replaying() const { return demonstrating() && !lesson.active(); }
  // Starts over on the runway, where the tow plane waits for the glider: ahead
  // of the usual place by the length of the rope. Restarts go there too.
  // Throws, or says why not, in the same words.
  void startAsTowplane();
  std::string towplaneProblem() const; // empty: it can

  // For the logbook: a line for each free flight, from a start to the next, and
  // one for a lesson with all its tries. Written once it is over; without a
  // window only into the file that $FU1995_LOGBOOK names.
  FlightLog log;
  bool logged = false;    // a line was written
  bool mastered = false;  // and it earned a lesson its star, a new one
  std::string logProblem; // why one wasn't
  void closeLog();        // the flight is over; the destructor does it too

  // The view.
  SceneRenderer renderer;
  OrbitCamera camera;
  View view = View::Chase;
  float chaseYaw = 0;  // follows the heading, eased
  float chaseLook = 0; // degrees turned from straight behind
  float chasePitch = 12.f, chaseDistance = 25.f; // degrees, metres
  float orbitYaw = 150.f, orbitPitch = 15.f, orbitDistance = 40.f;
  float lookYaw = 0, lookPitch = 0; // cockpit: > 0 right and up
  bool headMotion = true;           // the engine's head (fu1995) moves the eye
  HeadPose tracked; // the pilot's real head, set by the window; cockpit only
  float fov = 70.f; // cockpit and forward, vertical degrees

  // Sound, as the game plays it and fu_viewer replays it: the engine's two
  // loops pitched by its RPM and cross-faded, and the wind, louder with the
  // airspeed. Needs the game's sounds and a sound device.
  std::unique_ptr<SoundLibrary> sounds; // SOUNDFX.RES; null without it
  std::shared_ptr<Mixer> mixer;         // set by the window once it opens one
  bool sound = true;
  EngineMix engineLoops; // what the engine's loops play at (the panel)
  WindMix wind;          // and the wind
  VarioMix vario;        // the glider's variometer
  StressMix stress;      // the airframe near its limits
  TireMix tires;         // the wheels on the ground
  // The instructor's lines in a lesson, in English (AUDINSTR.RES); null
  // without the file.
  std::unique_ptr<SoundLibrary> instructor;
  fuinstructor::InstructorVoice instructorVoice;

  // The smoke and what shows the thermals, drawn together.
  ParticleSystem particles;
  bool emitSmoke = false;
  SmokeTrail smoke;
  ThermalPlumes plumes;

  // Loads the area and the aircraft and starts the flight. Throws.
  void load();
  // Back to the start, with the engine flying now; a lesson in progress
  // starts over, at its altitude.
  void restart();
  // Starts the selected lesson (again): with its whiteboard if that is due
  // (FlightLesson::briefingDue()); called again from there it goes on, with
  // the instructor's demo if one is due (demoDue()), else with the student's
  // try, which also cuts a demo of it short. Entering a lesson, and not flying
  // it again, shows its notes and has the instructor's welcome. Throws.
  void startLesson();
  // The selected lesson's whiteboard over the flight, which goes on as it was
  // once `briefing` is reset, or into the lesson with startLesson(). Throws.
  void showBriefing();
  // The instructor flies the selected lesson: its recording is replayed, with
  // the instructor's airplane, and the student's flight waits. The student's
  // try follows by itself. Throws.
  void startDemo();
  // The lesson is over; after a demo the student's flight goes on.
  void stopLesson();
  // A demo is replayed: `physics`, `aircraft` and its models are the
  // instructor's.
  bool demonstrating() const { return student_.physics != nullptr; }
  // The student's flight on a thread of its own, or not; a replay never is.
  void setThreaded(bool on);
  // Why this flight engine can't fly the aircraft (fu1995 without its
  // parameters file: it would hand back a wreck at once); empty if it can.
  std::string engineProblem(const std::string &id) const;
  // The glider's tow, from the start on the runway: the tow plane flies as it
  // was recorded, and the rope pulls the glider after it (docs/FLIGHT_MODEL.md,
  // "The tow") until it is let go, it breaks or the recording ends. The tow
  // plane flies on to its recording's end.
  bool towed() const { return now.towed; }
  void releaseTow();
  // How long the rope is now, in metres.
  float ropeLength() const;
  // How the last tow ended, for the panel; empty: it hasn't.
  std::string towNote;

  // Another engine takes over in mid-air, from where the aircraft is. Returns
  // why it can't, or nothing if it does. Throws for an unknown engine.
  std::string switchEngine(const std::string &id);
  // Of the engine flying now, as of the flight's start.
  std::string engineError;
  // One frame, dt real seconds after the last: the controls, the physics,
  // and the aircraft and camera placed for it.
  void update(float dt);
  void draw();
  // What draw() drew, as the pilot sees it.
  Image picture() const;
  void picture(Image &into) const; // which is used again every frame

  // Drives the engine and wind voices from the current state (update() does
  // it); silent while paused, switched off or without a mixer.
  void updateSound();
  void updateVoice();
  void stopSound();

  void updateParticles(float dt);
  void clearSmoke();
  // `now`, with the drawn wheels on the ground, not in it.
  fuengine::AircraftState drawn() const;

  void setView(View v);
  void nextView(); // as in kAllViews, and around
  // The mouse: dragged by (dx, dy) pixels turns the view; the wheel zooms
  // (factor < 1: closer, or a narrower field from the pilot's eye). The
  // forward view doesn't turn.
  void turn(float dx, float dy);
  void zoom(float factor);
  // A look at the scene from a camera that circles the airplane, for the
  // graphics settings; off: the view as it was. The pilot sees none of it.
  void setPreview(bool on);
  bool previewing() const { return previewed_.has_value(); }
  void lookAhead(); // the view back to straight ahead / behind

  Readout readout() const;
  // As the altimeter shows it, or without the game's the height over its zero.
  float altitudeFeet() const;
  std::string title() const; // "Extra 300S over Sedona, Arizona"
  // Writes the last frame to flight_unlimited_shot_NNN.png; returns the name.
  std::string screenshot();
  int shots = 0;

  inline int getResolutionWidth() const { return args.resolution_w; }
  inline int getResolutionHeight() const { return args.resolution_h; }

private:
  void keepLog(); // each frame
  void place(float dt);
  fuengine::AircraftState towplaneStart() const;
  // The area as a recording names it: its number, and its id for the file.
  int areaNumber() const;
  std::string areaId() const;
  // The pieces of a crash, dt real seconds on.
  void updateWreck(float dt);
  bool wrecked() const { return !wreck.empty() && !demonstrating(); }
  // `view`, but one from the pilot's eye soon gives way to one from outside in
  // a crash.
  View seenFrom() const;
  // The renderer gets the model this view shows now, if it has another or
  // `again`: the airplane, its cockpit or its pieces.
  void showModel(bool again = false);
  void placeWreck(float k); // the pieces in the renderer
  // The tow plane of this area and its model; `files` null without the game.
  // Throws if there is none.
  void loadTowplane(const GameFiles *files, const LoadedArea &loaded);
  void updateTow(float dt, bool wasTowed);
  void placeTowplane(float k); // with the rope, in the renderer
  void rest();                 // the pilot, for a flight that starts at `now`
  // The aircraft's models and panel, from the game's data. Throws, with the
  // models as they were, if the exterior isn't there.
  void loadAircraft(const GameFiles &files, Aircraft which);
  // The same in flight, shown at once; on failure the models stay.
  void showAircraft(Aircraft which);
  // The student's try: from here, or with FlightLesson::atAltitude, and after
  // a crash, from the start of the flight at the lesson's altitude. Throws.
  void startTry(bool hush, FlightLesson::Opening opening);
  void handOver(); // to the student, once the demo is over
  // Runs `start` with the lesson being flown selected, whatever is picked for
  // the next; if it throws, the lesson stops.
  void goOn(const std::function<void()> &start);
  void endDemo(); // back to the student's flight as it was
  // Flies a recording, while the student's flight waits.
  void fly(std::shared_ptr<const Recording> track, Aircraft plane);
  // What a lesson that starts at this place (x and y) measures its altitude
  // from. In the game's own areas that is their highest ground, as in the
  // game. Ours can have mountains far off that no airplane here climbs over:
  // there it is the highest ground in the 5 x 5 tiles around the place.
  float lessonGround(const glm::dvec3 &at) const;
  // Starts the flight over, `above` metres over the highest ground at least, or
  // in custom areas that far over lessonGround().
  // `hush`: the instructor stops speaking.
  void startOver(float above, bool hush = true);

  // The student's flight while the instructor demonstrates.
  struct {
    std::unique_ptr<Physics> physics;
    Aircraft aircraft = Aircraft::Extra;
  } student_;
  fuengine::EngineRegistry replays_; // the demo's recording as an engine
  double demoEnd_ = 0;               // the recording's last time
  bool threaded_ = false;
  bool briefingStarts_ = false; // `briefing` is on the way into a lesson

  Mixer::VoiceId engineLow_ = Mixer::kNoVoice, engineHigh_ = Mixer::kNoVoice,
                 wind_ = Mixer::kNoVoice, creak_ = Mixer::kNoVoice,
                 rattle_ = Mixer::kNoVoice, rope_ = Mixer::kNoVoice,
                 crash_ = Mixer::kNoVoice, roll_ = Mixer::kNoVoice,
                 varioVoice_ = Mixer::kNoVoice;
  std::array<Mixer::VoiceId, 3> squeals_{}; // of each wheel
  std::array<Mixer::VoiceId, 3> knocks_{};  // of the pieces on the ground
  std::minstd_rand chance_;                 // which knock, and its pitch
  bool crashHeard_ = false;                 // this crash was
  int knocked_ = 0;                         // hard ones since the last sounds
  float stressed_ = 0; // simulated seconds since the last sounds
  // The view to go back to after the preview.
  struct Orbit {
    View view;
    float yaw, pitch, distance;
  };
  std::optional<Orbit> previewed_;
  fuweather::Place place_;  // for the weather
  bool customArea_ = false; // not one of the game's
  std::optional<StartPosition> runwayStart_;
  // The tow plane; no track: none, as when the flight didn't start behind it.
  struct {
    std::shared_ptr<const Recording> track;
    Mesh mesh;
    std::shared_ptr<const ModelRig> rig;
    std::vector<glm::vec3> rest;
    DrawnWheels wheels;
    glm::vec3 tail{0.f}; // where the rope is fixed, in the model's axes
    double time = 0;     // in its recording; the flight's, until a crash
    bool flies = false;  // in this flight, up to now
    bool shown = false;  // in the renderer
  } towplane_;
  bool logs_ = false;      // there is a logbook to write
  bool logFresh_ = true;   // the flight started over
  int logLesson_ = -1;     // the one in `log`; -1: none
  double logTime_ = 0;     // the flight's, up to which it is in `log`
  std::string logAirport_; // as the game writes it, "SEZ (AZ)"
  bool letGo_ = false;     // the pilot did
  bool ropeGone_ = false;  // since the last sounds
  double feltTime_ = 0;    // the flight's time the pilot has felt so far
  float unseen_ = 0;       // real seconds since the last picture
  bool snap_ = true;       // the chase camera jumps behind next frame
  enum class Shown { Exterior, Cockpit, Pieces };
  Shown shown_ = Shown::Exterior; // which model the renderer has
};

} // namespace fu
