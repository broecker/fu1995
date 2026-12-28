// What is left of an aircraft in Flight Unlimited after a crash, ported from
// FLIGHT.EXE: its parts (fu::ModelLibrary::parts()) fly on as rigid boxes that
// fall and bounce on their corners. The set-up is 0x30E14 and 0x30AD8, the
// derivative 0x2FBAC, the integrator the aircraft's (0x7CCFC), all in the
// game's order of arithmetic: with Fixed16 to the bit, which
// research/oracle/wrecktest checks. See docs/FLIGHT_MODEL.md, "The wreck".
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "fufixed/Scalar.h"

namespace fuengine::fu1995 {

// A part as the model file has it, in the model's axes (x aft, y right, z up):
// half its size, and where its middle is in the aircraft.
template <fufixed::Scalar S> struct WreckPart {
  std::array<S, 3> halfSize{}, center{};
};

template <fufixed::Scalar S> struct Wreck {
  using V3 = std::array<S, 3>;
  using Q = std::array<S, 4>;
  static S raw(int32_t r) { return fufixed::scalarFromRaw<S>(r); }
  static constexpr size_t kMaxParts = 20;

  struct Piece {
    V3 corner{};    // half its size, at least 0.3 m
    S nearGround{}; // it may touch the ground once its middle is this low
    // Position (m; x east, y north, z up) and attitude (body axes x aft, y
    // right, z up), and their rates.
    V3 x{}, v{};
    Q q{}, dq{};
  };
  std::vector<Piece> pieces;
  std::function<S(S x, S y)> ground; // its height; empty: none
  // A corner hit the ground hard in the last step (the game plays a creak).
  bool struck = false;

  // The parts, where they are in an aircraft with this position, velocity,
  // attitude and its rate, moving as it does.
  void start(const std::vector<WreckPart<S>> &parts, const V3 &x, const V3 &v,
             const Q &q, const Q &dq) {
    pieces.clear();
    struck = false;
    const Turn turn(q);
    const V3 w = rates(q, dq);
    for (const WreckPart<S> &part : parts) {
      if (pieces.size() >= kMaxParts) break;
      Piece p;
      const V3 &c = part.center;
      const V3 spin{w[1] * c[2] + (-w[2]) * c[1], w[2] * c[0] - w[0] * c[2],
                    (-w[1]) * c[0] + w[0] * c[1]};
      const V3 at = turn.toWorld(c), moving = turn.toWorld(spin);
      for (int i = 0; i < 3; ++i) {
        p.x[i] = x[i] + at[i];
        p.v[i] = v[i] + moving[i];
        const S least = raw(0x4CCC);
        p.corner[i] = part.halfSize[i] < least ? least : part.halfSize[i];
      }
      p.q = q;
      p.dq = dq;
      // From its thinnest side, though it may stand on another.
      S thin = p.corner[2];
      if (thin > p.corner[1]) thin = p.corner[1];
      if (thin > p.corner[0]) thin = p.corner[0];
      p.nearGround = thin + raw(0x20000) * raw(kTouch);
      pieces.push_back(p);
    }
  }

  // The game's steps are 0.03 s (0x7AE) or a shorter remainder.
  void step(S dt) {
    struck = false;
    for (Piece &p : pieces) stepPiece(p, dt);
  }

private:
  static constexpr int32_t kTouch = 0x2666; // m: a corner touches from here

  // The rotation of an attitude, by the game's sums.
  struct Turn {
    S m[3][3];
    explicit Turn(const Q &q) {
      const S two = raw(0x20000);
      const S a = q[0] * q[0], b = q[1] * q[1], c = q[2] * q[2],
              d = q[3] * q[3];
      m[0][0] = a + b - c - d;
      m[0][1] = two * (q[1] * q[2] - q[0] * q[3]);
      m[0][2] = two * (q[1] * q[3] + q[0] * q[2]);
      m[1][0] = two * (q[1] * q[2] + q[0] * q[3]);
      m[1][1] = a - b + c - d;
      m[1][2] = two * (q[2] * q[3] - q[0] * q[1]);
      m[2][0] = two * ((-q[0]) * q[2] + q[1] * q[3]);
      m[2][1] = two * (q[0] * q[1] + q[2] * q[3]);
      m[2][2] = a - b - c + d;
    }
    V3 toWorld(const V3 &v) const { // 0x3171C
      V3 r;
      for (int i = 0; i < 3; ++i)
        r[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
      return r;
    }
    V3 toBody(const V3 &v) const { // 0x317E8
      V3 r;
      for (int i = 0; i < 3; ++i)
        r[i] = m[0][i] * v[0] + m[1][i] * v[1] + m[2][i] * v[2];
      return r;
    }
  };

  // 2 q* q': about (aft, right, up).
  static V3 rates(const Q &q, const Q &d) {
    const S two = raw(0x20000);
    return {two * (q[0] * d[1] + q[3] * d[2] - q[2] * d[3] - q[1] * d[0]),
            two * (q[0] * d[2] + (-q[3]) * d[1] + q[1] * d[3] - q[2] * d[0]),
            two * (q[0] * d[3] + q[2] * d[1] - q[1] * d[2] - q[3] * d[0])};
  }

  static S within(S v, S limit) {
    return v > limit ? limit : v < -limit ? -limit : v;
  }

  // What the derivative makes of a state: x and q, v and dq.
  struct Eval {
    V3 x, v;
    Q q, dq;
  };
  struct Accel {
    V3 x;
    Q q;
  };

  // 0x2FBAC. `p` is the piece itself: the air's drag goes by its own speed,
  // not by the one tried out, and one that sank in is put back.
  Accel derivative(Piece &p, Eval &e) {
    const Turn turn(e.q);
    const V3 w = rates(e.q, e.dq);
    V3 force{}, moment{};
    if (ground) {
      const S above = e.x[2] - ground(e.x[0], e.x[1]);
      if (above < p.nearGround) {
        if (above < raw(-0x8000)) {
          e.x[2] = e.x[2] - above;
          p.x[2] = e.x[2];
          e.v[2] = p.v[2] = S{};
        }
        for (int k = 0; k < 8; ++k) corner(p, e, turn, w, k, force, moment);
      }
    }
    force = turn.toWorld(force);
    Accel a;
    const S inverseMass = raw(0x333); // 1 / 80 kg, whatever the size
    for (int i = 0; i < 3; ++i)
      a.x[i] = inverseMass * (force[i] - raw(0x1999) * p.v[i]);
    a.x[2] = a.x[2] - raw(0x70000); // they fall at 7 m/s^2
    V3 t;
    for (int i = 0; i < 3; ++i)
      t[i] = raw(0x51E) * (moment[i] - raw(0xCCC) * w[i]);
    const Q &q = e.q, &d = e.dq;
    const S half = raw(0x8000);
    a.q[0] = -half * (q[1] * t[0] + q[2] * t[1] + q[3] * t[2] + d[1] * w[0] +
                      d[2] * w[1] + d[3] * w[2]);
    a.q[1] = half * (q[0] * t[0] + q[2] * t[2] - q[3] * t[1] + d[0] * w[0] +
                     d[2] * w[2] - d[3] * w[1]);
    a.q[2] = half * (q[0] * t[1] + q[3] * t[0] - q[1] * t[2] + d[0] * w[1] +
                     d[3] * w[0] - d[1] * w[2]);
    a.q[3] = half * (q[0] * t[2] + q[1] * t[1] - q[2] * t[0] + d[0] * w[2] +
                     d[1] * w[1] - d[2] * w[0]);
    return a;
  }

  // One corner of the box, if it touches: a spring and a damper upwards and
  // friction, five times as much along the ground.
  void corner(const Piece &p, const Eval &e, const Turn &turn, const V3 &w,
              int k, V3 &force, V3 &moment) {
    // Around the lower side, then the upper one.
    const bool aft = k % 4 == 0 || k % 4 == 3, right = k % 4 < 2;
    const V3 r{aft ? p.corner[0] : -p.corner[0],
               right ? p.corner[1] : -p.corner[1],
               k < 4 ? -p.corner[2] : p.corner[2]};
    const V3 arm = turn.toWorld(r);
    const V3 at{arm[0] + e.x[0], arm[1] + e.x[1], arm[2] + e.x[2]};
    const S touch = raw(kTouch), height = ground(at[0], at[1]);
    if (height + touch < at[2]) return;
    S depth = touch - at[2] + height;
    if (depth < S{}) depth = -depth;
    const S most = raw(0x90000) * touch;
    if (most < depth) {
      struck = true;
      depth = most;
    }
    V3 v{r[2] * w[1] + (-r[1]) * w[2], r[0] * w[2] + (-r[2]) * w[0],
         r[1] * w[0] + (-r[0]) * w[1]};
    v = turn.toWorld(v);
    for (int i = 0; i < 3; ++i) v[i] = within(v[i] + e.v[i], raw(0x140000));
    const V3 up = turn.toBody({S{}, S{}, raw(0x10000)});
    const S push = raw(0x3200000) * depth - raw(0x500000) * v[2];
    const S drag = raw(-0xF0000), across = raw(0x50000) * drag;
    const V3 rub = turn.toBody({across * v[0], across * v[1], drag * v[2]});
    V3 f;
    for (int i = 0; i < 3; ++i) {
      f[i] = push * up[i] + rub[i];
      force[i] = force[i] + f[i];
    }
    const S share = raw(0xE666);
    moment[0] = moment[0] + share * (r[1] * f[2] - r[2] * f[1]);
    moment[1] = moment[1] + share * (r[2] * f[0] - r[0] * f[2]);
    moment[2] = moment[2] + share * (r[0] * f[1] - r[1] * f[0]);
  }

  // 0x7CCFC, as the aircraft's: Heun's method, and a pull of the quaternion
  // towards unit length.
  void stepPiece(Piece &p, S dt) {
    const S half = raw(0x8000);
    Eval e{p.x, p.v, p.q, p.dq};
    const Accel a1 = derivative(p, e);
    V3 k1;
    Q r1;
    for (int i = 0; i < 3; ++i) k1[i] = dt * a1.x[i];
    for (int i = 0; i < 4; ++i) r1[i] = dt * a1.q[i];
    for (int i = 0; i < 3; ++i) {
      e.x[i] = p.x[i] + dt * p.v[i];
      e.v[i] = p.v[i] + k1[i];
    }
    for (int i = 0; i < 4; ++i) {
      e.q[i] = p.q[i] + dt * p.dq[i];
      e.dq[i] = p.dq[i] + r1[i];
    }
    const Accel a2 = derivative(p, e);
    const S norm =
        p.q[3] * p.q[3] + p.q[2] * p.q[2] + p.q[1] * p.q[1] + p.q[0] * p.q[0];
    const S pull = (raw(0x10000) - norm) * raw(0xA0000);
    const S square = dt * dt;
    for (int i = 0; i < 3; ++i) {
      p.x[i] = p.x[i] + dt * p.v[i] + half * (square * k1[i]);
      p.v[i] = p.v[i] + half * (k1[i] + dt * a2.x[i]);
    }
    for (int i = 0; i < 4; ++i) {
      const S drift = p.q[i] * pull;
      p.q[i] = p.q[i] + dt * (p.dq[i] + drift) + half * (square * r1[i]);
      p.dq[i] = p.dq[i] + half * (r1[i] + dt * a2.q[i]);
    }
  }
};

} // namespace fuengine::fu1995
