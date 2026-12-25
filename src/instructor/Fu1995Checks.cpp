#include "fuinstructor/Fu1995Checks.h"

#include <cmath>

#include "fufixed/FixMath.h"
#include "fufixed/Fixed16.h"

namespace fuinstructor::fu1995 {
namespace {

namespace lg = fufixed::lg;
using fufixed::fixDiv;
using fufixed::fixMul;

constexpr int32_t kPi = 0x3243F, kTwoPi = 0x6487E, kHalfPi = 0x1921F;
constexpr int32_t kDegrees180 = 0xB40000;

int32_t add(int32_t a, int32_t b) {
  return static_cast<int32_t>(static_cast<uint32_t>(a) +
                              static_cast<uint32_t>(b));
}
int32_t sub(int32_t a, int32_t b) {
  return static_cast<int32_t>(static_cast<uint32_t>(a) -
                              static_cast<uint32_t>(b));
}
int32_t neg(int32_t a) { return sub(0, a); }
int32_t magnitude(int32_t a) { return a < 0 ? neg(a) : a; }
int32_t shl16(int32_t a) {
  return static_cast<int32_t>(static_cast<uint32_t>(a) << 16);
}

// An angle (0x10000 a turn) in radians: sign-extended, times 2 pi
// (0x54360; 0x11F38 and 0x11EBC inline).
int32_t radians(int32_t angle) {
  return fixMul(lg::signedAngle(angle), kTwoPi);
}

// Into (-pi, pi], as 0x11F38 and 0x11EBC leave their angles.
int32_t wrapPi(int32_t r) {
  if (r < -kPi) r = add(r, kTwoPi);
  if (r > kPi) r = sub(r, kTwoPi);
  return r;
}

// a / b in whole units as the checks count them: towards minus infinity,
// then one up for a negative a (0x587EF, 0x57C14, 0x59B94).
int ratio(int32_t a, int32_t b) {
  const int32_t q = fixDiv(a, b) >> 16;
  return a >= 0 ? q : q + 1;
}

// The x87 sums the checkpoints are made of: extended precision, truncated
// (0x9399C), with the game's pi of 3.14159.
int32_t chop(long double v) { return static_cast<int32_t>(std::trunc(v)); }
constexpr double kX87Pi = 3.14159;

// The abort (0x54DC0): the step becomes 0x40 and the reason (0..8) is kept.
void abort(CheckState &st, int reason) {
  if (reason < 0 || reason > 8) reason = 0;
  st.step = 0x40;
  st.abortReason = reason;
}

// A report to the instructor's panel (0x54D70, 0x54DA0; 0x4D928, 0x4D978,
// 0x2D480): the slot shows the item, and the step's record keeps it.
void report(CheckState &st, int slot, int item) {
  if (item > -2 && item < 41) st.items[slot] = item;
  if (st.step >= 0 && st.step < 64 && item > 0)
    st.reports[slot][st.step] = item;
}

// A line of text the check makes itself, in a slot (0x54D88, 0x54DB0;
// 0x4D9B4, 0x4D9F4): item 38, kept in the step's record too.
void showText(CheckState &st, int slot) {
  st.items[slot] = 38;
  if (st.step >= 0 && st.step < 64) st.reports[slot][st.step] = 38;
}

// The instructor speaking up (0x18AA8, one of `clips` and the next two), at
// most every `every` seconds (16.16). False if the voice is busy.
bool speakUp(CheckState &st, int clips, int32_t every) {
  if (st.voiceBusy) return false;
  if (sub(st.now, st.lastRemark) > every || st.lastRemark == 0) {
    st.remark = clips;
    st.lastRemark = st.now;
  }
  return true;
}

// The loop angle in [0, 2 pi) (0x554E4).
int32_t loopAngleTurn(const Sample &s) {
  const int32_t a = loopAngle(s);
  return a < 0 ? add(a, kTwoPi) : a;
}

// The panel's errors (0x2DF48 through 0x544DC).
void setSlot(CheckState &st, int slot, int32_t value) {
  st.slots[slot] = value;
}

// Slot 1 and its abort (0x588DC, 0x5886C).
void planeError(CheckState &st, int error) {
  if (magnitude(error) > 90) abort(st, 3);
  setSlot(st, 1, error);
}

// The bank off `target` into slot 1, in tolerances (0x58940, 0x587EF);
// with `abortBeyond90`, off by more than 90 aborts (reason 3) first
// (0x586B0, 0x58AE0).
int bankCheck(CheckState &st, int tolerance, int target, bool abortBeyond90) {
  const int d = wrap180(static_cast<int>(sub(st.bank, target)));
  if (abortBeyond90 && magnitude(d) > 90) abort(st, 3);
  setSlot(st, 1, d);
  return ratio(shl16(d), shl16(tolerance));
}

// The climb off `target`, split by the bank into slots 2 and 3, in
// tolerances (0x59B94); with `abortBeyond60`, off by more than 60 aborts
// (reason 7) first (0x59910).
int climbCheck(const CheckContext &c, CheckState &st, int tolerance, int target,
               bool abortBeyond60) {
  // The bank as an angle (degrees * 0x477, then turns * 0x28BE).
  const int32_t turns = fixMul(fixMul(shl16(st.bank), 0x477), 0x28BE);
  const int32_t sine = lg::sinRaw(static_cast<uint16_t>(turns));
  const int32_t cosine = lg::cosRaw(static_cast<uint16_t>(turns));
  if (magnitude(wrap180(target)) > 90) target = 180 - target;
  int e = wrap180(static_cast<int>(sub(st.climb, target)));
  if (abortBeyond60 && magnitude(e) > 60) abort(st, 7);
  if (e > 45)
    e = 45;
  else if (e < -45)
    e = -45;
  const int32_t error = shl16(e);
  const int32_t pitchShare = fixMul(cosine, error) >> 16;
  setSlot(st, 2, pitchShare);
  const int32_t rudderShare = neg(fixMul(sine, error) >> 16);
  setSlot(st, 3, rudderShare);
  const int result = ratio(error, shl16(tolerance));
  // Slot 2 again (0x57C14; 0x57B58, which aborts above 60, reason 0).
  if (abortBeyond60 && magnitude(pitchShare) > 60) abort(st, 0);
  setSlot(st, 2, pitchShare);
  // Lessons after 4 in a steep bank (45..135) put the climb angle itself
  // into slot 3 (0x57C84), which the next line overwrites.
  (void)c;
  setSlot(st, 3, rudderShare);
  return result;
}

// A step's entry in a table as the game lays the tables out, one after the
// other with the count behind them: step 0x40 (an aborted maneuver's)
// reaches into the next table's step 0, and past the last into the count.
// Further is beyond what is ported.
int32_t *entry(Penalties &p, int table, int step) {
  const int flat = 64 * table + step;
  if (step < 0 || flat > 192) return nullptr;
  if (flat == 192) return &p.count;
  return &p.tables[flat / 64][flat % 64];
}

// Penalty points straight into the step's three tables (0x55F2C).
void note(CheckState &st, Penalties &p, int points) {
  for (int k = 0; k < 3; ++k)
    if (int32_t *t = entry(p, k, st.step)) *t = add(*t, shl16(points));
}

// The x87's sign(v) * k * 65536, truncated (0x58FFA, 0x5954B).
int32_t signedConstant(int32_t v, double k) {
  const int sign = v > 0 ? 1 : v < 0 ? -1 : 0;
  return chop(static_cast<long double>(sign) * k * 65536.0);
}

// A roll under way (0x58EE8): the reference rate is the current one until
// the bank has moved three tolerances from `start`, rolling faster than
// 0.2; then the roll is on, its direction kept.
void rollProgress(const CheckContext &c, CheckState &st, int start, int bank) {
  report(st, 0, 9);
  st.referenceRate = st.rollRate;
  const int32_t moved = magnitude(wrap180Fixed(sub(shl16(start), shl16(bank))));
  if (shl16(3 * c.tolerance) < moved && magnitude(st.referenceRate) > 0x3333) {
    ++st.step;
    const int32_t r = fixMul(st.rollRate, 0x2000000) >> 16;
    st.rollStartRate = st.rollSign = r;
    if (magnitude(st.referenceRate) < 0x560)
      st.referenceRate = signedConstant(st.referenceRate, 0.021);
    st.rollCapture = start == -1 ? 0 : start;
  }
}

// The compass bearing of a horizontal vector, degrees in 16.16 (inline
// everywhere: 0x94194, 0x54360).
int32_t bearing(int32_t east, int32_t north) {
  const int32_t r = radians(static_cast<uint16_t>(lg::atan2Angle(east, north)));
  return fixDiv(fixMul(r, kDegrees180), kPi);
}

// The angle of a vector above the horizon, degrees in 16.16 (0x82D68; with
// the nose inline in 0x52DF4).
int32_t elevation(const std::array<int32_t, 3> &v) {
  const int32_t horizontal =
      lg::sqrtRaw(add(fixMul(v[0], v[0]), fixMul(v[1], v[1])));
  return fixDiv(fixMul(radians(lg::atan2Angle(v[2], horizontal)), kDegrees180),
                kPi);
}

int32_t dot(const std::array<int32_t, 3> &a, const std::array<int32_t, 3> &b) {
  return add(add(fixMul(a[0], b[0]), fixMul(a[1], b[1])), fixMul(a[2], b[2]));
}

std::array<int32_t, 3> forward(const Sample &s) {
  return {neg(s.aft[0]), neg(s.aft[1]), neg(s.aft[2])};
}

// The nose off its angle in a loop (`+0x12`) into slot 2, in tolerances
// (0x57AAC); with `abortBeyond60`, off by more than 60 aborts (reason 0)
// first (0x579C4).
int pitchCheck(CheckState &st, int tolerance, int target, bool abortBeyond60) {
  const int e = wrap180(static_cast<int>(sub(st.pitch, target)));
  if (abortBeyond60 && magnitude(e) > 60) abort(st, 0);
  setSlot(st, 2, e);
  return ratio(shl16(e), shl16(tolerance));
}

// The wings off the horizon into slot 3, in tolerances (0x5A130, 0x59FAC).
int wingsCheck(CheckState &st, const Sample &s, int tolerance) {
  int e = elevation(s.right) >> 16;
  if (st.pitch > 0) e = -e;
  setSlot(st, 3, e);
  return ratio(shl16(e), shl16(tolerance));
}

// Which way the aircraft's top faces on a vertical line, against the
// compass bearing `target` into slot 1: going up (0x5891C), and going down,
// where it faces the other way (0x58938).
void facingUp(CheckState &st, const Sample &s, int target) {
  setSlot(st, 1, wrap180(target - (bearing(s.up[0], s.up[1]) >> 16)));
}
void facingDown(CheckState &st, const Sample &s, int target) {
  setSlot(st, 1, wrap180((bearing(s.up[0], s.up[1]) >> 16) - (target + 180)));
}

// The angle between the flight path and the nose, whole degrees (0x82E8C):
// the stall's measure in the spins.
int angleOffPath(const Sample &s) {
  const std::array<int32_t, 3> nose = forward(s);
  const int32_t speed = lg::sqrtRaw(dot(s.velocity, s.velocity));
  const int32_t length = lg::sqrtRaw(dot(nose, nose));
  const int32_t cosine = fixDiv(fixDiv(dot(s.velocity, nose), speed), length);
  return fixDiv(fixMul(radians(lg::acosAngle(cosine)), kDegrees180), kPi) >> 16;
}

// Half as much again as the tolerance.
int wideTolerance(const CheckContext &c) { return 3 * c.tolerance / 2; }

// Rotating (a spin's yaw or roll) faster than this, radians a second.
constexpr int32_t kSpinning = 0x23D7; // 0.14

// The x87 sums the roll's checkpoints are made of (0x596D7).
int32_t rollMark(int k, int32_t tolerance) {
  return sub(chop(static_cast<long double>(2 * k) * kX87Pi * 0.125 * 65536.0),
             tolerance);
}
// The tolerance in radians for them, with 0x32438 for pi here.
int32_t rollTolerance(const CheckContext &c) {
  return fixDiv(fixMul(shl16(c.tolerance), 0x32438), kDegrees180);
}

// A roll's checkpoint (0x593D8), `bank` the angle rolled to, in radians.
int rollCheckpointAt(const CheckContext &c, CheckState &st, int checkpoint,
                     int climb, int32_t bank);

// The nose off straight down, 0..180 whole degrees (0x52DF4, 0x52AC8).
int noseFromDown(const Sample &s) {
  return magnitude(wrap180Fixed(add(elevation(forward(s)), 0x5A0000))) >> 16;
}

// The C library's rand() (0x93081).
int nextRandom(CheckState &st) {
  st.random = st.random * 0x41C64E6D + 0x3039;
  return static_cast<int>(st.random >> 16 & 0x7FFF);
}

} // namespace

int32_t loopAngle(const Sample &s) {
  return wrapPi(radians(lg::atan2Angle(neg(s.aft[2]), s.up[2])));
}

int32_t climbAngle(const Sample &s) {
  const int32_t horizontal = lg::vectorLength(s.velocity[0], s.velocity[1], 0);
  return wrapPi(radians(lg::atan2Angle(s.velocity[2], horizontal)));
}

int degrees(int32_t r) { return fixDiv(fixMul(r, kDegrees180), kPi) >> 16; }

int bankDegrees(const Sample &s) {
  int32_t r =
      sub(radians(static_cast<uint16_t>(lg::atan2Angle(s.up[2], s.right[2]))),
          kHalfPi);
  if (r < -kPi) r = add(r, kTwoPi);
  return fixDiv(fixMul(r, kDegrees180), kPi) >> 16;
}

int32_t trackBearing(const Sample &s) {
  return bearing(s.velocity[0], s.velocity[1]);
}

int wrap180(int d) {
  while (d < -180) d += 360;
  while (d >= 180) d -= 360;
  return d;
}

int32_t wrap180Fixed(int32_t d) {
  while (d < -kDegrees180) d = add(d, 0x1680000);
  while (d >= kDegrees180) d = sub(d, 0x1680000);
  return d;
}

void track(CheckState &st, const Sample &s) {
  st.pitch = degrees(loopAngle(s));
  st.climb = degrees(climbAngle(s));
  st.bank = bankDegrees(s);
  st.offTrack = wrap180Fixed(sub(shl16(st.heading), trackBearing(s))) >> 16;
}

void planeCheck(const CheckContext &, CheckState &st, const Sample &s,
                int value) {
  const int reference = value + st.heading;
  const int p = st.pitch;
  const int upBearing = bearing(s.up[0], s.up[1]) >> 16;
  // 1 with the nose level, 0 straight up or down.
  int32_t w = fixDiv(shl16(magnitude(magnitude(p) - 90)), 0x5A0000);
  int headingError;
  if (w < 0xE666) {
    headingError = p < 0 ? wrap180(upBearing - 180 - reference)
                         : wrap180(reference - upBearing);
  } else {
    w = 0x10000;
    headingError = 0;
  }
  int bankError;
  if (w > 0x1999) {
    bankError = magnitude(p) < 90 ? wrap180(st.bank) : wrap180(st.bank - 180);
  } else {
    bankError = 0;
    w = 0;
  }
  const int32_t blend = add(fixMul(shl16(headingError), sub(0x10000, w)),
                            fixMul(shl16(bankError), w));
  planeError(st, blend >> 16);
}

void loopStart(const CheckContext &c, CheckState &st, const Sample &s,
               int value) {
  planeCheck(c, st, s, value); // an abort here doesn't stop the rest
  report(st, 0, st.option == 1 ? 37 : 36);
  // (Here 0x55404 also sets +0x93 to 1/r from the last two samples, when
  // under 500, and the checkpoints keep the larger of it and the loop's
  // angle in it; nothing decides on it (its only uses: 0x54F63, 0x57EBF,
  // 0x57F79, 0x58263), so it isn't ported.)
  const int32_t moved =
      magnitude(wrap180Fixed(sub(shl16(st.entryPitch), shl16(st.pitch))));
  if (static_cast<int32_t>(static_cast<uint32_t>(c.tolerance) << 17) <= moved) {
    ++st.step;
    st.loopStart = fixDiv(fixMul(shl16(st.entryPitch), kPi), kDegrees180);
    st.started = st.now;
    report(st, 4, -1);
    setSlot(st, 4, 0);
    st.curvature = 0;
  }
}

int loopCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint, int value) {
  int32_t angle = loopAngleTurn(s);
  if (st.maxAngle <= 0) st.maxAngle = angle;
  planeCheck(c, st, s, value); // an abort here doesn't stop the rest
  report(st, 0, 12);

  // Speed along the nose, and the acceleration along the up axis.
  const std::array<int32_t, 3> forward = {neg(s.aft[0]), neg(s.aft[1]),
                                          neg(s.aft[2])};
  const int32_t speed = add(fixMul(forward[2], s.velocity[2]),
                            add(fixMul(forward[0], s.velocity[0]),
                                fixMul(forward[1], s.velocity[1])));
  const int32_t normal = add(add(fixMul(s.acceleration[0], s.up[0]),
                                 fixMul(s.acceleration[1], s.up[1])),
                             fixMul(s.acceleration[2], s.up[2]));
  const int32_t speed2 = fixMul(speed, speed);
  int32_t curvature = fixDiv(normal, speed2);
  if (st.option == 1) curvature = neg(curvature);
  int32_t reference = st.curvature == 0 ? curvature : st.curvature;
  if (c.lesson < 16 && reference < 0x147) reference = 0x147; // 200 m
  int32_t expected = fixMul(fixMul(speed, speed), reference);
  if (st.option == 1) expected = neg(expected);
  const int32_t off = fixMul(fixMul(sub(normal, expected), 0x18000), 0x20000);
  int error = neg(neg(off) >> 16); // rounded up
  // The reference: the curvature flown a radian into the loop.
  if (st.curvature == 0) {
    int32_t d = sub(angle, st.loopStart);
    while (d < -kPi) d = add(d, kTwoPi);
    while (d >= kPi) d = sub(d, kTwoPi);
    if (magnitude(d) > 0x10000) st.curvature = curvature;
  }
  if (error > 45)
    error = 45;
  else if (error < -45)
    error = -45;
  setSlot(st, 2, error);

  // The checkpoints.
  const int32_t tolerance =
      chop(static_cast<long double>(c.tolerance) * kX87Pi / 180.0 * 65536.0);
  if (st.option == 1) {
    int32_t a = sub(kPi, angle);
    while (0 > a) a = add(a, kTwoPi);
    while (kTwoPi <= a) a = sub(a, kTwoPi);
    angle = a;
  }
  if (angle > st.maxAngle) st.maxAngle = angle;
  int32_t slack = fixMul(tolerance, 0x20000);
  if (checkpoint == 3) slack = fixMul(slack, 0x18000);
  auto at = [&](int k) {
    return sub(
        chop(static_cast<long double>((k + 1) * 2) * kX87Pi * 0.125 * 65536.0),
        slack);
  };
  if (angle > at(checkpoint)) {
    if (angle < at(checkpoint + 1)) {
      ++st.step;
      ++checkpoint;
    } else if (angle < 0x60000) {
      for (int k = 1; k < 6; ++k) st.slots[k] = 0; // 0x553D4
      abort(st, 7);
    }
  }
  return checkpoint;
}

