#include "fuweather/Fu1995Weather.h"

#include <algorithm>
#include <cmath>

#include "fufixed/Scalar.h"

namespace fuweather {
namespace {

using S = fufixed::Fixed16;
S raw(int32_t r) { return S::fromRaw(r); }

// The C library's rand() in the game (0x93081).
int random(uint32_t &state) {
  state = state * 0x41C64E6D + 0x3039;
  return static_cast<int>(state >> 16 & 0x7FFF);
}

// The part of the air's sea-level density at a height (0x174B8).
S densityRatio(S z) {
  const S t = raw(0x10000) - (raw(0x1A9) * z) / raw(0x1202666);
  return t * t * t * t * t;
}

} // namespace

const WeatherInfo &Fu1995Weather::info() const {
  static const WeatherInfo info{
      kId, "Flight Unlimited (1995)",
      "The game's own thermals and wind, ported from FLIGHT.EXE. Only the "
      "glider\nhas the thermals."};
  return info;
}

void Fu1995Weather::reset(const Place &place, const Conditions &conditions) {
  // 0x7F558: the first two places and one of the others.
  stand(place, conditions, [&] {
    std::vector<ThermalSite> sites = place.sites;
    if (sites.size() >= kStanding) {
      uint32_t state = place.seed;
      const int others = static_cast<int>(sites.size() - (kStanding - 1));
      std::swap(sites[kStanding - 1],
                sites[kStanding - 1 + (random(state) * others >> 15)]);
      sites.resize(kStanding);
    }
    return sites;
  });
}

void Fu1995Weather::stand(
    const Place &place, const Conditions &conditions,
    const std::function<std::vector<ThermalSite>()> &sites) {
  place_ = place;
  columns_.clear();
  liftFrom_ = std::numeric_limits<float>::infinity();

  // 0x73828: the direction times the strength, 0 to 20 mph, in m/s.
  const S one = raw(0x10000),
          slant = fufixed::scalarSqrt(raw(0x20000)) / raw(0x20000);
  const S to[kWindDirections][2] = {
      {S{}, one},  {slant, slant},   {one, S{}},  {slant, -slant},
      {S{}, -one}, {-slant, -slant}, {-one, S{}}, {-slant, slant}};
  const S mph = raw((4 - static_cast<int>(conditions.wind)) * 0x50000);
  const auto &d = to[static_cast<int>(conditions.windTo)];
  windX_ = (d[0] * mph) * raw(0x726E);
  windY_ = (d[1] * mph) * raw(0x726E);

  if (!conditions.thermals && !place.glider) return;
  const glm::dvec2 whole = 2.0 * place.size;
  for (const ThermalSite &s : sites()) {
    const glm::dvec2 p = s.position;
    const S base = S::from(place.ground(p.x, p.y));
    liftFrom_ = std::min(liftFrom_, float(base.value()) + kLiftFrom);
    const auto add = [&](double x, double y) {
      columns_.push_back({{x, y}, base, S::from(s.core), S::from(s.strength)});
    };
    add(p.x, p.y);
    if (whole.x <= 0 || whole.y <= 0) continue;
    add(whole.x - p.x, p.y);
    add(p.x, -(whole.y + p.y));
    add(whole.x - p.x, -(whole.y + p.y));
  }
}

glm::dvec2 Fu1995Weather::wrapped(double x, double y) const {
  const glm::dvec2 whole = 2.0 * place_.size;
  if (whole.x <= 0 || whole.y <= 0) return {x, y};
  return {x - whole.x * std::floor(x / whole.x),
          y - whole.y * std::ceil(y / whole.y)};
}

S Fu1995Weather::lift(const glm::dvec2 &at, S z) const {
  S up{};
  for (const Column &c : columns_) {
    if (!(z > c.base + S::from(kLiftFrom))) continue;
    const S radius = raw(0x50000) * c.core;
    const S reach = raw(0x169FB) * radius; // 1.41 times, before squaring
    const glm::dvec2 away = at - c.position;
    if (!(std::max(std::abs(away.x), std::abs(away.y)) < reach.value()))
      continue;
    const S dx = S::from(away.x), dy = S::from(away.y);
    const S squares = (raw(0x28F) * dx) * dx + (raw(0x28F) * dy) * dy;
    const S distance = raw(0xA0000) * fufixed::scalarSqrt(squares);
    if (!(distance < radius)) continue;
    // Where two overlap the later one counts.
    up = ((radius - distance) * (c.strength * densityRatio(z))) / radius;
  }
  return up;
}

// Across the triangle of the terrain's grid (12 m) that the point is over.
Fu1995Weather::Vec Fu1995Weather::groundNormal(double x, double y) const {
  constexpr double kStep = 12;
  const double right = x / kStep, down = -y / kStep;
  const double column = std::floor(right), row = std::floor(down);
  const auto height = [&](int east, int south) {
    return S::from(
        place_.ground((column + east) * kStep, -(row + south) * kStep));
  };
  const S east = height(1, 0), south = height(0, 1);
  Vec n;
  if (right - column + (down - row) < 1) {
    const S here = height(0, 0);
    n = {here - east, south - here, S::from(kStep)};
  } else {
    const S far = height(1, 1);
    n = {south - far, far - east, S::from(kStep)};
  }
  const S hundred = raw(0x640000); // not to overflow when squared
  if (n[0] > hundred || n[1] > hundred)
    for (S &c : n) c = c / hundred;
  const S squares = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
  if (squares != S{}) {
    const S length = fufixed::scalarSqrt(squares);
    for (S &c : n) c = c / length;
  }
  return n;
}

Fu1995Weather::Vec Fu1995Weather::windAt(double x, double y, S z) const {
  if (windX_ == S{} && windY_ == S{}) return {};
  const S most = raw(0x1F40000), share = raw(0x10000) / most; // 500 m
  const Vec n = groundNormal(x, y);
  const S along[3] = {n[2] * windX_, n[2] * windY_,
                      (-n[0]) * windX_ - n[1] * windY_};
  S above = z - S::from(place_.ground(x, y));
  if (above < S{}) above = S{};
  if (above > most) above = most;
  const S low = (most - above) * share, high = above * share;
  return {high * windX_ + low * along[0], high * windY_ + low * along[1],
          low * along[2]};
}

glm::vec3 Fu1995Weather::air(const glm::dvec3 &p) const {
  const glm::dvec2 at = wrapped(p.x, p.y);
  const S z = S::from(p.z);
  Vec v = windAt(at.x, at.y, z);
  v[2] = v[2] + lift(at, z);
  return {static_cast<float>(v[0].value()), static_cast<float>(v[1].value()),
          static_cast<float>(v[2].value())};
}

std::vector<Thermal> Fu1995Weather::reflections(const glm::dvec2 &from) const {
  std::vector<Thermal> out;
  const glm::dvec2 whole = 2.0 * place_.size;
  const bool repeats = whole.x > 0 && whole.y > 0;
  for (const Column &c : columns_) {
    glm::dvec2 p = c.position;
    if (repeats)
      p += whole * glm::dvec2(std::round((from.x - p.x) / whole.x),
                              std::round((from.y - p.y) / whole.y));
    out.push_back({p, static_cast<float>(c.base.value()),
                   static_cast<float>(5 * c.core.value()),
                   static_cast<float>(c.strength.value())});
  }
  return out;
}

std::vector<Thermal> Fu1995Weather::thermals(const glm::dvec2 &from) const {
  const std::vector<Thermal> all = reflections(from);
  const auto copies = static_cast<std::ptrdiff_t>(
      place_.size.x > 0 && place_.size.y > 0 ? 4 : 1);
  const auto away = [&](const Thermal &t) {
    return std::hypot(t.position.x - from.x, t.position.y - from.y);
  };
  std::vector<Thermal> out;
  for (auto i = all.begin(); i != all.end(); i += copies)
    out.push_back(*std::min_element(
        i, i + copies,
        [&](const Thermal &a, const Thermal &b) { return away(a) < away(b); }));
  return out;
}

} // namespace fuweather
