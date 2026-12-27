#include "ShadowMap.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fu {

namespace {
// The sun's radius in the sky: half of 0.53 degrees.
const float kSunRadius = std::tan(glm::radians(0.265f));
} // namespace

void ShadowMap::begin(int size, const glm::vec3 &towardsLight,
                      const glm::mat4 &model, const glm::vec3 &center,
                      float radius, float depth) {
  size_ = size;
  depth_.assign(static_cast<size_t>(size) * size,
                std::numeric_limits<float>::max());
  texel_ = 2.f * radius / static_cast<float>(size);
  middle_ = depth;

  // Across the light, along whichever of the airplane's axes is more so.
  const glm::vec3 light = glm::normalize(towardsLight);
  const glm::vec3 wing = glm::normalize(glm::vec3(model[0])),
                  nose = glm::normalize(glm::vec3(model[2]));
  const glm::vec3 along =
      std::abs(glm::dot(wing, light)) < std::abs(glm::dot(nose, light)) ? wing
                                                                        : nose;
  const glm::vec3 up = glm::normalize(glm::cross(light, along)),
                  right = glm::cross(up, light);
  // Whole texels from the model's origin, so that a center that moves in the
  // airplane (the pilot's head) doesn't make the shadows' edges crawl.
  const glm::vec3 origin(model[3]);
  const glm::vec3 d = center - origin;
  const auto whole = [&](float v) { return std::round(v / texel_) * texel_; };
  const glm::vec3 middle = origin + right * whole(glm::dot(d, right)) +
                           up * whole(glm::dot(d, up)) +
                           light * glm::dot(d, light);

  // Rows go down from `up`, columns to the right.
  const float half = 0.5f * static_cast<float>(size);
  const glm::mat3 axes =
      glm::transpose(glm::mat3(right / texel_, up / -texel_, -light)); // rows
  toMap_ = glm::mat4(axes);
  toMap_[3] = glm::vec4(glm::vec3(half, half, depth) - axes * middle, 1.f);
}

// Without gfx1993, which interpolates everything a shader could ask for: here
// it's only the depth, and without perspective that is a plane.
void ShadowMap::draw(const glm::mat4 &model,
                     const gfx1993::VertexList &vertices,
                     const gfx1993::IndexList &triangles) {
  const glm::mat4 place = toMap_ * model;
  corners_.clear();
  for (const gfx1993::Vertex &v : vertices)
    corners_.push_back(glm::vec3(place * v.position));
  const float last = static_cast<float>(size_ - 1);
  for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
    // Texels are sampled at their centers: there they have whole numbers.
    const glm::vec3 shift(0.5f, 0.5f, 0.f);
    const glm::vec3 a = corners_[triangles[t]] - shift,
                    b = corners_[triangles[t + 1]] - shift,
                    c = corners_[triangles[t + 2]] - shift;
    const glm::vec3 ab = b - a, ac = c - a;
    const float area = ab.x * ac.y - ab.y * ac.x;
    if (std::abs(area) < 1e-6f) continue; // edge on
    const float dzdx = (ab.z * ac.y - ab.y * ac.z) / area,
                dzdy = (ab.x * ac.z - ab.z * ac.x) / area;
    const int y0 = static_cast<int>(
                  std::ceil(std::max(0.f, std::min({a.y, b.y, c.y})))),
              y1 = static_cast<int>(
                  std::floor(std::min(last, std::max({a.y, b.y, c.y}))));
    for (int y = y0; y <= y1; ++y) {
      // The row's part between the edges.
      const float fy = static_cast<float>(y);
      float from = std::numeric_limits<float>::max(), to = -from;
      const auto edge = [&](const glm::vec3 &p, const glm::vec3 &q) {
        if ((p.y < fy && q.y < fy) || (p.y > fy && q.y > fy)) return;
        const float x =
            p.y == q.y ? p.x : p.x + (q.x - p.x) * (fy - p.y) / (q.y - p.y);
        from = std::min({from, x, p.y == q.y ? q.x : x});
        to = std::max({to, x, p.y == q.y ? q.x : x});
      };
      edge(a, b);
      edge(b, c);
      edge(c, a);
      const int x0 = static_cast<int>(std::ceil(std::max(from, 0.f))),
                x1 = static_cast<int>(std::floor(std::min(to, last)));
      const float start = a.z + (fy - a.y) * dzdy - a.x * dzdx;
      float *row = &depth_[static_cast<size_t>(y) * size_];
      for (int x = x0; x <= x1; ++x)
        row[x] = std::min(row[x], start + static_cast<float>(x) * dzdx);
    }
  }
}

bool ShadowMap::covers(const glm::vec3 &p) const {
  const glm::vec3 m = toMap(p);
  const float edge = 4.f, far = static_cast<float>(size_) - edge;
  return m.x > edge && m.y > edge && m.x < far && m.y < far;
}

float ShadowMap::lightOnSelf(const glm::vec3 &p,
                             const glm::vec3 &normal) const {
  // Off the surface, or it would shade itself: the texels around the point are
  // looked at too.
  const glm::vec3 m = toMap(p + normal * (2.f * texel_));
  // 3 x 3 texels, weighted by how much of them a square of 2 x 2 covers.
  const glm::vec2 t = glm::vec2(m) - 0.5f;
  const glm::vec2 whole = glm::floor(t), f = t - whole;
  const int x = static_cast<int>(whole.x), y = static_cast<int>(whole.y);
  const float wx[3] = {1.f - f.x, 1.f, f.x}, wy[3] = {1.f - f.y, 1.f, f.y};
  float sum = 0;
  for (int j = 0; j < 3; ++j)
    for (int i = 0; i < 3; ++i)
      if (lit(x + i - 1, y + j - 1, m.z)) sum += wx[i] * wy[j];
  return sum / 4.f;
}

float ShadowMap::blur(float depth) const {
  return std::max(1.f, (depth - middle_) * kSunRadius / texel_);
}

float ShadowMap::lightOnOther(const glm::vec3 &p) const {
  const glm::vec3 m = toMap(p);
  if (m.z <= 0.f) return 1.f; // before the airplane
  const float r = blur(m.z), size = static_cast<float>(size_);
  if (m.x < -r || m.y < -r || m.x > size + r || m.y > size + r) return 1.f;
  // The part of the sun's disc that shows, by points spread over it.
  const int n = std::clamp(static_cast<int>(std::ceil(r)) * 2, 4, 12);
  int points = 0, open = 0;
  for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i) {
      const glm::vec2 o =
          (glm::vec2(i, j) + 0.5f) * (2.f / static_cast<float>(n)) - 1.f;
      if (glm::dot(o, o) > 1.f) continue;
      ++points;
      const glm::ivec2 at(glm::floor(glm::vec2(m) + o * r));
      open += lit(at.x, at.y, m.z);
    }
  return static_cast<float>(open) / static_cast<float>(points);
}

bool ShadowMap::reaches(const glm::vec3 &min, const glm::vec3 &max) const {
  const glm::vec3 center = toMap((min + max) * 0.5f), half = (max - min) * 0.5f;
  glm::vec3 extent(0.f);
  for (int k = 0; k < 3; ++k)
    extent += glm::abs(glm::vec3(toMap_[k])) * half[k];
  const float farthest = center.z + extent.z;
  if (farthest <= 0.f) return false;
  const float r = blur(farthest), size = static_cast<float>(size_);
  return center.x + extent.x >= -r && center.x - extent.x <= size + r &&
         center.y + extent.y >= -r && center.y - extent.y <= size + r;
}

} // namespace fu
