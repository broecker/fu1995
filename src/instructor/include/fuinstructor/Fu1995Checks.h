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
// Covered so far: the climb (type 4) and the dive for speed (41); the loop
// (the start of the pull, 9, and its checkpoints, 10); rolls (the start,
// 11, the checkpoints, 13, the point of a point roll, 12, and the holds,
// inverted, 15, and on a knife edge, 14); fly level (7) and the
// level-flight test it and others use. Angles are whole degrees unless they
// say radians (16.16).

#include <array>
#include <cstdint>

namespace fuinstructor::fu1995 {

// One of the aircraft samples the lesson code keeps (0x11D80), 16.16 in
// world axes (x east, y north, z up).
struct Sample {
  int32_t time = 0;                      // +0x00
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
  int entryPitch = 0;    // +0x7F: the pitch the step started with
  int entryBank = 0;     // +0x8B: the bank the step started with
  int32_t curvature = 0; // +0x53: the loop's reference curvature, 0 unset
  int32_t maxAngle = 0;  // +0x93: the loop angle reached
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
  int32_t referenceRate = 0;      // +0x5B: the roll rate to keep
  std::array<int32_t, 6> slots{}; // the panel's error slots (+0x642 of it)
  // What the panel's slots show (+0x5D0 of it), -1 nothing: slot 0 what
  // the step checks, 5 a warning (13, rolling the wrong way).
  std::array<int32_t, 6> items{-1, -1, -1, -1, -1, -1};
  // What each step showed, by slot (the manager's +0x1223): the last item
  // each slot showed during the step, -1 none.
  Reports reports = noReports();
  int32_t lastRemark = 0; // +0x3F: when the instructor last spoke up in
                          // this step, 0 not yet
  // Set each frame from the flight model (see above).
  int32_t rollRate = 0; // radians a second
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
void enterStep(CheckState &st, Penalties &p);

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
void rollStart(const CheckContext &c, CheckState &st);

// Type 13, a roll's checkpoint (0x59120, 0x593D8): the climb, and from 65
// degrees into the roll a steady roll rate, (1 - rate / the rate then) *
// 16 within +-45, into slot 1. Checkpoint `checkpoint` (0..7) is passed at
// every 45 degrees of bank less the tolerance; skipping one or two is
// allowed. Rolling the wrong way faster than 0.05 rad/s shows the warning
// (slot 5, 13). Returns the checkpoint the step is at afterwards.
int rollCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint);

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

// One frame's accumulation (0x4D6A4): table 0 from slot 2, table 1 from
// slot 1, table 2 from slot 3.
void accumulate(Penalties &p, int step, const std::array<int32_t, 6> &slots);

} // namespace fuinstructor::fu1995
