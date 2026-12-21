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
// Covered so far: the steps of the loop (the start of the pull, type 9, and
// its checkpoints, type 10) and the level-flight test that type 7 and others
// use. Angles are whole degrees unless they say radians (16.16).

#include <array>
#include <cstdint>

namespace fuinstructor::fu1995 {

// One of the aircraft samples the lesson code keeps (0x11D80), 16.16 in
// world axes (x east, y north, z up). The lesson code sees nothing else of
// the aircraft.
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
// Radians (16.16) to whole degrees, as the game rounds them (towards minus
// infinity).
int degrees(int32_t radians);
// Into [-180, 180), in whole degrees and in 16.16 degrees.
int wrap180(int degrees);
int32_t wrap180Fixed(int32_t degrees);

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
  int32_t curvature = 0; // +0x53: the loop's reference curvature, 0 unset
  int32_t maxAngle = 0;  // +0x93: the loop angle reached
  int32_t loopStart = 0; // +0x9B: the loop angle the pull started from
  int32_t now = 0;       // +0x3B: the lesson's clock, 16.16 s
  int32_t started = 0;   // +0x37: when the step (or its hold) started
  std::array<int32_t, 6> slots{}; // the panel's error slots (+0x642 of it)
};

// The lesson's settings the checks use.
struct CheckContext {
  int lesson = 0;    // the manager's +0x190
  int tolerance = 8; // degrees, the manager's +0x1B33
};

// The tracking every frame (0x56344): bank, climb, pitch, off-track.
void track(CheckState &st, const Sample &s);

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

// The level-flight test (0x56294): the climb angle off `target` degrees,
// split by the bank into slot 2 (cos) and slot 3 (-sin), both doubled; the
// bank into slot 1. Level when both are within the tolerance.
bool levelTest(const CheckContext &c, CheckState &st, int target = 0);

// The penalty tables of the steps, as the manager keeps them (16.16).
struct Penalties {
  std::array<std::array<int32_t, 64>, 3> tables{}; // +0x1823, +0x1923, +0x1A23
  int32_t count = 0; // +0x1B23: the current step's frames so far
};
// One frame's accumulation (0x4D6A4): table 0 from slot 2, table 1 from
// slot 1, table 2 from slot 3.
void accumulate(Penalties &p, int step, const std::array<int32_t, 6> &slots);

} // namespace fuinstructor::fu1995
