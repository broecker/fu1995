// The fixed-point maths that Flight Unlimited's flight model calls: Looking
// Glass's fix library (square root, sine and cosine, arcsine, atan2) and the
// game's routines on six-element vectors. With Fixed16 each one does what
// the game's code does, to the bit; with a floating-point type it is the
// same formula in that type.
//
// The tables are not copied from the game: they are computed from the
// formulas they turned out to follow (sine: 321 entries of
// round(sin(2 pi i / 256) * 16384); arcsine: 129 entries of
// round(asin((i - 64) / 64) / 2 pi * 65536); the square root's first
// guesses: max(1, min(15, round(sqrt(i))))).
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <type_traits>

#include "fuengine/Fixed.h"

namespace fuengine::fu1995 {

template <class S> constexpr bool kIsFixed = std::is_same_v<S, Fixed16>;

namespace lg {

constexpr double kPi = 3.14159265358979323846;

inline const std::array<int16_t, 321> &sineTable() {
  static const auto table = [] {
    std::array<int16_t, 321> t{};
    for (int i = 0; i < 321; ++i)
      t[i] = static_cast<int16_t>(
          std::lround(std::sin(2 * kPi * i / 256) * 16384));
    return t;
  }();
  return table;
}

// The arcsine table has 129 entries, but out-of-range arguments (beyond
// +-1, which tiny vectors in atan2 produce) index past its end, into the
// exponential tables that follow it in the game: round(e^k 65536) for
// k = -11..11 (the last one wrapped to 32 bits), then round(e^(i/16) 65536)
// for i = 0..16. Those are here too, as the 16-bit halves the game reads;
// arguments that would reach past them are clamped.
constexpr int kArcsineEntries = 129 + 2 * (23 + 17);
inline const std::array<int16_t, kArcsineEntries> &arcsineTable() {
  static const auto table = [] {
    std::array<int16_t, kArcsineEntries> t{};
    for (int i = 0; i < 129; ++i)
      t[i] = static_cast<int16_t>(
          std::lround(std::asin((i - 64) / 64.0) / (2 * kPi) * 65536));
    int n = 129;
    auto put = [&](double v) {
      const uint32_t u = uint32_t(int64_t(std::llround(v)));
      t[n++] = int16_t(uint16_t(u));
      t[n++] = int16_t(uint16_t(u >> 16));
    };
    for (int k = -11; k <= 11; ++k) put(std::exp(double(k)) * 65536);
    for (int i = 0; i <= 16; ++i) put(std::exp(i / 16.0) * 65536);
    return t;
  }();
  return table;
}

inline uint8_t sqrtGuess(unsigned i) {
  const long r = std::lround(std::sqrt(double(i)));
  return static_cast<uint8_t>(r < 1 ? 1 : r > 15 ? 15 : r);
}

// 0x934E5: integer square root of a 32-bit number by Newton's method on
// 16-bit divisions, rounded up when the last division was not exact.
// Numbers with the top bit set give 0.
inline uint32_t isqrt(uint32_t n) {
  if (n & 0x80000000u) return 0;
  int shift;
  unsigned top;
  if (n >> 24)
    top = n >> 24, shift = 12;
  else if ((n >> 16) & 0xFF)
    top = (n >> 16) & 0xFF, shift = 8;
  else if ((n >> 8) & 0xFF)
    top = (n >> 8) & 0xFF, shift = 4;
  else if (n & 0xFF)
    top = n & 0xFF, shift = 0;
  else
    return 0;
  uint32_t bx = uint32_t(sqrtGuess(top)) << shift;
  auto divide = [&](uint32_t &q, uint32_t &r) {
    q = n / (bx & 0xFFFF);
    r = n % (bx & 0xFFFF);
    q &= 0xFFFF; // the game's DIV BX would fault instead
  };
  auto average = [&](uint32_t q) {
    bx = (bx & 0xFFFF0000u) | (((bx & 0xFFFF) + q) >> 1);
  };
  uint32_t q, r;
  divide(q, r);
  average(q);
  divide(q, r);
  average(q);
  for (;;) {
    divide(q, r);
    if (q == (bx & 0xFFFF)) return bx;
    const uint32_t previous = bx & 0xFFFF;
    average(q);
    if (q == (bx & 0xFFFF) || previous == (bx & 0xFFFF)) break;
  }
  return (r & 0xFFFF) ? bx + 1 : bx;
}

// 0x93566: fix_sqrt, with 8 fractional bits.
inline int32_t sqrtRaw(int32_t v) {
  return int32_t((isqrt(uint32_t(v)) & 0xFFFF) << 8);
}

// 0x940F4: arcsine of a 16.16 value, as an angle (0x10000 a turn); the
// result is not reduced to 16 bits.
inline int32_t asinAngle(int32_t v) {
  const auto &t = arcsineTable();
  const int frac = (v >> 2) & 0xFF;
  int i = ((v >> 10) + 0x40) & 0xFF;
  if (i > kArcsineEntries - 2) i = kArcsineEntries - 2;
  const int a = t[i], b = t[i + 1];
  const int step = int16_t((frac * (b - a)) >> 8);
  return int32_t(uint16_t(a)) + step;
}

// 0x94140: arccosine.
inline int32_t acosAngle(int32_t v) { return 0x4000 - asinAngle(v); }

inline int32_t fixDivRaw(int32_t a, int32_t b) {
  return int32_t((int64_t(a) * 65536) / b);
}

// 0x94194: atan2(y, x) as an angle.
inline int32_t atan2Angle(int32_t y, int32_t x) {
  if (y == 0) return x < 0 ? 0x8000 : 0;
  if (x == 0) return y < 0 ? 0xC000 : 0x4000;
  const auto mul = [](int32_t a, int32_t b) {
    return int32_t(uint32_t(uint64_t(int64_t(a) * b) >> 16));
  };
  const int32_t h = sqrtRaw(int32_t(uint32_t(mul(y, y)) + uint32_t(mul(x, x))));
  if (h == 0) return 0;
  const int32_t s = fixDivRaw(y, h);
  if (uint32_t(s) < 0x4000u || uint32_t(s) > 0xFFFFC000u) {
    const int32_t r = asinAngle(s);
    if (x >= 0) return r;
    if (uint16_t(r) < 0x4000) return 0x8000 - r;
    const uint32_t n = ~uint32_t(r);
    return int32_t((n & 0xFFFF00FFu) | ((((n >> 8) + 0x80) & 0xFF) << 8));
  }
  const int32_t r = acosAngle(fixDivRaw(x, h));
  return y < 0 ? ~r : r;
}

// 0x93F70: sine and cosine of an angle, 16.16.
inline void sinCosRaw(uint16_t angle, int32_t &sine, int32_t &cosine) {
  const auto &t = sineTable();
  const int i = angle >> 8, frac = angle & 0xFF;
  const int s = int16_t(t[i] + int16_t(((t[i + 1] - t[i]) * frac) >> 8));
  const int c =
      int16_t(t[i + 64] + int16_t(((t[i + 65] - t[i + 64]) * frac) >> 8));
  sine = s * 4;
  cosine = c * 4;
}

// The game turns angles into numbers by sign-extending (angle - 1) and
// adding 1: half a turn is +0x8000.
inline int32_t signedAngle(int32_t angle) {
  return int32_t(int16_t(uint16_t(angle - 1))) + 1;
}

} // namespace lg

// The game's angle functions in radians. 0x1B1C74 is 2 pi and 0x1B1C6C
// 1 / (2 pi), both as 16.16.
template <Scalar S> struct Angles {
  static S twoPi() { return scalarFromRaw<S>(0x6487E); }
  static S inverseTwoPi() { return scalarFromRaw<S>(0x28BE); }

  static S sqrt(S v) {
    if constexpr (kIsFixed<S>)
      return S::fromRaw(lg::sqrtRaw(v.raw()));
    else
      return v > S{} ? std::sqrt(v) : S{};
  }
  static S fromAngle(int32_t angle) {
    return S::fromRaw(lg::signedAngle(angle)) * twoPi();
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

// Six-element vectors: the flight model works on six strips at a time.
template <Scalar S> using V6 = std::array<S, 6>;

template <Scalar S> struct Vec6 {
  // Sum of products, accumulated without rounding and shifted once
  // (0xC3530, 0xC3943, 0xC37B6).
  static S dot(const S *a, const S *b) {
    if constexpr (kIsFixed<S>) {
      int64_t sum = 0;
      for (int i = 0; i < 6; ++i) sum += int64_t(a[i].raw()) * b[i].raw();
      return S::fromRaw(int32_t(uint32_t(uint64_t(sum) >> 16)));
    } else {
      S sum{};
      for (int i = 0; i < 6; ++i) sum += a[i] * b[i];
      return sum;
    }
  }
  static S dot(const V6<S> &a, const V6<S> &b) {
    return dot(a.data(), b.data());
  }
  // a * b + sign * c * d, unrounded
  static S pair(S a, S b, S c, S d, int sign) {
    if constexpr (kIsFixed<S>) {
      const int64_t p = int64_t(a.raw()) * b.raw(),
                    q = int64_t(c.raw()) * d.raw();
      const int64_t sum =
          int64_t(uint64_t(p) + (sign > 0 ? uint64_t(q) : -uint64_t(q)));
      return S::fromRaw(int32_t(uint32_t(uint64_t(sum) >> 16)));
    } else {
      return sign > 0 ? a * b + c * d : a * b - c * d;
    }
  }
  // 0xC3530: out = m v, m 6 x 6 by rows.
  static void multiply(V6<S> &out, const S *m, const V6<S> &v) {
    V6<S> r;
    for (int k = 0; k < 6; ++k) r[k] = dot(m + 6 * k, v.data());
    out = r;
  }
  // 0xC3715
  static void scale(V6<S> &out, const V6<S> &v, S s) {
    for (int i = 0; i < 6; ++i) out[i] = v[i] * s;
  }
  // 0xC375E
  static void product(V6<S> &out, const V6<S> &a, const V6<S> &b) {
    for (int i = 0; i < 6; ++i) out[i] = a[i] * b[i];
  }
  // 0xC37B6: rotates each pair (a, b) by (cos, sin).
  static void rotate(V6<S> &a, V6<S> &b, S c, S s) {
    for (int i = 0; i < 6; ++i) {
      const S x = a[i], y = b[i];
      a[i] = pair(x, c, y, s, +1);
      b[i] = pair(y, c, x, s, -1);
    }
  }
  // 0xC3C84 / 0xC3CBC
  static S sum(const V6<S> &v) {
    S t = v[0];
    for (int i = 1; i < 6; ++i) t = t + v[i];
    return t;
  }
  // 0xC3E48: values beyond +-limit become +-replacement.
  static void saturate(V6<S> &v, S limit, S replacement) {
    for (S &e : v) {
      if (S{} < e) {
        if (limit < e) e = replacement;
      } else if (e < -limit) {
        e = -replacement;
      }
    }
  }
};

} // namespace fuengine::fu1995
