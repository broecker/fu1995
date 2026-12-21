#pragma once
// The game's 16.16 fixed point: 32-bit integers that count 1/65536ths.
//
// Everything decoded from FLIGHT.EXE so far computes in it: the flight
// model, the fix library under it (FixMath.h), the instructor's grades.
// Fixed16 does exactly what the game's instructions do, so that a ported
// formula gives the game's bits:
// - add, subtract, negate: 32-bit, wrapping;
// - multiply: `imul` to 64 bits, `shrd 16`: the product shifted down, which
//   rounds towards minus infinity;
// - divide: the dividend shifted up 16 bits to 64, `idiv`: rounds towards
//   zero. Where the CPU faults (a zero divisor, or a quotient that doesn't
//   fit in 32 bits), the game's divide-error handler (0xC8370, 0xC8449)
//   skips the instruction and leaves 0x7FFFFFFF if the dividend and the
//   divisor have the same sign, 0 counting as positive, and 0x80000001 if
//   they don't. Fixed16 gives the same.
// fixMul and fixDiv are the multiply and the divide on raw values, for code
// that keeps the game's integers as they are.

#include <compare>
#include <cstdint>
#include <limits>

namespace fufixed {

// imul; shrd 16
constexpr int32_t fixMul(int32_t a, int32_t b) {
  const int64_t p = static_cast<int64_t>(a) * b;
  return static_cast<int32_t>(static_cast<uint32_t>(p >> 16));
}

// The dividend shifted up 16 bits; idiv. Where that faults, what the game's
// divide-error handler leaves.
constexpr int32_t fixDiv(int32_t a, int32_t b) {
  constexpr int32_t kMin = std::numeric_limits<int32_t>::min(),
                    kMax = std::numeric_limits<int32_t>::max();
  if (b != 0) {
    const int64_t q = static_cast<int64_t>(a) * 65536 / b;
    if (q >= kMin && q <= kMax) return static_cast<int32_t>(q);
  }
  return (a < 0) == (b < 0) ? kMax : kMin + 1;
}

class Fixed16 {
public:
  constexpr Fixed16() = default;
  // The value with these bits, e.g. fromRaw(0x9CCCC) is the game's 9.8.
  static constexpr Fixed16 fromRaw(int32_t raw) {
    Fixed16 f;
    f.raw_ = raw;
    return f;
  }
  // An integer shifted up 16 bits, as the game's `shl` does it (wrapping).
  static constexpr Fixed16 fromInt(int32_t i) {
    return fromRaw(static_cast<int32_t>(static_cast<uint32_t>(i) << 16));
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
  // The whole part as the game takes it, `sar 16`: towards minus infinity.
  constexpr int32_t floor() const { return raw_ >> 16; }

  friend constexpr Fixed16 operator+(Fixed16 a, Fixed16 b) {
    return fromRaw(static_cast<int32_t>(static_cast<uint32_t>(a.raw_) +
                                        static_cast<uint32_t>(b.raw_)));
  }
  friend constexpr Fixed16 operator-(Fixed16 a, Fixed16 b) {
    return fromRaw(static_cast<int32_t>(static_cast<uint32_t>(a.raw_) -
                                        static_cast<uint32_t>(b.raw_)));
  }
  constexpr Fixed16 operator-() const { return Fixed16() - *this; }
  friend constexpr Fixed16 operator*(Fixed16 a, Fixed16 b) {
    return fromRaw(fixMul(a.raw_, b.raw_));
  }
  friend constexpr Fixed16 operator/(Fixed16 a, Fixed16 b) {
    return fromRaw(fixDiv(a.raw_, b.raw_));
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

} // namespace fufixed
