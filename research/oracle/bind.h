// Shared by the checks: the port's model filled from a dump's memory, and
// the bindings between the port's members and the game's globals.
#pragma once

#include <cstdlib>
#include <cstring>
#include <vector>

#include "fuengine/Fu1995Model.h"
#include "oracle.h"

using fufixed::Fixed16;
using S = Fixed16;
using M = fuengine::fu1995::Model<S>;
inline S fx(uint32_t a) { return S::fromRaw(oracle::i32(a)); }
inline void put(uint32_t a, S v) { oracle::i32(a) = v.raw(); }
constexpr uint32_t kBody = 0x189628, kEval = 0x1ACDF0, kParams = 0x1AD930;
using oracle::call;
using oracle::i32;
using oracle::mem;
using oracle::Regs;

struct Binding {
  const char *name;
  S *p;
  uint32_t address;
  int count;
};

inline std::vector<Binding> aeroBindings(M &m) {
  auto &a = m.aero;
  std::vector<Binding> b = {
      {"q", a.q, 0x1ACA5D, 4},
      {"dq", a.dq, 0x1ACA6D, 4},
      {"omega", m.omega, 0x1AC691, 3},
      {"air", a.air, 0x1AC615, 3},
      {"s629", &a.s629, 0x1AC629, 1},
      {"s62d", &a.s62d, 0x1AC62D, 1},
      {"s631", &a.s631, 0x1AC631, 1},
      {"s635", &a.s635, 0x1AC635, 1},
      {"s639", &a.s639, 0x1AC639, 1},
      {"s63d", &a.s63d, 0x1AC63D, 1},
      {"s641", &a.s641, 0x1AC641, 1},
      {"s645", &a.s645, 0x1AC645, 1},
      {"s649", &a.s649, 0x1AC649, 1},
      {"s64d", &a.s64d, 0x1AC64D, 1},
      {"s651", &a.s651, 0x1AC651, 1},
      {"s655", &a.s655, 0x1AC655, 1},
      {"s659", &a.s659, 0x1AC659, 1},
      {"s65d", &a.s65d, 0x1AC65D, 1},
      {"s661", &a.s661, 0x1AC661, 1},
      {"s665", &a.s665, 0x1AC665, 1},
      {"s669", &a.s669, 0x1AC669, 1},
      {"s66d", &a.s66d, 0x1AC66D, 1},
      {"s5a0", &a.s5a0, 0x1AC5A0, 1},
      {"s5a4", &a.s5a4, 0x1AC5A4, 1},
      {"s5ad", &a.s5ad, 0x1AC5AD, 1},
      {"s5b1", &a.s5b1, 0x1AC5B1, 1},
      {"s5ba", &a.s5ba, 0x1AC5BA, 1},
      {"s5be", &a.s5be, 0x1AC5BE, 1},
      {"s5c7", &a.s5c7, 0x1AC5C7, 1},
      {"s5cb", &a.s5cb, 0x1AC5CB, 1},
      {"s609", &a.s609, 0x1AC609, 1},
      {"s60d", &a.s60d, 0x1AC60D, 1},
      {"hatRate", &m.hatRate, 0x1AC611, 1},
      {"load", &a.load, 0x1ACA95, 1},
      {"bodyAccel", a.bodyAccel, 0x1ACB3D, 3},
      {"k1acb29", &a.k1acb29, 0x1ACB29, 1},
      {"k1acb2d", &a.k1acb2d, 0x1ACB2D, 1},
      {"k1acb59", &a.k1acb59, 0x1ACB59, 1},
      {"k1acb5d", &a.k1acb5d, 0x1ACB5D, 1},
      {"force", m.force, 0x1ACA89, 3},
      {"omegaDot", m.omegaDot, 0x1AC69D, 3},
      {"density", &m.density, 0x18A16C, 1},
      {"densityRatio", &m.densityRatio, 0x156A90, 1},
      {"evalx0", &m.eval.x[0], 0x1ACDF0, 1},
      {"evalv11", &m.eval.v[11], 0x1ACE78, 1},
  };
  struct {
    const char *n;
    fuengine::fu1995::V6<S> *v;
    uint32_t a;
  } vs[] = {{"w6a9", &a.w6a9, 0x1AC6A9}, {"w6c1", &a.w6c1, 0x1AC6C1},
            {"w6d9", &a.w6d9, 0x1AC6D9}, {"w6f1", &a.w6f1, 0x1AC6F1},
            {"w709", &a.w709, 0x1AC709}, {"w721", &a.w721, 0x1AC721},
            {"w739", &a.w739, 0x1AC739}, {"w751", &a.w751, 0x1AC751},
            {"w769", &a.w769, 0x1AC769}, {"w799", &a.w799, 0x1AC799},
            {"w7b1", &a.w7b1, 0x1AC7B1}, {"w7c9", &a.w7c9, 0x1AC7C9},
            {"w7e1", &a.w7e1, 0x1AC7E1}, {"w7f9", &a.w7f9, 0x1AC7F9},
            {"w811", &a.w811, 0x1AC811}, {"w841", &a.w841, 0x1AC841},
            {"w859", &a.w859, 0x1AC859}, {"w871", &a.w871, 0x1AC871},
            {"w889", &a.w889, 0x1AC889}, {"w8a1", &a.w8a1, 0x1AC8A1},
            {"w8b9", &a.w8b9, 0x1AC8B9}, {"w8d1", &a.w8d1, 0x1AC8D1},
            {"w8e9", &a.w8e9, 0x1AC8E9}, {"w901", &a.w901, 0x1AC901},
            {"w919", &a.w919, 0x1AC919}, {"w931", &a.w931, 0x1AC931},
            {"w949", &a.w949, 0x1AC949}, {"w961", &a.w961, 0x1AC961},
            {"w979", &a.w979, 0x1AC979}, {"w991", &a.w991, 0x1AC991},
            {"w9a9", &a.w9a9, 0x1AC9A9}, {"w9c1", &a.w9c1, 0x1AC9C1},
            {"w9d9", &a.w9d9, 0x1AC9D9}, {"w9f1", &a.w9f1, 0x1AC9F1},
            {"wa09", &a.wa09, 0x1ACA09}, {"wa21", &a.wa21, 0x1ACA21},
            {"wa39", &a.wa39, 0x1ACA39}};
  for (auto &v : vs) b.push_back({v.n, v.v->data(), v.a, 6});
  return b;
}

