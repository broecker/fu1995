#pragma once
// Flight Unlimited's lesson checks (FLIGHT.EXE), ported to the bit on the
// game's own numbers: what the lesson code tracks of the aircraft each
// frame, the errors its checks put on the panel, and the penalties the
// manager makes of them. Checked frame by frame against the game's code by
// research/oracle/checktest; see docs/INSTRUCTOR.md.
//
// How a step is scored: each check writes signed errors into panel slots
// 1, 2 and 3 (the manager's +0xBEB, +0xBEF, +0xBF3). Every frame the manager
// (0x4D6A4) adds |error| to the step's running mean, one table per slot
// (+0x1923, +0x1823, +0x1A23); errors of 3 or less count as 0. A new step
// starts with the slots at 0 and its mean afresh.
//
// Covered so far: the interpreter's frame (interpretFrame, below) with the
// steps that go on by themselves (0-3, 46, 47, 52) and the debriefs
// (42-45); the climb (type 4) and the dive for speed (41); the loop (the
// start of the pull, 9, and its checkpoints, 10); rolls (the start, 11,
// the checkpoints, 13, the point of a point roll, 12, and the holds,
// inverted, 15, and on a knife edge, 14); lines at an angle (24) and rolls
// on them (25, 26); vertical lines (16, 17) and the hammerhead (21-23); the
// spins (32, 34-36); snaps (30, 31); turns (27-29); fly level (7) and the level-flight test it and others
// use. Angles are whole degrees unless they
// say radians (16.16).

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace fuinstructor::fu1995 {

// One of the aircraft samples the lesson code keeps (0x11D80), 16.16 in
// world axes (x east, y north, z up).
struct Sample {
  int32_t time = 0;                      // +0x00: the frame's length, s
  std::array<int32_t, 3> position{};     // +0x10
  std::array<int32_t, 3> velocity{};     // +0x1C
  std::array<int32_t, 3> aft{};          // +0x28: the attitude matrix,
  std::array<int32_t, 3> right{};        // +0x34  transposed: the aircraft's
  std::array<int32_t, 3> up{};           // +0x40  axes in world axes
  std::array<int32_t, 3> acceleration{}; // +0x58
};

// The angles the lesson code tracks (0x56344), from a sample.
// The pitch through a loop, (-pi, pi]: 0 level, pi/2 straight up (0x11F38).
int32_t loopAngle(const Sample &s);
// The flight path's climb angle, radians (0x11EBC).
int32_t climbAngle(const Sample &s);
// Bank, degrees (0x552D0).
int bankDegrees(const Sample &s);
// The track's compass bearing, degrees in 16.16 (0x564F0, 0x56344).
int32_t trackBearing(const Sample &s);
// The bank in radians, [0, 2 pi), as the roll checkpoints take it (0x5561C).
int32_t rollBank(const Sample &s);
// Radians (16.16) to whole degrees, as the game rounds them (towards minus
// infinity).
int degrees(int32_t radians);
// Into [-180, 180), in whole degrees and in 16.16 degrees.
int wrap180(int degrees);
int32_t wrap180Fixed(int32_t degrees);

// What the lesson code reads from the flight model besides the samples.
// The roll rate, radians a second (0x551A0, 0x387C4): from the attitude
// quaternion (q0..q3) and its rate, the flight model's body slots 3..6.
int32_t rollRate(const std::array<int32_t, 4> &q,
                 const std::array<int32_t, 4> &qRate);
// The manager's history of the samples (its +0x1D4, 0x12294): a ring of
// eight, of which the lesson code reads the current one and, in turns and at
// the end of a spin, how fast the nose turned over them all.
struct SampleHistory {
  struct Entry {
    int32_t time = 0;
    std::array<int32_t, 3> aft{};
  };
  std::array<Entry, 8> entries{};
  int next = 0; // +0x364
  void add(const Sample &s);
  // The mean turn rate, radians a second, without the largest and the
  // smallest step (0x551E0, 0x65EC8).
  int32_t turnRate() const;
};
// The airspeed in mph (0x4FC44) from the flight model's in m/s (0x1AC615),
// as the manager keeps it (+0x58C).
int32_t airspeedMph(int32_t metresPerSecond);

// The record of what the steps showed, as the lesson's start leaves it
// (0x4D607): nothing, -1.
using Reports = std::array<std::array<int32_t, 64>, 6>;
constexpr Reports noReports() {
  Reports r{};
  for (auto &slot : r) slot.fill(-1);
  return r;
}

// The lesson's state that the checks read and write: fields of the lesson
// object (offsets in comments) and the manager's.
struct CheckState {
  int step = 0;          // +0x00; 0x40 once aborted
  int abortReason = -1;  // +0x4F
  uint8_t option = 0;    // +0x26: the step's option byte
  int bank = 0;          // +0x0A
  int climb = 0;         // +0x0E
  int pitch = 0;         // +0x12
  int offTrack = 0;      // +0x16
  int heading = 0;       // +0x1A: the reference track, set at the Begin step
  int entryAltitude = 0; // +0x1E: whole metres, set there too
  int entryPitch = 0;    // +0x7F: the pitch the step started with
  int entryBank = 0;     // +0x8B: the bank the step started with
  int entryTrack = 0;    // +0x87: the track's bearing it started with
  int32_t waitUntil = 0; // +0x5F: the lesson's start, 16.16 s
  int32_t curvature = 0; // +0x53: the loop's reference curvature, 0 unset
  int32_t maxAngle = 0;  // +0x93: the loop angle reached (nothing reads it)
  int32_t loopStart = 0; // +0x9B: the loop angle the pull started from
  int32_t now = 0;       // +0x3B: the lesson's clock, 16.16 s
  int32_t started = 0;   // +0x37: when the step (or its hold) started
  bool level = false;    // +0x08: a hold's attitude held this frame
  bool wasLevel = false; // +0x09: and the frame before
  int rollStartBank = 0; // +0x8F: the bank a roll started from, 0 unset
  int rollCapture = 0;   // +0x97: that bank until the roll is 65 degrees
                         // past it, then -1
  int rollSign = 0;      // +0x27: the roll rate when it started, * 512
  int rollStartRate = 0; // +0x47: the same
  int32_t referenceRate = 0; // +0x5B: the roll rate to keep
  // The level game's targets (type 5): the heading as degrees left of the
  // reference track (+0x22), the airspeed in mph (+0x33), the altitude in
  // feet as the altimeter shows it (+0x2F). Its picks come from the C
  // library's random numbers, whose state this is (0x13B860).
  int gameHeading = 0, gameSpeed = 0, gameAltitude = 0;
  uint32_t random = 1;
  int32_t turnReference = 0;      // +0x57: the turn rate when a turn started
  std::array<int32_t, 6> slots{}; // the panel's error slots (+0x642 of it)
  // What the panel's slots show (+0x5D0 of it), -1 nothing: slot 0 what
  // the step checks, 5 a warning (13, rolling the wrong way).
  std::array<int32_t, 6> items{-1, -1, -1, -1, -1, -1};
  // What each step showed, by slot (the manager's +0x1223): the last item
  // each slot showed during the step, -1 none.
  Reports reports = noReports();
  // The exit, off the entry, as the debrief first saw it (the manager's
  // +0x1B5B, whole metres, and +0x1B4B, degrees); unset at the lesson's
  // start (0x4D679).
  static constexpr int kUnset = -9999;
  int exitAltitude = kUnset, exitHeading = kUnset;
  int lastSaid = -1;      // +0x04: the say step that last spoke
  int32_t lastRemark = 0; // +0x3F: when the instructor last spoke up in
                          // this step, 0 not yet
  // Set each frame from the flight model (see above).
  int32_t rollRate = 0; // radians a second
  int32_t turnRate = 0; // SampleHistory::turnRate(), for turns and the
                        // spin's end
  int32_t elevator = 0; // [0x18A19C], its sign only: > 0 pitches up
  int32_t airspeed = 0; // mph, 16.16 (the manager's +0x58C)
  // Set each frame: no remark can start, the instructor's voice busy
  // (0x1C254, [0x156D4C] != 0) or a demo playing (the recorder's state,
  // [[0x1AA180] + 0x23], is 1). File addresses.
  bool voiceBusy = false;
  // Set by a check that starts a remark: the first of its three clips
  // (0x18AA8 plays one of them at random). The caller clears it.
  int remark = 0;
};

// The lesson's settings the checks use.
struct CheckContext {
  int lesson = 0;        // the manager's +0x190
  int tolerance = 8;     // degrees, the manager's +0x1B33
  int highestGround = 0; // the area's highest ground, whole metres
  int altitude = 500;    // the lesson's, above that (+0x581F + lesson * 4)
  int32_t altimeterOffset = 0; // [0x19E04C], 16.16 feet: the altimeter
                               // shows z * 3.28 less this
  // The instructor's demonstration (mode 13; the interpreter's flag): no
  // debrief, demo-only lines said.
  bool demo = false;
};

// The penalty tables of the steps, as the manager keeps them (16.16).
struct Penalties {
  std::array<std::array<int32_t, 64>, 3> tables{}; // +0x1823, +0x1923, +0x1A23
  int32_t count = 0; // +0x1B23: the current step's frames so far
};

// The tracking every frame (0x56344): bank, climb, pitch, off-track.
void track(CheckState &st, const Sample &s);

// The panel cleared (0x2DEAC): no items, slots 1-5 zero. The interpreter
// does this at the start of every frame (0x545E0), before the tracking and
// the step's check, so the panel shows only what this frame's check
// reported.
void clearPanel(CheckState &st);

// Entering a step (0x54DE8): where it starts from, the panel cleared, the
// penalties' count restarted.
void enterStep(CheckState &st, Penalties &p, const Sample &s);

// Every check below shows what it checks in the panel's slot 0 (and keeps
// it in `reports`): 4 level (3 when not), 17 the climb, 26 the dive, 36
// the pull (37 pushing), 12 the loop, 9 starting a roll, 11 rolling, 14
// inverted (13 when not), 5 on a knife edge (6 when not).

// The level-flight test (0x56294): the climb angle off `target` degrees,
// split by the bank into slot 2 (cos) and slot 3 (-sin), both doubled; the
// bank into slot 1. Level when both are within the tolerance.
bool levelTest(const CheckContext &c, CheckState &st, int target = 0);

// Type 7, flying level for `seconds` (0x58B20): the level test; level for
// longer than `seconds`, the step goes on. Not level for 4 s, the
// instructor speaks up (clips 0x239A, at most every 12 s), and with
// `seconds` under 0.5 the step goes on anyway.
void flyLevel(const CheckContext &c, CheckState &st, int32_t seconds);

// Type 4, the climb (0x55018): the level test, then while lower than both
// 100 m and `altitude` (the lesson's) above the area's highest ground, a 20
// degree climb into slots 2 and 3; above both, the step goes on. From 2 s
// in, the instructor speaks up (clips 0x239E) at most every 10 s.
void climb(const CheckContext &c, CheckState &st, const Sample &s,
           int altitude);

// Type 41, the dive for speed (0x569B0): the bank into slot 1 (inverted
// with option 1), a 30 degree dive into slots 2 and 3, until the airspeed
// is past `mph`. With the nose up 2 s in, the instructor speaks up (clips
// 0x23A2) at most every 5 s.
void dive(const CheckContext &c, CheckState &st, int mph);

// Staying in the plane of a loop or a line (0x58420): the bank near level,
// the up axis's bearing against the reference near vertical, blended by
// the pitch. Into slot 1; above 90 the maneuver aborts (reason 3).
void planeCheck(const CheckContext &c, CheckState &st, const Sample &s,
                int value);

// Type 9, the start of the pull (0x57E60): the plane check, until the pitch
// has moved twice the tolerance from where the step started; then the loop
// starts there and the step advances.
void loopStart(const CheckContext &c, CheckState &st, const Sample &s,
               int value);

// Type 10, a checkpoint of a loop (0x57F60): the plane check, and the
// loop's roundness into slot 2: the normal acceleration against what a
// circle of the reference curvature needs at this speed, times 3, rounded
// up, within +-45. The reference is the curvature flown a radian into the
// loop (at least 1/200 m in lessons below 16). Checkpoint `checkpoint`
// (0..7) is passed at every 45 degrees of the loop, less twice the
// tolerance; skipping one aborts the maneuver (reason 7). Returns the
// checkpoint the step is at afterwards.
int loopCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint, int value);

