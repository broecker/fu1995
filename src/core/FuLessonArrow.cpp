#include "fuview/FuLessonArrow.h"

#include <cmath>
#include <stdexcept>

#include <glm/gtc/matrix_transform.hpp>

namespace fuview {
namespace {

// The game's model axes (x aft, y right, z up) in the viewer's.
glm::vec3 fromGame(const glm::vec3 &p) { return {p.y, p.z, p.x}; }

constexpr float kMetresPerTexel = 3.f;

} // namespace

// The points and faces of 0x1AFB4 and 0x1B0C4, called with 0x4000, 0x6000 and
// 0xA000 (0x1BBC0). Two of the 14 points (the shaft's lower top edge) are in
// no face: the shaft is a prism with its ridge on top.
Mesh lessonArrow() {
  constexpr float kHalf = 0.25f, kWing = 0.75f; // 0x4000, 2 * 0x6000
  constexpr float kHead = 0.625f;               // 0xA000
  constexpr float kShaft = 1.5f * kHead;
  // The game's y starts at kHalf where 0 would be the middle.
  constexpr float kMiddle = kHalf;
  constexpr float kTip = -kHead - kShaft;
  Mesh m;
  m.name = "lesson arrow";
  const auto point = [&](float x, float y, float z) {
    return m.addVertex(fromGame({x, kMiddle + y, z}));
  };
  const uint32_t tip = point(kTip, 0, kHalf), tipLow = point(kTip, 0, -kHalf),
                 right = point(-kShaft, kWing, kHalf),
                 rightLow = point(-kShaft, kWing, -kHalf),
                 left = point(-kShaft, -kWing, kHalf),
                 leftLow = point(-kShaft, -kWing, -kHalf),
                 ridge = point(-kShaft, 0, kHalf),
                 ridgeEnd = point(0, 0, kHalf),
                 baseRight = point(-kShaft, kHalf, -kHalf),
                 baseLeft = point(-kShaft, -kHalf, -kHalf),
                 endRight = point(0, kHalf, -kHalf),
                 endLeft = point(0, -kHalf, -kHalf);
  // Shades 3 to 5 of the palette's red, green and blue ramps, as DOSBox
  // shows 3 and 5; 4 is between them.
  constexpr uint8_t k3 = 207, k4 = 166, k5 = 125;
  const Rgba red{k3, 0, 0}, redEdge{k4, 0, 0}, redSide{k5, 0, 0};
  const Rgba green{0, k3, 0}, greenEdge{0, k4, 0}, greenSide{0, k5, 0};
  const Rgba blue{0, 0, k3}, blueSide{0, 0, k5};
  // The head's back, on each side of the shaft.
  m.addQuad(ridge, right, rightLow, baseRight, red);
  m.addQuad(left, ridge, baseLeft, leftLow, green);
  // The shaft: below, its two sides, its end.
  m.addQuad(baseLeft, endLeft, endRight, baseRight, blueSide);
  m.addQuad(ridge, ridgeEnd, endLeft, baseLeft, greenSide);
  m.addQuad(ridgeEnd, ridge, baseRight, endRight, redSide);
  const uint32_t end[] = {ridgeEnd, endRight, endLeft};
  m.addPolygon(end, blue);
  // The head's top and bottom, and its slanted edges.
  const uint32_t top[] = {tip, right, left};
  m.addPolygon(top, blueSide);
  const uint32_t bottom[] = {leftLow, rightLow, tipLow};
  m.addPolygon(bottom, blueSide);
  m.addQuad(tip, left, leftLow, tipLow, greenEdge);
  m.addQuad(right, tip, tipLow, rightLow, redEdge);
  return m;
}

// 0x9C744 with the order 3 (0xBBE96): the roll first, then the yaw, then the
// pitch, each against its error (0x1BE20, 0x2DBF0, 0x1B920).
glm::mat3 lessonArrowTurn(int noseHigh, int rolledRight, int noseRight) {
  glm::mat4 r(1.f);
  r = glm::rotate(r, glm::radians(-float(noseHigh)), {1, 0, 0});
  r = glm::rotate(r, glm::radians(float(noseRight)), {0, 1, 0});
  r = glm::rotate(r, glm::radians(float(rolledRight)), {0, 0, 1});
  return glm::mat3(r);
}

glm::vec3 lessonArrowPlace(Aircraft aircraft) {
  // [0x19D784], as the set-up of each aircraft (0x42CC0) leaves it, texels.
  constexpr int32_t kAbove[kAircraftCount] = {0x5999, 0xA666, 0x6E14, 0x8000,
                                              0x8000};
  constexpr float kAhead = 6.f, kEye = 1.f; // metres
  const int32_t above = kAbove[aircraftIndex(aircraft)];
  return {0.f, float(above) / 65536.f * kMetresPerTexel - kEye, -kAhead};
}

std::vector<StickSymbol> stickSymbols(int noseHigh, int rolledRight,
                                      int noseRight) {
  constexpr int kOff = 7;
  std::vector<StickSymbol> out;
  const auto show = [&](int error, StickSymbol over, StickSymbol under) {
    if (error > kOff) out.push_back(over);
    if (error < -kOff) out.push_back(under);
  };
  show(noseHigh, StickSymbol::Push, StickSymbol::Pull);
  show(rolledRight, StickSymbol::Left, StickSymbol::Right);
  show(noseRight, StickSymbol::LeftPedal, StickSymbol::RightPedal);
  return out;
}

namespace {

constexpr uint16_t kPictures = 0x48F;
constexpr int kSizes = 4;

// A picture as the game's compound resources hold them: a bitmap header, a
// rectangle and the offset of the palette in the resource (28 bytes), then
// the pixels.
constexpr size_t kPictureHeader = 28;

} // namespace

std::array<Image, kStickSymbols> stickPictures(const Bytes &resource,
                                               int size) {
  if (size < 0 || size >= kSizes) throw FormatError("no such size");
  const ByteView all(resource);
  if (readU16(all, 0) != kSizes * kStickSymbols)
    throw FormatError("not the stick symbols");
  const auto item = [&](int i) { return readU32(all, 2 + 4 * size_t(i)); };
  // The first picture's palette does for all of them, as in the game
  // (0x2B5A3): u16 first index, u16 count, then the colours.
  const size_t palette = readU32(all, item(0) + 24);
  const int first = readU16(all, palette), count = readU16(all, palette + 2);
  const ByteView colours = subspan(all, palette + 4, size_t(count) * 3);
  std::array<Image, kStickSymbols> out;
  for (int i = 0; i < kStickSymbols; ++i) {
    const size_t at = item(size * kStickSymbols + i);
    const int w = readI16(all, at + 8), h = readI16(all, at + 10);
    const int row = readU16(all, at + 12);
    if (all[at + 4] != 2 || w <= 0 || h <= 0 || w > 1024 || h > 1024 || row < w)
      throw FormatError("not a stick symbol's picture");
    const ByteView pixels =
        subspan(all, at + kPictureHeader, size_t(row) * (h - 1) + w);
    Image img(w, h);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const int v = pixels[size_t(y) * row + x];
        if (v == 0 || v < first || v >= first + count) continue;
        const size_t c = size_t(v - first) * 3;
        uint8_t *p = img.pixel(x, y);
        p[0] = colours[c];
        p[1] = colours[c + 1];
        p[2] = colours[c + 2];
        p[3] = 255;
      }
    out[size_t(i)] = std::move(img);
  }
  return out;
}

std::array<Image, kStickSymbols> stickPictures(const GameFiles &files,
                                               int size) {
  // In the dumps it comes from a file of over 25 MB, which only SCRNRES.RES
  // is; the others are a guess for other releases.
  for (const char *name : {"SCRNRES.RES", "COKRES.RES", "PANEL4.RES"}) {
    if (!files.find(name)) continue;
    const ResFile res = files.openRes(name);
    if (const ResEntry *e = res.find(kPictures))
      return stickPictures(res.load(*e), size);
  }
  throw std::runtime_error("no pictures of the stick (resource 0x48F)");
}

} // namespace fuview
