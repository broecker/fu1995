// Flight Unlimited's flight model (FLIGHT.EXE, 1995), ported: the frame's
// controls (0x36BB4), the integrator (0x7CCFC), the aircraft's derivative
// (0x39274), the aerodynamics (0x6F5A0), the propeller (0x742FC) and the
// undercarriage (0x662CC). See docs/FLIGHT_MODEL.md. Built with Fixed16 it does the game's arithmetic to
// the bit (research/oracle checks it against the game's own code).
//
// The wind and the thermals (0x17038, 0x171A4) are the weather's
// (src/weather). Not ported yet: the keyboard's control filter.
//
// Addresses are those of the DOS executable's file image (see
// docs/FORMATS.md); each member names the global it replaces. The hooks
// let research/oracle put the game's own routines in place of the port's.
#pragma once

#include <array>
#include <cstdint>
#include <functional>

#include "fu/Aircraft.h"
#include "fuengine/CrashCause.h"
#include "fuengine/Fu1995Aero.h"
#include "fuengine/Fu1995Params.h"
#include "fufixed/Scalar.h"

namespace fuengine::fu1995 {

// One second-order state variable: value, rate and acceleration.
template <fufixed::Scalar S> struct Slot {
  S x{}, v{}, a{};
};

// The 12 slots of a body (0x189628 + 0x90 * body). Body 0 is the aircraft:
// 0–2 position (m; x east, y north, z up), 3–6 attitude quaternion,
// 7–10 unknown, 11 engine (angle, speed in rad/s).
template <fufixed::Scalar S> struct Body {
  std::array<Slot<S>, 12> s{};
  Slot<S> &q(int i) { return s[3 + i]; }
  const Slot<S> &q(int i) const { return s[3 + i]; }
};

// What the derivative reads: value and rate per slot (0x1ACDF0).
template <fufixed::Scalar S> struct Eval {
  std::array<S, 12> x{}, v{};
};

template <fufixed::Scalar S> struct Model {
  static S raw(int32_t r) { return fufixed::scalarFromRaw<S>(r); }

  // --- integrator state (0x7CCFC) ---
  Body<S> body;              // 0x189628
  Eval<S> eval;              // 0x1ACDF0
  S halfStep{};              // 0x1ACDEC
  int crashed = 0;           // 0x1AF108 (100 after a structural failure)
  bool invulnerable = false; // byte 0x138EF0
  Body<S> lastGood;          // 0x1AF10C: position, velocity, quaternion

  // --- inputs ---
  fu::Aircraft aircraft = fu::Aircraft::Extra; // 0x19D5FC
  S throttle{};                                // 0x18A194, lever 0..127
  bool strict = false; // 0x1895F0 is 0: it breaks sooner ("Plane Strength")
  bool torqueEffects = true; // byte 0x138F98
  Parameters<S> params;

  // --- outputs of the aerodynamics (0x6F5A0) ---
  S force[3]{};    // 0x1ACA89, world frame
  S omega[3]{};    // 0x1AC691, 0x1AC695, 0x1AC699
  S omegaDot[3]{}; // 0x1AC69D, 0x1AC6A1, 0x1AC6A5
  S propTorque{};  // 0x1ACD38

  S wind[3]{}; // m/s, world axes: the air's velocity at `eval`
  // Sets `wind` for each evaluation, as the game asks its wind (0x17038) and
  // its thermals (0x171A4). Empty: `wind` stays as it is.
  std::function<void(Model &)> weather;

  // --- the ground (0x662CC) ---
  // Its height at (x, y), as 0x602A4 gives it. Empty: there is none.
  std::function<S(S x, S y)> ground;
  bool brakeRight = false, brakeLeft = false; // 0x1396B8, 0x1396B4
  // Not the game's: the limit on a wheel's speed counts along and across the
  // nose instead of east-west and north-south, so that runways in any
  // direction roll like the game's, which run east-west.
  bool limitAlongNose = false;
  // What touched when the forces were last worked out, a bit per point of
  // params.contacts, and which of those slid at over 1 m/s (the game marks
  // them: 0x1AA288 + 16 * point).
  unsigned touching = 0, sliding = 0;
  // A point went deeper than 20 contact heights in this frame (0x1AA2FC).
  bool tooDeep = false;
  // The nose touched, which stops the engine and closes the throttle.
  bool noseStruck = false;

  // --- the tow (0x11A10) ---
  bool towed = false;          // 0x19D504: on the rope
  S towAt[3]{}, towSpeed[3]{}; // the tow plane, [0x1AA180] + 0xCF and + 0xFF

  // --- atmosphere (0x174B8) ---
  S density{};      // 0x18A16C
  S densityRatio{}; // 0x156A90

  AeroState<S> aero;

  // Development hooks: the game's own routines, until ported.
  std::function<void(Model &)> aeroHook; // replaces aerodynamics()
  std::function<void(Model &, S &thrust, S &torque)> engineHook;    // 0x742FC
  std::function<void(Model &, S force[3], S moment[3])> groundHook; // 0x662CC

  // The view: the hat moves the pilot's head (slots 9 and 10, 0x72FB8).
  int viewMode = 0; // byte 0x1AAA68; the hat counts in mode 2
  int hat[2]{};     // signed bytes 0x19DFD4, 0x19DFD5
  S hatRate{};      // 0x1AC611

  // 0x174B8: density from the altitude, (1 - 0.0065 z / 288.15)^5.
  void atmosphere(S z) {
    const S t = raw(0x10000) - (raw(0x1A9) * z) / raw(0x1202666);
    densityRatio = t * t * t * t * t;
    density = params.seaLevelDensity * densityRatio;
  }

  // 0x39274: accelerations of every slot of the aircraft at `eval`.
  void derivative() {
    Body<S> &b = body;
    atmosphere(b.s[2].x);
    if (isGlider(aircraft)) { // the glider: no engine
      eval.v[11] = S{};
      b.s[11].v = S{};
      b.s[11].a = S{};
    }
    if (b.s[11].v < S{}) b.s[11].v = S{};
    if (aeroHook)
      aeroHook(*this);
    else
      aerodynamics();
    const Parameters<S> &p = params;
    b.s[0].a = p.inverseMass * force[0];
    b.s[1].a = p.inverseMass * force[1];
    b.s[2].a = p.inverseMass * force[2] - p.gravity;

    // Body rates from the quaternion and its rate: omega = 2 q* q'.
    const S q0 = eval.x[3], q1 = eval.x[4], q2 = eval.x[5], q3 = eval.x[6];
    const S d0 = eval.v[3], d1 = eval.v[4], d2 = eval.v[5], d3 = eval.v[6];
    const S two = raw(0x20000);
    omega[1] = two * (q0 * d1 + q3 * d2 - q2 * d3 - q1 * d0);
    omega[0] = two * (q1 * d3 + (-q3) * d1 + q0 * d2 - q2 * d0);
    omega[2] = two * (q2 * d1 - q1 * d2 + q0 * d3 - q3 * d0);

    // The engine: torque from the lever, friction and the propeller.
    const S lever = p.engineThrottleGain * (throttle + p.throttleIdle);
    b.s[11].a = p.engineInverseInertia *
                (propTorque + (-p.engineFriction) * eval.v[11] + lever);
    if (b.s[11].v < S{}) b.s[11].v = S{};

    if (torqueEffects && !isGlider(aircraft)) {
      const S engineSpeed = eval.v[11];
      const S gyro = p.gyroScale * p.inverseInertia[0] * omega[2] *
                     engineSpeed / p.engineInverseInertia;
      const S reaction =
          p.torqueScale * p.inverseInertia[1] *
          (p.engineThrottleGain * throttle + (-p.engineFriction) * engineSpeed);
      if (aircraft ==
          fu::Aircraft::Sukhoi) { // the Sukhoi's propeller turns the other way
        omegaDot[0] = omegaDot[0] + gyro;
        omegaDot[1] = omegaDot[1] - reaction;
      } else {
        omegaDot[0] = omegaDot[0] - gyro;
        omegaDot[1] = omegaDot[1] + reaction;
      }
    }

    // q'' = (q' omega + q omega') / 2.
    const S w0 = omega[0], w1 = omega[1], w2 = omega[2];
    const S a0 = omegaDot[0], a1 = omegaDot[1], a2 = omegaDot[2];
    const S half = raw(0x8000), mhalf = raw(-0x8000);
    b.s[3].a =
        mhalf * (d1 * w1 + (q1 * a1 + q2 * a0 + q3 * a2) + d2 * w0 + d3 * w2);
    b.s[4].a =
        half * (d0 * w1 + (q0 * a1 + q2 * a2 - q3 * a0) + d2 * w2 - d3 * w0);
    b.s[5].a =
        half * (q3 * a1 + q0 * a0 - q1 * a2 + d0 * w0 + d3 * w1 - d1 * w2);
    b.s[6].a =
        half * (q1 * a0 - q2 * a1 + q0 * a2 + d0 * w2 + d1 * w0 - d2 * w1);
  }

  // --- helpers on six-element vectors, in the game's argument order ---
  using O = Vec6<S>;
  using Ang = fufixed::Angles<S>;
  static void fill(V6<S> &out, S s, const V6<S> &v,
                   int sign) { // 0xC3FA8, 0xC4004
    for (int i = 0; i < 6; ++i) out[i] = sign > 0 ? s + v[i] : s - v[i];
  }
  static void combine(V6<S> &out, const V6<S> &a, const V6<S> &b,
                      int sign) { // 0xC4268, 0xC42D8
    for (int i = 0; i < 6; ++i) out[i] = sign > 0 ? a[i] + b[i] : a[i] - b[i];
  }
  // Turns (a, b) by (c, s) in place, the second line using the new a.
  static void turn(S &a, S &b, S c, S s) {
    a = a * c + b * s;
    b = b * c + (-a) * s;
  }

  // 0x72C80: a world vector into the body's axes, with the quaternion
  // copies (not normalised).
  void toBody(S v[3]) const {
    const S *q = aero.q;
    const S two = raw(0x20000);
    const S x = v[0], y = v[1], z = v[2];
    const S zTerm = z * (two * (q[1] * q[3] - q[0] * q[2]));
    const S yTerm = y * (two * (q[0] * q[3] + q[1] * q[2]));
    v[0] = x * (q[0] * q[0] + q[1] * q[1] - q[2] * q[2] - q[3] * q[3]) + yTerm +
           zTerm;
    const S zTerm1 = z * (two * (q[0] * q[1] + q[2] * q[3]));
    const S yTerm1 =
        y * (q[2] * q[2] + (q[0] * q[0] - q[1] * q[1]) - q[3] * q[3]);
    v[1] = x * (two * (q[1] * q[2] - q[0] * q[3])) + yTerm1 + zTerm1;
    v[2] = x * (two * (q[1] * q[3] + q[0] * q[2])) +
           y * (two * (q[2] * q[3] - q[0] * q[1])) +
           z * (q[0] * q[0] - q[1] * q[1] - q[2] * q[2] + q[3] * q[3]);
  }

  // The end of 0x6F5A0: a body vector into world axes.
  void toWorld(S f[3]) const {
    const S *q = aero.q;
    const S two = raw(0x20000);
    const S x = f[0], y = f[1], z = f[2];
    const S q00 = q[0] * q[0], q11 = q[1] * q[1], q22 = q[2] * q[2],
            q33 = q[3] * q[3];
    f[0] = x * (q00 + q11 - q22 - q33) +
           y * (two * (q[1] * q[2] - q[0] * q[3])) +
           z * (two * (q[0] * q[2] + q[1] * q[3]));
    f[1] = x * (two * (q[1] * q[2] + q[0] * q[3])) +
           y * (q00 - q11 + q22 - q33) +
           z * (two * (q[2] * q[3] - q[0] * q[1]));
    f[2] = x * (two * ((-q[0]) * q[2] + q[1] * q[3])) +
           y * (two * (q[0] * q[1] + q[2] * q[3])) +
           z * (q00 - q11 - q22 + q33);
  }

  // Circulation and forces of one group, from its flow (normal, along).
  void group(const V6<S> &normal, const V6<S> &along,
             const std::array<S, 36> &m1, const std::array<S, 36> &m2) {
    AeroState<S> &a = aero;
    const Parameters<S> &t = params;
    O::multiply(a.w709, m1.data(), normal);
    O::saturate(a.w709, t.circulationLimit, raw(0x8000) * t.circulationLimit);
    O::multiply(a.w721, m2.data(), a.w709);
    combine(a.w751, normal, a.w721, -1);
    O::product(a.w6f1, a.w751, a.w709);
    O::product(a.w739, along, a.w709);
  }

  // Lift, side and drag scales of a group into w6a9, w6c1, w6d9, turned
  // into the body's axes by (cos, -sin) of the flow's angle.
  void strips(S lift, S side, S drag, S c, S s) {
    AeroState<S> &a = aero;
    O::scale(a.w6a9, a.w6f1, lift);
    O::scale(a.w6c1, a.w6f1, side);
    O::scale(a.w6d9, a.w739, drag);
    O::rotate(a.w6a9, a.w6d9, c, -s);
  }

  // The flow angles of a group: (along, normal) at strips 0 and 5.
  void angles(S along, S across, S normal, S &norm, S &slip, S &attack) {
    norm = Ang::sqrt(along * along + across * across);
    slip = Ang::asin(across / (norm + raw(0x28F)));
    attack = Ang::atan2(normal, norm + raw(0x28F));
  }

  // 0x742FC: the propeller by blade elements. Returns the thrust (body x)
  // and the yawing moment it makes; sets the torque on the engine.
  S engineSpeed{}; // 0x1ACD3C
  void engine(S k, S &thrust, S &yaw) {
    const Parameters<S> &t = params;
    const S *air = aero.air;
    const S five = raw(0x50000), half = raw(0x8000);
    const S dr = t.propRadius / five;
    const S dpsi = (raw(0x20000) * t.halfTurn) / five;
    const S area = dr * dpsi;
    thrust = yaw = propTorque = S{};
    engineSpeed = eval.v[11];
    if (engineSpeed < S{}) engineSpeed = S{};
    const S lift = ((t.bladeLift * k) * area) * densityRatio;
    const S drag = (((-t.bladeDrag) * k) * area) * densityRatio;
    for (int i = 0; i < 5; ++i) {
      const S r = dr * raw(i * 0x10000 + 0x8000);
      const S pitch = t.rootPitch - (r * t.pitchSlope) * t.pitchScale;
      S sp, cp;
      Ang::sinCos(pitch, sp, cp);
      const S blade = r * engineSpeed;
      for (int j = 0; j < 5; ++j) {
        const S psi = dpsi * raw(j * 0x10000 + 0x8000);
        S s, c;
        Ang::sinCos(psi, s, c);
        const S across = air[2] * c - air[1] * s - blade;
        const S w = Ang::sqrt(across * across + air[0] * air[0]);
        const S aoa = Ang::asin(air[0] / w) - pitch;
        const S l = (lift * aoa) * w, d = (drag * aoa) * w;
        const S along = l * cp - d * sp;
        const S around = d * cp + l * sp;
        const S arm = along * (r * c);
        thrust = thrust + along;
        yaw = yaw + half * (arm * t.pFactor - arm);
        propTorque = propTorque + around;
      }
    }
  }

  // 0x72FB8: the hat pans the view, faster the longer it is held.
  void effects(S k) {
    if (viewMode == 2) {
      a_add(aero.s609, (k * hatRate) * raw(hat[0] * 0x10000));
      a_add(aero.s60d, (k * hatRate) * raw(hat[1] * 0x10000));
    }
    if (hat[0] | hat[1]) {
      if (hatRate < raw(0x106)) hatRate = hatRate + raw(6);
    } else {
      hatRate = raw(0x83);
    }
  }
  static void a_add(S &a, S b) { a = a + b; }

  // 0x6F5A0: forces (world axes) and angular accelerations (body axes).
  void aerodynamics() {
    AeroState<S> &a = aero;
    const Parameters<S> &t = params;
    const S two = raw(0x20000), small = raw(0x28F);
    for (int i = 0; i < 4; ++i) {
      a.q[i] = eval.x[3 + i];
      a.dq[i] = eval.v[3 + i];
    }
    for (int i = 0; i < 3; ++i) omegaDot[i] = force[i] = S{};
    {
      const S *q = a.q, *d = a.dq;
      omega[1] = two * (q[0] * d[1] + q[3] * d[2] - q[2] * d[3] - q[1] * d[0]);
      omega[0] =
          two * ((-q[3]) * d[1] + q[0] * d[2] + q[1] * d[3] - q[2] * d[0]);
      omega[2] = two * (q[2] * d[1] - q[1] * d[2] + q[0] * d[3] - q[3] * d[0]);
    }
    if (omega[0] > raw(0x50000)) omega[0] = raw(0x30000);

    // The airflow: the wind and the thermals less the velocity.
    if (weather) weather(*this);
    for (int i = 0; i < 3; ++i) a.air[i] = (-eval.v[i]) + wind[i];
    toBody(a.air);
    if (abs(a.air[0]) < raw(0x41)) a.air[0] = raw(0x41);
    const S *air = a.air;
    const S rho = density;

    // Group 1.
    O::scale(a.w769, t.a182bdc, omega[0]);
    O::scale(a.w8a1, t.a182bdc, omega[2]);
    fill(a.w799, air[1], a.w8a1, -1);
    fill(a.w8b9, air[2], a.w769, +1);
    a.s651 = t.half * (a.w8b9[0] + a.w8b9[5]);
    a.s64d = t.half * (a.w799[0] + a.w799[5]);
    a.s65d = Ang::sqrt(air[0] * air[0] + a.s651 * a.s651);
    a.s661 = Ang::asin(a.s651 / (a.s65d + small));
    a.s63d = Ang::atan2(-a.s64d, air[0] + small);
    Ang::sinCos(a.s63d, a.s631, a.s635);
    Ang::sinCos(a.s661, a.s5a0, a.s5a4);
    O::scale(a.w799, a.w799, raw(-0x10000));
    group(a.w799, a.w799, t.m1808b4, t.m1816c4);
    O::scale(a.w739, a.w709, air[0]);
    strips((-a.s5a4) * rho, a.s5a0 * rho, a.s5a4 * rho, a.s635, a.s631);
    {
      const S *t3 = t.t1824d4.data();
      const S la4 = (-t.k19d794) * O::dot(t3 + 12, a.w709.data());
      const S la8 = (-t.k19d794) * O::dot(t3 + 6, a.w709.data());
      const S lac = (-t.k19d794) * O::dot(t3, a.w709.data());
      a.w979 = {lac, la8, la4, lac, la8, la4};
    }
    O::product(a.w7e1, a.w6c1, t.a182bdc);
    O::product(a.w7f9, a.w6d9, t.a182bdc);
    omegaDot[0] = omegaDot[0] - O::sum(a.w7e1);
    omegaDot[2] = omegaDot[2] - O::sum(a.w7f9);
    force[0] = force[0] + O::sum(a.w6a9);
    force[1] = force[1] - O::sum(a.w6d9);
    force[2] = force[2] + O::sum(a.w6c1);

    // Group 2, with the elevator.
    O::scale(a.w769, t.a186b6c, omega[0]);
    O::scale(a.w7b1, t.a186b84, omega[1]);
    O::scale(a.w7c9, t.a186b84, omega[2]);
    fill(a.w8d1, air[0], a.w7c9, +1);
    fill(a.w8d1, t.washWing * body.s[11].v, a.w8d1, +1);
    fill(a.w811, air[2], a.w769, -1);
    combine(a.w811, a.w811, a.w7b1, -1);
    a.s655 = t.half * (a.w8d1[0] + a.w8d1[5]);
    a.s639 = t.half * (a.w811[0] + a.w811[5]);
    angles(a.s655, air[1], a.s639, a.s659, a.s665, a.s641);
    a.s641 = a.s641 + t.incidence;
    Ang::sinCos(a.s641, a.s629, a.s62d);
    Ang::sinCos(a.s665, a.s5ad, a.s5b1);
    for (int i = 0; i < 6; ++i)
      turn(a.w811[i], a.w8d1[i], t.tailCos, t.tailSin);
    for (int i = 3; i < 6; ++i)
      turn(a.w811[i], a.w8d1[i], a.elevatorCos, a.elevatorSin);
    group(a.w811, a.w8d1, t.m184844, t.m185654);
    strips(((-t.k19d78c) * a.s5b1) * rho, (t.k19d78c * a.s5ad) * rho,
           (t.k19d790 * a.s5b1) * rho, a.s62d, a.s629);
    {
      const S *t4 = t.t186464.data();
      const S lfc = t.k19d798 * O::dot(t4 + 6, a.w709.data());
      const S l100 = t.k19d798 * O::dot(t4, a.w709.data());
      a.w961 = {S{}, S{}, l100, l100, lfc, lfc};
    }
    O::product(a.w8e9, a.w6d9, t.a186b6c);
    O::product(a.w901, a.w6d9, t.a186b84);
    O::product(a.w919, a.w6a9, t.a186b84);
    O::product(a.w931, a.w6c1, t.a186b6c);
    omegaDot[0] = omegaDot[0] + O::sum(a.w8e9);
    omegaDot[1] = omegaDot[1] + O::sum(a.w901);
    omegaDot[2] = omegaDot[2] - O::sum(a.w919);
    omegaDot[2] = omegaDot[2] - O::sum(a.w931);
    force[0] = force[0] + O::sum(a.w6a9);
    force[1] = force[1] + O::sum(a.w6c1);
    force[2] = force[2] + O::sum(a.w6d9);

    // Group 3, with the rudder.
    O::scale(a.w769, t.a1887bc, omega[0]);
    O::scale(a.w949, t.a1887d4, omega[1]);
    O::scale(a.w8a1, t.a1887bc, omega[2]);
    fill(a.w841, air[0], a.w961, -1);
    fill(a.w841, t.washTail * body.s[11].v, a.w841, +1);
    fill(a.w991, air[1], a.w949, +1);
    combine(a.w991, a.w991, a.w8a1, -1);
    fill(a.w9a9, air[2], a.w769, +1);
    a.s651 = t.half * (a.w9a9[0] + a.w9a9[5]);
    a.s655 = t.half * (a.w841[3] + a.w841[4]);
    a.s64d = t.half * (a.w991[0] + a.w991[5]);
    a.s65d = Ang::sqrt(a.s655 * a.s655 + a.s651 * a.s651);
    a.s669 = Ang::asin(a.s651 / (a.s65d + small));
    a.s645 = Ang::atan2(-a.s64d, a.s655 + small);
    Ang::sinCos(a.s645, a.s631, a.s635);
    Ang::sinCos(a.s669, a.s5ba, a.s5be);
    O::scale(a.w991, a.w991, raw(-0x10000));
    for (int i : {3, 5}) turn(a.w991[i], a.w841[i], a.rudderCos, a.rudderSin);
    group(a.w991, a.w841, t.m186b9c, t.m1879ac);
    strips((-a.s5be) * rho, a.s5ba * rho, a.s5be * rho, a.s635, a.s631);
    O::product(a.w871, a.w6c1, t.a1887bc);
    O::product(a.w859, a.w6d9, t.a1887d4);
    O::product(a.w889, a.w6d9, t.a1887bc);
    omegaDot[0] = omegaDot[0] - O::sum(a.w871);
    O::product(a.w871, a.w6a9, t.a1887d4);
    omegaDot[0] = omegaDot[0] + O::sum(a.w871);
    omegaDot[1] = omegaDot[1] + O::sum(a.w859);
    omegaDot[2] = omegaDot[2] - O::sum(a.w889);
    force[0] = force[0] + O::sum(a.w6a9);
    force[1] = force[1] - O::sum(a.w6d9);
    force[2] = force[2] + O::sum(a.w6c1);

    // Groups 4 and 5, the two wings, with the ailerons.
    auto wingFlow = [&](int side) {
      O::scale(a.w769, t.a184814, omega[0]);
      O::scale(a.w7b1, t.a18482c, omega[1]);
      O::scale(a.w7c9, t.a18482c, omega[2]);
      fill(a.w9c1, air[0], a.w7c9, side);
      combine(a.w9c1, a.w9c1, a.w979, -side);
      fill(a.w9d9, air[2], a.w769, -1);
      combine(a.w9d9, a.w9d9, a.w7b1, -side);
      const S h = side > 0 ? t.half : -t.half;
      a.s655 = h * (a.w9c1[0] + a.w9c1[5]);
      a.s659 = Ang::sqrt(a.s655 * a.s655 + air[1] * air[1]);
      a.s639 = t.half * (a.w9d9[0] + a.w9d9[5]);
      a.s66d = Ang::asin(air[1] / (a.s659 + small));
      a.s649 = Ang::atan2(a.s639, a.s659 + small);
      Ang::sinCos(a.s649, a.s629, a.s62d);
    };
    auto wing = [&](S aileron, int side) {
      S k = a.s66d * t.k19d79c;
      if (k > raw(0x30000)) k = raw(0x30000);
      Ang::sinCos(k, a.s5c7, a.s5cb);
      S s{}, c = raw(0x10000);
      if (isGlider(aircraft)) Ang::sinCos(t.gliderAngle, s, c);
      for (int i = 0; i < 6; ++i) turn(a.w9d9[i], a.w9c1[i], c, s);
      for (int i = 4; i < 6; ++i) {
        S &x = a.w9d9[i], &y = a.w9c1[i];
        x = x * a.aileronCos + (y * aileron) * a.aileronSin;
        y = y * a.aileronCos + ((-x) * aileron) * a.aileronSin;
      }
      group(a.w9d9, a.w9c1, t.m182bf4, t.m183a04);
      S kl = t.k19d78c, kd = t.k19d790;
      if (isGlider(aircraft)) { // the glider's airbrakes, from the lever
        const S one = raw(0x10000), open = one - throttle * raw(0x201);
        kl = (one + t.airbrake * open) * t.k19d78c;
        kd = (one - t.airbrake * (one - throttle * raw(0x201))) * t.k19d790;
      }
      strips(((-kl) * a.s5cb) * rho, (kl * a.s5c7) * rho, (kd * a.s5cb) * rho,
             a.s62d, a.s629);
      O::product(a.w9f1, a.w6d9, t.a184814);
      O::product(a.wa09, a.w6d9, t.a18482c);
      O::product(a.wa21, a.w6a9, t.a18482c);
      O::product(a.wa39, a.w6c1, t.a184814);
      omegaDot[0] = omegaDot[0] + O::sum(a.w9f1);
      if (side > 0) {
        omegaDot[1] = omegaDot[1] + O::sum(a.wa09);
        omegaDot[2] = omegaDot[2] - O::sum(a.wa21);
      } else {
        omegaDot[1] = omegaDot[1] - O::sum(a.wa09);
        omegaDot[2] = omegaDot[2] + O::sum(a.wa21);
      }
      omegaDot[2] = omegaDot[2] - O::sum(a.wa39);
      force[0] = force[0] + O::sum(a.w6a9);
      force[1] = force[1] + O::sum(a.w6c1);
      force[2] = force[2] + O::sum(a.w6d9);
    };
    wingFlow(+1);
    wing(t.aileronLeft, +1);
    wingFlow(-1);
    wing(t.aileronRight, -1);

    // The engine and propeller, the undercarriage.
    if (!isGlider(aircraft)) {
      S thrust{}, torque{};
      if (engineHook)
        engineHook(*this, thrust, torque);
      else
        engine(raw(0x1999), thrust, torque);
      force[0] = force[0] + thrust;
      omegaDot[2] = omegaDot[2] + torque;
    }
    {
      S f[3]{}, m[3]{};
      if (groundHook)
        groundHook(*this, f, m);
      else if (ground)
        undercarriage(f, m);
      for (int i = 0; i < 3; ++i) force[i] = force[i] + f[i];
      omegaDot[1] = omegaDot[1] + m[0];
      omegaDot[0] = omegaDot[0] + m[1];
      omegaDot[2] = omegaDot[2] + m[2];
    }
    for (int i = 0; i < 3; ++i) a.bodyAccel[i] = t.inverseMass * force[i];
    Body<S> &b = body;
    b.s[7].a = a.k1acb59 + a.k1acb29 - a.bodyAccel[1] -
               t.k1acab5 * (t.k1acacd * eval.x[7] + t.k1acae9 * eval.v[7]);
    b.s[8].a = a.k1acb5d + a.k1acb2d - a.bodyAccel[2] -
               t.k1acab5 * (t.k1acad1 * eval.x[8] + t.k1acaf9 * eval.v[8]);
    effects(raw(0x10000));
    b.s[9].a = t.k1acac5 *
               ((two * a.s609 - t.k1acad5 * eval.x[9]) - t.k1acb0d * eval.v[9]);
    b.s[10].a = t.k1acac9 * ((raw(-0x20000) * a.s60d - t.k1acad9 * eval.x[10]) -
                             t.k1acb21 * eval.v[10]);
    a.load = t.inverseMass * force[2];
    toWorld(force);
    if (towed) pull();
    for (int i = 0; i < 3; ++i) omegaDot[i] = omegaDot[i] * t.inverseInertia[i];
  }

  // 0x11A10: what the rope's force is, times the way from the tow plane to the
  // glider (its speed: the glider's less the tow plane's). A spring of 50 m,
  // which pulls while the rope is shorter, and a damper, which does the towing:
  // it pulls while the two move apart. Never more than 0: a rope doesn't push.
  static S ropeForce(const S way[3], const S speed[3]) {
    const S length = fufixed::scalarLength(way[0], way[1], way[2]);
    const S damping =
        fufixed::scalarSqrt(raw(0x500000) * raw(0x20000)) *
        (way[0] * speed[0] + way[1] * speed[1] + way[2] * speed[2]) / length;
    const S force =
        raw(-0x20000) * (raw(0x320000) / length - raw(0x10000)) - damping;
    return S{} < force ? S{} : force;
  }

  // 0x7280E: the rope, on the forces in world axes. It breaks when it pulls too
  // hard to the side, up or down.
  void pull() {
    S f[3], speed[3];
    for (int i = 0; i < 3; ++i) {
      f[i] = eval.x[i] - towAt[i];
      speed[i] = eval.v[i] - towSpeed[i];
    }
    const S k = ropeForce(f, speed);
    for (int i = 0; i < 3; ++i) {
      f[i] = k * f[i];
      force[i] = force[i] + f[i];
    }
    toBody(f);
    const S most = raw(0x12C0000), arm = raw(0x70000); // 300; 0x156A6C
    if (most < abs(f[1]) || most < abs(f[2])) towed = false;
    omegaDot[0] = omegaDot[0] + arm * f[2];
    omegaDot[2] = omegaDot[2] + (-arm) * f[1];
  }

  // 0x662CC: the force (body axes) and the moments (pitch, roll, yaw) of what
  // touches the ground. Each point is a damped spring straight up and a
  // friction that grows with its speed.
  void undercarriage(S force[3], S moment[3]) {
    const Parameters<S> &p = params;
    const S one = raw(0x10000), two = raw(0x20000);
    touching = sliding = 0;

    const S q0 = eval.x[3], q1 = eval.x[4], q2 = eval.x[5], q3 = eval.x[6];
    const S toWorld[3][3] = {
        {q0 * q0 + q1 * q1 - q2 * q2 - q3 * q3, two * (q1 * q2 - q0 * q3),
         two * (q1 * q3 + q0 * q2)},
        {two * (q1 * q2 + q0 * q3), q0 * q0 - q1 * q1 + q2 * q2 - q3 * q3,
         two * (q2 * q3 - q0 * q1)},
        {two * (q1 * q3 + (-q0) * q2), two * (q0 * q1 + q2 * q3),
         q0 * q0 - q1 * q1 - q2 * q2 + q3 * q3}};
    const auto turn = [&](S v[3]) { // 0x66F30: body to world
      const S a = v[0], b = v[1], c = v[2];
      for (int i = 0; i < 3; ++i)
        v[i] = a * toWorld[i][0] + b * toWorld[i][1] + c * toWorld[i][2];
    };
    const auto turnBack = [&](S v[3]) { // 0x66FFC: world to body
      const S a = v[0], b = v[1], c = v[2];
      for (int i = 0; i < 3; ++i)
        v[i] = a * toWorld[0][i] + b * toWorld[1][i] + c * toWorld[2][i];
    };
    S steerSin{}, steerCos{};
    Ang::sinCos(p.tailSteering * rudder, steerSin, steerCos);

    S noseX = one, noseY{}; // level, one long
    if (limitAlongNose) {
      const S x = toWorld[0][0], y = toWorld[1][0];
      if (const S size = fufixed::scalarSqrt(x * x + y * y);
          raw(0x1000) < size) { // not pointing straight up or down
        noseX = x / size;
        noseY = y / size;
      }
    }

    const S height = eval.x[2] - ground(eval.x[0], eval.x[1]);
    if (!(height < two * p.contactReach)) return;
    if (height < raw(-0x8000)) { // under the ground: put back on it
      eval.x[2] = eval.x[2] - height;
      body.s[2].x = eval.x[2];
      body.s[2].v = raw(-0x1999) * body.s[2].v;
      eval.v[2] = body.s[2].v;
    }

    for (int k = 0; k < 8; ++k) {
      const S *arm = p.contacts + 4 * k;
      const S kind = arm[3];
      S at[3] = {arm[0], arm[1], arm[2]};
      turn(at);
      for (int i = 0; i < 3; ++i) at[i] = at[i] + eval.x[i];
      const S surface = ground(at[0], at[1]) + p.contactHeight;
      if (!(at[2] < surface)) continue;
      touching |= 1u << k;
      S depth = surface - at[2];
      // 20 in the setting the game starts with, 10 in the strict one (0x73A24).
      if (raw(strict ? 0xA0000 : 0x140000) * p.contactHeight < depth)
        tooDeep = true;
      if (const S most = raw(0xA0000) * p.contactHeight; most < depth)
        depth = most;

      S v[3] = {(-arm[1]) * omega[2] + arm[2] * omega[0],
                (-arm[2]) * omega[1] + arm[0] * omega[2],
                (-arm[0]) * omega[0] + arm[1] * omega[1]};
      turn(v);
      for (int i = 0; i < 3; ++i) v[i] = v[i] + eval.v[i];
      if (limitAlongNose) {
        const S x = v[0], y = v[1];
        v[0] = x * noseX + y * noseY;
        v[1] = y * noseX - x * noseY;
      }
      for (int i = 0; i < 3; ++i) {
        const S fastest = raw(0x140000);
        if (fastest < v[i]) v[i] = fastest;
        if (v[i] < -fastest) v[i] = -fastest;
      }
      if (limitAlongNose) {
        const S along = v[0], across = v[1];
        v[0] = along * noseX - across * noseY;
        v[1] = along * noseY + across * noseX;
      }

      S up[3] = {S{}, S{}, one};
      turnBack(up);
      const S spring = raw(0x3200000) * depth - raw(0x500000) * v[2];
      S drag[3];
      for (int i = 0; i < 3; ++i) {
        up[i] = spring * up[i];
        drag[i] = raw(-0xF0000) * v[i];
      }
      turnBack(drag);
      if (kind == two) { // the tail wheel turns with the rudder
        drag[0] = (two * steerSin) * drag[0];
        drag[1] = (two * steerCos) * drag[1];
      } else if (kind == one) {
        const S five = raw(0x50000);
        if (!((k == 1 && brakeRight) || (k == 2 && brakeLeft))) {
          drag[0] = raw(0x3333) * drag[0];
          drag[1] = raw(0x40000) * drag[1];
        } else if (drag[0] < raw(0xA0000)) {
          drag[0] = five * drag[0];
          drag[1] = five * drag[1];
        }
      }
      S f[3];
      for (int i = 0; i < 3; ++i) {
        f[i] = up[i] + drag[i];
        force[i] = force[i] + f[i];
      }
      const S share = raw(0xE666);
      moment[0] = moment[0] + share * (arm[1] * f[2] - arm[2] * f[1]);
      moment[1] = moment[1] + share * (arm[2] * f[0] - arm[0] * f[2]);
      moment[2] = moment[2] + share * (arm[0] * f[1] - arm[1] * f[0]);
      if (towed && kind == one) // all there is so far; it keeps straight so
        for (int i = 0; i < 3; ++i) moment[i] = raw(0x1999) * moment[i];

      if (one < abs(v[0]) || one < abs(v[1])) sliding |= 1u << k;
      if (k == 3) {
        noseStruck = true;
        throttle = S{};
        eval.v[11] = S{};
        body.s[11].v = S{};
      }
    }
  }

  // --- what breaks the aircraft (the frame's checks, 0x3773C to 0x3795C) ---
  // The game allows more than the aircraft's limits: 1.8 times them in the
  // setting it starts with, the Sukhoi's 1.6 times; in the strict one 1.5 and
  // 1.3 times.
  S margin() const {
    const bool sukhoi = aircraft == fu::Aircraft::Sukhoi;
    if (strict) return raw(sukhoi ? 0x14CCC : 0x18000);
    return raw(sukhoi ? 0x19999 : 0x1CCCC);
  }
  // The load and the airspeed as shares of what breaks the aircraft (over 1);
  // 0 without limits. A load against the limit's sign gives a negative share,
  // so the larger one counts.
  S loadShare() const {
    const S *limits = params.limits;
    if (limits[0] == S{} || limits[1] == S{}) return S{};
    const S load = raw(0x1A1F) * aero.load; // in g (0x4FC60)
    const S pull = load / (margin() * limits[0]),
            push = load / (margin() * limits[1]);
    return push > pull ? push : pull;
  }
  S speedShare() const {
    if (params.limits[2] == S{}) return S{};
    const S speed = raw(0x23B64) * aero.air[0]; // the gauges' (0x4FC44)
    return speed / (raw(0xDC28) * margin() * params.limits[2]); // 0.86
  }
  // Checked after each step; the game does it before the next. Anything but a
  // wheel touching when a point went too deep, then the load, on the ground
  // or in the air, then the airspeed.
  CrashCause failure() const {
    if (tooDeep && (touching & ~7u)) return CrashCause::Ground;
    if (!overstressed()) return CrashCause::None;
    if (loadShare() > raw(0x10000))
      return touching ? CrashCause::Ground : CrashCause::Load;
    return CrashCause::Airspeed;
  }
  bool overstressed() const {
    return loadShare() > raw(0x10000) || speedShare() > raw(0x10000);
  }

  // The body's rates about (aft, right, up): 2 q* q'.
  std::array<S, 3> bodyRates() const {
    const Body<S> &b = body;
    const S q0 = b.q(0).x, q1 = b.q(1).x, q2 = b.q(2).x, q3 = b.q(3).x;
    const S d0 = b.q(0).v, d1 = b.q(1).v, d2 = b.q(2).v, d3 = b.q(3).v;
    const S two = raw(0x20000);
    return {two * (q0 * d1 + q3 * d2 - q2 * d3 - q1 * d0),
            two * (q0 * d2 + (-q3) * d1 + q1 * d3 - q2 * d0),
            two * (q0 * d3 + q2 * d1 - q1 * d2 - q3 * d0)};
  }
  void setBodyRates(const std::array<S, 3> &w) {
    Body<S> &b = body;
    const S q0 = b.q(0).x, q1 = b.q(1).x, q2 = b.q(2).x, q3 = b.q(3).x;
    const S half = raw(0x8000);
    b.q(0).v = -half * (q1 * w[0] + q2 * w[1] + q3 * w[2]);
    b.q(1).v = half * (q0 * w[0] + q2 * w[2] - q3 * w[1]);
    b.q(2).v = half * (q0 * w[1] + q3 * w[0] - q1 * w[2]);
    b.q(3).v = half * (q0 * w[2] + q1 * w[1] - q2 * w[0]);
    omega[0] = w[1]; // kept about (right, aft, up)
    omega[1] = w[0];
    omega[2] = w[2];
  }
  // 0x7DA34: an aircraft that breaks from its load or speed turns at least a
  // little, for its parts to come apart.
  void tumble() {
    auto w = bodyRates();
    const auto atLeast = [](S &v, S least) {
      if (abs(v) < least) v = v < S{} ? -least : least;
    };
    atLeast(w[1], raw(0x8000));
    atLeast(w[2], raw(0x1999));
    setBodyRates(w);
  }
  // 0x7D71C: one that spun itself apart, back in the last sound attitude and
  // turning at 5 rad/s at most about each axis.
  void spinApart() {
    crashed = 100;
    for (int i = 0; i < 4; ++i) body.q(i) = lastGood.q(i);
    auto w = bodyRates();
    const S most = raw(0x50000);
    for (S &v : w) v = v > most ? most : v < -most ? -most : v;
    setBodyRates(w);
  }

  // --- the frame (0x36BB4) ---
  S elevator{}, aileron{}, rudder{}; // 0x18A19C, 0x18A198, 0x18A190

  // The joystick's way: positions -127..127 (roll right and pitch back
  // positive), the throttle lever 0..127. Aileron and rudder follow the
  // cube of the position. The game's keyboard filter (0x189610-0x189624)
  // is not ported: the host smooths keys.
  void controls(int pitch, int roll, int yaw, int lever) {
    const Parameters<S> &p = params;
    tooDeep = noseStruck = false;
    throttle = raw((lever < 0 ? 0 : lever) * 0x10000);
    auto cubic = [](int v) {
      const S l = raw(0x9FB) * raw((v < 0 ? -v : v) * 0x10000);
      S c = l * l * l;
      if (v < 0) c = c * raw(-0x10000);
      return c;
    };
    aileron = p.aileronGain * cubic(roll);
    elevator = p.elevatorGain * raw(pitch * 0x10000);
    rudder = p.rudderGain * cubic(yaw);
    auto limit = [](S &v, S gain) {
      const S m = abs(raw(0x7F0000) * gain);
      if (v > m) v = m;
      if (-m > v) v = -m;
    };
    limit(elevator, p.elevatorGain);
    limit(aileron, p.aileronGain);
    limit(rudder, p.rudderGain);
    Ang::sinCos(-rudder, aero.rudderSin, aero.rudderCos);
    Ang::sinCos(-elevator, aero.elevatorSin, aero.elevatorCos);
    Ang::sinCos(aileron, aero.aileronSin, aero.aileronCos);
  }

  // Integrates a frame's time in steps of 0.03 s; a remainder of 0.01 s or
  // less is dropped, as in the game.
  void frame(S dt) {
    const S step = raw(0x7AE);
    while (step < dt) {
      this->step(step);
      dt = dt - step;
    }
    if (dt > raw(0x28F)) this->step(dt);
  }

  // 0x7CCFC: one step of Heun's method, then the quaternion's constraint.
  void step(S dt) {
    Body<S> &b = body;
    halfStep = dt;
    if (crashed) return;
    for (int j = 0; j < 12; ++j) {
      eval.x[j] = b.s[j].x;
      eval.v[j] = b.s[j].v;
    }
    halfStep = raw(0x8000) * dt;
    std::array<S, 12> k1, k2;
    derivative();
    for (int j = 0; j < 12; ++j) k1[j] = dt * b.s[j].a;
    for (int j = 0; j < 12; ++j) {
      eval.x[j] = b.s[j].x + dt * b.s[j].v;
      eval.v[j] = b.s[j].v + k1[j];
    }
    derivative();
    for (int j = 0; j < 12; ++j) k2[j] = dt * b.s[j].a;

    const S one = raw(0x10000), half = raw(0x8000);
    auto norm = [&] {
      return b.q(3).x * b.q(3).x + b.q(2).x * b.q(2).x + b.q(1).x * b.q(1).x +
             b.q(0).x * b.q(0).x;
    };
    const S pull = (one - norm()) * raw(0xA0000);
    std::array<S, 12> drift{};
    for (int i = 0; i < 4; ++i) drift[3 + i] = b.q(i).x * pull;
    for (int j = 0; j < 12; ++j) {
      Slot<S> &s = b.s[j];
      // The last term is dt^3 a / 2, not dt^2 a / 2, as in the game.
      const S curve = half * (dt * dt * k1[j]);
      s.x = s.x + dt * (s.v + drift[j]) + curve;
      s.v = s.v + half * (k1[j] + k2[j]);
      if (j == 11 && s.v < S{}) s.v = S{};
    }
    if (invulnerable) return;

    const S q0 = b.q(0).x, q1 = b.q(1).x, q2 = b.q(2).x, q3 = b.q(3).x;
    const S rate = raw(0x20000) * ((-q3) * b.q(1).v + q0 * b.q(2).v +
                                   q1 * b.q(3).v - q2 * b.q(0).v);
    const S limit = raw(isGlider(aircraft) ? 0xA0000 : 0x140000);
    if (abs(rate) > limit) {
      spinApart();
      return;
    }
    S error = one - norm();
    if (abs(error) < raw(0x28F)) lastGood = b;
    for (int n = 0; abs(error) > raw(0xCCC); ++n) {
      if (n > 100 && !invulnerable) {
        spinApart();
        return;
      }
      const S k = raw(0xA0000) * error;
      for (int i = 0; i < 4; ++i) b.q(i).v = b.q(i).v + k * b.q(i).x;
      for (int i = 0; i < 4; ++i) b.q(i).x = b.q(i).x + raw(0x28F) * b.q(i).v;
      error = one - norm();
    }
  }

  static S abs(S v) { return v < S{} ? -v : v; }
};

} // namespace fuengine::fu1995
