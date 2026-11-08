#include "fuview/FuRecording.h"

#include "fuview/FuModel.h"

#include <algorithm>
#include <cmath>

namespace fu93::fuview {

namespace {

float fixed(ByteView b, size_t off) { return readI32(b, off) / 65536.f; }

Vec3 fixed3(ByteView b, size_t off) {
  return {fixed(b, off), fixed(b, off + 4), fixed(b, off + 8)};
}

float length(const Vec3 &v) {
  return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

Vec3 normalized(const Vec3 &v) {
  const float l = length(v);
  return l > 0 ? Vec3{v.x / l, v.y / l, v.z / l} : v;
}

// Orientation as a quaternion (w, x, y, z) of the matrix whose columns are the
// right, forward and up axes (body to world).
struct Quat {
  float w = 1, x = 0, y = 0, z = 0;
};

Quat toQuat(const std::array<Vec3, 3> &a) {
  // m[row][col]
  const float m00 = a[0].x, m01 = a[1].x, m02 = a[2].x;
  const float m10 = a[0].y, m11 = a[1].y, m12 = a[2].y;
  const float m20 = a[0].z, m21 = a[1].z, m22 = a[2].z;
  Quat q;
  const float trace = m00 + m11 + m22;
  if (trace > 0) {
    const float s = std::sqrt(trace + 1.f) * 2.f;
    q = {0.25f * s, (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s};
  } else if (m00 > m11 && m00 > m22) {
    const float s = std::sqrt(1.f + m00 - m11 - m22) * 2.f;
    q = {(m21 - m12) / s, 0.25f * s, (m01 + m10) / s, (m02 + m20) / s};
  } else if (m11 > m22) {
    const float s = std::sqrt(1.f + m11 - m00 - m22) * 2.f;
    q = {(m02 - m20) / s, (m01 + m10) / s, 0.25f * s, (m12 + m21) / s};
  } else {
    const float s = std::sqrt(1.f + m22 - m00 - m11) * 2.f;
    q = {(m10 - m01) / s, (m02 + m20) / s, (m12 + m21) / s, 0.25f * s};
  }
  return q;
}

std::array<Vec3, 3> fromQuat(Quat q) {
  const float n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
  q = {q.w / n, q.x / n, q.y / n, q.z / n};
  const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
  const float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
  const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
  // Columns of the rotation matrix.
  return {Vec3{1 - 2 * (yy + zz), 2 * (xy + wz), 2 * (xz - wy)},
          Vec3{2 * (xy - wz), 1 - 2 * (xx + zz), 2 * (yz + wx)},
          Vec3{2 * (xz + wy), 2 * (yz - wx), 1 - 2 * (xx + yy)}};
}

Quat slerp(Quat a, Quat b, float t) {
  float d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
  if (d < 0) { // the short way round
    b = {-b.w, -b.x, -b.y, -b.z};
    d = -d;
  }
  float wa = 1 - t, wb = t;
  if (d < 0.9995f) {
    const float theta = std::acos(d), s = std::sin(theta);
    wa = std::sin((1 - t) * theta) / s;
    wb = std::sin(t * theta) / s;
  }
  return {wa * a.w + wb * b.w, wa * a.x + wb * b.x, wa * a.y + wb * b.y,
          wa * a.z + wb * b.z};
}

} // namespace

Recording Recording::parse(ByteView data, const std::string &name) {
  if (data.size() < kHeaderSize + kBlockSize ||
      (data.size() - kHeaderSize) % kBlockSize != 0)
    throw FormatError(name + ": not a recording (size " +
                      std::to_string(data.size()) + " is not 18 + n * 4008)");
  Recording r;
  r.name = name;
  std::copy_n(data.begin(), kHeaderSize, r.header.begin());
  if (r.header[0] != 1)
    throw FormatError(name + ": recording version " +
                      std::to_string(r.header[0]) + " not supported");
  const ByteView head = data.first(kHeaderSize);
  r.area = readI32(head, 1);
  r.aircraft = readI32(head, 5);
  r.width = readI32(head, 10);
  r.depth = readI32(head, 14);
  if (r.area < 0 || r.area > 255 || r.aircraft < 0 || r.aircraft > 255 ||
      r.width < 0 || r.depth < 0 || r.width > 4096 || r.depth > 4096)
    throw FormatError(name + ": bad recording header");

  const size_t blocks = (data.size() - kHeaderSize) / kBlockSize;
  for (size_t k = 0; k < blocks; ++k) {
    const ByteView block = data.subspan(kHeaderSize + k * kBlockSize);
    const int firstStatus = readI32(block, kSlots * kSlotSize);
    const int lastSample = readI32(block, kSlots * kSlotSize + 4);
    if (lastSample < -1 || lastSample >= kSlots || firstStatus < 0 ||
        firstStatus > kSlots || firstStatus <= lastSample)
      throw FormatError(name + ": block " + std::to_string(k) +
                        " has bad slot counts");
    for (int i = 0; i <= lastSample; ++i) {
      const size_t o = static_cast<size_t>(i) * kSlotSize;
      RecordingSample s;
      s.time = fixed(block, o);
      s.position = fixed3(block, o + 4);
      for (int a = 0; a < 3; ++a)
        s.axes[a] = normalized(fixed3(block, o + 16 + 12 * a));
      s.velocity = fixed3(block, o + 52);
      for (int c = 0; c < 3; ++c) s.controls[c] = fixed(block, o + 64 + 4 * c);
      s.rpm = fixed(block, o + 76);
      r.samples.push_back(s);
    }
    for (int i = firstStatus; i < kSlots; ++i) {
      const size_t o = static_cast<size_t>(i) * kSlotSize;
      RecordingStatus st;
      for (int v = 0; v < 20; ++v) st.raw[v] = readI32(block, o + 4 * v);
      st.time = st.raw[0] / 65536.f;
      r.status.push_back(st);
    }
  }
  if (r.samples.empty()) throw FormatError(name + ": no samples");
  auto byTime = [](const auto &a, const auto &b) { return a.time < b.time; };
  std::stable_sort(r.samples.begin(), r.samples.end(), byTime);
  std::stable_sort(r.status.begin(), r.status.end(), byTime);
  r.computeLoads();
  return r;
}

void Recording::computeLoads() {
  // Acceleration from the recorded velocities (central differences, one-sided
  // at the ends), plus gravity, along the up axis.
  const size_t n = samples.size();
  for (size_t i = 0; i < n; ++i) {
    const RecordingSample &a = samples[i > 0 ? i - 1 : i];
    const RecordingSample &b = samples[i + 1 < n ? i + 1 : i];
    const float dt = b.time - a.time;
    Vec3 acc{};
    if (dt > 1e-4f)
      acc = {(b.velocity.x - a.velocity.x) / dt,
             (b.velocity.y - a.velocity.y) / dt,
             (b.velocity.z - a.velocity.z) / dt};
    RecordingSample &s = samples[i];
    const Vec3 &up = s.axes[2];
    s.load = acc.x * up.x + acc.y * up.y + (acc.z + kGameGravity) * up.z;
  }
}

float Recording::startTime() const {
  return samples.empty() ? 0.f : samples.front().time;
}

float Recording::endTime() const {
  return samples.empty() ? 0.f : samples.back().time;
}

RecordingSample Recording::at(float t) const {
  if (samples.empty()) return {};
  if (t <= samples.front().time) return samples.front();
  if (t >= samples.back().time) return samples.back();
  const auto it = std::upper_bound(
      samples.begin(), samples.end(), t,
      [](float v, const RecordingSample &s) { return v < s.time; });
  const RecordingSample &b = *it, &a = *(it - 1);
  const float dt = b.time - a.time;
  const float u = dt > 0 ? (t - a.time) / dt : 0.f;

  RecordingSample s;
  s.time = t;
  // Cubic Hermite through the positions with the recorded velocities.
  const float u2 = u * u, u3 = u2 * u;
  const float h00 = 2 * u3 - 3 * u2 + 1, h10 = u3 - 2 * u2 + u,
              h01 = -2 * u3 + 3 * u2, h11 = u3 - u2;
  auto hermite = [&](float p0, float v0, float p1, float v1) {
    return h00 * p0 + h10 * dt * v0 + h01 * p1 + h11 * dt * v1;
  };
  s.position = {
      hermite(a.position.x, a.velocity.x, b.position.x, b.velocity.x),
      hermite(a.position.y, a.velocity.y, b.position.y, b.velocity.y),
      hermite(a.position.z, a.velocity.z, b.position.z, b.velocity.z)};
  auto lerp = [&](float x, float y) { return x + (y - x) * u; };
  s.velocity = {lerp(a.velocity.x, b.velocity.x),
                lerp(a.velocity.y, b.velocity.y),
                lerp(a.velocity.z, b.velocity.z)};
  for (int c = 0; c < 3; ++c)
    s.controls[c] = lerp(a.controls[c], b.controls[c]);
  s.rpm = lerp(a.rpm, b.rpm);
  s.load = lerp(a.load, b.load);
  s.axes = fromQuat(slerp(toQuat(a.axes), toQuat(b.axes), u));
  return s;
}

Bounds Recording::bounds() const {
  Bounds b;
  for (const auto &s : samples) b.extend(s.position);
  return b;
}

int Recording::unwrap(float areaWidth, float areaDepth) {
  const float px = 2.f * areaWidth, py = 2.f * areaDepth;
  int jumps = 0;
  float shiftX = 0, shiftY = 0;
  for (size_t i = 0; i < samples.size(); ++i) {
    Vec3 &p = samples[i].position;
    if (i > 0) {
      const Vec3 &prev = samples[i - 1].position; // already shifted
      const float dx = p.x + shiftX - prev.x, dy = p.y + shiftY - prev.y;
      if (px > 0 && std::abs(dx) > px / 2) {
        shiftX -= std::round(dx / px) * px;
        ++jumps;
      }
      if (py > 0 && std::abs(dy) > py / 2) {
        shiftY -= std::round(dy / py) * py;
        ++jumps;
      }
    }
    p.x += shiftX;
    p.y += shiftY;
  }
  return jumps;
}

int Recording::unwrap() { return unwrap(width * kSizeUnit, depth * kSizeUnit); }

Vec3 Recording::origin(const TerrainArea &area) const {
  if (!onAirfieldTiles() || area.airfieldTile < 0 || area.columns <= 0)
    return {};
  const int column = area.airfieldTile % area.columns,
            row = area.airfieldTile / area.columns;
  const float t = TerrainOptions::kGameTileSize;
  return {(column - 1) * t, -(row - 1) * t, 0.f};
}

bool Recording::matches(const TerrainArea &area) const {
  const float w = width * kSizeUnit, d = depth * kSizeUnit;
  return std::abs(w - area.columns * TerrainOptions::kGameTileSize) < 1.f &&
         std::abs(d - area.rows * TerrainOptions::kGameTileSize) < 1.f;
}

const char *aircraftName(int aircraft) {
  static const char *const kNames[Recording::kAircraftCount] = {
      "Extra 300S", "Bellanca Decathlon", "Pitts S-2B", "Sukhoi Su-31",
      "Grob G103 Twin II"};
  return aircraft >= 0 && aircraft < Recording::kAircraftCount
             ? kNames[aircraft]
             : "unknown aircraft";
}

Vec3 gameToArea(const TerrainArea &area, const Vec3 &game) {
  const float k = area.tileSize / TerrainOptions::kGameTileSize;
  // A height step is 3 * heightUnit game metres; the mesh makes it
  // heightStep, so altitudes keep their place relative to the ground.
  const float kz =
      area.heightUnit > 0 ? area.heightStep / (3.f * area.heightUnit) : k;
  return {game.x * k - area.columns * area.tileSize * 0.5f, game.z * kz,
          -game.y * k - area.rows * area.tileSize * 0.5f};
}

} // namespace fu93::fuview
