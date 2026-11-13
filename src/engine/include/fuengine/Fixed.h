#pragma once
// Number types for the port of the game's flight model.
//
// Everything decoded from FLIGHT.EXE so far computes in 16.16 fixed point:
// 32-bit integers that count 1/65536ths. If the flight model does too, its
// port is written once, as templates over the number type, and built
// twice:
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
// Fixed16 does exactly what the game's instructions do, so that a ported
// formula gives the game's bits:
// - add, subtract, negate: 32-bit, wrapping;
// - multiply: `imul` to 64 bits, `shrd 16`: the product shifted down, which
//   rounds towards minus infinity;
// - divide: the dividend shifted up 16 bits to 64, `idiv`: rounds towards
//   zero. Where the game's CPU would fault (a zero divisor, a quotient that
//   doesn't fit), this saturates instead.
// The multiply is as documented in docs/FORMATS.md; the divide is
// the usual sequence and still to be confirmed against the flight model's
// code, as are its square root and trigonometry, which will be ports of
// whatever routines or tables the game uses (fixedSqrt below is a
// placeholder with the mathematically exact result, rounded down).

#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>

namespace fuengine {

class Fixed16 {
public:
  constexpr Fixed16() = default;
  // The value with these bits, e.g. fromRaw(0x9CCCC) is the game's 9.8.
  static constexpr Fixed16 fromRaw(int32_t raw) {
    Fixed16 f;
    f.raw_ = raw;
    return f;
  }
  // The nearest value to a real number (saturating).
  static constexpr Fixed16 from(double v) {
    const double scaled = v * 65536.0;
    if (!(scaled > -2147483648.0)) return fromRaw(kMin); // also NaN
    if (scaled >= 2147483647.0) return fromRaw(kMax);
    return fromRaw(
        static_cast<int32_t>(scaled < 0 ? scaled - 0.5 : scaled + 0.5));
  }
  constexpr int32_t raw() const { return raw_; }
  constexpr double value() const { return raw_ / 65536.0; }

  friend constexpr Fixed16 operator+(Fixed16 a, Fixed16 b) {
    return fromRaw(static_cast<int32_t>(static_cast<uint32_t>(a.raw_) +
                                        static_cast<uint32_t>(b.raw_)));
  }
  friend constexpr Fixed16 operator-(Fixed16 a, Fixed16 b) {
    return fromRaw(static_cast<int32_t>(static_cast<uint32_t>(a.raw_) -
                                        static_cast<uint32_t>(b.raw_)));
  }
  constexpr Fixed16 operator-() const { return Fixed16() - *this; }
  // imul; shrd 16
  friend constexpr Fixed16 operator*(Fixed16 a, Fixed16 b) {
    const int64_t p = static_cast<int64_t>(a.raw_) * b.raw_;
    return fromRaw(static_cast<int32_t>(static_cast<uint32_t>(p >> 16)));
  }
  // The dividend shifted up 16 bits; idiv
  friend constexpr Fixed16 operator/(Fixed16 a, Fixed16 b) {
    if (b.raw_ == 0) return fromRaw(a.raw_ < 0 ? kMin : kMax);
    const int64_t q = (static_cast<int64_t>(a.raw_) * 65536) / b.raw_;
    if (q > kMax) return fromRaw(kMax);
    if (q < kMin) return fromRaw(kMin);
    return fromRaw(static_cast<int32_t>(q));
  }
  constexpr Fixed16 &operator+=(Fixed16 b) { return *this = *this + b; }
  constexpr Fixed16 &operator-=(Fixed16 b) { return *this = *this - b; }
  constexpr Fixed16 &operator*=(Fixed16 b) { return *this = *this * b; }
  constexpr Fixed16 &operator/=(Fixed16 b) { return *this = *this / b; }
  friend constexpr auto operator<=>(Fixed16, Fixed16) = default;

private:
  static constexpr int32_t kMin = std::numeric_limits<int32_t>::min();
  static constexpr int32_t kMax = std::numeric_limits<int32_t>::max();
  int32_t raw_ = 0;
};

// The largest Fixed16 whose square is no more than v; 0 for v <= 0.
constexpr Fixed16 fixedSqrt(Fixed16 v) {
  if (v.raw() <= 0) return Fixed16();
  // sqrt(raw / 2^16) * 2^16 = sqrt(raw * 2^16)
  const uint64_t n = static_cast<uint64_t>(v.raw()) << 16;
  uint64_t lo = 0, hi = uint64_t(1) << 24;
  while (lo < hi) { // lo = floor(sqrt(n))
    const uint64_t mid = (lo + hi + 1) / 2;
    if (mid * mid <= n)
      lo = mid;
    else
      hi = mid - 1;
  }
  return Fixed16::fromRaw(static_cast<int32_t>(lo));
}

// What a number type has to offer for the port's templates.
template <class S>
concept Scalar = requires(S a, S b) {
  { a + b } -> std::convertible_to<S>;
  { a - b } -> std::convertible_to<S>;
  { a *b } -> std::convertible_to<S>;
  { a / b } -> std::convertible_to<S>;
  { -a } -> std::convertible_to<S>;
  { a < b } -> std::convertible_to<bool>;
};

// Conversions and the few functions the arithmetic operators don't cover,
// per number type. A new type (double, another fixed format) adds its own.
template <class S> struct ScalarOps;

template <std::floating_point F> struct ScalarOps<F> {
  static constexpr F from(double v) { return static_cast<F>(v); }
  static constexpr F fromRaw(int32_t raw) {
    return static_cast<F>(raw / 65536.0);
  }
  static constexpr double value(F v) { return v; }
  static F sqrt(F v) { return v > 0 ? std::sqrt(v) : F(0); }
};

template <> struct ScalarOps<Fixed16> {
  static constexpr Fixed16 from(double v) { return Fixed16::from(v); }
  static constexpr Fixed16 fromRaw(int32_t raw) {
    return Fixed16::fromRaw(raw);
  }
  static constexpr double value(Fixed16 v) { return v.value(); }
  static constexpr Fixed16 sqrt(Fixed16 v) { return fixedSqrt(v); }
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
template <Scalar S> constexpr S scalarSqrt(S v) {
  return ScalarOps<S>::sqrt(v);
}

} // namespace fuengine