inline void readBody(fuengine::fu1995::Body<S> &b) {
  for (int j = 0; j < 12; ++j) {
    b.s[j].x = fx(kBody + 12 * j);
    b.s[j].v = fx(kBody + 12 * j + 4);
    b.s[j].a = fx(kBody + 12 * j + 8);
  }
}
inline void writeBody(const fuengine::fu1995::Body<S> &b) {
  for (int j = 0; j < 12; ++j) {
    put(kBody + 12 * j, b.s[j].x);
    put(kBody + 12 * j + 4, b.s[j].v);
    put(kBody + 12 * j + 8, b.s[j].a);
  }
}
template <size_t N> void readArray(std::array<S, N> &a, uint32_t address) {
  for (size_t i = 0; i < N; ++i) a[i] = fx(address + 4 * uint32_t(i));
}

// The port's state into the game's memory, as the game's frame would leave
// it: the body, what the derivative read, everything the aerodynamics keep,
// the throttle and the crash.
inline void writeState(const M &m) {
  writeBody(m.body);
  for (int j = 0; j < 12; ++j) {
    put(kEval + 12 * j, m.eval.x[j]);
    put(kEval + 12 * j + 4, m.eval.v[j]);
  }
  for (auto &b : aeroBindings(const_cast<M &>(m)))
    for (int i = 0; i < b.count; ++i) put(b.address + 4 * i, b.p[i]);
  put(0x18A194, m.throttle);
  put(0x18A19C, m.elevator); // the snap roll's check reads it
  put(0x18A198, m.aileron);
  put(0x18A190, m.rudder);
  i32(0x1AF108) = m.crashed;
}

// The game's terrain height (0x602A4) at a point.
inline S gameGround(S x, S y) {
  int32_t *at = reinterpret_cast<int32_t *>(uintptr_t(0x50000020));
  at[0] = x.raw(), at[1] = y.raw();
  Regs r;
  r.eax = 0x50000020, r.edx = 0x50000024, r.ebx = 0x50000028;
  call(0x602A4, r);
  return S::fromRaw(at[2]);
}