bool levelTest(const CheckContext &c, CheckState &st, int target) {
  setSlot(st, 3, 0);
  const bool climbOk = climbCheck(c, st, c.tolerance, target, false) == 0;
  setSlot(st, 2, add(st.slots[2], st.slots[2]));
  setSlot(st, 3, add(st.slots[3], st.slots[3]));
  const bool level = bankCheck(st, c.tolerance, 0, false) == 0 && climbOk;
  report(st, 0, level ? 4 : 3);
  return level;
}

void flyLevel(const CheckContext &c, CheckState &st, int32_t seconds) {
  st.level = levelTest(c, st);
  if (st.level && !st.wasLevel) st.started = st.now;
  if (!st.level && sub(st.now, st.started) > 0x40000 &&
      speakUp(st, 0x239A, 0xC0000) && seconds < 0x8000)
    ++st.step;
  const int32_t held = sub(st.now, st.started);
  st.wasLevel = st.level;
  if (st.level && held > seconds) {
    ++st.step;
    st.started = st.now;
  }
}

void accumulate(Penalties &p, int step, const std::array<int32_t, 6> &slots) {
  p.count = add(p.count, 1);
  const int32_t errors[3] = {shl16(magnitude(slots[2])),
                             shl16(magnitude(slots[1])),
                             shl16(magnitude(slots[3]))};
  for (int k = 0; k < 3; ++k) {
    int32_t *t = entry(p, k, step); // after an abort, past the table
    if (!t) continue;
    const int32_t n = shl16(p.count);
    const int32_t e = errors[k] <= 0x30000 ? 0 : errors[k];
    *t = add(*t, fixDiv(sub(e, *t), n));
  }
}

