// The game's routines on six-element vectors: Flight Unlimited's flight
// model works on six strips at a time. With Fixed16 each one does what the
// game's code does, to the bit; with a floating-point type it is the same
// formula in that type. The fix library they sit on (square root, sine and
// cosine, arcsine, atan2) and the number types are in fufixed.
#pragma once

#include <array>
#include <cstdint>

#include "fufixed/Scalar.h"

namespace fuengine::fu1995 {

template <fufixed::Scalar S> using V6 = std::array<S, 6>;

template <fufixed::Scalar S> struct Vec6 {
  // Sum of products, accumulated without rounding and shifted once
  // (0xC3530, 0xC3943, 0xC37B6).
  static S dot(const S *a, const S *b) {
    if constexpr (fufixed::kIsFixed<S>) {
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
    if constexpr (fufixed::kIsFixed<S>) {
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
