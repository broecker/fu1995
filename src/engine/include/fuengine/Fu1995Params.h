// The parameters of Flight Unlimited's flight model for one aircraft, as the
// port reads them. The game sets them up in code at the start of a flight
// (0x39ED0 and its like, one routine per aircraft, then 0x399E4 and 0x2E404
// for the tables); none of them are in this repository.
#pragma once

#include <array>
#include <cstdint>

#include "fuengine/Fu1995Math.h"

namespace fuengine::fu1995 {

// Tables and constants of the aircraft that the aerodynamics read.
template <fufixed::Scalar S> struct Parameters {
  using M36 = std::array<S, 36>;
  using T18 = std::array<S, 18>;
  M36 m1808b4{}, m1816c4{}, m182bf4{}, m183a04{}, m184844{}, m185654{},
      m186b9c{}, m1879ac{};
  T18 t1824d4{}, t186464{};
  V6<S> a182bdc{}, a184814{}, a18482c{}, a186b6c{}, a186b84{}, a1887bc{},
      a1887d4{};
  S circulationLimit{}; // 0x18A174
  S k19d78c{}, k19d790{}, k19d794{}, k19d798{}, k19d79c{};
  S incidence{};          // 0x19D7A0
  S tailCos{}, tailSin{}; // 0x19D7A8, 0x19D7A4
  S washWing{};           // 0x19D7AC, propeller wash on the wing per rad/s
  S washTail{};           // 0x19D7B0
  S gliderAngle{};        // 0x19D7C0
  S airbrake{};           // 0x19D7C4
  S half{};               // 0x1ACA51 (0.5)
  S aileronLeft{}, aileronRight{}; // 0x1ACA55, 0x1ACA59 (+1, -1)
  // The body's parameters (0x1AD930 + 124 * body, copied from 0x19D750).
  S inverseMass{};          // +0x54
  S inverseInertia[3]{};    // +0x58, +0x5C, +0x60: roll, pitch, yaw
  S engineInverseInertia{}; // +0x68
  S engineFriction{};       // +0x6C, per rad/s
  S engineThrottleGain{};   // +0x70, per lever step
  S gravity{};              // +0x74
  // The engine's coupling to the airframe.
  S throttleIdle{};    // 0x18A1D4, added to the lever
  S gyroScale{};       // 0x18A1D8
  S torqueScale{};     // 0x19D7B4
  S seaLevelDensity{}; // 0x18A170
  // The controls (0x36BB4): stick positions -127..127 times these.
  S elevatorGain{}; // 0x19D774, linear
  S aileronGain{};  // 0x19D778, on the cube of the position
  S rudderGain{};   // 0x19D77C, on the cube of the position
  // Structural limits (0x19D600 + 12 * aircraft): load in g, both ways,
  // and airspeed in the gauges' unit; 0: none.
  S limits[3]{};
  // The propeller (0x742FC): five blade sections by five positions.
  S propRadius{}; // 0x19D72C
  S pitchSlope{}; // 0x19D730
  S rootPitch{};  // 0x19D734, rad
  S pitchScale{}; // 0x19D73C
  S bladeLift{};  // 0x19D740
  S bladeDrag{};  // 0x19D744
  S pFactor{};    // 0x19D748
  S halfTurn{};   // 0x1ACD1C (pi)
  // The undercarriage (0x662CC): eight points that can touch the ground, four
  // values each: x aft, y right and z up in m, and what it is: 2 the tail
  // wheel, 1 a main wheel, 0 nose, fin, canopy or wing tip.
  S contacts[32]{};
  S contactHeight{}; // body +0x64: it touches from this far above the ground
  S contactReach{};  // 0x19D67C: nothing touches from twice this far up
  S tailSteering{};  // 0x19D780: the tail wheel's angle per rudder
  // Slots 7 to 10: springs and dampers driven by the accelerations.
  S k1acab5{}, k1acacd{}, k1acae9{}, k1acad1{}, k1acaf9{};
  S k1acac5{}, k1acad5{}, k1acb0d{}, k1acac9{}, k1acad9{}, k1acb21{};
};

// Every parameter with the address the game keeps it at, in a fixed order:
// the order of the parameters file (research/oracle/fu1995_params.cpp).
// Tables are the game's entry 11 (address + 144 * 11, or 72 * 11).
template <fufixed::Scalar S, class F>
void forEachParameter(Parameters<S> &p, F &&f) {
  constexpr uint32_t kBody = 0x1AD930;
  f("inverseMass", &p.inverseMass, 1, kBody + 0x54);
  f("inverseInertia", p.inverseInertia, 3, kBody + 0x58);
  f("engineInverseInertia", &p.engineInverseInertia, 1, kBody + 0x68);
  f("engineFriction", &p.engineFriction, 1, kBody + 0x6C);
  f("engineThrottleGain", &p.engineThrottleGain, 1, kBody + 0x70);
  f("gravity", &p.gravity, 1, kBody + 0x74);
  f("throttleIdle", &p.throttleIdle, 1, 0x18A1D4);
  f("gyroScale", &p.gyroScale, 1, 0x18A1D8);
  f("torqueScale", &p.torqueScale, 1, 0x19D7B4);
  f("seaLevelDensity", &p.seaLevelDensity, 1, 0x18A170);
  f("elevatorGain", &p.elevatorGain, 1, 0x19D774);
  f("aileronGain", &p.aileronGain, 1, 0x19D778);
  f("rudderGain", &p.rudderGain, 1, 0x19D77C);
  f("limits", p.limits, 3, 0); // address depends on the aircraft
  f("m1808b4", p.m1808b4.data(), 36, 0x1808B4 + 144 * 11);
  f("m1816c4", p.m1816c4.data(), 36, 0x1816C4 + 144 * 11);
  f("m182bf4", p.m182bf4.data(), 36, 0x182BF4 + 144 * 11);
  f("m183a04", p.m183a04.data(), 36, 0x183A04 + 144 * 11);
  f("m184844", p.m184844.data(), 36, 0x184844 + 144 * 11);
  f("m185654", p.m185654.data(), 36, 0x185654 + 144 * 11);
  f("m186b9c", p.m186b9c.data(), 36, 0x186B9C + 144 * 11);
  f("m1879ac", p.m1879ac.data(), 36, 0x1879AC + 144 * 11);
  f("t1824d4", p.t1824d4.data(), 18, 0x1824D4 + 72 * 11);
  f("t186464", p.t186464.data(), 18, 0x186464 + 72 * 11);
  f("a182bdc", p.a182bdc.data(), 6, 0x182BDC);
  f("a184814", p.a184814.data(), 6, 0x184814);
  f("a18482c", p.a18482c.data(), 6, 0x18482C);
  f("a186b6c", p.a186b6c.data(), 6, 0x186B6C);
  f("a186b84", p.a186b84.data(), 6, 0x186B84);
  f("a1887bc", p.a1887bc.data(), 6, 0x1887BC);
  f("a1887d4", p.a1887d4.data(), 6, 0x1887D4);
  f("circulationLimit", &p.circulationLimit, 1, 0x18A174);
  f("k19d78c", &p.k19d78c, 1, 0x19D78C);
  f("k19d790", &p.k19d790, 1, 0x19D790);
  f("k19d794", &p.k19d794, 1, 0x19D794);
  f("k19d798", &p.k19d798, 1, 0x19D798);
  f("k19d79c", &p.k19d79c, 1, 0x19D79C);
  f("incidence", &p.incidence, 1, 0x19D7A0);
  f("tailSin", &p.tailSin, 1, 0x19D7A4);
  f("tailCos", &p.tailCos, 1, 0x19D7A8);
  f("washWing", &p.washWing, 1, 0x19D7AC);
  f("washTail", &p.washTail, 1, 0x19D7B0);
  f("gliderAngle", &p.gliderAngle, 1, 0x19D7C0);
  f("airbrake", &p.airbrake, 1, 0x19D7C4);
  f("half", &p.half, 1, 0x1ACA51);
  f("aileronLeft", &p.aileronLeft, 1, 0x1ACA55);
  f("aileronRight", &p.aileronRight, 1, 0x1ACA59);
  f("propRadius", &p.propRadius, 1, 0x19D72C);
  f("pitchSlope", &p.pitchSlope, 1, 0x19D730);
  f("rootPitch", &p.rootPitch, 1, 0x19D734);
  f("pitchScale", &p.pitchScale, 1, 0x19D73C);
  f("bladeLift", &p.bladeLift, 1, 0x19D740);
  f("bladeDrag", &p.bladeDrag, 1, 0x19D744);
  f("pFactor", &p.pFactor, 1, 0x19D748);
  f("halfTurn", &p.halfTurn, 1, 0x1ACD1C);
  f("contacts", p.contacts, 32, 0x19D6AC);
  f("contactHeight", &p.contactHeight, 1, kBody + 0x64);
  f("contactReach", &p.contactReach, 1, 0x19D67C);
  f("tailSteering", &p.tailSteering, 1, 0x19D780);
  f("k1acab5", &p.k1acab5, 1, 0x1ACAB5);
  f("k1acacd", &p.k1acacd, 1, 0x1ACACD);
  f("k1acae9", &p.k1acae9, 1, 0x1ACAE9);
  f("k1acad1", &p.k1acad1, 1, 0x1ACAD1);
  f("k1acaf9", &p.k1acaf9, 1, 0x1ACAF9);
  f("k1acac5", &p.k1acac5, 1, 0x1ACAC5);
  f("k1acad5", &p.k1acad5, 1, 0x1ACAD5);
  f("k1acb0d", &p.k1acb0d, 1, 0x1ACB0D);
  f("k1acac9", &p.k1acac9, 1, 0x1ACAC9);
  f("k1acad9", &p.k1acad9, 1, 0x1ACAD9);
  f("k1acb21", &p.k1acb21, 1, 0x1ACB21);
}

} // namespace fuengine::fu1995
