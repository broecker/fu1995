#include "fuview/FuHoops.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace fu93::fuview {
namespace {

constexpr float kPi = 3.14159265f;
constexpr int kHighlightColour = 0x33; // 0x47D04: the next hoop's marker
constexpr float kBaseFactor = 0x1B5C2 / 65536.f; // 0x47876: about sqrt(3)

float fixed(ByteView d, size_t off) { return readI32(d, off) / 65536.f; }

// The file's axes (x east, y south, z up) to the game's (y north).
Vec3 toGame(Vec3 v) { return {v.x, -v.y, v.z}; }

} // namespace

Vec3 Hoop::direction() const {
  const Vec3 &a = rows[0];
  const float l = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
  return l > 0 ? Vec3{-a.x / l, -a.y / l, -a.z / l} : Vec3{};
}

float Hoop::pyramidSize() const { return pulsing ? 1.5f : size / 8.f + 0.5f; }

float Hoop::ringSize() const {
  return kind == 1 ? size * 1.125f : static_cast<float>(size);
}

std::array<float, 6> Hoop::angles() const {
  // 0x4781C: +-0x2666 (54 deg) for most kinds, +-0x2000 (45 deg) for kind 1;
  // the second three are turned by a further half turn (0x47CCF).
  const float a = kind == 1 ? 45.f : 0x2666 * 360.f / 65536.f;
  return {-a, 0.f, a, 180.f - a, 180.f, 180.f + a};
}

HoopCourse HoopCourse::parse(ByteView d, int number) {
  if (d.size() < kHeaderSize)
    throw FormatError("hoop course: too short for its header");
  HoopCourse c;
  c.number = number;
  for (size_t i = 0; i < c.scores.size(); ++i) {
    HoopScore &s = c.scores[i];
    for (size_t k = 0; k < 4; ++k) s.splits[k] = fixed(d, 20 * i + 4 * k);
    s.missed = readI32(d, 20 * i + 16);
    const size_t name = 0x64 + 20 * i;
    for (size_t k = 0; k < 20 && d[name + k]; ++k)
      s.pilot.push_back(static_cast<char>(d[name + k]));
    const int code = readI32(d, 0xC8 + 4 * i);
    s.aircraft = (code - 6) % 16 == 0 ? (code - 6) / 16 : -1;
  }
  const int count = readI16(d, 0xDC);
  if (count < 0 || d.size() != kHeaderSize + kHoopSize * count)
    throw FormatError("hoop course: " + std::to_string(count) +
                      " hoops don't fill " + std::to_string(d.size()) +
                      " bytes");
  for (int k = 0; k < count; ++k) {
    const size_t o = kHeaderSize + kHoopSize * k;
    Hoop h;
    h.kind = d[o] & 0x3F;
    h.pulsing = (d[o] & 0x40) != 0;
    h.size = d[o + 1];
    h.colour = d[o + 2];
    h.wrapX = readI16(d, o + 0x40);
    h.wrapY = readI16(d, o + 0x42);
    const float t = Hoop::kMetresPerUnit;
    h.position = {(fixed(d, o + 0x10) + h.wrapX * kWorldTexels) * t,
                  -(fixed(d, o + 0x14) + h.wrapY * kWorldTexels) * t,
                  fixed(d, o + 0x18) * t};
    for (size_t r = 0; r < 3; ++r)
      h.rows[r] =
          toGame({fixed(d, o + 0x1C + 12 * r), fixed(d, o + 0x20 + 12 * r),
                  fixed(d, o + 0x24 + 12 * r)});
    c.hoops.push_back(h);
  }
  return c;
}

int HoopCourse::numberFromName(const std::string &name) {
  std::string stem = name.substr(name.find_last_of("/\\") + 1);
  for (auto &ch : stem)
    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  if (stem.size() < 7 || stem.compare(0, 4, "HOOP") != 0) return -1;
  int n = 0;
  for (size_t i = 4; i < 7; ++i) {
    if (stem[i] < '0' || stem[i] > '7') return -1;
    n = n * 8 + (stem[i] - '0');
  }
  const std::string rest = stem.substr(7);
  if (!rest.empty() && rest != ".DAT" && rest != "G.REC" && rest != "G")
    return -1;
  return n;
}

