#include "fuengine/Fu1995SetUp.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "fu/LeImage.h"
#include "fu/PeImage.h"
#include "fuengine/Fu1995Params.h"
#include "fufixed/FixMath.h"

namespace fuengine::fu1995 {
namespace {

using fu::ByteView;
using fu::FormatError;
using fufixed::fixDiv;
using fufixed::fixMul;

[[noreturn]] void unexpected(uint32_t address, const char *what) {
  char text[96];
  std::snprintf(text, sizeof text, "FLIGHT.EXE: unexpected %s at %#x", what,
                address);
  throw FormatError(text);
}

int32_t global(const Globals &globals, uint32_t address) {
  const auto it = globals.find(address);
  if (it == globals.end()) unexpected(address, "global, not set,");
  return it->second;
}

// ---- The tables: a vortex lattice of six strips -------------------------
//
// 0x2E404 and what it calls. The game computes with the x87 and stores
// floats; double precision in between gives the same tables.

// A strip: its bound vortex from (x1, y1) to (x2, y2), a point where the
// flow is made to follow the surface and one where the induced flow is
// wanted.
struct Strip {
  float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
  float inducedX = 0, inducedY = 0, controlX = 0, controlY = 0;
};
struct Lattice {
  std::array<Strip, 6> strips; // 0x19AF24
  // Three points off the surface: x, y, height. 0x19AFE4
  std::array<std::array<float, 3>, 3> points{};
};

// 0x40B90: the wing, two strips along the span by three along the chord.
Lattice wing(float span, float chord, float induced, float control) {
  Lattice l;
  const float dx = float(chord / 3.0), half = float(span * 0.5);
  Strip &inner = l.strips[0], &outer = l.strips[1];
  inner = {0,
           0,
           0,
           half,
           induced * dx,
           float(half * 0.5),
           control * dx,
           float(half * 0.5)};
  outer = {0,
           half,
           0,
           float(half * 2.0),
           induced * dx,
           float(half * 1.5),
           control * dx,
           float(half * 1.5)};
  for (int row = 1; row < 3; ++row)
    for (int k = 0; k < 2; ++k) {
      Strip s = l.strips[k];
      const double back = double(dx) * row;
      for (float *x : {&s.x1, &s.x2, &s.inducedX, &s.controlX})
        *x = float(*x + back);
      l.strips[2 * row + k] = s;
    }
  const float a = float(chord * 0.5), b = float(span * 0.5);
  // The second and third point have x and y swapped, as in the game.
  l.points = {{{a, b, -1}, {b, a, -2}, {b, a, -3}}};
  return l;
}

// 0x4099C: a surface that may taper (the ailerons' part of the wing, the
// elevator's tail), three strips along the span by two along the chord.
Lattice taperedSurface(float span, float root, float tip, float induced,
                       float control) {
  Lattice l;
  const float slope = float((double(root) - tip) / span);
  const float width = float(span / 3.25), middle = float(root * 0.5);
  const float inducedBack = float(root * 0.5625),
              controlBack = float(root * 0.6875);
  for (int k = 0; k < 3; ++k) {
    Strip &front = l.strips[k], &back = l.strips[3 + k];
    front.y1 = back.y1 = float(double(k) * width);
    front.y2 = back.y2 = float((k + 1.0) * width);
    back.x1 = float(middle - double(slope) * k * width);
    back.x2 = float(middle - double(slope) * (k + 1.0) * width);
    const double chords = double(back.x1) + back.x2;
    front.inducedX = float(chords * (induced * 0.5));
    front.controlX = float(chords * (control * 0.5));
    const double at = k + 0.5;
    front.inducedY = front.controlY = back.inducedY = back.controlY =
        float(at * width);
    back.inducedX = float(inducedBack - slope * at * width);
    back.controlX = float(controlBack - slope * at * width);
  }
  const float a = float(root * 0.2), b = float(span * 0.5);
  l.points = {{{a, b, 1}, {a, b, 2}, {a, b, 3}}};
  return l;
}

// 0x40D38: the fin with the rudder. Always of the same shape: the game passes
// the size from the aircraft's set-up but does not use it.
Lattice fin(float induced, float control) {
  Lattice l;
  const auto strip = [&](float x, float y, double scale, double offset) {
    Strip s{x, y, x, y + 0.5f};
    s.inducedX = float(induced * scale + offset);
    s.controlX = float(control * scale + offset);
    s.inducedY = s.controlY = y + 0.25f;
    return s;
  };
  l.strips = {strip(0.f, 0.f, 0.25, 0),        strip(0.25f, 0.f, 0.25, 0.25),
              strip(0.5f, 0.5f, 0.125, 0.625), strip(0.75f, 0.5f, 1, 0.75),
              strip(0.5f, 0.f, 0.25, 0.5),     strip(0.75f, 0.f, 1.5, 0.75)};
  l.strips[2].x2 = 0.75f; // the one slanted strip
  l.points = {{{1, 1, 1}, {1, 1, 2}, {1, 1, 3}}};
  return l;
}

constexpr float kQuarterPi = 0.785398185f;

// 0x40834: the flow at (x, y) through the surface, induced by a strip's
// horseshoe vortex.
float downwash(const Strip &s, float x, float y) {
  const double along = float(double(s.y2) - s.y1),
               across = float(double(s.x2) - s.x1);
  // As the game does, partly rounded to floats and partly not.
  const double dx[2] = {double(x) - s.x1, double(x) - s.x2},
               dy[2] = {double(y) - s.y1, double(y) - s.y2};
  double term[2], cross[2];
  float r[2];
  for (int i = 0; i < 2; ++i) {
    const float fx = float(dx[i]), fy = float(dy[i]);
    r[i] = float(std::sqrt(dx[i] * fx + dy[i] * fy));
    cross[i] = double(float(fx * along)) - float(fy * across);
  }
  // On the line through the vortex only the trailing ones count.
  const bool inLine = cross[0] == 0 || cross[1] == 0;
  for (int i = 0; i < 2; ++i)
    term[i] = inLine ? (dx[i] / r[i] + 1) / dy[i]
                     : (along * r[i] / cross[i] + 1) / double(float(dy[i]));
  return float((term[0] - term[1]) * kQuarterPi);
}

// 0x2EEA0: the same at a point off the surface.
float downwashAbove(const Strip &s, const std::array<float, 3> &point) {
  const double hh = double(point[2]) * point[2];
  const double dx = float(double(s.x1) - point[0]);
  const auto end = [&](double dy) {
    const double rr = dx * dx + dy * dy;
    const double area = dx * dy;
    return dy / (hh + dy * dy) -
           (2 * hh + rr) * area /
               ((hh + rr) * hh * (1 + area * area / (hh * (hh + rr))));
  };
  return float((end(float(double(s.y2) - point[1])) -
                end(float(double(s.y1) - point[1]))) *
               kQuarterPi);
}

using Matrix = std::array<std::array<float, 6>, 6>;

// 0x500C0: inverts in place by Gauss-Jordan elimination with full pivoting,
// in single precision.
void invert(Matrix &m) {
  std::array<int, 6> rows{}, columns{};
  std::array<bool, 6> used{};
  for (int n = 0; n < 6; ++n) {
    double largest = 0;
    int row = 0, column = 0;
    for (int i = 0; i < 6; ++i)
      for (int j = 0; j < 6 && !used[i]; ++j)
        if (!used[j] && std::fabs(double(m[i][j])) >= largest) {
          largest = std::fabs(double(m[i][j]));
          row = i, column = j;
        }
    if (largest == 0) throw FormatError("FLIGHT.EXE: singular wing table");
    used[column] = true;
    std::swap(m[row], m[column]);
    rows[n] = row, columns[n] = column;
    auto &pivot = m[column];
    const double scale = 1.0 / pivot[column];
    pivot[column] = 1;
    for (float &v : pivot) v = float(v * scale);
    for (int i = 0; i < 6; ++i) {
      if (i == column) continue;
      const double factor = std::exchange(m[i][column], 0.f);
      for (int j = 0; j < 6; ++j) m[i][j] = float(m[i][j] - factor * pivot[j]);
    }
  }
  for (int n = 5; n >= 0; --n)
    if (rows[n] != columns[n])
      for (auto &r : m) std::swap(r[rows[n]], r[columns[n]]);
}

// 0x9399C and fistp: 16.16, towards zero.
int32_t toFixed(double v) { return int32_t(std::trunc(v * 65536.0)); }

// Where the game keeps a surface's tables: 25 of each, of which the flight
// model reads the twelfth, for flow along the surface. 0: not kept.
struct Tables {
  uint32_t circulation, induced, above;
};

// The surface and its points seen by a flow at an angle to it (0x40F78).
Lattice turned(const Lattice &l, float angle) {
  const float sine = float(std::sin(double(angle))),
              cosine = float(std::cos(double(angle)));
  const auto turn = [&](float &x, float &y) {
    const double x0 = x, y0 = y;
    x = float(cosine * x0 + sine * y0);
    y = float(cosine * y0 - sine * x0);
  };
  Lattice t = l;
  for (Strip &s : t.strips) {
    turn(s.x1, s.y1);
    turn(s.x2, s.y2);
  }
  for (auto &p : t.points) turn(p[0], p[1]);
  return t;
}

// 0x411AC. The tables are for angles 2 degrees apart. The twelfth
// circulation and induction tables are those for 0, so nothing is turned for
// them; the game stores the ones above the surface a place earlier, and their
// twelfth is for 2 degrees.
void addTables(const Lattice &l, const Tables &at, Globals &globals) {
  constexpr uint32_t kUsed = 11;
  Matrix control{}, induced{};
  for (int i = 0; i < 6; ++i)
    for (int j = 0; j < 6; ++j) {
      const Strip &p = l.strips[i], &s = l.strips[j];
      control[i][j] = downwash(s, p.controlX, p.controlY);
      induced[i][j] = downwash(s, p.inducedX, p.inducedY);
    }
  invert(control);
  constexpr float kDegree = 0.01745f; // the game's
  const Lattice askew = turned(l, float(2.0 * kDegree));
  for (int i = 0; i < 6; ++i)
    for (int j = 0; j < 6; ++j) {
      const uint32_t entry = 144 * kUsed + 4 * uint32_t(6 * i + j);
      globals[at.circulation + entry] = toFixed(control[i][j]);
      globals[at.induced + entry] = toFixed(induced[i][j]);
      if (at.above && i < 3)
        globals[at.above + 72 * kUsed + 4 * uint32_t(6 * i + j)] =
            toFixed(downwashAbove(askew.strips[j], askew.points[i]));
    }
}

// 0x2E404: the tables and the strips' arms, from the shape of the aircraft
// (floats at 0x19D63C..0x19D678).
void addSurfaces(Globals &globals) {
  const auto shape = [&](uint32_t address) {
    const int32_t raw = global(globals, address);
    float v;
    std::memcpy(&v, &raw, 4);
    return v;
  };
  const auto arms = [&](uint32_t address, auto &&arm) {
    for (uint32_t i = 0; i < 6; ++i) globals[address + 4 * i] = toFixed(arm(i));
  };
  const float induced = shape(0x19D674), control = shape(0x19D678);

  const Lattice main = wing(shape(0x19D63C), shape(0x19D640), induced, control);
  arms(0x182BDC, [&](uint32_t i) {
    return double(main.strips[i % 3].inducedX) + shape(0x19D644);
  });
  addTables(main, {0x1808B4, 0x1816C4, 0x1824D4}, globals);

  const Lattice ailerons = taperedSurface(shape(0x19D648), shape(0x19D64C),
                                          shape(0x19D650), induced, control);
  arms(0x184814, [&](uint32_t i) {
    return double(shape(0x19D654)) - ailerons.strips[i / 3 * 3].inducedX;
  });
  arms(0x18482C,
       [&](uint32_t i) { return double(ailerons.strips[i % 3].inducedY); });
  addTables(ailerons, {0x182BF4, 0x183A04, 0}, globals);

  const float tailSpan = shape(0x19D658), tailChord = shape(0x19D65C);
  const Lattice tail =
      taperedSurface(tailSpan, tailChord, tailChord, induced, control);
  arms(0x186B6C, [&](uint32_t i) {
    return double(shape(0x19D660)) - tail.strips[i / 3 * 3].inducedX;
  });
  arms(0x186B84, [&](uint32_t i) {
    return tail.strips[i % 3].inducedY - tailSpan * 0.4615402;
  });
  addTables(tail, {0x184844, 0x185654, 0x186464}, globals);

  const Lattice rudder = fin(induced, control);
  arms(0x1887BC, [&](uint32_t i) {
    return double(shape(0x19D670)) + rudder.strips[i].inducedX;
  });
  arms(0x1887D4, [&](uint32_t i) { return double(rudder.strips[i].inducedY); });
  addTables(rudder, {0x186B9C, 0x1879AC, 0}, globals);
}

} // namespace

// ---- The editions ---------------------------------------------------------
//
// The Windows 95 edition was compiled from the same source as the DOS one,
// with other settings: the same assignments in another order, by way of the
// stack, and at other addresses. The DOS one of 1996 has the same code as the
// first, moved.

namespace {

// Straight-line code that sets globals: from an address until another one, or
// until it returns (0).
struct Stretch {
  uint32_t from, to;
};

// Globals that lie together in an edition and in the first one.
struct Block {
  uint32_t here, dos, bytes;
};

struct Build {
  size_t exeSize;
  // The helpers the set-up calls: the square root, and filling an array
  // (which holds none of the parameters).
  uint32_t squareRoot, fill;
  // What the game sets once, when it starts: the controls' and the engine's
  // constants, the limits of the load, the head's springs, pi.
  std::array<Stretch, 5> once;
  // For any aircraft: defaults, then the Extra's.
  std::array<Stretch, 2> defaults;
  // Then the aircraft's own, by fu::Aircraft; none for the Extra.
  std::array<Stretch, fu::kAircraftCount> aircraft;
};

constexpr Build kDos{
    2358231,
    0x93566,
    0x9363A,
    {{{0x39231, 0x39264},
      {0x36B34, 0x36B77},
      {0x42BE6, 0x42CB9},
      {0x6EF20, 0x6F53F},
      {0x742D3, 0x742F1}}},
    {{{0x42CD3, 0x42D44}, {0x39ED0, 0}}}, // 0x42CC0
    {{{0, 0}, {0x2F7B0, 0}, {0x6EC50, 0}, {0x7E190, 0}, {0x44270, 0}}}};

constexpr Build kWindows{
    2107270,
    0x4DC282,
    0x4D3BF8,
    {{{0x44F430, 0x44F48A},
      {0x448928, 0x4489D0},
      {0x45C619, 0x45C6F7},
      {0x4A1DD4, 0x4A26FF},
      {0x4AD897, 0x4AD8C7}}},
    {{{0x45C70E, 0x45C7C6}, {0x452060, 0}}}, // 0x45C704
    {{{0, 0}, {0x43B7F0, 0}, {0x4A17E0, 0}, {0x4BFA70, 0}, {0x45DD10, 0}}}};

constexpr Build kDos1996{
    1699645,
    0x94C82,
    0x94D56,
    {{{0x39231, 0x39264},
      {0x36B84, 0x36BC7},
      {0x42C96, 0x42D69},
      {0x6F790, 0x6FDAF},
      {0x74B43, 0x74B61}}},
    {{{0x42D83, 0x42DF4}, {0x39ED0, 0}}}, // 0x42D70
    {{{0, 0}, {0x2F8C0, 0}, {0x6F4C0, 0}, {0x7E9B0, 0}, {0x44320, 0}}}};

const Build &buildOf(Edition edition) {
  switch (edition) {
  case Edition::Windows:
    return kWindows;
  case Edition::Dos1996:
    return kDos1996;
  case Edition::Dos:
    break;
  }
  return kDos;
}

constexpr Block kWindowsBlocks[] = {
    {0x5BEC80, 0x18A16C, 12},    // throttle, air
    {0x5BECD0, 0x18A1D4, 8},     // idle, gyroscopic effect
    {0x5D2140, 0x19D5F8, 0x1D0}, // limits, shape, mass, engine, gains
    {0x5E14FC, 0x1ACA51, 12},    // the ailerons' shares
    {0x5E1560, 0x1ACAB5, 4},     // the head's springs
    {0x5E1564, 0x1ACAC5, 24},    {0x5E157C, 0x1ACAE9, 4},
    {0x5E1580, 0x1ACAF9, 4},     {0x5E1584, 0x1ACB0D, 4},
    {0x5E1588, 0x1ACB21, 4},     {0x5E1770, 0x1ACD18, 8}, // pi
};
constexpr Block kDos1996Blocks[] = {
    {0x18C340, 0x18A168, 0x78},  // throttle, air, idle, gyroscopic effect
    {0x19F7D0, 0x19D5F8, 0x1D0}, // limits, shape, mass, engine, gains
    {0x1AE7BD, 0x1AC5DD, 0x548}, // the ailerons' shares, the head's springs
    {0x1AEF00, 0x1ACD18, 0x28},  // pi
};

// The first DOS edition's address of a global, by which everything here goes.
// One that no parameter needs keeps its own: the Windows edition's are all above
// the DOS ones, and the other DOS edition's set-up has none.
uint32_t dosAddress(Edition edition, uint32_t address) {
  const auto in = [&](const auto &blocks) {
    for (const Block &b : blocks)
      if (address >= b.here && address - b.here < b.bytes)
        return address - b.here + b.dos;
    return address;
  };
  if (edition == Edition::Windows) return in(kWindowsBlocks);
  if (edition == Edition::Dos1996) return in(kDos1996Blocks);
  return address;
}

} // namespace

// ---- The numbers: the game's code, followed ------------------------------

void follow(const GameCode &code, uint32_t from, uint32_t to,
            Globals &globals) {
  const Build &build = buildOf(code.edition);
  enum { Eax, Ecx, Edx, Ebx, Esp };
  std::array<int32_t, 8> reg{};
  // The stack is far from the globals and starts empty: reading what the code
  // has not put there fails.
  constexpr uint32_t kStackEnd = 0xF0000000, kStackSize = 0x10000;
  std::map<uint32_t, int32_t> stack;
  reg[Esp] = int32_t(kStackEnd);
  uint32_t ip = from, start = from;
  // What the last comparison compared, if nothing came between.
  bool compared = false;
  uint32_t left = 0, right = 0;

  const auto onStack = [&](uint32_t at) {
    return at < kStackEnd + kStackSize && at >= kStackEnd - kStackSize;
  };
  const auto load = [&](uint32_t at) {
    if (!onStack(at)) return global(globals, dosAddress(code.edition, at));
    const auto it = stack.find(at);
    if (it == stack.end()) unexpected(start, "read from the stack");
    return it->second;
  };
  const auto store = [&](uint32_t at, int32_t v) {
    if (onStack(at))
      stack[at] = v;
    else
      globals[dosAddress(code.edition, at)] = v;
  };
  const auto push = [&](int32_t v) {
    reg[Esp] -= 4;
    store(uint32_t(reg[Esp]), v);
  };
  const auto wide = [&] {
    return int64_t(uint64_t(uint32_t(reg[Edx])) << 32 | uint32_t(reg[Eax]));
  };

  for (int steps = 0; ip != to; ++steps) {
    if (steps == 5000) unexpected(from, "length of the code");
    start = ip;
    const auto byte = [&] { return code.at(ip++, 1)[0]; };
    const auto word = [&] {
      const uint32_t v = fu::readU32(code.at(ip, 4), 0);
      ip += 4;
      return v;
    };
    const auto address = [&] { return word() - code.dataShift; };

    // An instruction's operands: a register (its number in `reg`, or what the
    // instruction does), and another one or a place in memory.
    struct Operands {
      int other = 0;
      bool memory = false;
      int number = 0;
      uint32_t at = 0;
    };
    const auto operands = [&] {
      const uint8_t m = byte();
      Operands o;
      o.other = (m >> 3) & 7;
      const int mode = m >> 6, base = m & 7;
      if (mode == 3) {
        o.number = base;
        return o;
      }
      o.memory = true;
      if (mode == 0 && base == 5) {
        o.at = address();
        return o;
      }
      if (base == Esp && byte() != 0x24) unexpected(start, "operand");
      o.at = uint32_t(reg[base]);
      if (mode == 1) o.at += uint32_t(int32_t(int8_t(byte())));
      if (mode == 2) o.at += word();
      return o;
    };
    const auto get = [&](const Operands &o) {
      return o.memory ? load(o.at) : reg[o.number];
    };
    const auto set = [&](const Operands &o, int32_t v) {
      if (o.memory)
        store(o.at, v);
      else
        reg[o.number] = v;
    };
    const auto compare = [&](int32_t a, int32_t b) {
      compared = true;
      left = uint32_t(a), right = uint32_t(b);
    };
    const auto jump = [&](bool taken) {
      const auto by = int8_t(byte());
      if (taken) ip += uint32_t(int32_t(by));
    };

    const uint8_t op = byte();
    if (op >= 0x50 && op <= 0x57) { // push
      push(reg[op & 7]);
      continue;
    }
    if (op >= 0x58 && op <= 0x5F) { // pop
      const int32_t v = load(uint32_t(reg[Esp]));
      reg[Esp] += 4;
      reg[op & 7] = v;
      continue;
    }
    if (op >= 0xB8 && op <= 0xBF) { // mov register, number
      reg[op & 7] = int32_t(word());
      continue;
    }
    switch (op) {
    case 0x89: { // mov to
      const Operands o = operands();
      set(o, reg[o.other]);
      break;
    }
    case 0x8B: { // mov from
      const Operands o = operands();
      reg[o.other] = get(o);
      break;
    }
    case 0xC7: { // mov to, a number
      const Operands o = operands();
      set(o, int32_t(word()));
      break;
    }
    case 0x8D: { // lea
      const Operands o = operands();
      if (!o.memory) unexpected(start, "operand");
      reg[o.other] = int32_t(o.at);
      break;
    }
    case 0xA1:
      reg[Eax] = load(address());
      break;
    case 0xA3:
      store(address(), reg[Eax]);
      break;
    case 0x29: { // sub
      const Operands o = operands();
      set(o, int32_t(uint32_t(get(o)) - uint32_t(reg[o.other])));
      compared = false;
      break;
    }
    case 0x31: { // xor
      const Operands o = operands();
      // A register with itself: 0, whatever is in it.
      set(o, get(o) ^ reg[o.other]);
      compared = false;
      break;
    }
    case 0x39: { // cmp
      const Operands o = operands();
      compare(get(o), reg[o.other]);
      break;
    }
    case 0x85: { // test
      const Operands o = operands();
      compare(get(o) & reg[o.other], 0);
      break;
    }
    case 0x81:   // add, sub with a number
    case 0x83: { // the same with a short one
      const Operands o = operands();
      const uint32_t by =
          op == 0x81 ? word() : uint32_t(int32_t(int8_t(byte())));
      if (o.other == 0)
        set(o, int32_t(uint32_t(get(o)) + by));
      else if (o.other == 5)
        set(o, int32_t(uint32_t(get(o)) - by));
      else
        unexpected(start, "arithmetic");
      compared = false;
      break;
    }
    case 0xC1:   // sar, shl
    case 0xD1: { // by one
      const Operands o = operands();
      const int by = op == 0xC1 ? byte() & 31 : 1;
      if (o.other == 7)
        set(o, get(o) >> by);
      else if (o.other == 4)
        set(o, int32_t(uint32_t(get(o)) << by));
      else
        unexpected(start, "shift");
      compared = false;
      break;
    }
    case 0xF7: {
      const Operands o = operands();
      const int64_t by = get(o);
      if (o.other == 3) { // neg
        set(o, int32_t(0u - uint32_t(by)));
      } else if (o.other == 5) { // imul
        const int64_t p = reg[Eax] * by;
        reg[Eax] = int32_t(uint32_t(p));
        reg[Edx] = int32_t(p >> 32);
      } else if (o.other == 7 && by != 0) { // idiv
        const int64_t n = wide();
        // The one quotient that would not even fit 64 bits.
        if (by == -1 && n == INT64_MIN) unexpected(start, "division");
        const int64_t q = n / by;
        if (q != int32_t(q)) unexpected(start, "division");
        reg[Eax] = int32_t(q);
        reg[Edx] = int32_t(n % by);
      } else
        unexpected(start, "arithmetic");
      compared = false;
      break;
    }
    case 0x0F: // shrd eax, edx, 16: the end of a 16.16 multiplication
      if (byte() != 0xAC || byte() != 0xD0 || byte() != 16)
        unexpected(start, "instruction");
      reg[Eax] = int32_t(uint32_t(wide() >> 16));
      compared = false;
      break;
    case 0x77: // ja
      if (!compared) unexpected(start, "jump");
      jump(left > right);
      break;
    case 0x79: // jns
      if (!compared) unexpected(start, "jump");
      jump(int32_t(left - right) >= 0);
      break;
    case 0xEB: // jmp
      jump(true);
      break;
    case 0xE8: { // call
      const uint32_t offset = word(), target = ip + offset;
      if (target == build.squareRoot)
        reg[Eax] = fufixed::lg::sqrtRaw(reg[Eax]);
      else if (target != build.fill)
        unexpected(start, "call");
      compared = false;
      break;
    }
    case 0xC3: // ret
      return;
    default:
      unexpected(start, "instruction");
    }
  }
}

namespace {

// 0x42E17: the points that touch the ground, from the aircraft's shape.
void addContacts(Globals &g, Aircraft aircraft) {
  const auto shape = [&](uint32_t address) { return global(g, address); };
  constexpr int32_t kTailWheel = 0x20000, kWheel = 0x10000;
  // The Grob's second wheel is 2.3 m further forward: its nose wheel.
  const int32_t ahead = aircraft == Aircraft::Grob ? 0x24ED9 : 0;
  const int32_t mains = shape(0x19D684), track = shape(0x19D688),
                gear = shape(0x19D68C), span = shape(0x19D6A4),
                tips = shape(0x19D6A8);
  const int32_t points[8][4] = {
      {shape(0x19D67C), 0, -shape(0x19D680), kTailWheel},
      {mains, track, -gear, kWheel},
      {mains - ahead, -track, -gear, kWheel},
      {-shape(0x19D690), 0, 0, 0},              // nose
      {shape(0x19D694), 0, shape(0x19D698), 0}, // fin
      {shape(0x19D69C), 0, shape(0x19D6A0), 0}, // canopy
      {0, span, tips, 0},                       // wing tips
      {0, -span, tips, 0}};
  uint32_t address = 0x19D6AC;
  for (const auto &point : points)
    for (const int32_t v : point) {
      g[address] = v;
      address += 4;
    }
}

} // namespace

Globals setUp(const GameCode &code, Aircraft aircraft) {
  const Build &build = buildOf(code.edition);
  Globals g;
  for (const Stretch &s : build.once) follow(code, s.from, s.to, g);
  for (const Stretch &s : build.defaults) follow(code, s.from, s.to, g);
  if (const Stretch &own = build.aircraft[size_t(fu::aircraftIndex(aircraft))];
      own.from)
    follow(code, own.from, own.to, g);
  // The tail's incidence, as its sine and cosine (0x1B1C6C: radians to
  // angles of 0x10000 a turn).
  constexpr int32_t kAnglePerRadian = 0x28BE;
  const auto incidence = uint16_t(fixMul(global(g, 0x19D7A0), kAnglePerRadian));
  g[0x19D7A4] = fufixed::lg::sinRaw(incidence);
  g[0x19D7A8] = fufixed::lg::cosRaw(incidence);
  // 0x399E4 copies the mass, 1 / mass and what follows to the body.
  constexpr uint32_t kFrom = 0x19D750, kBody = 0x1AD930 + 0x50;
  g[kBody] = global(g, kFrom);
  g[kBody + 4] = fixDiv(0x10000, global(g, kFrom));
  for (uint32_t i = 2; i < 10; ++i)
    g[kBody + 4 * i] = global(g, kFrom + 4 * (i - 1));
  addContacts(g, aircraft);
  addSurfaces(g);
  return g;
}

fu::Bytes parametersFile(const GameCode &code) {
  fu::Bytes out;
  const auto put = [&](int32_t v) {
    for (int b = 0; b < 4; ++b) out.push_back(uint8_t(uint32_t(v) >> (8 * b)));
  };
  for (const char c : {'F', 'U', '1', '9', '9', '5', 'P', '1'})
    out.push_back(uint8_t(c));
  put(int32_t(fu::kAircraftCount));
  for (const Aircraft aircraft : fu::kAllAircraft) {
    const Globals g = setUp(code, aircraft);
    const int32_t index = int32_t(fu::aircraftIndex(aircraft));
    std::vector<int32_t> values;
    Parameters<fufixed::Fixed16> p;
    forEachParameter(
        p, [&](const char *name, fufixed::Fixed16 *, int n, uint32_t address) {
          if (!std::strcmp(name, "limits"))
            address = 0x19D600 + 12 * uint32_t(index);
          for (int i = 0; i < n; ++i)
            values.push_back(global(g, address + 4 * uint32_t(i)));
        });
    put(index);
    put(int32_t(values.size()));
    for (const int32_t v : values) put(v);
  }
  return out;
}

fu::Bytes parametersFile(ByteView flightExe) {
  const bool dos = flightExe.size() == kDos.exeSize;
  if (dos || flightExe.size() == kDos1996.exeSize) {
    const fu::LeImage image(flightExe);
    return parametersFile(GameCode{
        [&](uint32_t address, size_t size) { return image.at(address, size); },
        0, dos ? Edition::Dos : Edition::Dos1996});
  }
  if (flightExe.size() == kWindows.exeSize) {
    const fu::PeImage image(flightExe);
    return parametersFile(GameCode{
        [&](uint32_t address, size_t size) { return image.at(address, size); },
        0, Edition::Windows});
  }
  throw FormatError("FLIGHT.EXE: neither a DOS CD's nor the Windows 95 one's (" +
                    std::to_string(flightExe.size()) + " bytes, not " +
                    std::to_string(kDos.exeSize) + ", " +
                    std::to_string(kDos1996.exeSize) + " or " +
                    std::to_string(kWindows.exeSize) + ")");
}

} // namespace fuengine::fu1995