inline void fromMemory(M &m) {
  readBody(m.body);
  for (int j = 0; j < 12; ++j) {
    m.eval.x[j] = fx(kEval + 12 * j);
    m.eval.v[j] = fx(kEval + 12 * j + 4);
  }
  m.crashed = i32(0x1AF108);
  m.strict = *reinterpret_cast<const int32_t *>(mem(0x1895F0)) == 0;
  m.invulnerable = *mem(0x138EF0) != 0;
  m.aircraft = fu::aircraftFromIndex(i32(0x19D5FC)).value();
  m.throttle = fx(0x18A194);
  m.params.throttleIdle = fx(0x18A1D4);
  m.torqueEffects = *mem(0x138F98) != 0;
  m.params.gyroScale = fx(0x18A1D8);
  m.params.torqueScale = fx(0x19D7B4);
  m.params.seaLevelDensity = fx(0x18A170);
  m.density = fx(0x18A16C);
  m.densityRatio = fx(0x156A90);
  m.viewMode = *mem(0x1AAA68);
  m.hat[0] = int8_t(*mem(0x19DFD4));
  m.hat[1] = int8_t(*mem(0x19DFD5));
  auto &p = m.params;
  p.inverseMass = fx(kParams + 0x54);
  p.engineInverseInertia = fx(kParams + 0x68);
  p.engineFriction = fx(kParams + 0x6C);
  p.engineThrottleGain = fx(kParams + 0x70);
  p.gravity = fx(kParams + 0x74);
  auto &t = m.params;
  readArray(t.m1808b4, 0x1808B4 + 144 * 11);
  readArray(t.m1816c4, 0x1816C4 + 144 * 11);
  readArray(t.m182bf4, 0x182BF4 + 144 * 11);
  readArray(t.m183a04, 0x183A04 + 144 * 11);
  readArray(t.m184844, 0x184844 + 144 * 11);
  readArray(t.m185654, 0x185654 + 144 * 11);
  readArray(t.m186b9c, 0x186B9C + 144 * 11);
  readArray(t.m1879ac, 0x1879AC + 144 * 11);
  readArray(t.t1824d4, 0x1824D4 + 72 * 11);
  readArray(t.t186464, 0x186464 + 72 * 11);
  readArray(t.a182bdc, 0x182BDC);
  readArray(t.a184814, 0x184814);
  readArray(t.a18482c, 0x18482C);
  readArray(t.a186b6c, 0x186B6C);
  readArray(t.a186b84, 0x186B84);
  readArray(t.a1887bc, 0x1887BC);
  readArray(t.a1887d4, 0x1887D4);
  t.elevatorGain = fx(0x19D774);
  t.aileronGain = fx(0x19D778);
  t.rudderGain = fx(0x19D77C);
  for (int i = 0; i < 3; ++i)
    t.limits[i] = fx(0x19D600 + 12 * aircraftIndex(m.aircraft) + 4 * i);
  t.circulationLimit = fx(0x18A174);
  t.k19d78c = fx(0x19D78C);
  t.k19d790 = fx(0x19D790);
  t.k19d794 = fx(0x19D794);
  t.k19d798 = fx(0x19D798);
  t.k19d79c = fx(0x19D79C);
  t.incidence = fx(0x19D7A0);
  t.tailSin = fx(0x19D7A4);
  t.tailCos = fx(0x19D7A8);
  t.washWing = fx(0x19D7AC);
  t.washTail = fx(0x19D7B0);
  t.gliderAngle = fx(0x19D7C0);
  t.airbrake = fx(0x19D7C4);
  t.half = fx(0x1ACA51);
  t.aileronLeft = fx(0x1ACA55);
  t.aileronRight = fx(0x1ACA59);
  for (int i = 0; i < 3; ++i) t.inverseInertia[i] = fx(kParams + 0x58 + 4 * i);
  t.propRadius = fx(0x19D72C);
  t.pitchSlope = fx(0x19D730);
  t.rootPitch = fx(0x19D734);
  t.pitchScale = fx(0x19D73C);
  t.bladeLift = fx(0x19D740);
  t.bladeDrag = fx(0x19D744);
  t.pFactor = fx(0x19D748);
  t.halfTurn = fx(0x1ACD1C);
  t.k1acab5 = fx(0x1ACAB5);
  t.k1acacd = fx(0x1ACACD);
  t.k1acae9 = fx(0x1ACAE9);
  t.k1acad1 = fx(0x1ACAD1);
  t.k1acaf9 = fx(0x1ACAF9);
  t.k1acac5 = fx(0x1ACAC5);
  t.k1acad5 = fx(0x1ACAD5);
  t.k1acb0d = fx(0x1ACB0D);
  t.k1acac9 = fx(0x1ACAC9);
  t.k1acad9 = fx(0x1ACAD9);
  t.k1acb21 = fx(0x1ACB21);
  auto &a = m.aero;
  a.rudderSin = fx(0x18A178);
  a.rudderCos = fx(0x18A17C);
  a.elevatorSin = fx(0x18A180);
  a.elevatorCos = fx(0x18A184);
  a.aileronSin = fx(0x18A188);
  a.aileronCos = fx(0x18A18C);
  for (auto &b : aeroBindings(m))
    for (int i = 0; i < b.count; ++i) b.p[i] = fx(b.address + 4 * i);
  // ENGINE_HOOK=1: the game's propeller in place of the port's.
  if (std::getenv("ENGINE_HOOK"))
    m.engineHook = [](M &m, S &thrust, S &torque) {
      for (auto &b : aeroBindings(m))
        for (int i = 0; i < b.count; ++i) put(b.address + 4 * i, b.p[i]);
      writeBody(m.body);
      for (int j = 0; j < 12; ++j) {
        put(kEval + 12 * j, m.eval.x[j]);
        put(kEval + 12 * j + 4, m.eval.v[j]);
      }
      *reinterpret_cast<int32_t *>(uintptr_t(0x50000000)) = 0x1999;
      Regs r;
      r.eax = 0x50000000;
      call(0x742FC, r);
      thrust = fx(0x1ACD20);
      torque = fx(0x1ACD34);
      m.propTorque = fx(0x1ACD38);
    };
  for (int i = 0; i < 32; ++i) t.contacts[i] = fx(0x19D6AC + 4 * i);
  t.contactHeight = fx(kParams + 0x64);
  t.contactReach = fx(0x19D67C);
  t.tailSteering = fx(0x19D780);
  m.brakeRight = i32(0x1396B8) != 0;
  m.brakeLeft = i32(0x1396B4) != 0;
  m.elevator = fx(0x18A19C);
  m.aileron = fx(0x18A198);
  m.rudder = fx(0x18A190);
  m.propTorque = fx(0x1ACD38); // the glider keeps the last one
  m.ground = gameGround;
}