// Type 11, the start of a roll (0x58C1C): the climb within 60 degrees
// (beyond, the maneuver aborts, reason 7) into slots 2 and 3, until the
// bank has moved three times the tolerance from where it started, rolling
// at more than 0.2 rad/s.
// Type 25, on a climbing or diving line (0x59174), is the same with the
// climb at `climb` degrees.
void rollStart(const CheckContext &c, CheckState &st, int climb = 0);

// Type 13, a roll's checkpoint (0x59120, 0x593D8): the climb, and from 65
// degrees into the roll a steady roll rate, (1 - rate / the rate then) *
// 16 within +-45, into slot 1. Checkpoint `checkpoint` (0..7) is passed at
// every 45 degrees of bank less the tolerance; skipping one or two is
// allowed. Rolling the wrong way faster than 0.05 rad/s shows the warning
// (slot 5, 13). Returns the checkpoint the step is at afterwards.
int rollCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint);
// Type 26, the same on a line at `climb` degrees (0x591B0).
int lineRollCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                       int checkpoint, int climb);

// Type 12, the point of a point roll (0x5903C): on once the roll goes on
// the same way past three times the tolerance. Rolling back past the
// tolerance shows the warning (slot 5, 13); more than 90 degrees aborts
// (reason 7).
void rollPoint(const CheckContext &c, CheckState &st);

