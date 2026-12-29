// The port of the wind and the thermals (src/weather, Fu1995Weather) against
// the game's, on a dump's area:
//   weathertest DUMP.flat [POINTS] [STEPS]
// - the thermals the game picks (0x7F558), for each of a hundred seeds;
// - every wind direction and strength (0x73828);
// - the air at random points: the wind (0x17038) and the lift (0x171A4), half
//   of them in and around the thermals;
// - the whole step (0x7CCFC) of each aircraft flown through a thermal and wind,
//   until it nears the ground;
// - the puffs that show the thermals (0x7FAB8): what the game's emitter sends
//   out over 2,000 s, each followed with ours (ThermalPlumes).
#include "bind.h"
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <random>

#include "fu/FuThermals.h"
#include "fuweather/Fu1995Weather.h"

namespace {

using namespace fuweather;
constexpr uint32_t kThermals = 0x1AFA00, kOptions = 0x1ACBDC + 9;

uint32_t linear(uint32_t at) { // a dword of the running game's memory
  uint32_t v;
  std::memcpy(&v, reinterpret_cast<const void *>(uintptr_t(at)), sizeof v);
  return v;
}

void option(int which, int value) {
  *reinterpret_cast<uint16_t *>(mem(kOptions + 2 * which)) = uint16_t(value);
}

Place place(uint32_t seed) {
  const uint32_t area = uint32_t(i32(0x1AA17C)), grid = linear(area + 8);
  const auto columns = int32_t(linear(grid + 8)),
             rows = int32_t(linear(grid + 12));
  Place p;
  p.groundHeight = [](double x, double y) {
    return gameGround(S::from(x), S::from(y)).value();
  };
  p.size = {columns * 768.0, rows * 768.0};
  p.seed = seed;
  for (uint32_t i = 2; i < 12; ++i) {
    int32_t r[6];
    for (uint32_t k = 0; k < 6; ++k)
      r[k] = int32_t(linear(area + 0x10 + 24 * i + 4 * k));
    if (r[0] < 0 || r[0] > columns || r[1] < 0 || r[1] > rows) continue;
    p.sites.push_back({{(r[0] * 256 + r[2]) * 3.0, -(r[1] * 256 + r[3]) * 3.0},
                       float(r[4] / 65536.0),
                       float(r[5] / 65536.0)});
  }
  return p;
}

// The game's set-up of the thermals, without what draws them.
void pick(uint32_t seed) {
  oracle::stub(0xC5982, seed); // time()
  oracle::stub(0x6AC3C);
  oracle::stub(0x6AD5C);
  Regs r;
  call(0x7F558, r);
}

void setWind(int to, int strength) {
  option(12, to);
  option(13, strength);
  call(0x73828);
}

// The game's emitter for the first thermal, in a strong wind, against ours.
bool samePuffs() {
  oracle::reset();
  setWind(2, 1);
  using Plumes = fu::ThermalPlumes;
  Fu1995Weather w;
  w.reset(place(1), {false, WindDirection::East, WindStrength::Strong});
  const uint32_t from = kThermals, slot = 0x1AFAF6; // with its emitter
  const glm::dvec3 foot(fx(from).value(), fx(from + 4).value(),
                        fx(from + 8).value());
  const glm::vec3 air = w.air(foot);
  const auto real = [](uint32_t at) { return int32_t(linear(at)) / 65536.f; };
  // y is up in fu::Particle.
  const auto vector = [&](uint32_t at) {
    return glm::vec3(real(at), real(at + 8), -real(at + 4));
  };
  const glm::vec3 start(foot.x, foot.z, -foot.y);
  Regs r;
  r.eax = oracle::live(slot);
  fu::ParticleSystem ours; // for how many there are
  Plumes plumes;
  const Plumes::Source source[] = {{start, {air.x, air.z, -air.y}}};
  std::map<uint32_t, fu::Particle> puffs; // by their address in the game
  constexpr int kSteps = 16000;
  int born = 0;
  int64_t standing = 0, oursStanding = 0;
  size_t most = 0;
  float place = 0, speed = 0, shortest = 1e9f, longest = 0;
  bool same = true;
  for (int n = 0; n < kSteps; ++n) {
    *mem(slot + 0x18) = 1; // it was seen in the last frame
    call(0x7FAB8, r);
    const uint32_t emitter = linear(oracle::live(slot));
    const uint32_t first = linear(emitter + 0x44), count = linear(emitter + 4);
    size_t alive = 0;
    for (uint32_t at = first; at < first + 0x50 * count; at += 0x50) {
      if (!(linear(at + 0x4C) >> 16 & 1)) {
        puffs.erase(at);
        continue;
      }
      ++alive;
      const float life = real(at + 4), age = real(at);
      if (age == 0) { // just sent out
        ++born;
        shortest = std::min(shortest, life);
        longest = std::max(longest, life);
        fu::Particle &p = puffs[at] = {.kind = &Plumes::kKind,
                                       .position = start,
                                       .velocity = {0, Plumes::kRise, 0},
                                       .air = source[0].air,
                                       .drag = Plumes::kDrag,
                                       .life = life};
        same = same && vector(at + 0x18) == p.position &&
               vector(at + 0x24) == p.velocity && vector(at + 0x3C) == p.air;
        continue;
      }
      fu::Particle &p = puffs.at(at);
      p.advance(Plumes::kStep);
      place = std::max(place, glm::distance(vector(at + 0x18), p.position));
      speed = std::max(speed, glm::distance(vector(at + 0x24), p.velocity));
      same = same && std::abs(age - p.age) < 0.001f;
    }
    most = std::max(most, alive);
    standing += int64_t(alive);
    ours.update(Plumes::kStep);
    plumes.update(ours, Plumes::kStep, source);
    oursStanding += int64_t(ours.particles().size());
  }
  std::printf("puffs: %d sent out, living %.1f to %.1f s, %.1f at a time, at "
              "most %zu; ours %.1f at a time; at most %.2f m and %.3f m/s "
              "apart\n",
              born, shortest, longest, double(standing) / kSteps, most,
              double(oursStanding) / kSteps, place, speed);
  return same && born > 1000 && place < 5 && speed < 0.2f &&
         shortest >= Plumes::kLife - 0.01f &&
         longest <= Plumes::kLife + Plumes::kLifeMore + 0.01f &&
         most <= Plumes::kMost &&
         std::abs(double(standing - oursStanding) / kSteps) < 1;
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fprintf(stderr, "weathertest DUMP.flat [POINTS] [STEPS]\n");
    return 2;
  }
  oracle::load(argv[1]);
  const int points = argc > 2 ? std::atoi(argv[2]) : 100000;
  const int steps = argc > 3 ? std::atoi(argv[3]) : 300;
  std::mt19937 random(1);
  std::uniform_real_distribution<double> part(-1, 1);
  int bad = 0;

