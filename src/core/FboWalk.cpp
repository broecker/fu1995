#include "fu/FboWalk.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <set>
#include <tuple>
#include <utility>

#include <glm/geometric.hpp>
#include <glm/matrix.hpp>

namespace fu {
namespace {

constexpr float kRadius = 0.13f;   // how close the eye gets to a wall
constexpr float kSpeed = 0.95f;    // units per second, about 2.6 m
constexpr float kSettle = 0.08f;   // seconds to get most of the way to it
constexpr float kMostTilt = 1.2f;  // radians
constexpr float kNearMiss = 0.07f; // radians, 4 degrees
constexpr float kLowest = 0.05f;   // one steps over what is lower

// The scene's axes to the viewer's, which the models have, as a matrix.
const glm::mat4 kToViewer{
    {0, 0, 1, 0}, {1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 0, 1}};

// Where the ray enters the box, in units of the ray; infinite if it doesn't.
float enters(const Bounds &b, const glm::vec3 &from, const glm::vec3 &ray) {
  float first = 0, last = std::numeric_limits<float>::infinity();
  for (int k = 0; k < 3; ++k) {
    if (std::abs(ray[k]) < 1e-9f) {
      if (from[k] < b.min[k] || from[k] > b.max[k])
        return std::numeric_limits<float>::infinity();
      continue;
    }
    const float a = (b.min[k] - from[k]) / ray[k],
                c = (b.max[k] - from[k]) / ray[k];
    first = std::max(first, std::min(a, c));
    last = std::min(last, std::max(a, c));
  }
  return first <= last ? first : std::numeric_limits<float>::infinity();
}

glm::vec3 transformed(const glm::mat4 &m, const glm::vec3 &p) {
  return glm::vec3(m * glm::vec4(p, 1.f));
}

} // namespace

FboWalk::FboWalk(const FboScene &scene, std::span<const Bounds> bounds)
    : eye_(scene.start), heading_(scene.heading) {
  std::set<std::tuple<int, int, int>> cubes;
  for (const FboCube &c : scene.cubes) cubes.insert({c.x, c.y, c.z});
  for (const FboCube &c : scene.cubes) {
    ceiling_ = std::max(ceiling_, float(c.z + 1));
    const auto side = [&](FboWall::Side s, int dx, int dy, glm::vec2 from,
                          glm::vec2 to) {
      const bool wall = std::any_of(c.walls.begin(), c.walls.end(),
                                    [&](const auto &w) { return w.side == s; });
      // The room ends there too if nothing comes next.
      if (wall || !cubes.count({c.x + dx, c.y + dy, c.z}))
        edges_.push_back(
            {glm::vec2(c.x, c.y) + from, glm::vec2(c.x, c.y) + to});
    };
    side(FboWall::North, 0, 1, {0, 1}, {1, 1});
    side(FboWall::South, 0, -1, {0, 0}, {1, 0});
    side(FboWall::East, 1, 0, {1, 0}, {1, 1});
    side(FboWall::West, -1, 0, {0, 0}, {0, 1});
  }
  if (!scene.solid.empty()) addSolid(scene);
  for (size_t i = 0; i < scene.objects.size() && i < bounds.size(); ++i) {
    const FboObject &o = scene.objects[i];
    if (o.missing || !bounds[i].valid()) continue;
    Box box;
    box.bounds = bounds[i];
    box.toScene = glm::inverse(kToViewer) * fboObjectMatrix(o);
    box.fromScene = glm::inverse(box.toScene);
    box.place = static_cast<int>(i);
    if (o.clickable) clickable_.push_back(box);
    // Not the airplanes, which the table keeps one away from.
    const float bottom = o.position.z + bounds[i].min.y * o.scale,
                top = o.position.z + bounds[i].max.y * o.scale;
    if (fboAction(i).kind != FboAction::Kind::Aircraft &&
        top > floor_ + kLowest && bottom < eye_.z)
      solid_.push_back(box);
  }
}

void FboWalk::addSolid(const FboScene &scene) {
  floor_ = eye_.z - kFboEye;
  triangles_ = scene.solid;
  const float low = floor_ + kLowest, high = eye_.z;
  // Models share corners and edges; one of each is enough.
  std::set<std::array<long, 4>> known;
  const auto add = [&](glm::vec2 a, glm::vec2 b) {
    constexpr float kGrid = 512;
    std::array<long, 2> p{std::lround(a.x * kGrid), std::lround(a.y * kGrid)},
        q{std::lround(b.x * kGrid), std::lround(b.y * kGrid)};
    if (p == q) return;
    if (q < p) std::swap(p, q);
    if (known.insert({p[0], p[1], q[0], q[1]}).second) edges_.push_back({a, b});
  };
  for (const auto &t : triangles_) {
    // The part between the two heights.
    std::vector<glm::vec3> part(t.begin(), t.end());
    for (const auto &[height, up] : {std::pair(low, 1.f), {high, -1.f}}) {
      std::vector<glm::vec3> rest;
      for (size_t i = 0; i < part.size(); ++i) {
        const glm::vec3 &a = part[i], &b = part[(i + 1) % part.size()];
        const float da = (a.z - height) * up, db = (b.z - height) * up;
        if (da >= 0) rest.push_back(a);
        if ((da >= 0) != (db >= 0))
          rest.push_back(a + (b - a) * (da / (da - db)));
      }
      part = std::move(rest);
    }
    if (part.size() < 2) continue;
    const glm::vec3 normal = glm::cross(t[1] - t[0], t[2] - t[0]);
    const float size = glm::length(normal);
    if (size > 0 && std::abs(normal.z) < 0.02f * size) { // upright: one line
      const glm::vec2 along(-normal.y, normal.x);
      const auto less = [&](const glm::vec3 &a, const glm::vec3 &b) {
        return glm::dot(glm::vec2(a), along) < glm::dot(glm::vec2(b), along);
      };
      const auto [first, last] =
          std::minmax_element(part.begin(), part.end(), less);
      add(glm::vec2(*first), glm::vec2(*last));
      continue;
    }
    for (size_t i = 0; i < part.size(); ++i)
      add(glm::vec2(part[i]), glm::vec2(part[(i + 1) % part.size()]));
  }
}

void FboWalk::look(float turn, float tilt) {
  heading_ = std::remainder(heading_ + turn, 2 * std::numbers::pi_v<float>);
  tilt_ = std::clamp(tilt_ + tilt, -kMostTilt, kMostTilt);
}

glm::vec3 FboWalk::direction() const {
  return {-std::sin(heading_) * std::cos(tilt_),
          std::cos(heading_) * std::cos(tilt_), std::sin(tilt_)};
}

glm::vec2 FboWalk::pushedOut(glm::vec2 at) const {
  // Out of one may be into the next: in a corner it takes a few rounds.
  for (int round = 0; round < 4; ++round) {
    const glm::vec2 before = at;
    for (const Box &b : solid_) {
      const float scale = glm::length(glm::vec3(b.toScene[0]));
      glm::vec3 p = transformed(b.fromScene, glm::vec3(at, eye_.z));
      const float margin = kRadius / scale;
      const glm::vec2 local(p.x, p.z), low(b.bounds.min.x, b.bounds.min.z),
          high(b.bounds.max.x, b.bounds.max.z);
      const glm::vec2 nearest = glm::clamp(local, low, high);
      const glm::vec2 off = local - nearest;
      const float distance = glm::length(off);
      if (distance >= margin) continue;
      glm::vec2 to;
      if (distance > 0) {
        to = nearest + off * (margin / distance);
      } else { // inside: to the nearest side
        const float ways[] = {local.x - low.x, high.x - local.x,
                              local.y - low.y, high.y - local.y};
        to = local;
        switch (std::min_element(ways, ways + 4) - ways) {
        case 0:
          to.x = low.x - margin;
          break;
        case 1:
          to.x = high.x + margin;
          break;
        case 2:
          to.y = low.y - margin;
          break;
        default:
          to.y = high.y + margin;
        }
      }
      p.x = to.x;
      p.z = to.y;
      at = glm::vec2(transformed(b.toScene, p));
    }
    for (const Edge &e : edges_) { // the walls last: they count
      if (std::max(e.from.x, e.to.x) < at.x - kRadius ||
          std::min(e.from.x, e.to.x) > at.x + kRadius)
        continue; // most of a custom room's
      const glm::vec2 along = e.to - e.from;
      const float t = std::clamp(
          glm::dot(at - e.from, along) / glm::dot(along, along), 0.f, 1.f);
      const glm::vec2 off = at - (e.from + along * t);
      const float distance = glm::length(off);
      if (distance < kRadius && distance > 0)
        at += off * (kRadius / distance - 1.f);
    }
    if (glm::length(at - before) < 1e-5f) break;
  }
  return at;
}

void FboWalk::walk(float forward, float right, float dt) {
  if (dt <= 0) return;
  const glm::vec2 ahead(-std::sin(heading_), std::cos(heading_)),
      aside(ahead.y, -ahead.x);
  glm::vec2 wanted = ahead * forward + aside * right;
  if (const float l = glm::length(wanted); l > 1.f) wanted /= l;
  speed_ += (wanted * kSpeed - speed_) * (1.f - std::exp(-dt / kSettle));
  if (glm::length(speed_) < 1e-3f) {
    speed_ = glm::vec2(0.f);
    return;
  }
  // In steps too short to get through a wall.
  const int steps =
      1 + static_cast<int>(glm::length(speed_) * dt / (kRadius * 0.5f));
  for (int i = 0; i < steps; ++i) {
    const glm::vec2 from(eye_),
        to = pushedOut(from + speed_ * (dt / float(steps)));
    // Between things too close together there may be no place to be.
    if (pushedOut(to) != to && glm::length(pushedOut(to) - to) > 1e-3f) break;
    eye_.x = to.x;
    eye_.y = to.y;
  }
}

float FboWalk::toWall(const glm::vec3 &ray) const {
  float nearest = std::numeric_limits<float>::infinity();
  if (!triangles_.empty()) {
    for (const auto &[a, b, c] : triangles_) {
      const glm::vec3 ab = b - a, ac = c - a, h = glm::cross(ray, ac);
      const float d = glm::dot(ab, h);
      if (std::abs(d) < 1e-12f) continue;
      const glm::vec3 s = eye_ - a, q = glm::cross(s, ab);
      const float u = glm::dot(s, h) / d, v = glm::dot(ray, q) / d,
                  t = glm::dot(ac, q) / d;
      if (u >= 0 && v >= 0 && u + v <= 1 && t > 0)
        nearest = std::min(nearest, t);
    }
    return nearest;
  }
  if (ray.z > 0) nearest = (ceiling_ - eye_.z) / ray.z;
  if (ray.z < 0) nearest = -eye_.z / ray.z;
  const glm::vec2 r(ray), from(eye_);
  const auto cross = [](glm::vec2 a, glm::vec2 b) {
    return a.x * b.y - a.y * b.x;
  };
  for (const Edge &e : edges_) {
    const glm::vec2 along = e.to - e.from;
    const float d = cross(r, along);
    if (std::abs(d) < 1e-9f) continue;
    const float t = cross(e.from - from, along) / d,
                u = cross(e.from - from, r) / d;
    if (t > 0 && u >= 0 && u <= 1) nearest = std::min(nearest, t);
  }
  return nearest;
}

int FboWalk::lookedAt(const glm::vec3 &ray) const {
  constexpr float kInWall = 0.05f; // what hangs there may be partly in it
  int found = -1;
  float nearest = toWall(ray) + kInWall;
  for (const Box &b : clickable_) {
    const float t = enters(b.bounds, transformed(b.fromScene, eye_),
                           glm::vec3(b.fromScene * glm::vec4(ray, 0.f)));
    if (t < nearest) {
      nearest = t;
      found = b.place;
    }
  }
  if (found >= 0) return found;
  float least = kNearMiss;
  for (const Box &b : clickable_) {
    const glm::vec3 to = transformed(b.toScene, b.bounds.center()) - eye_;
    const float distance = glm::length(to);
    if (distance <= 0) continue;
    const float off =
        std::acos(std::clamp(glm::dot(to / distance, ray), -1.f, 1.f));
    if (off < least && toWall(to / distance) + kInWall > distance) {
      least = off;
      found = b.place;
    }
  }
  return found;
}

} // namespace fu