// Type 15, holding inverted for `seconds` (0x525DC), and type 14, on a
// knife edge (0x52718): the climb and the bank (180, or the nearer of
// +-90) within the tolerance, held. A short hold (under 0.6 s) well off
// goes on with penalty points instead (15, 10); in a longer one, type 15
// rolled out of inverted aborts (reason 3) and type 14 more than nine
// tolerances off its bank (reason 7), and an aborted type 15 under a
// second goes on with 40 points.
void holdInverted(const CheckContext &c, CheckState &st, Penalties &p,
                  int32_t seconds);
void holdKnifeEdge(const CheckContext &c, CheckState &st, Penalties &p,
                   int32_t seconds);

// Type 24, a line at `angle` degrees, wings level or (option 1) inverted,
// held for `seconds` (0x52880): the nose's angle (in a bank of 45..135 the
// flight path's) into slot 2 and the bank into slot 1, both within 1.5
// tolerances; off by over 60 or 90 the maneuver aborts (reason 0, 3). To be
// held for 0.5 s or less, a line more than three (wider) tolerances off goes
// on too.
void line(const CheckContext &c, CheckState &st, int angle, int32_t seconds);

// The vertical lines and the hammerhead. On all of them slot 2 has the
// nose off the vertical, slot 3 the wings off the horizon, and slot 1 which
// way the aircraft's top faces against the reference track + `facing`.
//
// Type 16, up for `seconds`, on whether it was vertical or not (0x56674);
// sinking aborts (reason 7).
void verticalUp(const CheckContext &c, CheckState &st, const Sample &s,
                int facing, int32_t seconds);