  // The thermals.
  int differ = 0;
  for (uint32_t seed = 1; seed <= 100; ++seed) {
    oracle::reset();
    const uint32_t s = seed * 7919 + 867000000;
    pick(s);
    Fu1995Weather w;
    w.reset(place(s), {true, {}, WindStrength::Calm});
    const auto standing = w.thermals({0, 0});
    bool same = i32(0x1AFAF2) >> 16 == int(4 * standing.size());
    for (size_t i = 0; same && i < standing.size(); ++i)
      for (uint32_t copy = 0; copy < 4; ++copy) {
        const uint32_t at = kThermals + 20 * uint32_t(4 * i + copy);
        const glm::dvec2 p(fx(at).value(), fx(at + 4).value());
        const Thermal t = w.thermals(p)[i];
        same = same && t.position == p && t.base == float(fx(at + 8).value()) &&
               t.radius == 5 * float(fx(at + 12).value()) &&
               t.strength == float(fx(at + 16).value());
      }
    differ += !same;
  }
  std::printf("thermals: 100 seeds, %d differ\n", differ);
  bad += differ;

  // The air.
  oracle::reset();
  pick(1234);
  option(11, 1);
  int64_t windy = 0, lifted = 0, windDiffers = 0, liftDiffers = 0;
  int worst = 0;
  std::vector<std::unique_ptr<Fu1995Weather>> winds;
  for (int k = 0; k < kWindDirections * kWindStrengths; ++k) {
    winds.push_back(std::make_unique<Fu1995Weather>());
    winds.back()->reset(place(1234),
                        {false, WindDirection(k % 8), WindStrength(k / 8)});
  }
  Fu1995Weather still;
  still.reset(place(1234), {true, {}, WindStrength::Calm});
  const Place here = place(1234);
  int32_t *in = reinterpret_cast<int32_t *>(uintptr_t(0x50000060));
  int32_t *out = reinterpret_cast<int32_t *>(uintptr_t(0x50000070));
  Regs r;
  r.eax = 0x50000060, r.edx = 0x50000070;
  for (int n = 0; n < points; ++n) {
    S p[3];
    if (n % 2) {
      const uint32_t at = kThermals + 20 * (random() % 12);
      const double reach = 6 * fx(at + 12).value();
      p[0] = S::from(fx(at).value() + reach * part(random));
      p[1] = S::from(fx(at + 4).value() + reach * part(random));
    } else {
      p[0] = S::from(here.size.x * (1 + part(random)));
      p[1] = S::from(here.size.y * (-1 + part(random)));
    }
    // The game's coordinates end there.
    if (p[0] < S{} || p[0].value() >= 2 * here.size.x || p[1] > S{} ||
        p[1].value() <= -2 * here.size.y)
      continue;
    p[2] = gameGround(p[0], p[1]) + S::from(400 + 450 * part(random));
    const glm::dvec3 at(p[0].value(), p[1].value(), p[2].value());
    const auto compare = [&](const Weather &w, uint32_t routine, int64_t &count,
                             int64_t &wrong) {
      for (int i = 0; i < 3; ++i) in[i] = p[i].raw();
      call(routine, r);
      const glm::vec3 air = w.air(at);
      int off = 0;
      for (int i = 0; i < 3; ++i)
        off = std::max(off, std::abs(S::from(air[i]).raw() - out[i]));
      count += (out[0] | out[1] | out[2]) != 0;
      wrong += off != 0;
      worst = std::max(worst, off);
    };
    const int k = n / 2 % int(winds.size());
    setWind(k % 8, k / 8);
    compare(*winds[size_t(k)], 0x17038, windy, windDiffers);
    compare(still, 0x171A4, lifted, liftDiffers);
  }
  std::printf("%d points: wind at %lld, %lld differ; lift at %lld, %lld "
              "differ; at most %d/65536 m/s off\n",
              points, (long long)windy, (long long)windDiffers,
              (long long)lifted, (long long)liftDiffers, worst);
  bad += liftDiffers + windDiffers != 0;

