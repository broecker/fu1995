#include "fuview/FuCockpit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtx/intersect.hpp>
#include <glm/gtx/rotate_vector.hpp>
#include <glm/mat2x2.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>

#include "fuview/Spring.h"

namespace fuview {
namespace {

using Scale = std::vector<std::pair<float, float>>;

// A table of needle positions in percent of a turn, one every `step` from 0
// (the game's airspeed tables, 0x1AC3C8).
Scale percentTable(std::initializer_list<float> percent, float step) {
  Scale s;
  float v = 0;
  for (float p : percent) {
    s.emplace_back(v, p * 3.6f);
    v += step;
  }
  return s;
}

// The scales shared by every panel (the same dial artwork).
const Scale kVerticalSpeed{{-2000, -270}, {0, -90}, {2000, 90}};
const Scale kAltimeter{{0, 0}, {1000, 360}}; // the long hand; wraps
const Scale kGMeter{{-5, -101.25f}, {12, 243}};
const Scale kTachometer{{0, -160}, {35, 120}};
const Scale kVariometer{{-10, -240}, {10, 60}};

Dial dial(Instrument i, float cx, float cy, float upX, float upY, float rightX,
          float rightY, const Scale &s) {
  return {i, {cx, cy}, {upX, upY}, {rightX, rightY}, s};
}
// A round dial (not distorted).
Dial round(Instrument i, float cx, float cy, float r, const Scale &s) {
  return dial(i, cx, cy, 0, -r, r, 0, s);
}

std::array<CockpitPanel, kAircraftCount> makePanels() {
  using I = Instrument;
  std::array<CockpitPanel, kAircraftCount> panels;
  auto &[extra, decathlon, pitts, sukhoi, grob] = panels;
  // Extra 300S (0x1a95): the game's table, knots.
  extra.texture = 0x1b5d;
  extra.speedUnit = SpeedUnit::Knots;
  extra.dials = {
      round(I::VerticalSpeed, 45, 62, 19, kVerticalSpeed),
      round(I::Altimeter, 97, 41, 20, kAltimeter),
      round(I::Airspeed, 154, 53, 27,
            percentTable({0, 2.7f, 5.5f, 11.6f, 21, 30.9f, 40.3f, 50.6f, 60.6f,
                          70.1f, 79.06f, 87.04f, 94.4f, 100},
                         20)),
      round(I::GMeter, 211, 55, 17, kGMeter),
      round(I::Tachometer, 227, 113, 15, kTachometer)};
  // Bellanca Decathlon (0x1a96): dials drawn about three times as tall as
  // wide; airspeed in knots, read off the dial.
  decathlon.texture = 0x1b6a;
  decathlon.speedUnit = SpeedUnit::Knots;
  decathlon.dials = {
      dial(I::VerticalSpeed, 30, 126, 0, -52, 16, 0, kVerticalSpeed),
      dial(I::Altimeter, 79, 158, 0, -50, 16, 0, kAltimeter),
      dial(I::Airspeed, 132, 120, 0, -66, 20, 0,
           {{0, 0},
            {40, 20},
            {60, 45},
            {80, 75},
            {100, 108},
            {120, 145},
            {140, 180},
            {160, 215},
            {180, 252},
            {200, 290}}),
      dial(I::GMeter, 186, 118, 0, -46, 16, 0, kGMeter),
      dial(I::Tachometer, 230, 156, 0, -37, 12, 0, kTachometer)};
  // Pitts S-2B (0x1a97): tall dials too; the game's table, in mph (the dial
  // says MPH).
  pitts.texture = 0x1b76;
  pitts.speedUnit = SpeedUnit::MilesPerHour;
  pitts.dials = {
      dial(I::VerticalSpeed, 28, 187, 0, -30, 12, 0, kVerticalSpeed),
      dial(I::Altimeter, 67, 112, 0, -42, 16, 0, kAltimeter),
      dial(I::Airspeed, 127, 99, 0, -52, 17, 0,
           percentTable({0, 3, 6, 11.7f, 18, 24.75f, 34.5f, 43.5f, 55.2f,
                         64.25f, 73.25f, 80.25f, 88.75f, 98.25f},
                        20)),
      dial(I::GMeter, 188, 122, 0, -40, 14, 0, kGMeter),
      dial(I::Tachometer, 225, 181, 0, -28, 11, 0, kTachometer)};
  // Sukhoi Su-31 (0x1a98): the game's table, km/h. Its airspeed dial has a
  // needle painted in, at 450 km/h.
  sukhoi.texture = 0x1b85;
  sukhoi.speedUnit = SpeedUnit::KilometresPerHour;
  sukhoi.dials = {round(I::Altimeter, 43, 68, 18, kAltimeter),
                  round(I::Airspeed, 97, 38, 21,
                        percentTable({3.11f, 9, 15, 26.62f, 37.72f, 49.52f,
                                      61.31f, 72.83f, 84.5f, 96},
                                     50)),
                  round(I::Tachometer, 157, 31, 16, kTachometer),
                  round(I::VerticalSpeed, 123, 97, 20, kVerticalSpeed),
                  round(I::GMeter, 210, 68, 18, kGMeter)};
  sukhoi.paintedNeedles = {{1, 96 * 3.6f}};
  // Grob G103 (0x1a99): wider than tall; airspeed in knots on a scale that
  // goes round once and on (100 knots near the top, 120 to 160 on an inner
  // ring), as on many European gliders; a variometer in knots.
  grob.texture = 0x1b8c;
  grob.speedUnit = SpeedUnit::Knots;
  grob.canopyTexture = 0x1b8b;
  grob.dials = {dial(I::Airspeed, 62, 56, 0, -23, 27, 0,
                     {{0, -10},
                      {20, 33},
                      {40, 119},
                      {60, 237},
                      {80, 299},
                      {100, 352},
                      {120, 390},
                      {140, 417},
                      {160, 459}}),
                dial(I::Variometer, 192, 54, 0, -26, 28, 0, kVariometer),
                dial(I::Altimeter, 79, 117, 0, -25, 28, 0, kAltimeter),
                dial(I::VerticalSpeed, 172, 118, 0, -25, 28, 0, kVerticalSpeed),
                dial(I::GMeter, 123, 188, 0, -20, 23, 0, kGMeter)};
  return panels;
}

using Point = glm::vec2;

// A point given on the undistorted dial (x right, y up, radius 1), turned
// clockwise by `degrees`, in texels.
Point onDial(const Dial &d, float x, float y, float degrees) {
  const glm::vec2 turned = glm::rotate(glm::vec2(x, y), -glm::radians(degrees));
  return d.centre + glm::mat2(d.three, d.twelve) * turned;
}

// Fills a convex polygon, 4x4 samples per texel for smooth edges.
void fill(Image &img, std::span<const Point> poly, Rgba colour) {
  Point lo{1e30f}, hi{-1e30f};
  for (const Point &p : poly) {
    lo = glm::min(lo, p);
    hi = glm::max(hi, p);
  }
  // The polygon's winding, so inside means the same side of every edge.
  float area = 0;
  for (size_t i = 0; i < poly.size(); ++i)
    area += glm::determinant(glm::mat2(poly[i], poly[(i + 1) % poly.size()]));
  const float sign = area < 0 ? -1.f : 1.f;
  auto inside = [&](float x, float y) {
    for (size_t i = 0; i < poly.size(); ++i) {
      const Point &a = poly[i], &b = poly[(i + 1) % poly.size()];
      if (sign * glm::determinant(glm::mat2(b - a, Point(x, y) - a)) < 0)
        return false;
    }
    return true;
  };
  const int ix0 = std::max(0, static_cast<int>(std::floor(lo.x))),
            iy0 = std::max(0, static_cast<int>(std::floor(lo.y))),
            ix1 = std::min(img.width - 1, static_cast<int>(std::ceil(hi.x))),
            iy1 = std::min(img.height - 1, static_cast<int>(std::ceil(hi.y)));
  for (int y = iy0; y <= iy1; ++y)
    for (int x = ix0; x <= ix1; ++x) {
      int hits = 0;
      for (int sy = 0; sy < 4; ++sy)
        for (int sx = 0; sx < 4; ++sx)
          hits += inside(x + (sx + 0.5f) / 4.f, y + (sy + 0.5f) / 4.f);
      if (!hits) continue;
      const float a = hits / 16.f;
      uint8_t *px = &img.rgba[(static_cast<size_t>(y) * img.width + x) * 4];
      px[0] = static_cast<uint8_t>(px[0] + (colour.r - px[0]) * a);
      px[1] = static_cast<uint8_t>(px[1] + (colour.g - px[1]) * a);
      px[2] = static_cast<uint8_t>(px[2] + (colour.b - px[2]) * a);
    }
}

// A needle from just behind the centre to `length` (of the radius), `width`
// wide at the hub, tapering to a point.
void needle(Image &img, const Dial &d, float degrees, float length, float width,
            Rgba colour) {
  const Point poly[] = {onDial(d, -width, -0.15f, degrees),
                        onDial(d, width, -0.15f, degrees),
                        onDial(d, width * 0.6f, length - 0.08f, degrees),
                        onDial(d, 0, length, degrees),
                        onDial(d, -width * 0.6f, length - 0.08f, degrees)};
  fill(img, poly, colour);
}

void hub(Image &img, const Dial &d, float radius, Rgba colour) {
  Point poly[16];
  for (int i = 0; i < 16; ++i) {
    poly[i] = onDial(d, radius, 0, i * 360.f / 16);
  }
  fill(img, poly, colour);
}

Rgba texel(const Image &img, Point p) {
  const int x = std::clamp(static_cast<int>(p.x), 0, img.width - 1),
            y = std::clamp(static_cast<int>(p.y), 0, img.height - 1);
  const uint8_t *px = &img.rgba[(static_cast<size_t>(y) * img.width + x) * 4];
  return {px[0], px[1], px[2], 255};
}

constexpr Rgba kNeedle{238, 238, 230, 255}, kHub{40, 40, 40, 255};
constexpr Rgba kLowest{215, 35, 30, 255}, kHighest{40, 185, 60, 255};

} // namespace

const CockpitPanel &cockpitPanel(Aircraft aircraft) {
  static const std::array<CockpitPanel, kAircraftCount> panels = makePanels();
  return panels[static_cast<size_t>(aircraftIndex(aircraft))];
}

float dialAngle(const Dial &d, float value) {
  const auto &s = d.scale;
  if (s.empty()) return 0;
  if (value <= s.front().first) return s.front().second;
  for (size_t i = 1; i < s.size(); ++i)
    if (value <= s[i].first) {
      const auto &[v0, a0] = s[i - 1];
      const auto &[v1, a1] = s[i];
      return a0 + (a1 - a0) * (value - v0) / (v1 - v0);
    }
  return s.back().second;
}

float dialValue(const Dial &d, SpeedUnit unit, const InstrumentReadings &r) {
  switch (d.instrument) {
  case Instrument::Airspeed:
    if (r.asGame) {
      // 0x4FC44 gives mph; the gauges take it as knots.
      const float mph = r.airspeed * 0x23B64 / 65536.f;
      return unit == SpeedUnit::KilometresPerHour ? mph * 1.852f : mph;
    }
    switch (unit) {
    case SpeedUnit::Knots:
      return r.airspeed * 1.943844f;
    case SpeedUnit::MilesPerHour:
      return r.airspeed * 2.236936f;
    case SpeedUnit::KilometresPerHour:
      return r.airspeed * 3.6f;
    }
    return 0;
  case Instrument::Altimeter:
    return r.altitude;
  case Instrument::VerticalSpeed:
    return r.verticalSpeed * (r.asGame ? 0x1EAC0 / 65536.f : 1.968504f) * 100;
  case Instrument::Variometer:
    return r.verticalSpeed * 1.943844f;
  case Instrument::GMeter:
    return r.load;
  case Instrument::Tachometer:
    return r.rpm / 100.f;
  }
  return 0;
}

void paintNeedles(Image &panel, const Image &clean, const CockpitPanel &p,
                  const InstrumentReadings &r) {
  panel = clean;
  // Painted needles: covered in the dial's colour beside them.
  for (const auto &[index, degrees] : p.paintedNeedles) {
    const Dial &d = p.dials[static_cast<size_t>(index)];
    const Rgba face = texel(clean, onDial(d, 0.25f, 0.3f, degrees));
    const Point poly[] = {
        onDial(d, -0.07f, -0.05f, degrees), onDial(d, 0.07f, -0.05f, degrees),
        onDial(d, 0.07f, 0.97f, degrees), onDial(d, -0.07f, 0.97f, degrees)};
    fill(panel, poly, face);
  }
  for (const Dial &d : p.dials) {
    const float value = dialValue(d, p.speedUnit, r);
    if (d.instrument == Instrument::Altimeter) {
      const float feet = std::max(value, 0.f);
      needle(panel, d, std::fmod(feet, 10000.f) * 0.036f, 0.5f, 0.09f,
             kNeedle); // short hand: 10000 ft a turn
      needle(panel, d, std::fmod(feet, 1000.f) * 0.36f, 0.82f, 0.05f, kNeedle);
    } else {
      if (d.instrument == Instrument::GMeter && r.telltales) {
        needle(panel, d, dialAngle(d, std::clamp(r.loadMin, -10.f, 10.f)),
               0.74f, 0.05f, kLowest);
        needle(panel, d, dialAngle(d, std::clamp(r.loadMax, -10.f, 10.f)),
               0.74f, 0.05f, kHighest);
      }
      needle(panel, d, dialAngle(d, value), 0.8f, 0.055f, kNeedle);
    }
    hub(panel, d, 0.09f, kHub);
  }
}

bool YawString::surface(float x, float z, float &height,
                        glm::vec3 &normal) const {
  // Straight down from well above the canopy: the nearest hit is its top.
  constexpr float kAbove = 10.f, kMiss = 1e30f;
  const glm::vec3 from{x, kAbove, z}, down{0, -1, 0};
  float nearest = kMiss;
  for (const auto &t : canopy) {
    glm::vec2 bary;
    float distance = 0;
    if (!glm::intersectRayTriangle(from, down, t[0], t[1], t[2], bary,
                                   distance) ||
        distance >= nearest)
      continue;
    nearest = distance;
    normal = glm::normalize(glm::cross(t[1] - t[0], t[2] - t[0]));
    if (normal.y < 0) normal = -normal;
  }
  if (nearest == kMiss) return false;
  height = kAbove - nearest;
  return true;
}

std::vector<glm::vec3> YawString::lay(const glm::vec3 &flow,
                                      int segments) const {
  segments = std::clamp(segments, 1, kMaxSegments);
  float h = 0;
  glm::vec3 n{0, 1, 0};
  glm::vec3 p = anchor;
  const float above = surface(p.x, p.z, h, n) ? p.y - h : 0.f;
  std::vector<glm::vec3> points{p};
  const float step = length / segments;
  for (int i = 0; i < segments; ++i) {
    surface(p.x, p.z, h, n);
    // Along the airflow within the canopy's surface; aft if there is none.
    glm::vec3 d = flow - n * glm::dot(flow, n);
    if (glm::dot(d, d) < 1e-8f) d = glm::vec3(0, 0, 1) - n * n.z;
    p += glm::normalize(d) * step;
    if (segments > 1 && surface(p.x, p.z, h, n)) p.y = h + above;
    points.push_back(p);
  }
  return points;
}

glm::vec3 YawString::airflow(const glm::vec3 &velocity, const glm::vec3 &spin,
                             const glm::vec3 &eyeOffset) const {
  return -(velocity + glm::cross(spin, anchor + eyeOffset));
}

void YawString::addRibbon(Mesh &cockpit) const {
  const auto first = static_cast<uint32_t>(cockpit.positions.size());
  for (int i = 0; i < kRibbonVertices; ++i) cockpit.addVertex(anchor);
  for (uint32_t i = 0; i < static_cast<uint32_t>(kMaxSegments); ++i) {
    const uint32_t a = first + 2 * i;
    cockpit.addQuad(a, a + 1, a + 3, a + 2, Rgba{200, 30, 30, 255});
  }
}

void YawString::appendRibbon(const glm::vec3 &flow, int segments,
                             const glm::vec3 &eye, float pixel,
                             std::vector<glm::vec3> &positions) const {
  const auto points = lay(flow, segments);
  for (int i = 0; i <= kMaxSegments; ++i) {
    const size_t k = std::min(static_cast<size_t>(i), points.size() - 1);
    const glm::vec3 p = points[k];
    const float half = std::max(0.0015f, 0.6f * pixel * glm::distance(eye, p));
    const glm::vec3 along =
        points[std::min(k + 1, points.size() - 1)] - points[k > 0 ? k - 1 : 0];
    glm::vec3 side = glm::cross(along, eye - p);
    side = glm::length(side) > 1e-9f ? glm::normalize(side) * half
                                     : glm::vec3(half, 0, 0);
    positions.push_back(p - side);
    positions.push_back(p + side);
  }
}

float pixelSize(float fovY, int height) {
  return 2.f * std::tan(glm::radians(fovY) / 2.f) /
         static_cast<float>(std::max(height, 1));
}

void StringFlow::follow(const glm::vec3 &air, float dt) {
  const glm::vec3 target =
      glm::length(air) > 2.f ? glm::normalize(air) : glm::vec3(0, 0, 1);
  if (dt > 0) {
    spring(direction, velocity, target, 12.f, dt);
  } else {
    direction = target;
    velocity = glm::vec3(0.f);
  }
}

std::optional<YawString> yawString(Aircraft aircraft, const Mesh &exterior,
                                   const ModelRig &exteriorRig,
                                   const Mesh &cockpit,
                                   const ModelRig &cockpitRig,
                                   const glm::vec3 &eyeOffset) {
  const CockpitPanel &panel = cockpitPanel(aircraft);
  if (!panel.canopyTexture) return std::nullopt;
  const ModelCallback *at = nullptr;
  for (const ModelCallback &c : cockpitRig.callbacks)
    if (c.index == 1) at = &c;
  bool outside = false;
  for (const ModelCallback &c : exteriorRig.callbacks)
    outside = outside || c.index == 1;
  if (!at || !outside) return std::nullopt;
  char name[16];
  std::snprintf(name, sizeof name, "tex%04x", panel.canopyTexture);
  YawString s;
  s.anchor = at->position;
  // The tape: red faces next to the callback; the string starts at their
  // centre.
  glm::vec3 sum{0.f};
  int count = 0;
  for (const Triangle &t : cockpit.triangles) {
    if (t.color.r < 150 || t.color.g > 60 || t.color.b > 60) continue;
    const glm::vec3 c = (cockpit.positions[t.v[0]] + cockpit.positions[t.v[1]] +
                         cockpit.positions[t.v[2]]) /
                        3.f;
    if (glm::distance(c, at->position) > 0.06f) continue;
    sum += c;
    ++count;
  }
  if (count) s.anchor = sum / static_cast<float>(count);
  for (const Triangle &t : exterior.triangles) {
    if (t.material < 0 ||
        exterior.materials[static_cast<size_t>(t.material)].name != name)
      continue;
    std::array<glm::vec3, 3> tri;
    for (size_t k = 0; k < 3; ++k)
      tri[k] = exterior.positions[t.v[k]] - eyeOffset;
    s.canopy.push_back(tri);
  }
  if (s.canopy.empty()) return std::nullopt;
  return s;
}

} // namespace fuview