// Type 17, down for `seconds` (0x56818); more than 60 degrees off aborts
// (reason 0), and so does climbing (reason 7).
void verticalDown(const CheckContext &c, CheckState &st, const Sample &s,
                  int facing, int32_t seconds);
// Type 22, up a hammerhead's line until the climb is under `climbRate` m/s
// (0x52DA4), checked as type 16.
void hammerheadUp(const CheckContext &c, CheckState &st, const Sample &s,
                  int climbRate, int facing);
// Type 21, the pivot (0x52DF4): over the top the nose off straight up, then
// between 45 and 135 degrees the bank off a knife edge (over 90 aborts,
// reason 3), then the nose off straight down; on once it is within 60
// degrees of straight down and faster than `mph`.
void hammerheadPivot(const CheckContext &c, CheckState &st, const Sample &s,
                     int mph, int facing);
// Type 23, down the line until faster than `mph` (0x529C8): the wings and
// the facing only.
void hammerheadDown(const CheckContext &c, CheckState &st, const Sample &s,
                    int mph, int facing);

// The spins. The wing counts as stalled with the nose over 22 degrees off
// the flight path (inverted 20), and the aircraft as spinning when its roll
// rate is over 0.14 rad/s too.
//
// Type 32, slowing to the stall (0x536DC): the level test, inverted (option
// 1) the bank and the climb; on once stalled below 80 mph (inverted 90).
void spinStall(const CheckContext &c, CheckState &st, const Sample &s);
// Type 34, the entry (0x53798): on once spinning. Entered on a track within
// two tolerances of due east it never is (a slip in the game: see the
// source).
void spinStart(const CheckContext &c, CheckState &st, const Sample &s,
               bool inverted);
