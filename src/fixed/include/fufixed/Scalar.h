#pragma once
// Code ported from the game written once, as templates over the number
// type, and built twice:
//
//   Fixed16  the game's arithmetic, to the bit: the build that is checked
//            against the original code, step by step;
//   float    the same formulas in floating point: no 1/65536 grain and no
//            overflow at 32768, but no longer identical to the game.
//
//   template <Scalar S> S lift(S density, S speed, S area, S cl) {
//     return scalar<S>(0.5) * density * speed * speed * area * cl;
//   }
//
// The game's constants go in by their bits, scalarFromRaw<S>(0x9CCCC), so
// that both builds start from the same numbers. Angles<S> has the game's
// square root and angle functions in either.

#include <cmath>
#include <concepts>
#include <cstdint>
#include <type_traits>

#include "fufixed/FixMath.h"
#include "fufixed/Fixed16.h"

namespace fufixed {

// What a number type has to offer for the templates.
template <class S>
concept Scalar = requires(S a, S b) {
  { a + b } -> std::convertible_to<S>;
  { a - b } -> std::convertible_to<S>;
  { a *b } -> std::convertible_to<S>;
  { a / b } -> std::convertible_to<S>;
  { -a } -> std::convertible_to<S>;
  { a < b } -> std::convertible_to<bool>;
};

// For the few places where the game's bits are taken apart by hand.
template <class S> constexpr bool kIsFixed = std::is_same_v<S, Fixed16>;

// Conversions and the square root, per number type. A new type (another
// fixed format) adds its own.
template <class S> struct ScalarOps;

template <std::floating_point F> struct ScalarOps<F> {
  static constexpr F from(double v) { return static_cast<F>(v); }
  static constexpr F fromRaw(int32_t raw) {
    return static_cast<F>(raw / 65536.0);
  }
  static constexpr double value(F v) { return v; }
  static F sqrt(F v) { return v > 0 ? std::sqrt(v) : F(0); }
  static F length(F x, F y, F z) { return std::sqrt(x * x + y * y + z * z); }
};

template <> struct ScalarOps<Fixed16> {
  static constexpr Fixed16 from(double v) { return Fixed16::from(v); }
  static constexpr Fixed16 fromRaw(int32_t raw) {
    return Fixed16::fromRaw(raw);
  }
  static constexpr double value(Fixed16 v) { return v.value(); }
  // The game's fix_sqrt (0x93566): 8 fractional bits; 0 for v <= 0.
  static Fixed16 sqrt(Fixed16 v) {
    return Fixed16::fromRaw(lg::sqrtRaw(v.raw()));
  }
  // Of a vector (0x93788).
  static Fixed16 length(Fixed16 x, Fixed16 y, Fixed16 z) {
    return Fixed16::fromRaw(lg::vectorLength(x.raw(), y.raw(), z.raw()));
  }
};

// A constant in a template: scalar<S>(0.5).
template <Scalar S> constexpr S scalar(double v) {
  return ScalarOps<S>::from(v);
}
// One of the game's own 16.16 constants, bit for bit in Fixed16:
// scalarFromRaw<S>(0x9CCCC).
template <Scalar S> constexpr S scalarFromRaw(int32_t raw) {
  return ScalarOps<S>::fromRaw(raw);
}
template <Scalar S> constexpr double scalarValue(S v) {
  return ScalarOps<S>::value(v);
}
template <Scalar S> S scalarSqrt(S v) { return ScalarOps<S>::sqrt(v); }
template <Scalar S> S scalarLength(S x, S y, S z) {
  return ScalarOps<S>::length(x, y, z);
}

// The game's angle functions in radians. 0x1B1C74 is 2 pi and 0x1B1C6C
// 1 / (2 pi), both as 16.16.
template <Scalar S> struct Angles {
  static S twoPi() { return scalarFromRaw<S>(0x6487E); }
  static S inverseTwoPi() { return scalarFromRaw<S>(0x28BE); }

  static S sqrt(S v) { return scalarSqrt(v); }
  static S fromAngle(int32_t angle) {
    return scalarFromRaw<S>(lg::signedAngle(angle)) * twoPi();
  }
  static S asin(S v) {
    if constexpr (kIsFixed<S>)
      return fromAngle(lg::asinAngle(v.raw()));
    else
      return std::asin(v < S(-1) ? S(-1) : v > S(1) ? S(1) : v);
  }
  static S atan2(S y, S x) {
    if constexpr (kIsFixed<S>)
      return fromAngle(lg::atan2Angle(y.raw(), x.raw()));
    else
      return std::atan2(y, x);
  }
  // The game passes the angle in turns (radians * 0x28BE), keeping 16 bits.
  static void sinCos(S radians, S &sine, S &cosine) {
    if constexpr (kIsFixed<S>) {
      const S turns = radians * inverseTwoPi();
      int32_t s, c;
      lg::sinCosRaw(uint16_t(turns.raw()), s, c);
      sine = S::fromRaw(s);
      cosine = S::fromRaw(c);
    } else {
      sine = std::sin(radians);
      cosine = std::cos(radians);
    }
  }
};

} // namespace fufixed