int32_t rollBank(const Sample &s) {
  int32_t a =
      sub(radians(static_cast<uint16_t>(lg::atan2Angle(s.up[2], s.right[2]))),
          kHalfPi);
  if (a < -kPi) a = add(a, kTwoPi);
  if (a < 0) a = add(a, kTwoPi);
  return a;
}

int32_t rollRate(const std::array<int32_t, 4> &q,
                 const std::array<int32_t, 4> &qRate) {
  const int32_t sum =
      sub(sub(add(fixMul(q[0], qRate[1]), fixMul(q[3], qRate[2])),
              fixMul(q[2], qRate[3])),
          fixMul(q[1], qRate[0]));
  return neg(fixMul(0x20000, sum));
}

int32_t airspeedMph(int32_t metresPerSecond) {
  return fixMul(metresPerSecond, 0x23B64);
}

void SampleHistory::add(const Sample &s) {
  if (next == 0) {
    entries[0] = entries[7];
    next = 1;
  }
  entries[next] = {s.time, s.aft};
  next = next == 7 ? 0 : next + 1;
}

int32_t SampleHistory::turnRate() const {
  int32_t sum = 0, time = 0;
  int32_t largest = static_cast<int32_t>(0x83000000), smallest = 0x7D000000;
  int n = 0;
  auto pair = [&](int i) { // from the entry before to this one (0x65CEC)
    const auto &a = entries[i - 1].aft, &b = entries[i].aft;
    const int32_t turned =
        wrap180Fixed(sub(bearing(a[0], a[1]), bearing(b[0], b[1])));
    const int32_t r = wrapPi(fixDiv(fixMul(turned, kPi), kDegrees180));
    if (r > largest) largest = r;
    if (r < smallest) smallest = r;
    sum = sum + r;
    time = time + entries[i].time;
    ++n;
  };
  for (int i = next + 1; i < 8; ++i) pair(i);
  for (int i = 1; i < next; ++i) pair(i);
  const int32_t scale = fixDiv(shl16(n), shl16(n - 2));
  return fixDiv(fixMul(sub(sub(sum, largest), smallest), scale), time);
}

