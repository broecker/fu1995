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

// The bank sub-check of the level test (0x58940, 0x587EF).
int bankCheck(const CheckContext &c, CheckState &st, int bank, int target) {
  const int d = wrap180(static_cast<int>(sub(bank, target)));
  setSlot(st, 1, d);
  return ratio(shl16(d), shl16(c.tolerance));
}

// The climb sub-check of the level test (0x59B94).
int climbCheck(const CheckContext &c, CheckState &st, int target) {
  // The bank as an angle (degrees * 0x477, then turns * 0x28BE).
  const int32_t turns = fixMul(fixMul(shl16(st.bank), 0x477), 0x28BE);
  const int32_t sine = lg::sinRaw(static_cast<uint16_t>(turns));
  const int32_t cosine = lg::cosRaw(static_cast<uint16_t>(turns));
  if (magnitude(wrap180(target)) > 90) target = 180 - target;
  int e = wrap180(static_cast<int>(sub(st.climb, target)));
  if (e > 45)
    e = 45;
  else if (e < -45)
    e = -45;
  const int32_t error = shl16(e);
  const int32_t pitchShare = fixMul(cosine, error) >> 16;
  setSlot(st, 2, pitchShare);
  const int32_t rudderShare = neg(fixMul(sine, error) >> 16);
  setSlot(st, 3, rudderShare);
  const int result = ratio(error, shl16(c.tolerance));
  setSlot(st, 2, pitchShare); // 0x57C14 again
  // Lessons after 4 in a steep bank (45..135) put the climb angle itself
  // into slot 3 (0x57C84), which the next line overwrites.
  setSlot(st, 3, rudderShare);
  return result;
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
  const int32_t r = radians(
      static_cast<uint16_t>(lg::atan2Angle(s.velocity[0], s.velocity[1])));
  return fixDiv(fixMul(r, kDegrees180), kPi);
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
  // The up axis's compass bearing.
  const int32_t r =
      radians(static_cast<uint16_t>(lg::atan2Angle(s.up[0], s.up[1])));
  int upBearing = fixDiv(fixMul(r, kDegrees180), kPi) >> 16;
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
  // (0x55404 sets +0x93 from the last two samples here; only the loop's
  // later steps read it, as their highest angle.)
  const int32_t moved =
      magnitude(wrap180Fixed(sub(shl16(st.entryPitch), shl16(st.pitch))));
  if (static_cast<int32_t>(static_cast<uint32_t>(c.tolerance) << 17) <= moved) {
    ++st.step;
    st.loopStart = fixDiv(fixMul(shl16(st.entryPitch), kPi), kDegrees180);
    st.started = st.now;
    setSlot(st, 4, 0);
    st.curvature = 0;
  }
}

int loopCheckpoint(const CheckContext &c, CheckState &st, const Sample &s,
                   int checkpoint, int value) {
  int32_t angle = loopAngleTurn(s);
  if (st.maxAngle <= 0) st.maxAngle = angle;
  planeCheck(c, st, s, value); // an abort here doesn't stop the rest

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
  const bool climbOk = climbCheck(c, st, target) == 0;
  setSlot(st, 2, add(st.slots[2], st.slots[2]));
  setSlot(st, 3, add(st.slots[3], st.slots[3]));
  const bool bankOk = bankCheck(c, st, st.bank, 0) == 0;
  return bankOk && climbOk;
}

void accumulate(Penalties &p, int step, const std::array<int32_t, 6> &slots) {
  p.count = add(p.count, 1);
  if (step < 0 || step >= 64) return; // the game writes past its tables
  const int32_t n = shl16(p.count);
  const int32_t errors[3] = {shl16(magnitude(slots[2])),
                             shl16(magnitude(slots[1])),
                             shl16(magnitude(slots[3]))};
  for (int k = 0; k < 3; ++k) {
    const int32_t e = errors[k] <= 0x30000 ? 0 : errors[k];
    int32_t &t = p.tables[k][step];
    t = add(t, fixDiv(sub(e, t), n));
  }
}

} // namespace fuinstructor::fu1995
