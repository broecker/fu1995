#include "fu/FuRecording.h"

#include "fu/FuModel.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

namespace fu {

namespace {

float fixed(ByteView b, size_t off) { return readI32(b, off) / 65536.f; }

glm::vec3 fixed3(ByteView b, size_t off) {
  return {fixed(b, off), fixed(b, off + 4), fixed(b, off + 8)};
}

} // namespace

Recording Recording::parse(ByteView data, const std::string &name) {
  const bool old = !data.empty() && data[0] == kOldVersion;
  const size_t headerSize = old ? kOldHeaderSize : kHeaderSize,
               slotSize = old ? kOldSlotSize : kSlotSize,
               blockSize = kSlots * slotSize + 8;
  if (data.size() < headerSize + blockSize ||
      (data.size() - headerSize) % blockSize != 0)
    throw FormatError(name + ": not a recording (size " +
                      std::to_string(data.size()) + " is not " +
                      std::to_string(headerSize) + " + n * " +
                      std::to_string(blockSize) + ")");
  Recording r;
  r.name = name;
  std::copy_n(data.begin(), headerSize, r.header.begin());
  if (old) {
    r.complete = false;
    r.area = readI32(data, 4);
  } else {
    if (r.header[0] != 1)
      throw FormatError(name + ": recording version " +
                        std::to_string(r.header[0]) + " not supported");
    const ByteView head = data.first(kHeaderSize);
    r.area = readI32(head, 1);
    const auto aircraft = aircraftFromIndex(readI32(head, 5));
    r.width = readI32(head, 10);
    r.depth = readI32(head, 14);
    if (!aircraft || r.width < 0 || r.depth < 0 || r.width > 4096 ||
        r.depth > 4096)
      throw FormatError(name + ": bad recording header");
    r.aircraft = *aircraft;
  }
  if ((r.area < 0 && (old || r.area != kOtherArea)) || r.area > 255)
    throw FormatError(name + ": bad recording header");

  const size_t blocks = (data.size() - headerSize) / blockSize;
  for (size_t k = 0; k < blocks; ++k) {
    const ByteView block = data.subspan(headerSize + k * blockSize);
    const int firstStatus = readI32(block, kSlots * slotSize);
    const int lastSample = readI32(block, kSlots * slotSize + 4);
    if (lastSample < -1 || lastSample >= kSlots || firstStatus < 0 ||
        firstStatus > kSlots || firstStatus <= lastSample)
      throw FormatError(name + ": block " + std::to_string(k) +
                        " has bad slot counts");
    for (int i = 0; i <= lastSample; ++i) {
      const size_t o = static_cast<size_t>(i) * slotSize;
      RecordingSample s;
      s.time = fixed(block, o);
      s.position = fixed3(block, o + 4);
      for (int a = 0; a < 3; ++a) {
        const glm::vec3 axis = fixed3(block, o + 16 + 12 * a);
        s.axes[a] = glm::length(axis) > 0 ? glm::normalize(axis) : axis;
      }
      s.velocity = fixed3(block, o + 52);
      if (!old) {
        for (int c = 0; c < 3; ++c)
          s.controls[c] = fixed(block, o + 64 + 4 * c);
        s.rpm = fixed(block, o + 76);
      }
      r.samples.push_back(s);
    }
    for (int i = firstStatus; i < kSlots; ++i) {
      const size_t o = static_cast<size_t>(i) * slotSize;
      RecordingStatus st;
      for (size_t v = 0; v < slotSize / 4; ++v)
        st.raw[v] = readI32(block, o + 4 * v);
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

Bytes Recording::write() const {
  if (!complete)
    throw FormatError(name + ": this kind of recording can't be written");
  if (samples.empty()) throw FormatError(name + ": no samples to write");
  Bytes out;
  const auto put = [&](int32_t v) {
    for (int shift = 0; shift < 32; shift += 8)
      out.push_back(static_cast<uint8_t>(static_cast<uint32_t>(v) >> shift));
  };
  const auto fix = [&](float v) {
    const double f = std::round(v * 65536.0);
    if (!(std::abs(f) < 2147483648.0)) // nor a NaN
      throw FormatError(name + ": " + std::to_string(v) +
                        " is too large for a recording");
    put(static_cast<int32_t>(f));
  };
  const auto fix3 = [&](const glm::vec3 &v) {
    for (int i = 0; i < 3; ++i) fix(v[i]);
  };
  out.push_back(1);
  put(area);
  put(aircraftIndex(aircraft));
  out.push_back(0);
  put(width);
  put(depth);
  for (size_t from = 0; from < samples.size(); from += kSlots) {
    const size_t count = std::min<size_t>(kSlots, samples.size() - from);
    const size_t start = out.size();
    for (size_t i = from; i < from + count; ++i) {
      const RecordingSample &s = samples[i];
      fix(s.time);
      fix3(s.position);
      for (int a = 0; a < 3; ++a) fix3(s.axes[a]);
      fix3(s.velocity);
      for (float c : s.controls) fix(c);
      fix(s.rpm);
    }
    out.resize(start + kSlots * kSlotSize, 0);
    put(kSlots); // no status records
    put(static_cast<int32_t>(count) - 1);
  }
  return out;
}

void Recording::computeLoads() {
  // Acceleration from the recorded velocities (central differences, one-sided
  // at the ends), plus gravity, along the up axis.
  const size_t n = samples.size();
  for (size_t i = 0; i < n; ++i) {
    const RecordingSample &a = samples[i > 0 ? i - 1 : i];
    const RecordingSample &b = samples[i + 1 < n ? i + 1 : i];
    const float dt = b.time - a.time;
    const glm::vec3 acc =
        dt > 1e-4f ? (b.velocity - a.velocity) / dt : glm::vec3(0.f);
    RecordingSample &s = samples[i];
    s.load = glm::dot(acc + glm::vec3(0, 0, kGameGravity), s.axes[2]);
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
  s.position = h00 * a.position + h10 * dt * a.velocity + h01 * b.position +
               h11 * dt * b.velocity;
  s.velocity = glm::mix(a.velocity, b.velocity, u);
  for (int c = 0; c < 3; ++c)
    s.controls[c] = std::lerp(a.controls[c], b.controls[c], u);
  s.rpm = std::lerp(a.rpm, b.rpm, u);
  s.load = std::lerp(a.load, b.load, u);
  // Orientation: along the shorter arc between the two.
  s.axes = glm::mat3_cast(glm::normalize(
      glm::slerp(glm::quat_cast(a.axes), glm::quat_cast(b.axes), u)));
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
    glm::vec3 &p = samples[i].position;
    if (i > 0) {
      const glm::vec3 &prev = samples[i - 1].position; // already shifted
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

glm::vec3 Recording::origin(const TerrainArea &area) const {
  if (!onAirfieldTiles() || area.airfieldTile < 0 || area.columns <= 0)
    return {};
  const int column = area.airfieldTile % area.columns,
            row = area.airfieldTile / area.columns;
  const float t = TerrainOptions::kGameTileSize;
  return {(column - 1) * t, -(row - 1) * t, 0.f};
}

bool Recording::matches(const TerrainArea &area) const {
  return matches(area.columns, area.rows);
}

bool Recording::matches(int columns, int rows) const {
  const float w = width * kSizeUnit, d = depth * kSizeUnit;
  return std::abs(w - columns * TerrainOptions::kGameTileSize) < 1.f &&
         std::abs(d - rows * TerrainOptions::kGameTileSize) < 1.f;
}

bool Recording::belongsTo(const TerrainArea &over, int number,
                          const std::string &id) const {
  if (!matches(over) || area != number) return false;
  return number != kOtherArea || isNamedAfter(id);
}

bool Recording::isNamedAfter(const std::string &id) const {
  const std::string file = name.substr(name.find_last_of("/\\") + 1);
  const auto same = [](unsigned char a, unsigned char b) {
    return std::tolower(a) == std::tolower(b);
  };
  return !id.empty() && file.size() > id.size() && file[id.size()] == '-' &&
         std::equal(id.begin(), id.end(), file.begin(), same);
}

namespace {
template <typename Vec> Vec toArea(const TerrainArea &area, const Vec &game) {
  const float k = area.tileSize / TerrainOptions::kGameTileSize;
  // A height step is 3 * heightUnit game metres; the mesh makes it
  // heightStep, so altitudes keep their place relative to the ground.
  const float kz =
      area.heightUnit > 0 ? area.heightStep / (3.f * area.heightUnit) : k;
  return {game.x * k - area.columns * area.tileSize * 0.5f, game.z * kz,
          -game.y * k - area.rows * area.tileSize * 0.5f};
}
} // namespace

glm::vec3 gameToArea(const TerrainArea &area, const glm::vec3 &game) {
  return toArea(area, game);
}

glm::dvec3 gameToAreaPrecise(const TerrainArea &area, const glm::dvec3 &game) {
  return toArea(area, game);
}

float replayHeightOffset(const std::string &name, float highestGround) {
  if (name != "DEMO.03") return 0.f;
  return highestGround - 0x273b851 / 65536.f;
}

Recording placedDemo(const Recording &demo, const TerrainArea &area,
                     bool ownArea, float highestGround, float minAltitude,
                     const glm::vec3 &over) {
  constexpr float kLift = 100.f;  // over the lesson's altitude, as the game
  constexpr float kClear = 100.f; // the least left under the lowest point
  if (demo.samples.empty()) throw std::runtime_error(demo.name + " is empty");
  Recording r = demo;
  r.unwrap();
  glm::vec3 by{0.f};
  if (r.name == "DEMO.03") { // the landing, on Sedona's runway
    if (!ownArea)
      throw std::runtime_error("this demonstration lands on a runway: it can "
                               "only be flown over the area it was made for");
    by.z = replayHeightOffset(r.name, highestGround);
  } else if (!ownArea || !r.matches(area)) {
    const glm::vec3 start = r.samples.front().position;
    by = over - start;
    by.z = std::max(highestGround + minAltitude + kLift - start.z,
                    highestGround + kClear - r.bounds().min.z);
    // `highestGround` may be only that near the start.
    const float k = area.tileSize / TerrainOptions::kGameTileSize;
    float lift = 0;
    for (const RecordingSample &s : r.samples) {
      const glm::vec3 p = s.position + by;
      if (const auto h =
              area.heightAtMirrored(p.x * k - area.columns * area.tileSize / 2,
                                    -p.y * k - area.rows * area.tileSize / 2))
        lift = std::max(lift, *h * area.gameHeightScale() + kClear - p.z);
    }
    by.z += lift;
  }
  for (RecordingSample &s : r.samples) s.position += by;
  return r;
}

std::vector<std::string> recordingPaths(const GameFiles &files) {
  std::vector<std::string> paths = files.list("RECORD");
  for (const std::string &path : files.list("GENPILE")) {
    std::string name = path.substr(path.find_last_of("/\\") + 1);
    for (char &c : name)
      c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    const bool ghost = name.size() > 4 && name.ends_with(".REC");
    // SUPER.0..4: five more flights in the same format, of unknown use.
    const bool super = name.size() == 7 && name.starts_with("SUPER.") &&
                       std::isdigit(static_cast<unsigned char>(name[6]));
    if (ghost || super) paths.push_back(path);
  }
  return paths;
}

} // namespace fu