void begin(CheckState &st, const Sample &s) {
  st.heading = trackBearing(s) >> 16;
  st.entryAltitude = s.position[2] >> 16;
  st.curvature = 0;
  st.referenceRate = 0;
}

void exitCheck(const CheckContext &c, CheckState &st, const Sample &s,
               int param, bool headingOnly) {
  levelTest(c, st);
  report(st, 0, 8);
  if (!headingOnly && st.exitAltitude == CheckState::kUnset)
    st.exitAltitude = (s.position[2] >> 16) - st.entryAltitude;
  if (st.exitHeading == CheckState::kUnset)
    st.exitHeading = wrap180(st.offTrack - param);
  // The grade (0x4F2A8; 0x4F09C) runs every frame of it, and puts its lines
  // of text in slots 2, 3 and 1 (type 45: 3 and 1; the manager's method
  // +0xC, 0x4D9F4).
  for (int slot : {2, 3, 1}) {
    if (headingOnly && slot == 2) continue;
    showText(st, slot);
  }
}

void clearPanel(CheckState &st) {
  st.items.fill(-1);
  for (int k = 1; k < 6; ++k) st.slots[k] = 0;
}

void enterStep(CheckState &st, Penalties &p, const Sample &s) {
  st.entryPitch = st.pitch;
  st.entryBank = st.bank;
  st.entryTrack = trackBearing(s) >> 16;
  st.rollStartBank = 0;
  st.maxAngle = 0;
  st.started = st.now;
  st.wasLevel = false;
  st.lastRemark = 0;
  clearPanel(st);
  p.count = 0;
}

void climb(const CheckContext &c, CheckState &st, const Sample &s,
           int altitude) {
  levelTest(c, st);
  if (sub(st.now, st.started) > 0x20000) speakUp(st, 0x239E, 0xA0000);
  report(st, 0, 17);
  const int z = s.position[2] >> 16;
  if (z < c.highestGround + 100 || z < altitude + c.highestGround) {
    climbCheck(c, st, c.tolerance, 20, false);
    return;
  }
  ++st.step;
}

void dive(const CheckContext &c, CheckState &st, int mph) {
  bankCheck(st, c.tolerance, st.option ? 180 : 0, false);
  climbCheck(c, st, c.tolerance, -30, false);
  if (st.climb >= 0 && sub(st.now, st.started) > 0x20000)
    speakUp(st, 0x23A2, 0x50000);
  report(st, 0, 26);
  if (st.step != 0x40 && (st.airspeed >> 16) > mph) ++st.step;
}

void rollStart(const CheckContext &c, CheckState &st, int climb) {
  if (st.rollStartBank == 0) st.rollStartBank = st.bank;
  climbCheck(c, st, c.tolerance, climb, true);
  rollProgress(c, st, st.rollStartBank, st.bank);
}

int rollCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint) {
  if (climbCheck(c, st, c.tolerance, 0, true) > 6) {
    abort(st, 0);
    return 0;
  }
  return lineRollCheckpoint(c, st, s, checkpoint, 0);
}

int lineRollCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                       int checkpoint, int climb) {
  return rollCheckpointAt(c, st, checkpoint, climb, rollBank(s));
}

namespace {
int rollCheckpointAt(const CheckContext &c, CheckState &st, int checkpoint,
                     int climb, int32_t bank) {
  // 0x593D8: the climb, a roll the wrong way, then the rate.
  report(st, 0, 11);
  climbCheck(c, st, c.tolerance, climb, true);
  if (fixDiv(st.rollRate, shl16(st.rollStartRate)) < 0 &&
      magnitude(st.rollRate) > 0xCCC)
    report(st, 5, 13);
  if (st.rollCapture != -1) {
    const int32_t b = fixDiv(fixMul(bank, kDegrees180), kPi);
    const int32_t past = magnitude(wrap180Fixed(sub(shl16(st.rollCapture), b)));
    if (past > 0x410000) { // 65 degrees: the rate to keep from now on
      st.referenceRate = st.rollRate;
      if (magnitude(st.rollRate) < 0x106)
        st.referenceRate = signedConstant(st.referenceRate, 0.004);
      st.rollCapture = -1;
    }
  } else {
    const int32_t e = fixDiv(st.rollRate, st.referenceRate);
    int32_t error = fixMul(sub(0x10000, e), 0x100000);
    if (error > 0x2D0000)
      error = 0x2D0000;
    else if (error < -0x2D0000)
      error = -0x2D0000;
    setSlot(st, 1, error >> 16);
    if (st.referenceRate > 0) error = neg(error);
    setSlot(st, 1, error >> 16);
  }
  if (st.rollSign < 0) bank = sub(kTwoPi, bank);
  const int32_t tolerance = rollTolerance(c);
  if (bank > rollMark(checkpoint + 1, tolerance)) {
    for (int skip = 1; skip <= 3; ++skip)
      if (bank < rollMark(checkpoint + 1 + skip, tolerance)) {
        st.step += skip;
        return checkpoint + skip;
      }
  } else if (checkpoint >= 5 && bank < 0x18000) {
    ++st.step; // round past 360 degrees
  }
  return checkpoint;
}
} // namespace