// Type 35, the spin's checkpoint `checkpoint` (0..7; 0x53990), at every 45
// degrees of turn less the tolerance; skipping one or two is allowed. Not
// spinning for a second aborts (reason 7), except at the last. It judges
// nothing: no errors. Returns the checkpoint the step is at afterwards.
int spinCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint, bool inverted);
// Type 36, stopping the spin (0x54108): the facing into slot 1, on once it
// has stopped with the nose within 60 degrees of straight down. Falling at
// under 10 m/s aborts (reason 7).
void spinStop(const CheckContext &c, CheckState &st, const Sample &s,
              int facing);

// Type 30, the start of a snap roll (0x53138): nothing is judged; on once the
// bank is three tolerances from where the step began, rolling at more than
// 0.5 rad/s. `outside` (the option) pushes instead of pulling.
void snapStart(const CheckContext &c, CheckState &st, bool outside);
// Type 31, a snap roll's checkpoint `checkpoint` (0..7; 0x53260), at every
// 45 degrees of bank as in a roll (an outside snap's from inverted), up to
// two skipped. A wing that isn't stalled (the nose under 22 degrees off the
// flight path, outside 20) gives errors in slots 2 and 3; the climb, within
// 60 degrees of `climb` (beyond, reason 7), gives none. Returns the
// checkpoint the step is at afterwards.
int snapCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint, int climb, bool outside);

// The turns. A bank of 721 isn't judged.
constexpr int kAnyBank = 721;
// Type 27, rolling into a turn at `bank` degrees (0x589C0). The game takes
// the test the wrong way round (see the source): on after two frames off
// that bank, waiting while on it.
void turnBank(const CheckContext &c, CheckState &st, int bank);
// Type 28, the start of a turn (0x521B0): the climb and the bank off `bank`
// to the side it is on; on once the track is two tolerances off the
// reference and still turning away. Against the roll before it, a warning
// instead (slot 3, 40).
void turnStart(const CheckContext &c, CheckState &st, const Sample &s,
               int bank);
// Type 29, a turn's checkpoint `checkpoint` (0x523A8): the same checks, on
// at every 45 degrees of turn less the tolerance, none skipped. Turning
// back shows the warning. Returns the checkpoint the step is at afterwards.
int turnCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint, int bank);

// Type 20, the tail slide (0x52AC8), judged by the nose's angle from
// straight down: over 135 the wings and the facing going up, under 45 the
// same going down, between them the bank off level or inverted, the nearer.
// On once under 45 and sinking faster than `sink` m/s.
void tailSlide(const CheckContext &c, CheckState &st, const Sample &s, int sink,
               int facing);
// Type 37, the start of a roll on a vertical line (0x591D8): the line as
// type 16, and the roll as type 11 by the bearing of the aircraft's top.
void verticalRollStart(const CheckContext &c, CheckState &st, const Sample &s);
// Type 38, its checkpoint (0x59300): as a roll's on a line at 90 degrees.
int verticalRollCheckpoint(const CheckContext &c, CheckState &st,
                           const Sample &s, int checkpoint);
