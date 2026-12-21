// Checks the ported fix maths against the game's routines.
#include "fufixed/FixMath.h"
#include "oracle.h"
#include <cstdio>
#include <random>

using namespace oracle;
namespace lg = fufixed::lg;

int main(int argc, char **argv) {
  load(argv[1]);
  std::mt19937_64 rng(1);
  auto pick = [&]() -> int32_t {
    switch (rng() % 4) {
    case 0:
      return int32_t(rng());
    case 1:
      return int32_t(rng() % 0x40000) - 0x20000;
    case 2:
      return int32_t(rng() % 0x2000000) - 0x1000000;
    default:
      return int32_t(rng() % 0x100);
    }
  };
  int bad = 0;
  const int n = argc > 2 ? std::atoi(argv[2]) : 200000;
  for (int k = 0; k < n && bad < 10; ++k) {
    const int32_t v = pick() & 0x7FFFFFFF;
    Regs r;
    r.eax = uint32_t(v);
    const uint32_t want = call(0x93566, r).eax;
    const uint32_t got = uint32_t(lg::sqrtRaw(v));
    if (want != got) {
      ++bad;
      std::printf("sqrt(%#x): game %#x port %#x\n", v, want, got);
    }
  }
  for (int k = 0; k < n && bad < 20; ++k) {
    const int32_t v = int32_t(rng() % 0x20001) - 0x10000; // [-1, 1]
    Regs r;
    r.eax = uint32_t(v);
    const uint32_t want = call(0x940F4, r).eax,
                   got = uint32_t(lg::asinAngle(v));
    if (want != got) {
      ++bad;
      std::printf("asin(%#x): game %#x port %#x\n", v, want, got);
    }
  }
  for (int k = 0; k < n && bad < 30; ++k) {
    int32_t y = pick() >> (rng() % 12), x = pick() >> (rng() % 12);
    if (rng() % 16 == 0) y = 0;
    if (rng() % 16 == 0) x = 0;
    // Keep x^2 + y^2 below the overflow that makes the game divide by zero.
    if (int64_t(x) * x + int64_t(y) * y >= (int64_t(1) << 46)) continue;
    // Below about 1/64 the game reads past its tables (see fufixed/FixMath.h).
    if (int64_t(x) * x + int64_t(y) * y < (int64_t(1) << 26)) continue;
    Regs r;
    r.eax = uint32_t(y);
    r.edx = uint32_t(x);
    const uint32_t want = call(0x94194, r).eax,
                   got = uint32_t(lg::atan2Angle(y, x));
    if ((want & 0xFFFF) != (got & 0xFFFF)) {
      ++bad;
      std::printf("atan2(%#x, %#x): game %#x port %#x\n", y, x, want, got);
    }
  }
  int32_t *out = reinterpret_cast<int32_t *>(uintptr_t(0x50000000));
  for (uint32_t a = 0; a < 0x10000 && bad < 40; ++a) {
    Regs r;
    r.eax = a;
    r.edx = 0x50000000;
    r.ebx = 0x50000004;
    call(0x93F70, r);
    int32_t s, c;
    lg::sinCosRaw(uint16_t(a), s, c);
    if (s != out[0] || c != out[1]) {
      ++bad;
      std::printf("sincos(%#x): game %#x %#x port %#x %#x\n", a, out[0], out[1],
                  s, c);
    }
  }
  for (uint32_t a = 0; a < 0x10000 && bad < 50; ++a) {
    Regs r;
    r.eax = a;
    const int32_t s = int32_t(call(0x94008, r).eax);
    r.eax = a;
    const int32_t c = int32_t(call(0x94050, r).eax);
    if (s != lg::sinRaw(uint16_t(a)) || c != lg::cosRaw(uint16_t(a))) {
      ++bad;
      std::printf("sin/cos(%#x): game %#x %#x port %#x %#x\n", a, s, c,
                  lg::sinRaw(uint16_t(a)), lg::cosRaw(uint16_t(a)));
    }
  }
  int32_t *v = reinterpret_cast<int32_t *>(uintptr_t(0x50000000));
  for (int k = 0; k < n && bad < 60; ++k) {
    for (int i = 0; i < 3; ++i) {
      v[i] = pick() >> (rng() % 16);
      if (rng() % 8 == 0) v[i] = 0;
    }
    Regs r;
    r.eax = 0x50000000;
    r.edx = 0x5000000C;
    call(0x93788, r);
    const int32_t want = v[3], got = lg::vectorLength(v[0], v[1], v[2]);
    if (want != got) {
      ++bad;
      std::printf("length(%#x, %#x, %#x): game %#x port %#x\n", v[0], v[1],
                  v[2], want, got);
    }
  }
  std::printf("%s (%d mismatches)\n", bad ? "FAIL" : "all identical", bad);
}