void rollPoint(const CheckContext &c, CheckState &st) {
  const int entry = st.entryBank;
  const int32_t q = fixDiv(shl16(st.rollStartRate), st.rollRate);
  if (q < 0) { // rolling back
    const int32_t back =
        magnitude(wrap180Fixed(sub(shl16(entry), shl16(st.bank))));
    if (shl16(c.tolerance) < back) {
      report(st, 5, 13);
      if (back > 0x5A0000) abort(st, 7);
      return;
    }
  }
  rollProgress(c, st, entry, st.bank);
}

void holdInverted(const CheckContext &c, CheckState &st, Penalties &p,
                  int32_t seconds) {
  const int before = st.step;
  const int climbOff = climbCheck(c, st, c.tolerance, 0, true);
  st.level = climbOff == 0;
  const int bankOff = bankCheck(st, c.tolerance, 180, true);
  st.level = st.level && bankOff == 0;
  if (st.level && !st.wasLevel) st.started = st.now;
  st.wasLevel = st.level;
  const int32_t held = sub(st.now, st.started);
  report(st, 0, st.level ? 14 : 13);
  if (st.level && held > seconds) {
    ++st.step;
  } else if (seconds < 0x9999) {
    if (magnitude(bankOff) > 3 || magnitude(climbOff) > 3) {
      note(st, p, 15);
      ++st.step;
    }
  } else if (magnitude(st.bank) <= 90) {
    abort(st, 3);
  }
  if (st.step == 0x40 && seconds < 0x10000) {
    note(st, p, 40);
    st.step = before + 1;
  }
}

void holdKnifeEdge(const CheckContext &c, CheckState &st, Penalties &p,
                   int32_t seconds) {
  const int side =
      magnitude(wrap180Fixed(sub(0x5A0000, shl16(st.bank)))) < 0x5A0000 ? 90
                                                                        : -90;
  const int bankOff = bankCheck(st, c.tolerance, side, true);
  st.level = bankOff == 0;
  const int climbOff = climbCheck(c, st, wideTolerance(c), 0, true);
  const bool wasLevel = st.wasLevel;
  st.level = climbOff == 0 && st.level;
  if (!wasLevel && st.level) st.started = st.now;
  report(st, 0, st.level ? 5 : 6);
  if (st.level && sub(st.now, st.started) > seconds) {
    ++st.step;
  } else if (seconds < 0x9999) {
    if (magnitude(bankOff) > 3 || magnitude(climbOff) > 3) {
      note(st, p, 10);
      ++st.step;
    }
  } else if (magnitude(bankOff) > 9) {
    abort(st, 7);
  }
  st.wasLevel = st.level;
}

void line(const CheckContext &c, CheckState &st, int angle, int32_t seconds) {
  const int tolerance = wideTolerance(c);
  const bool inverted = st.option == 1;
  const int target = inverted ? wrap180(180 - angle) : angle;
  // The nose, or in a steep bank the flight path (0x59B20).
  const int bank = magnitude(st.bank);
  const int off = bank < 45 || bank > 135
                      ? pitchCheck(st, tolerance, target, true)
                      : climbCheck(c, st, tolerance, target, true);
  const int bankOff = bankCheck(st, tolerance, inverted ? 180 : 0, true);
  st.level = off == 0 && bankOff == 0;
  report(st, 0, st.level ? 30 : 29);
  if (st.wasLevel && st.level) {
    if (sub(st.now, st.started) > seconds) ++st.step;
  } else {
    st.started = st.now;
    if (seconds <= 0x8000 && magnitude(off) > 3) ++st.step;
  }
  st.wasLevel = st.level;
}

void verticalUp(const CheckContext &c, CheckState &st, const Sample &s,
                int facing, int32_t seconds) {
  st.level = pitchCheck(st, c.tolerance, 90, false) == 0;
  st.level = wingsCheck(st, s, c.tolerance) == 0 && st.level;
  if (facing != 721) facingUp(st, s, facing + st.heading);
  if (sub(st.now, st.started) > seconds) ++st.step;
  st.wasLevel = st.level;
  report(st, 0, st.level ? 18 : 28);
  if (s.velocity[2] < 0) abort(st, 7);
}

void verticalDown(const CheckContext &c, CheckState &st, const Sample &s,
                  int facing, int32_t seconds) {
  report(st, 0, 19);
  st.level = pitchCheck(st, c.tolerance, -90, true) == 0;
  st.level = wingsCheck(st, s, c.tolerance) == 0 && st.level;
  if (facing != 721) facingDown(st, s, facing + st.heading);
  if (sub(st.now, st.started) > seconds) ++st.step;
  st.wasLevel = st.level;
  if (s.velocity[2] > 0) abort(st, 7);
}

void hammerheadUp(const CheckContext &c, CheckState &st, const Sample &s,
                  int climbRate, int facing) {
  verticalUp(c, st, s, facing, 0xE100000); // an hour: never on by time
  report(st, 5, 4);
  if (climbRate > s.velocity[2] >> 16) ++st.step;
}

void hammerheadPivot(const CheckContext &c, CheckState &st, const Sample &s,
                     int mph, int facing) {
  const int target = facing + st.heading;
  const int fromDown = noseFromDown(s);
  if (fromDown > 135) {
    pitchCheck(st, c.tolerance, 90, false);
    facingUp(st, s, target);
  } else if (fromDown < 45) {
    pitchCheck(st, c.tolerance, -90, false);
    facingDown(st, s, target + 180);
  } else { // sideways: on a knife edge, the nearer one
    const bool right =
        magnitude(wrap180Fixed(sub(shl16(st.bank), 0x5A0000))) < 0x5A0000;
    bankCheck(st, c.tolerance, right ? 90 : -90, true);
  }
  if (fromDown > 30) report(st, 3, 19);
  report(st, 0, 32);
  if (fromDown < 60 && (st.airspeed >> 16) > mph) ++st.step;
}

void hammerheadDown(const CheckContext &c, CheckState &st, const Sample &s,
                    int mph, int facing) {
  wingsCheck(st, s, c.tolerance);
  facingDown(st, s, facing + st.heading);
  report(st, 5, 5);
  report(st, 0, 19);
  if ((st.airspeed >> 16) > mph) ++st.step;
}

