// Unit tests for the game's fixed-point arithmetic (src/fixed): Fixed16, the
// fix library and the templates over the number type. No game files: the
// values here are worked out by hand or were checked against the game.

#include <cmath>
#include <cstdint>
#include <cstdio>

#include "fufixed/FixMath.h"
#include "fufixed/Fixed16.h"
#include "fufixed/Scalar.h"

namespace fufixed {
namespace {

int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,    \
                   #cond);                                                     \
      ++failures;                                                              \
    }                                                                          \
  } while (0)
#define CHECK_NEAR(a, b, eps)                                                  \
  do {                                                                         \
    const double a_ = (a), b_ = (b);                                           \
    if (!(std::abs(a_ - b_) <= (eps))) {                                       \
      std::fprintf(stderr, "%s:%d: CHECK_NEAR failed: %s = %g, %s = %g\n",     \
                   __FILE__, __LINE__, #a, a_, #b, b_);                        \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

using F = Fixed16;

void testBits() {
  CHECK(F::fromRaw(0x9CCCC).value() > 9.7999 &&
        F::fromRaw(0x9CCCC).value() < 9.8);
  CHECK(F::from(1.0).raw() == 0x10000 && F::from(-0.5).raw() == -0x8000);
  CHECK(F::from(9.8).raw() == 0x9CCCD); // nearest; the game's is one less
  CHECK(F::from(1e9).raw() == INT32_MAX && F::from(-1e9).raw() == INT32_MIN);
  CHECK(F::from(std::nan("")).raw() == INT32_MIN);
  CHECK(F().raw() == 0);
  // Integers in and out as the game shifts them: shl wraps, sar floors.
  CHECK(F::fromInt(100).raw() == 0x640000 && F::fromInt(-3).raw() == -0x30000);
  CHECK(F::fromInt(0x8000).raw() == INT32_MIN); // shl 16 wraps
  CHECK(F::from(2.75).floor() == 2 && F::from(-2.25).floor() == -3);
  CHECK(F::fromRaw(-1).floor() == -1);
}

void testArithmetic() {
  // Multiply as imul / shrd 16: the product shifted down, so towards minus
  // infinity. 3.28 (0x347AE) times 100 m is the game's 328 ft.
  CHECK((F::fromRaw(0x347AE) * F::from(100)).raw() == 0x347AE * 100);
  CHECK((F::fromRaw(1) * F::fromRaw(1)).raw() == 0);
  CHECK((F::fromRaw(-1) * F::fromRaw(1)).raw() == -1); // not 0
  CHECK((F::from(-1.5) * F::from(2)).raw() == F::from(-3).raw());
  CHECK((F::from(181) * F::from(181)).raw() == F::from(32761).raw());
  // Divide as idiv: towards zero.
  CHECK((F::from(1) / F::from(3)).raw() == 0x5555);
  CHECK((F::from(-1) / F::from(3)).raw() == -0x5555);
  CHECK((F::from(7) / F::from(2)).raw() == F::from(3.5).raw());
  // Where the CPU faults, the game's divide-error handler: 0x7FFFFFFF for
  // the same signs, 0 counting as positive, 0x80000001 for different ones.
  CHECK((F::from(1) / F()).raw() == INT32_MAX);
  CHECK((F() / F()).raw() == INT32_MAX);
  CHECK((F::from(-1) / F()).raw() == INT32_MIN + 1);
  CHECK((F::from(30000) / F::fromRaw(1)).raw() == INT32_MAX);
  CHECK((F::from(30000) / F::fromRaw(-1)).raw() == INT32_MIN + 1);
  CHECK((F::from(-30000) / F::fromRaw(1)).raw() == INT32_MIN + 1);
  CHECK((F::from(-30000) / F::fromRaw(-1)).raw() == INT32_MAX);
  // A quotient of exactly -2^31 fits: no fault.
  CHECK((F::fromRaw(-0x8000) / F::fromRaw(1)).raw() == INT32_MIN);
  CHECK((F::fromRaw(0x8000) / F::fromRaw(1)).raw() == INT32_MAX);
  // Add and subtract wrap, as 32-bit registers do.
  CHECK((F::fromRaw(INT32_MAX) + F::fromRaw(1)).raw() == INT32_MIN);
  CHECK((F::fromRaw(INT32_MIN) - F::fromRaw(1)).raw() == INT32_MAX);
  CHECK((-F::from(2.5)).raw() == F::from(-2.5).raw());
  F acc = F::from(1);
  acc += F::from(2);
  acc *= F::from(3);
  acc -= F::from(1);
  acc /= F::from(4);
  CHECK(acc == F::from(2) && acc < F::from(2.5) && acc >= F::from(2));
  // The same on raw values.
  CHECK(fixMul(0x347AE, 0x640000) == 0x347AE * 100);
  CHECK(fixMul(-1, 1) == -1);
  CHECK(fixDiv(0x10000, 0x30000) == 0x5555);
  CHECK(fixDiv(-0x10000, 0) == INT32_MIN + 1);
  static_assert(F::fromRaw(0x18000) * F::fromRaw(0x20000) ==
                F::fromRaw(0x30000));
  static_assert(fixDiv(0, 0) == INT32_MAX);
}

// The fix library's routines, against values worked out by hand or read
// off the game.
void testFixMath() {
  // Square root: Newton's method rounded up, 8 fractional bits.
  CHECK(lg::isqrt(0) == 0 && lg::isqrt(1) == 1 && lg::isqrt(4) == 2);
  // As the game: 65537 gives 256, 0x3FFFF gives 0x200 (checked against it).
  CHECK(lg::isqrt(65536) == 256 && lg::isqrt(65537) == 256);
  CHECK(lg::isqrt(0x3FFFF) == 0x200);
  CHECK(lg::isqrt(0x80000000u) == 0);
  CHECK(lg::sqrtRaw(0x40000) == 0x20000); // sqrt(4) = 2
  // Sine and cosine of a quarter turn; arcsine and atan2 as angles.
  int32_t s = 0, c = 0;
  lg::sinCosRaw(0x4000, s, c);
  CHECK(s == 0x10000 && c == 0);
  CHECK(lg::asinAngle(0x10000) == 0x4000 && lg::asinAngle(0) == 0);
  CHECK(lg::acosAngle(0) == 0x4000);
  CHECK(lg::atan2Angle(0x10000, 0) == 0x4000);
  CHECK(lg::atan2Angle(0, -0x10000) == 0x8000);
  CHECK(std::abs(lg::atan2Angle(0x10000, 0x10000) - 0x2000) <= 2);
  // The sine and the cosine alone (0x94008, 0x94050).
  CHECK(lg::sinRaw(0x4000) == 0x10000 && lg::cosRaw(0) == 0x10000);
  CHECK(lg::cosRaw(0x8000) == -0x10000);
  // A vector's length, its components scaled to keep the precision: 3-4-5
  // both small and large.
  CHECK(lg::vectorLength(0x30000, 0x40000, 0) == 0x50000);
  CHECK(lg::vectorLength(3000 << 16, -4000 * 65536, 0) == 5000 * 65536);
  CHECK(lg::vectorLength(0, 0, 0) == 0);
  // Short vectors make the game's arcsine read past its tables: here
  // x / h is -1.41, an index of 229.
  CHECK(lg::atan2InTables(0x10000, 0x10000));
  CHECK(!lg::atan2InTables(0x80, -0x16A));
  // Half a turn is +0x8000 as a number, three quarters -0x4000.
  CHECK(lg::signedAngle(0x8000) == 0x8000 &&
        lg::signedAngle(0xC000) == -0x4000);
}

// One formula for any number type, as a port is written.
template <Scalar S> S fallen(S gravity, S seconds) {
  return scalar<S>(0.5) * gravity * seconds * seconds;
}
template <Scalar S> S hypotenuse(S a, S b) { return scalarSqrt(a * a + b * b); }

void testScalar() {
  // The same template in the game's arithmetic and in floats: close, and
  // different in the last bits, which is the point of having both.
  const F g = scalarFromRaw<F>(0x9CCCC);
  const float gf = scalarFromRaw<float>(0x9CCCC);
  CHECK_NEAR(gf, 9.8, 1e-4);
  const double fixed = scalarValue(fallen(g, scalar<F>(2.5)));
  const double floating = scalarValue(fallen(gf, scalar<float>(2.5)));
  CHECK_NEAR(fixed, 30.625, 1e-3);
  CHECK_NEAR(floating, 30.625, 1e-3);
  CHECK(fixed != floating);
  CHECK(hypotenuse(scalar<F>(3), scalar<F>(4)) == F::from(5));
  CHECK(hypotenuse(3.f, 4.f) == 5.f);
  CHECK(hypotenuse(3.0, 4.0) == 5.0); // doubles too
  static_assert(Scalar<Fixed16> && Scalar<float> && Scalar<double>);
  static_assert(kIsFixed<Fixed16> && !kIsFixed<float>);

  // The square root in Fixed16 is the game's, with 8 fractional bits:
  // sqrt(2) is 362 / 256 (Newton's method from 256 stops at 362).
  CHECK(scalarSqrt(F::from(2)).raw() == 0x16A00);
  CHECK(scalarSqrt(F::from(4)) == F::from(2));
  CHECK(scalarSqrt(F::from(-1)) == F() && scalarSqrt(F()) == F());
  CHECK(scalarSqrt(-1.0) == 0.0);

  // The angle functions in radians, in either.
  F sf, cf;
  Angles<F>::sinCos(F::from(lg::kPi / 2), sf, cf);
  CHECK_NEAR(sf.value(), 1.0, 1e-3);
  CHECK_NEAR(cf.value(), 0.0, 1e-3);
  double sd, cd;
  Angles<double>::sinCos(lg::kPi / 6, sd, cd);
  CHECK_NEAR(sd, 0.5, 1e-12);
  CHECK_NEAR(Angles<F>::asin(F::from(0.5)).value(), lg::kPi / 6, 1e-3);
  CHECK_NEAR(Angles<F>::atan2(F::from(1), F::from(-1)).value(), 3 * lg::kPi / 4,
             1e-3);
  CHECK_NEAR(Angles<double>::atan2(1, -1), 3 * lg::kPi / 4, 1e-12);
  CHECK(Angles<double>::asin(2.0) == Angles<double>::asin(1.0)); // clamped
}

} // namespace
} // namespace fufixed

int main() {
  using namespace fufixed;
  testBits();
  testArithmetic();
  testFixMath();
  testScalar();
  if (failures) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("fuview_fixed: all checks passed\n");
  return 0;
}