  // The step.
  for (int a = 0; a < 5; ++a) {
    oracle::reset();
    pick(1234);
    r = {};
    r.eax = uint32_t(a);
    call(0x42CC0, r);
    i32(0x19D5FC) = a;
    option(11, 1);
    setWind(a, 1);
    Fu1995Weather w;
    w.reset(place(1234), {true, WindDirection(a), WindStrength::Strong});
    for (int j = 0; j < 36; ++j) i32(kBody + 4 * j) = 0;
    put(kBody, fx(kThermals) + S::from(100));
    put(kBody + 4, S::from(-35)); // west, through the middle
    put(kBody + 12, fx(kThermals + 4) + S::from(10));
    put(kBody + 24, fx(kThermals + 8) + S::from(300));
    put(kBody + 36, S::from(1));
    put(kBody + 0x88, S::from(a == 4 ? 0 : 200));
    i32(0x18A194) = 100 << 16;
    i32(0x18A190) = i32(0x18A198) = i32(0x18A19C) = 0;
    i32(0x19D504) = i32(0x1AF108) = 0;
    auto m = std::make_unique<M>();
    fromMemory(*m);
    float most = 0;
    m->weather = [&](M &model) { // as Fu1995Engine::feelAir
      const auto &x = model.eval.x;
      const glm::vec3 air = w.air({x[0].value(), x[1].value(), x[2].value()});
      for (int i = 0; i < 3; ++i) model.wind[i] = S::from(air[i]);
      if (x[2].value() > w.liftFrom()) model.atmosphere(x[2]);
      most = std::max(most, air.z);
    };
    int n = 0;
    bool same = true;
    for (; n < steps; ++n) {
      // Near the ground groundtest compares.
      const S x = fx(kBody), y = fx(kBody + 12);
      if (fx(kBody + 24) < gameGround(x, y) + S::from(10)) break;
      *reinterpret_cast<int32_t *>(uintptr_t(0x50000000)) = 0x7AE;
      Regs step;
      step.eax = 0x50000000;
      call(0x7CCFC, step);
      m->step(S::fromRaw(0x7AE));
      same = m->crashed == i32(0x1AF108);
      for (int j = 0; j < 11; ++j)
        same = same && m->body.s[j].x == fx(kBody + 12 * j) &&
               m->body.s[j].v == fx(kBody + 12 * j + 4) &&
               m->body.s[j].a == fx(kBody + 12 * j + 8);
      if (!same) break;
    }
    std::printf("aircraft %d: %d steps the same%s, up to %.2f m/s of lift\n", a,
                n, same ? "" : ", then they differ", most);
    bad += !same;
  }
  bad += !samePuffs();
  return bad != 0;
}