void spinStall(const CheckContext &c, CheckState &st, const Sample &s) {
  report(st, 0, 23);
  report(st, 5, 4);
  const int off = angleOffPath(s);
  int stalled = 22, mph = 80;
  if (st.option == 1) {
    stalled = 20, mph = 90;
    bankCheck(st, c.tolerance, 180, true);
    climbCheck(c, st, c.tolerance, 0, true);
  } else {
    levelTest(c, st);
  }
  if (off > stalled && (st.airspeed >> 16) < mph) ++st.step;
}

void spinStart(const CheckContext &c, CheckState &st, const Sample &s,
               bool inverted) {
  report(st, 0, 24);
  report(st, 3, 19);
  const int off = angleOffPath(s);
  st.referenceRate = st.rollRate;
  // Meant to be how far the turn has gone from where the step began, but
  // the game takes the bearing from a vector it never sets (0x5383E): on
  // the stack there lie the interpreter's registers, the time the lesson
  // waited for (+0x5F) and the step. That bearing is 90, or 0 for a lesson
  // that began at 0 (or when the time's square overflows), so a spin
  // entered on a track within two tolerances of it never counts as started.
  const int32_t stray = bearing(st.waitUntil, st.step);
  const int32_t turned =
      magnitude(wrap180Fixed(sub(shl16(st.entryTrack), stray)));
  if (shl16(2 * c.tolerance) < turned && off > (inverted ? 20 : 22) &&
      magnitude(st.referenceRate) > kSpinning)
    ++st.step;
}

int spinCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint, bool inverted) {
  if (angleOffPath(s) > (inverted ? 20 : 22) &&
      magnitude(st.rollRate) > kSpinning) {
    clearPanel(st);
    st.started = st.now;
  } else {
    report(st, 5, 6);
    if (checkpoint > 6)
      ++st.step; // the last one: out of the spin is fine
    else if (sub(st.now, st.started) > 0x10000)
      abort(st, 7);
  }
  report(st, 0, 31);

  // The turn: the bearing of the nose and the top (the bottom inverted)
  // taken together, from the reference track, in the spin's direction.
  const std::array<int32_t, 3> nose = forward(s);
  std::array<int32_t, 2> v;
  for (int i = 0; i < 2; ++i)
    v[i] =
        fixDiv(st.option == 1 ? sub(nose[i], s.up[i]) : add(s.up[i], nose[i]),
               0x20000);
  int32_t turn = sub(bearing(v[0], v[1]), shl16(st.heading));
  while (turn < 0) turn = add(turn, 0x1680000);
  while (turn >= 0x1680000) turn = sub(turn, 0x1680000);
  if (st.referenceRate < 0) turn = sub(0x1680000, turn);
  auto mark = [&](int k) { return shl16(45 * (k + 1) - c.tolerance); };
  if (turn > mark(checkpoint)) {
    for (int skip = 1; skip <= 3; ++skip)
      if (turn < mark(checkpoint + skip)) {
        st.step += skip;
        return checkpoint + skip;
      }
  } else if (checkpoint > 5 && turn < 0x2D0000) {
    ++st.step; // round past 360 degrees
  }
  return checkpoint;
}

void spinStop(const CheckContext &, CheckState &st, const Sample &s,
              int facing) {
  report(st, 0, 25);
  const int off = angleOffPath(s);
  facingDown(st, s, facing + st.heading);
  // (The game means to tell upright spins (22) from inverted ones (20)
  // here, but tests the option table's address: always 20.)
  const bool spinning = off > 20 && magnitude(st.turnRate) > kSpinning;
  if (!spinning &&
      magnitude(wrap180Fixed(add(shl16(st.pitch), 0x5A0000))) < 0x3C0000)
    ++st.step;
  if (s.velocity[2] > -0xA0000) abort(st, 7);
}

void snapStart(const CheckContext &c, CheckState &st, bool outside) {
  clearPanel(st);
  const int start = st.entryBank;
  report(st, 0, 22);
  report(st, 2, outside ? 8 : 9);
  report(st, 3, 19);
  st.referenceRate = st.rollRate;
  const int32_t moved =
      magnitude(wrap180Fixed(sub(shl16(start), shl16(st.bank))));
  if (shl16(3 * c.tolerance) <= moved && magnitude(st.referenceRate) > 0x8000) {
    // (Where a roll keeps its rate, a snap keeps how far it has rolled.)
    st.rollStartRate = st.rollSign = st.bank - start;
    ++st.step;
    st.rollCapture = start == -1 ? 0 : start;
  }
}

int snapCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint, int climb, bool outside) {
  clearPanel(st);
  report(st, 0, 21);
  const int off = angleOffPath(s);
  climbCheck(c, st, c.tolerance, climb, true); // its errors overwritten below
  const bool wrongWay = fixDiv(st.rollRate, st.referenceRate) < 0;
  if (wrongWay) report(st, 5, 13);

  // The whole-degree bank, in radians on the x87; an outside snap's from
  // inverted. Not stalled, twice the degrees short: the game means that, but
  // inside it takes -22 - off for off - 22, so the error grows towards the
  // stall. (Slot 2 has no text for items 10 and 11.)
  int32_t bank =
      chop(static_cast<long double>(st.bank) / 57.29582790879778 * 65536.0);
  int error = 0;
  if (!outside) {
    if (off < 22) {
      report(st, 2, 11);
      report(st, 3, 19);
      error = 2 * (-22 - off);
    } else if (st.elevator < 0) {
      report(st, 2, 11);
    }
  } else {
    bank = add(bank, kPi);
    if (off < 20) {
      report(st, 2, 10);
      report(st, 3, 19);
      error = 2 * (20 - off);
    } else if (st.elevator > 0) {
      report(st, 2, 10);
    }
  }
  if (wrongWay) report(st, 1, 40);
  while (bank < 0) bank = add(bank, kTwoPi);
  while (bank >= kTwoPi) bank = sub(bank, kTwoPi);
  setSlot(st, 2, error);
  if (st.referenceRate < 0) {
    bank = sub(kTwoPi, bank);
    setSlot(st, 3, -error);
  } else {
    setSlot(st, 3, error);
  }

  const int32_t tolerance = rollTolerance(c);
  if (bank > rollMark(checkpoint + 1, tolerance)) {
    for (int skip = 1; skip <= 3; ++skip)
      if (bank < rollMark(checkpoint + 1 + skip, tolerance)) {
        st.step += skip;
        return checkpoint + skip;
      }
  } else if (checkpoint >= 5 && bank < 0x18000) {
    st.step += 8 - checkpoint; // round past 360 degrees: past the last
    return 8;
  }
  return checkpoint;
}

