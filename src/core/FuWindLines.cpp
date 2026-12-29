#include "fu/FuWindLines.h"

#include <algorithm>
#include <cmath>

namespace fu {

namespace {

constexpr float kCalm = 0.1f;  // m/s: no lines below
constexpr double kHigh = 1000; // m above the ground, where the wind is even
constexpr double kEdge = 200;  // m over which lines fade at the square's edge
constexpr float kPulse = 240;  // m from a pulse to the next
constexpr float kFollow = 1.f; // seconds the square takes to the next tile
constexpr float kHalfWidth = 1.2f;           // m
constexpr float kPixels = 0.75f;             // half the width, at least
constexpr float kDim = 0.3f, kBright = 0.9f; // alpha between and in the pulses
constexpr glm::vec3 kColor{0.62f, 0.86f, 1.f};

// 0 .. 1, the same for the same line: neighbours don't start side by side.
double stagger(int across, int layer) {
  const double x = across * 0.618034 + layer * 0.381966;
  return x - std::floor(x);
}

uint8_t toByte(float v) {
  return static_cast<uint8_t>(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f);
}

} // namespace

void WindLines::clear() {
  along_.reset();
  lines_.clear();
}

WindLines::Line WindLines::trace(const Air &air, const glm::dvec2 &from,
                                 double above) const {
  constexpr double kStep = kLength / kSteps;
  Line line;
  line.reserve(kSteps + 1);
  glm::dvec3 p(from, air.ground(from.x, from.y) + above);
  float time = 0;
  line.push_back({p, time});
  for (int i = 0; i < kSteps; ++i) {
    // As long over the ground each step, by the air halfway. Air that hardly
    // moves along would take for ever.
    const auto seconds = [&](const glm::dvec3 &v) {
      return kStep / std::max(glm::length(glm::dvec2(v)), 0.25 * speed_);
    };
    const glm::dvec3 here = air.velocity(p);
    const glm::dvec3 v = air.velocity(p + here * (seconds(here) / 2));
    const double dt = seconds(v);
    p += v * dt;
    p.z = std::max(p.z, air.ground(p.x, p.y) + 2);
    time += static_cast<float>(dt);
    line.push_back({p, time});
  }
  return line;
}

void WindLines::update(const Air &air, const glm::dvec2 &at, float dt,
                       float realDt) {
  time_ += dt;
  const glm::dvec2 tile = (glm::floor(at / kTile) + 0.5) * kTile;
  // From one tile to the next smoothly; elsewhere at once.
  const bool jump = !along_ || glm::length(tile - center_) > 3 * kTile;
  center_ = jump
                ? tile
                : tile + (center_ - tile) *
                             std::exp(-double(std::max(realDt, 0.f)) / kFollow);
  if (!along_) {
    const glm::dvec2 wind(air.velocity({at, air.ground(at.x, at.y) + kHigh}));
    speed_ = static_cast<float>(glm::length(wind));
    along_ = speed_ > kCalm ? wind / double(speed_) : glm::dvec2(0.0);
  }
  if (speed_ <= kCalm) return;

  // The layers' lines aren't above each other but side by side.
  // The grid's places from which a line can reach into the square.
  const glm::dvec2 along = *along_, across(-along.y, along.x);
  const double reach = kHalf * (std::abs(along.x) + std::abs(along.y));
  const double u = glm::dot(center_, across), w = glm::dot(center_, along);
  std::map<Key, Line> next;
  const int layers = static_cast<int>(kAbove.size());
  for (int i = int(std::floor((u - reach) / kApart)); i * kApart <= u + reach;
       ++i)
    for (int layer = 0; layer < layers; ++layer) {
      const double shift = stagger(i, layer);
      for (int j = int(std::floor((w - reach) / kLength - shift));
           (j + shift) * kLength < w + reach; ++j) {
        const glm::dvec2 from =
            across * ((i + double(layer) / layers) * kApart) +
            along * ((j + shift) * kLength);
        const glm::dvec2 to = from + along * kLength;
        if (glm::any(glm::greaterThan(glm::min(from, to), center_ + kHalf)) ||
            glm::any(glm::lessThan(glm::max(from, to), center_ - kHalf)))
          continue;
        const Key key{i, j, layer};
        if (auto old = lines_.extract(key))
          next.insert(std::move(old));
        else
          next.emplace(key, trace(air, from, kAbove[size_t(layer)]));
      }
    }
  lines_ = std::move(next);
}

std::vector<const WindLines::Line *> WindLines::lines() const {
  std::vector<const Line *> out;
  for (const auto &[key, line] : lines_) out.push_back(&line);
  return out;
}

Mesh WindLines::mesh(
    const std::function<glm::vec3(const glm::dvec3 &)> &toScene,
    const glm::vec3 &eye, float pixel) const {
  Mesh mesh;
  mesh.name = "wind";
  const double period = kPulse / std::max(speed_, kCalm);
  std::vector<glm::vec3> points;
  std::vector<float> alphas;
  for (const auto &[key, line] : lines_) {
    points.clear();
    alphas.clear();
    for (size_t i = 0; i < line.size(); ++i) {
      const Point &p = line[i];
      points.push_back(toScene(p.position));
      const glm::dvec2 in = kHalf - glm::abs(glm::dvec2(p.position) - center_);
      const auto edge = static_cast<float>(
          std::clamp(std::min(in.x, in.y) / kEdge, 0.0, 1.0));
      // Thin at the line's own ends, too.
      const float ends =
          std::min(1.f, 6.f * float(std::min(i, line.size() - 1 - i)) / kSteps);
      // 1 in front of a pulse, falling to 0 behind it.
      const double phase =
          (p.time - time_) / period + stagger(key[1] + 7 * key[0], key[2]);
      const auto pulse = static_cast<float>(phase - std::floor(phase));
      alphas.push_back(edge * ends * (kDim + (kBright - kDim) * pulse * pulse));
    }
    uint32_t last = 0;
    for (size_t i = 0; i < points.size(); ++i) {
      const glm::vec3 &p = points[i];
      const glm::vec3 way =
          points[std::min(i + 1, points.size() - 1)] - points[i ? i - 1 : 0];
      const glm::vec3 toEye = eye - p;
      glm::vec3 side = glm::cross(way, toEye);
      const float length = glm::length(side);
      side = length > 1e-3f ? side / length : glm::vec3(0, 1, 0);
      side *= std::max(kHalfWidth, kPixels * pixel * glm::length(toEye));
      const uint32_t v = mesh.addVertex(p - side);
      mesh.addVertex(p + side);
      const Rgba color{toByte(kColor.r), toByte(kColor.g), toByte(kColor.b),
                       toByte(alphas[i])};
      mesh.vertexColors.insert(mesh.vertexColors.end(), 2, color);
      if (i && (alphas[i] > 0 || alphas[i - 1] > 0))
        mesh.addQuad(last, last + 1, v + 1, v, color);
      last = v;
    }
  }
  return mesh;
}

} // namespace fu