std::string HoopCourse::fileName(int number) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "HOOP%o%o%o.DAT", (number >> 6) & 7,
                (number >> 3) & 7, number & 7);
  return buf;
}

void HoopCourse::alignTo(const Vec3 &start) {
  if (hoops.empty()) return;
  const float repeat = kWorldTexels * Hoop::kMetresPerUnit;
  const int kx = static_cast<int>(
                std::lround((start.x - hoops[0].position.x) / repeat)),
            ky = static_cast<int>(
                std::lround((start.y - hoops[0].position.y) / repeat));
  for (Hoop &h : hoops) {
    h.position.x += kx * repeat;
    h.position.y += ky * repeat;
    h.wrapX += kx;
    h.wrapY -= ky; // the file's y points south
  }
}

float hoopPulse(const Hoop &hoop, int index, float t) {
  if (!hoop.pulsing) return 1.f;
  // 0x49755: phase = index / 64 + t, over 4 s; up to 2 and back.
  float phase = std::fmod(index / 64.f + t, 4.f);
  if (phase < 0) phase += 4.f;
  const float wave = phase < 2.f ? phase : 4.f - phase;
  return std::max(wave, hoop.size > 0 ? 1.f / hoop.size : 1.f);
}

int hoopColour(const Hoop &hoop, int index, int next) {
  if (hoop.kind >= 3) return 14;
  const int base = hoop.kind == 1 ? 21 : 1;
  if (next < 0) return base;
  return base + std::min(std::abs(index - next) / 3, 4);
}

Mesh hoopMesh(const Hoop &hoop, const Palette &palette, int colour,
              int highlight, float pulse) {
  Mesh m;
  m.name = "hoop";
  // In the ring's frame (x along its axis), 0x47864 builds a pyramid with
  // its apex towards the centre: apex (0, 0, 2s - c), base corners at
  // z = -s - c around the axis, with c twice the ring size.
  const float s = hoop.pyramidSize(), c = 2.f * hoop.ringSize() * pulse,
              a = s * kBaseFactor;
  const Vec3 local[4] = {
      {0, 0, 2 * s - c}, {0, 2 * s, -s - c}, {-a, -s, -s - c}, {a, -s, -s - c}};
  // 0x47964: the faces and their shades, in the game's order.
  const int faces[4][3] = {{0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {2, 3, 1}};
  const auto angles = hoop.angles();
  const float t = Hoop::kMetresPerUnit;
  for (int p = 0; p < 6; ++p) {
    const float th = angles[static_cast<size_t>(p)] * kPi / 180.f;
    const float cs = std::cos(th), sn = std::sin(th);
    uint32_t idx[4];
    for (int v = 0; v < 4; ++v) {
      const Vec3 &l = local[v];
      // Turned about the ring's axis (local x).
      const Vec3 r{l.x, l.y * cs - l.z * sn, l.y * sn + l.z * cs};
      const auto &R = hoop.rows;
      idx[v] = m.addVertex(
          {hoop.position.x + t * (r.x * R[0].x + r.y * R[1].x + r.z * R[2].x),
           hoop.position.y + t * (r.x * R[0].y + r.y * R[1].y + r.z * R[2].y),
           hoop.position.z + t * (r.x * R[0].z + r.y * R[1].z + r.z * R[2].z)});
    }
    const int base = p == highlight ? kHighlightColour : colour;
    for (int f = 0; f < 4; ++f) {
      const uint32_t tri[3] = {idx[faces[f][0]], idx[faces[f][1]],
                               idx[faces[f][2]]};
      m.addPolygon(tri,
                   palette[static_cast<size_t>(std::clamp(base + f, 0, 255))]);
    }
  }
  return m;
}

} // namespace fu93::fuview