void turnBank(const CheckContext &c, CheckState &st, int bank) {
  climbCheck(c, st, c.tolerance, 0, true);
  report(st, 0, 11);
  bank = magnitude(bank);
  if (st.rollSign <= 0) bank = -bank;
  // The game keeps the check's result, 0 within the tolerance, as if it were
  // "level": the step ends when it has been off the bank for two frames.
  st.level = bankCheck(st, c.tolerance, bank, true) != 0;
  if (st.wasLevel && st.level) ++st.step;
  st.wasLevel = st.level;
}

void turnStart(const CheckContext &c, CheckState &st, const Sample &s,
               int bank) {
  if (st.bank < 0) bank = -bank;
  report(st, 0, 7);
  const int32_t turned = wrap180Fixed(sub(trackBearing(s), shl16(st.heading)));
  if (magnitude(st.turnRate) > 0xCCC && fixDiv(st.turnRate, turned) < 0 &&
      magnitude(turned) >> 16 >= 2 * c.tolerance) {
    if (st.rollSign == 0 || fixDiv(shl16(st.rollSign), turned) > 0) {
      ++st.step;
      st.rollStartRate = -st.rollStartRate;
      st.turnReference = st.turnRate;
      st.started = st.now;
    } else {
      report(st, 3, 40);
    }
  }
  climbCheck(c, st, c.tolerance, 0, true);
  if (magnitude(bank) != kAnyBank) bankCheck(st, c.tolerance, bank, true);
}

int turnCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint, int bank) {
  if (st.turnReference > 0) bank = -bank;
  report(st, 0, 15);
  climbCheck(c, st, c.tolerance, 0, true);
  if (magnitude(bank) != kAnyBank) bankCheck(st, c.tolerance, bank, true);
  if (fixDiv(st.turnRate, st.turnReference) < 0 &&
      magnitude(st.turnRate) > 0xCCC)
    report(st, 3, 40);

  int32_t turned = sub(trackBearing(s), shl16(st.heading));
  while (turned < 0) turned = add(turned, 0x1680000);
  while (turned >= 0x1680000) turned = sub(turned, 0x1680000);
  if (st.turnReference > 0) turned = sub(0x1680000, turned);
  auto mark = [&](int k) { return shl16(45 * k - c.tolerance); };
  if (turned > mark(checkpoint + 1) && turned < mark(checkpoint + 2)) {
    ++st.step;
    return checkpoint + 1;
  }
  return checkpoint;
}

void tailSlide(const CheckContext &c, CheckState &st, const Sample &s, int sink,
               int facing) {
  const int target = facing + st.heading;
  const int fromDown = noseFromDown(s);
  if (fromDown > 135) {
    wingsCheck(st, s, c.tolerance);
    facingUp(st, s, target);
    report(st, 2, 8);
  } else if (fromDown < 45) {
    wingsCheck(st, s, c.tolerance);
    facingDown(st, s, target);
    if (s.velocity[2] >> 16 < -sink) ++st.step;
  } else {
    bankCheck(st, c.tolerance, magnitude(wrap180(st.bank)) < 90 ? 0 : 180,
              false);
  }
  report(st, 0, 35);
}

void verticalRollStart(const CheckContext &c, CheckState &st, const Sample &s) {
  const int top = bearing(s.up[0], s.up[1]) >> 16;
  if (st.rollStartBank == 0) st.rollStartBank = top;
  verticalUp(c, st, s, 721, 0x3E80000); // 1,000 s: never on by time
  rollProgress(c, st, 0, top - st.rollStartBank);
  st.loopStart = fixDiv(fixMul(shl16(st.rollStartBank), kPi), kDegrees180);
  report(st, 0, 9);
}

int verticalRollCheckpoint(const CheckContext &c, CheckState &st,
                           const Sample &s, int checkpoint) {
  // How far the top has gone round since the roll began, in radians.
  int32_t rolled =
      add(sub(kTwoPi, radians(lg::atan2Angle(s.up[0], s.up[1]))), st.loopStart);
  while (rolled < 0) rolled = add(rolled, kTwoPi);
  while (rolled >= kTwoPi) rolled = sub(rolled, kTwoPi);
  verticalUp(c, st, s, 721, 0x3E80000);
  return rollCheckpointAt(c, st, checkpoint, 90, rolled);
}

void rollingTurnStart(const CheckContext &c, CheckState &st, const Sample &s) {
  turnStart(c, st, s, kAnyBank);
  const int turned = (trackBearing(s) >> 16) - st.heading;
  bankCheck(st, c.tolerance, wrap180(4 * turned), false);
}

int rollingTurnCheckpoint(const CheckContext &c, CheckState &st,
                          const Sample &s, int checkpoint) {
  checkpoint = turnCheckpoint(c, st, s, checkpoint, kAnyBank);
  int32_t turned = sub(trackBearing(s), shl16(st.heading));
  while (turned < 0) turned = add(turned, 0x1680000);
  while (turned >= 0x1680000) turned = sub(turned, 0x1680000);
  bankCheck(st, c.tolerance, wrap180Fixed(fixMul(turned, 0x40000)) >> 16,
            false);
  return checkpoint;
}

void flyLevelAt(const CheckContext &c, CheckState &st, int mph,
                int32_t seconds) {
  // 0x56000: the level test, and the airspeed (0x56218 for a least one).
  const bool level = levelTest(c, st);
  const int32_t range =
      chop(static_cast<long double>(c.tolerance) * 1.5 * 65536.0);
  const int32_t short_ = sub(shl16(magnitude(mph)), shl16(st.airspeed >> 16));
  const int off = fixDiv(short_, range) >> 16;
  bool speed = true;
  if (mph > 0 && off > 0) {
    speed = false;
    setSlot(st, 4, short_ >> 16);
    report(st, 4, off > 2 ? 1 : off == 2 ? 2 : 3);
  } else if (mph <= 0 && off < 0) {
    speed = false;
    report(st, 4, off < -2 ? 4 : off == -2 ? 5 : 6);
  }
  st.level = level && speed;
  if (st.level && !st.wasLevel) st.started = st.now;
  // Only for not being level, not for the airspeed.
  if (!level && sub(st.now, st.started) > 0x40000) speakUp(st, 0x239A, 0xC0000);
  st.wasLevel = st.level;
  if (st.level && sub(st.now, st.started) > seconds) {
    ++st.step;
    st.started = st.now;
  }
}