// Types 39 and 40, a rolling turn's start (0x58C5C) and checkpoints
// (0x58D5C): a turn's at any bank, and then the bank off four times the
// turn so far, a whole roll in 90 degrees.
void rollingTurnStart(const CheckContext &c, CheckState &st, const Sample &s);
int rollingTurnCheckpoint(const CheckContext &c, CheckState &st,
                          const Sample &s, int checkpoint);

// Type 8 (0x57D64): fly level for `seconds` as type 7, at under -`mph` (or,
// positive, over `mph`) within 1.5 tolerances.
void flyLevelAt(const CheckContext &c, CheckState &st, int mph,
                int32_t seconds);

// The level game. Type 5 (0x5F930) picks a heading, an airspeed and an
// altitude, and goes on once all three are held for 9 s: within 10 degrees,
// 19 mph and 99 ft.
void levelGame(const CheckContext &c, CheckState &st, const Sample &s);
// A target is held closer than this: degrees, mph, feet; and the 16.16 seconds
// it counts down from.
inline constexpr int kGameHeadingRange = 11, kGameSpeedRange = 20,
                     kGameAltitudeRange = 100;
inline constexpr int32_t kGameCount = 0xA0000;
// Type 6 (0x60180): its end, shown for 5 s; the score is always 100.
void levelGameOver(CheckState &st);
// Type 51 (0x54300): "Under construction!", for good.
void underConstruction(CheckState &st);

// The references a maneuver is judged against (0x564F0): the track, the
// altitude; the loop's curvature and the roll's rate cleared. Type 2, the
// begin step, sets them, and the interpreter does every frame while on
// step 0.
void begin(CheckState &st, const Sample &s);

// The debrief's exit check, each frame for its first 5 s (types 42-44,
// 0x58368; type 45, the heading alone, 0x530E0): the level test, slot 0
// showing 8, and the exit as the grade takes it, kept from the first frame:
// the altitude off the entry and the track off the reference + `param`.
// The grade, run every frame of it, shows its lines of text in slots 1-3
// (item 38; type 45: 1 and 3).
void exitCheck(const CheckContext &c, CheckState &st, const Sample &s,
               int param, bool headingOnly);

// One frame's accumulation (0x4D6A4): table 0 from slot 2, table 1 from
// slot 1, table 2 from slot 3.
void accumulate(Penalties &p, int step, const std::array<int32_t, 6> &slots);

// A step of the lesson's script as the interpreter reads it (the lesson
// object's tables; fuview::LessonSegment).
struct ScriptStep {
  int type = 0;
  int32_t param = 0;
  int32_t value = 0; // 16.16
  int option = 0;    // its low byte
};

// What a frame of the interpreter did.
struct Frame {
  enum class End {
    Running,     // on a step that waits
    Aborted,     // the maneuver failed (CheckState::abortReason)
    Over,        // past the script's last step
    Unsupported, // at a step type that isn't ported (and `other` wasn't)
  };
  End end = End::Running;
  std::vector<int> entered; // the steps entered, in order
  std::vector<int> said;    // the say steps that spoke
};

// A step type interpretFrame doesn't port, handled by its caller: runs the
// step (changing `st.step` when it is done) and returns whether it could.
using OtherStep = std::function<bool(CheckState &st, int step)>;

// A frame of the lesson's interpreter (0x545E0), after the manager has set
// the clock (CheckState::now) and the flight model's inputs: the panel
// cleared, the references set while on step 0, the tracking, the step's
// handler; when the step changed, the next one entered (0x54DE8) and run
// the same way, until one waits. The penalties' accumulate() comes after
// it, in the manager's frame.
Frame interpretFrame(const CheckContext &c, CheckState &st, Penalties &p,
                     const Sample &s, std::span<const ScriptStep> script,
                     const OtherStep &other = {});

} // namespace fuinstructor::fu1995
