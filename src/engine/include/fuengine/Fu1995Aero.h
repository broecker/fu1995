// Flight Unlimited's aerodynamics (0x6F5A0), ported. Included by
// Fu1995Model.h.
//
// The model works on five groups of six strips each: the airflow at each
// strip, a 6 x 6 matrix that turns it into circulation (0xC3530), a second
// that gives the flow the circulation induces, and the force on each strip
// from the circulation and the flow that is left. Groups, in the order the
// game computes them:
//   1  tables 0x1808B4 / 0x1816C4, arms 0x182BDC (the fuselage, so far as
//      the tables tell);
//   2  0x184844 / 0x185654, arms 0x186B6C and 0x186B84, strips 3-5 turned by
//      the elevator (the horizontal tail);
//   3  0x186B9C / 0x1879AC, arms 0x1887BC and 0x1887D4, strips 3 and 5 turned
//      by the rudder (the fin);
//   4, 5  0x182BF4 / 0x183A04, arms 0x184814 and 0x18482C, strips 4 and 5
//      turned by the aileron, once with +1 and once with -1 (the wings).
// Every table is indexed by 11 here (0x1AC59C and its like are set to 11 on
// every call).
#pragma once

#include <array>
#include <functional>

#include "fuengine/Fu1995Math.h"
#include "fufixed/Scalar.h"

namespace fuengine::fu1995 {

template <fufixed::Scalar S> struct AeroState {
  using V = V6<S>;
  using Ops = Vec6<S>;
  using A = fufixed::Angles<S>;

  // Inputs set each frame (0x36BB4).
  S rudderSin{}, rudderCos{};     // 0x18A178, 0x18A17C
  S elevatorSin{}, elevatorCos{}; // 0x18A180, 0x18A184
  S aileronSin{}, aileronCos{};   // 0x18A188, 0x18A18C

  // State the game keeps in globals.
  S q[4]{}, dq[4]{}; // 0x1ACA5D, 0x1ACA6D: copies of the quaternion
  S air[3]{};        // 0x1AC615: airflow, world frame then body frame
  S s629{}, s62d{}, s631{}, s635{}, s639{}, s63d{}, s641{}, s645{}, s649{},
      s64d{}, s651{}, s655{}, s659{}, s65d{}, s661{}, s665{}, s669{}, s66d{};
  S s5a0{}, s5a4{}, s5ad{}, s5b1{}, s5ba{}, s5be{}, s5c7{}, s5cb{};
  S s609{}, s60d{}; // 0x1AC609, 0x1AC60D: drive slots 9 and 10
  S load{};         // 0x1ACA95, m/s^2 along the body's z axis
  S bodyAccel[3]{}; // 0x1ACB3D
  S k1acb29{}, k1acb2d{}, k1acb59{}, k1acb5d{};
  V w6a9{}, w6c1{}, w6d9{}, w6f1{}, w709{}, w721{}, w739{}, w751{}, w769{},
      w799{}, w7b1{}, w7c9{}, w7e1{}, w7f9{}, w811{}, w841{}, w859{}, w871{},
      w889{}, w8a1{}, w8b9{}, w8d1{}, w8e9{}, w901{}, w919{}, w931{}, w949{},
      w961{}, w979{}, w991{}, w9a9{}, w9c1{}, w9d9{}, w9f1{}, wa09{}, wa21{},
      wa39{};
};

} // namespace fuengine::fu1995