void levelGame(const CheckContext &c, CheckState &st, const Sample &s) {
  // Each target is picked when it is out of its range; a pick may be too,
  // and then it is picked again the next frame.
  if (st.gameHeading <= 0 || st.gameHeading > 360)
    st.gameHeading = nextRandom(st) % 359 + 1;
  const int turn = wrap180(st.offTrack - st.gameHeading);
  setSlot(st, 3, turn);
  showText(st, 3);

  if (st.gameSpeed < 100 || st.gameSpeed > 160)
    st.gameSpeed = nextRandom(st) % 60 + 90;
  const int faster = (st.airspeed >> 16) - st.gameSpeed;
  setSlot(st, 4, faster);
  showText(st, 4);

  // The altimeter's feet, over the area's highest ground and here.
  auto feet = [&](int32_t metres) {
    return sub(fixMul(metres, 0x347AE), c.altimeterOffset) >> 16;
  };
  const int ground = feet(shl16(c.highestGround));
  const int above = st.gameAltitude - ground;
  if (above <= 1000 || above > 2000)
    st.gameAltitude = ground + nextRandom(st) % 1000 + 1000;
  const int higher = feet(s.position[2]) - st.gameAltitude;
  setSlot(st, 2, higher);
  showText(st, 2);

  if (magnitude(turn) < kGameHeadingRange &&
      magnitude(faster) < kGameSpeedRange &&
      magnitude(higher) < kGameAltitudeRange) {
    // The seconds left, counted from 9.
    if (sub(add(st.now, 0x10000), st.started) < kGameCount) {
      showText(st, 0);
    } else {
      ++st.step;
      st.started = st.now;
    }
  } else {
    st.started = st.now;
    report(st, 0, 3);
  }
  st.rollStartBank = 1; // the targets announced
}

void levelGameOver(CheckState &st) {
  clearPanel(st);
  showText(st, 0);
  st.gameHeading = st.gameSpeed = st.gameAltitude = -999;
}

void underConstruction(CheckState &st) { showText(st, 0); }

Frame interpretFrame(const CheckContext &c, CheckState &st, Penalties &p,
                     const Sample &s, std::span<const ScriptStep> script,
                     const OtherStep &other) {
  Frame f;
  const int last = static_cast<int>(script.size()) - 1;
  // The manager tracks and tests for level flight first (0x4DB00,
  // 0x4DB0B): the panel is cleared again below, but the step's record keeps
  // it, for good if the step ends this frame before reporting.
  track(st, s);
  levelTest(c, st);
  // Each step entered runs in the same frame (0x546AC calls the
  // interpreter again); the guard only stops a script that never waits.
  for (int guard = 0; guard < 256; ++guard) {
    clearPanel(st);
    if (st.step == 0) begin(st, s);
    // (Past 0x40 too: a checkpoint can abort and still count itself passed.)
    if (st.step >= 0x40) {
      f.end = Frame::End::Aborted;
      return f;
    }
    if (st.step > last) {
      f.end = Frame::End::Over;
      return f;
    }
    track(st, s);
    const int step = st.step;
    const ScriptStep &g = script[step];
    switch (g.type) {
    case 0:
    case 3:
    case 52: // the student's start of a demo: the manager takes over
      ++st.step;
      break;
    case 1: // back one step
      --st.step;
      break;
    case 2:
      begin(st, s);
      ++st.step;
      break;
    case 4:
      climb(c, st, s, c.altitude);
      break;
    case 5:
      levelGame(c, st, s);
      break;
    case 6: // the level game's end, for 5 s; none in a demo
      if (!c.demo && sub(st.now, st.started) < 0x50000)
        levelGameOver(st);
      else
        ++st.step;
      break;
    case 7:
      flyLevel(c, st, g.value);
      break;
    case 8:
      flyLevelAt(c, st, g.param, g.value);
      break;
    case 9:
      st.option = static_cast<uint8_t>(g.option);
      loopStart(c, st, s, g.value >> 16);
      break;
    case 10:
      st.option = static_cast<uint8_t>(g.option);
      loopCheckpoint(c, st, s, g.param, g.value >> 16);
      break;
    case 11:
      rollStart(c, st, 0);
      break;
    case 12:
      rollPoint(c, st);
      break;
    case 13:
      rollCheckpoint(c, st, s, g.param);
      break;
    case 14:
      holdKnifeEdge(c, st, p, g.value);
      break;
    case 15:
      holdInverted(c, st, p, g.value);
      break;
    case 16:
      verticalUp(c, st, s, g.param, g.value);
      break;
    case 17:
      verticalDown(c, st, s, g.param, g.value);
      break;
    case 20:
      tailSlide(c, st, s, g.param, g.value >> 16);
      break;
    case 21:
      hammerheadPivot(c, st, s, g.param, g.value >> 16);
      break;
    case 22:
      hammerheadUp(c, st, s, g.param, g.value >> 16);
      break;
    case 23:
      hammerheadDown(c, st, s, g.param, g.value >> 16);
      break;
    case 24:
      st.option = static_cast<uint8_t>(g.option);
      line(c, st, g.param, g.value);
      break;
    case 25:
      rollStart(c, st, g.param);
      break;
    case 26:
      lineRollCheckpoint(c, st, s, g.param, g.value >> 16);
      break;
    case 27:
      turnBank(c, st, g.param);
      break;
    case 28:
      turnStart(c, st, s, g.param);
      break;
    case 29:
      turnCheckpoint(c, st, s, g.param, g.value >> 16);
      break;
    case 30:
      snapStart(c, st, static_cast<uint8_t>(g.option) != 0);
      break;
    case 31:
      snapCheckpoint(c, st, s, g.param, g.value >> 16,
                     static_cast<uint8_t>(g.option) != 0);
      break;
    case 32:
      st.option = static_cast<uint8_t>(g.option);
      spinStall(c, st, s);
      break;
    case 34:
      spinStart(c, st, s, static_cast<uint8_t>(g.option) != 0);
      break;
    case 35:
      spinCheckpoint(c, st, s, g.param, static_cast<uint8_t>(g.option) != 0);
      break;
    case 36:
      spinStop(c, st, s, g.param);
      break;
    case 37:
      verticalRollStart(c, st, s);
      break;
    case 38:
      verticalRollCheckpoint(c, st, s, g.param);
      break;
    case 39:
      rollingTurnStart(c, st, s);
      break;
    case 40:
      rollingTurnCheckpoint(c, st, s, g.param);
      break;
    case 41:
      st.option = static_cast<uint8_t>(g.option);
      dive(c, st, g.param);
      break;
    case 42:
    case 43:
    case 44:
    case 45: // the debrief: the exit checked for 5 s; none in a demo
      if (!c.demo && sub(st.now, st.started) < 0x50000)
        exitCheck(c, st, s, g.param, g.type == 45);
      else
        ++st.step;
      break;
    case 46: // wait (0x5432C)
      if (sub(st.now, st.started) > g.value) ++st.step;
      break;
    case 47: // say (0x17530): once per step, not waiting for the speech;
             // a line for the demo is skipped outside it
      if (st.lastSaid == step) break;
      if ((g.param & 0x10000) && !c.demo) {
        ++st.step;
        break;
      }
      f.said.push_back(step);
      st.lastSaid = step;
      ++st.step;
      break;
    case 51:
      underConstruction(st);
      break;
    default:
      if (!other || !other(st, step)) {
        f.end = Frame::End::Unsupported;
        return f;
      }
    }
    if (st.step == step) return f;
    enterStep(st, p, s);
    if (st.step < 0x40) f.entered.push_back(st.step);
  }
  return f;
}

} // namespace fuinstructor::fu1995
