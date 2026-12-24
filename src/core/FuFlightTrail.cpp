#include "fuview/FuFlightTrail.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace fuview {

void FlightTrail::clear() {
  dropped_.clear();
  started_ = false;
}

void FlightTrail::add(const glm::dvec3 &position, double time, bool good) {
  if (started_ && time < time_) clear();
  if (!started_) {
    started_ = true;
    due_ = time;
  }
  position_ = position;
  time_ = time;
  good_ = good;
  if (time < due_) return;
  dropped_.push_front({position, good});
  if (dropped_.size() > size_t(kCrumbs)) dropped_.pop_back();
  due_ += kInterval;
  if (due_ <= time) due_ = time + kInterval; // not several after a long step
}

std::vector<FlightTrail::Crumb> FlightTrail::crumbs() const {
  std::vector<Crumb> out;
  if (!started_) return out;
  out.reserve(dropped_.size() + 1);
  out.push_back({glm::vec3(0.f), good_});
  for (const Dropped &d : dropped_)
    out.push_back({glm::vec3(d.position - position_), d.good});
  return out;
}

namespace {

using Color = glm::u8vec3;
constexpr Color kGreen{0, 255, 0}, kWhite{255, 255, 255};

void put(Image &img, int x, int y, Color c) {
  if (x < 0 || y < 0 || x >= img.width || y >= img.height) return;
  uint8_t *p = img.pixel(x, y);
  p[0] = c.r, p[1] = c.g, p[2] = c.b, p[3] = 255;
}

// A crumb is smaller than a pixel: it is shared out over the four it lies
// between, each at full brightness from half a share up (0x84168, the tables
// of 0x849A4). They replace what was there, as in the game.
void dot(Image &img, glm::vec2 at, bool good) {
  const glm::vec2 corner = glm::floor(at), f = at - corner;
  const int x = int(corner.x), y = int(corner.y);
  const auto share = [&](int dx, int dy, float part) {
    const auto v = uint8_t(std::min(part * 2.f, 1.f) * 255.f);
    put(img, x + dx, y + dy, good ? Color(0, v, 0) : Color(v, 0, 0));
  };
  share(0, 0, (1 - f.x) * (1 - f.y));
  share(1, 1, f.x * f.y);
  share(1, 0, f.x * (1 - f.y));
  share(0, 1, (1 - f.x) * f.y);
}

void line(Image &img, glm::vec2 a, glm::vec2 b, Color c) {
  const glm::vec2 d = b - a;
  const int n =
      std::max(1, int(std::ceil(std::max(std::abs(d.x), std::abs(d.y)))));
  for (int i = 0; i <= n; ++i) {
    const glm::vec2 p = a + d * (float(i) / float(n));
    put(img, int(std::floor(p.x)), int(std::floor(p.y)), c);
  }
}

} // namespace

Image trailPicture(const std::vector<FlightTrail::Crumb> &crumbs,
                   const glm::mat3 &axes, float turn, float cube, int width,
                   int height) {
  Image img(width, height);
  for (size_t i = 3; i < img.rgba.size(); i += 4) img.rgba[i] = 255;
  if (crumbs.empty() || width <= 0 || height <= 0) return img;

  // The cube reaches from the airplane towards the first crumb that is
  // further away than its edge, else the last: its middle is half an edge
  // that way.
  glm::vec3 tail = crumbs.back().offset;
  for (const auto &c : crumbs)
    if (glm::length(c.offset) > cube) {
      tail = c.offset;
      break;
    }
  const float length = glm::length(tail);
  const glm::vec3 middle =
      length > 0 ? tail * (cube * 0.5f / length) : glm::vec3(0.f);

  // The camera is level with it, 1.8 times as far as where the edge would
  // fill the picture's width, and sees 90 degrees from top to bottom.
  const float focal = float(height) * 0.5f;
  const float distance = 1.8f * cube * focal / float(width);
  const glm::vec3 out(std::cos(turn), std::sin(turn), 0.f);
  const glm::vec3 eye = middle + out * distance;
  const glm::vec3 right(-out.y, out.x, 0.f);
  const auto project = [&](const glm::vec3 &p) -> std::optional<glm::vec2> {
    const glm::vec3 v = p - eye;
    const float depth = -glm::dot(v, out);
    if (depth < 1.f) return std::nullopt;
    const glm::vec2 at(float(width) * 0.5f + focal * glm::dot(v, right) / depth,
                       float(height) * 0.5f - focal * v.z / depth);
    // The game leaves out what is further off the picture than this.
    if (std::abs(at.x) > 10000.f || std::abs(at.y) > 10000.f)
      return std::nullopt;
    return at;
  };
  const auto segment = [&](const glm::vec3 &a, const glm::vec3 &b, Color c) {
    const auto from = project(a), to = project(b);
    if (from && to) line(img, *from, *to, c);
  };

  for (const auto &c : crumbs)
    if (const auto at = project(c.offset)) dot(img, *at, c.good);

  // The airplane (0x1AFE5A), in the model's axes: aft, right and up. Three
  // times the size and moved 1.5 m aft: 18 m of wings, to be seen at all.
  static constexpr glm::vec3 kPlane[5][2] = {
      {{-3, 0, 0}, {0, 0, 0}},   // the body
      {{-2, 0, 0}, {-2, -3, 0}}, // the wings
      {{0, 1, 1}, {0, -1, 1}},   // the tailplane, on top of
      {{0, 0, 0}, {0, 0, 1}},    // the fin
      {{-2, 0, 0}, {-2, 3, 0}},
  };
  const auto placed = [&](const glm::vec3 &p) {
    const glm::vec3 m = p * 3.f + glm::vec3(1.5f, 0.f, 0.f);
    return axes[0] * m.y - axes[1] * m.x + axes[2] * m.z;
  };
  for (const auto &l : kPlane) segment(placed(l[0]), placed(l[1]), kGreen);

  // Only the cube's floor and ceiling have lines (0x85AB4).
  const float h = cube * 0.5f;
  const glm::vec2 corners[4] = {{h, h}, {-h, h}, {-h, -h}, {h, -h}};
  for (const float z : {h, -h})
    for (int i = 0; i < 4; ++i)
      segment(middle + glm::vec3(corners[i], z),
              middle + glm::vec3(corners[(i + 1) % 4], z), kWhite);
  return img;
}

} // namespace fuview
