#include "fu/LgFont.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace fu {
namespace {
constexpr uint16_t kBits = 0, kColoured = 0xcccc;
constexpr size_t kHeader = 84;
} // namespace

int LgFont::width(int character) const {
  if (character < first || character > last) return 0;
  const size_t i = size_t(character - first);
  return starts[i + 1] - starts[i];
}

LgFont decodeFont(ByteView d) {
  if (d.size() < kHeader) throw FormatError("too short for a font");
  const uint16_t kind = readU16(d, 0);
  LgFont font;
  font.first = readI16(d, 36);
  font.last = readI16(d, 38);
  const size_t columns = readU32(d, 72), pixels = readU32(d, 76);
  const int row = readI16(d, 80); // bytes
  font.height = readI16(d, 82);
  if ((kind != kBits && kind != kColoured) || font.first < 0 ||
      font.last < font.first || font.last > 255 || row <= 0 ||
      font.height <= 0 || font.height > 1024)
    throw FormatError("not a font");
  font.coloured = kind == kColoured;
  const int width = font.coloured ? row : row * 8;
  for (int c = font.first; c <= font.last + 1; ++c) {
    const int at = readU16(d, columns + 2 * size_t(c - font.first));
    if (at > width || (!font.starts.empty() && at < font.starts.back()))
      throw FormatError("a font's characters are out of order");
    font.starts.push_back(at);
  }
  const ByteView in = subspan(d, pixels, size_t(row) * size_t(font.height));
  font.strip.width = width;
  font.strip.height = font.height;
  if (font.coloured) {
    font.strip.pixels.assign(in.begin(), in.end());
  } else {
    font.strip.pixels.reserve(in.size() * 8);
    for (const uint8_t byte : in)
      for (int bit = 7; bit >= 0; --bit)
        font.strip.pixels.push_back(byte >> bit & 1);
  }
  return font;
}

Image fontSheet(const LgFont &font, const Palette &palette) {
  constexpr int kPerRow = 16, kGap = 2;
  int widest = 1;
  for (int c = font.first; c <= font.last; ++c)
    widest = std::max(widest, font.width(c));
  const int count = font.last - font.first + 1;
  const int cellW = widest + kGap, cellH = font.height + kGap;
  Image out(kPerRow * cellW, (count + kPerRow - 1) / kPerRow * cellH);
  std::fill(out.rgba.begin(), out.rgba.end(), uint8_t(0));
  for (int i = 0; i < count; ++i) {
    const int from = font.starts[size_t(i)];
    for (int y = 0; y < font.height; ++y)
      for (int x = 0; x < font.width(font.first + i); ++x) {
        const uint8_t v =
            font.strip.pixels[size_t(y) * font.strip.width + from + x];
        if (!v) continue;
        const Rgba c = font.coloured ? palette[v] : Rgba{255, 255, 255, 255};
        uint8_t *p =
            out.pixel(i % kPerRow * cellW + x, i / kPerRow * cellH + y);
        p[0] = c.r, p[1] = c.g, p[2] = c.b, p[3] = 255;
      }
  }
  return out;
}

std::vector<StrokeLetter> decodeStrokeFont(ByteView d) {
  constexpr size_t kLetterHeader = 11; // points, lines, 77, two u32 of 0
  std::vector<StrokeLetter> out;
  for (size_t at = 0; at < d.size();) {
    const ByteView head = subspan(d, at, kLetterHeader);
    const size_t points = head[0], lines = head[1];
    at += kLetterHeader;
    StrokeLetter letter;
    for (size_t i = 0; i < points; ++i, at += 8) {
      const glm::vec2 p{std::bit_cast<float>(readU32(d, at)),
                        std::bit_cast<float>(readU32(d, at + 4))};
      if (!(p.x >= 0 && p.x <= 1 && p.y >= 0 && p.y <= 1))
        throw FormatError("a letter's point outside it");
      letter.points.push_back(p);
    }
    for (size_t i = 0; i < lines; ++i, at += 2) {
      const ByteView ends = subspan(d, at, 2);
      if (ends[0] >= points || ends[1] >= points)
        throw FormatError("a letter's line to no point");
      letter.lines.push_back({ends[0], ends[1]});
    }
    out.push_back(std::move(letter));
  }
  if (out.empty()) throw FormatError("a font without letters");
  return out;
}

Image strokeSheet(const std::vector<StrokeLetter> &letters) {
  constexpr int kPerRow = 16, kSize = 36, kCell = kSize + 4;
  const int count = static_cast<int>(letters.size());
  Image out(kPerRow * kCell, (count + kPerRow - 1) / kPerRow * kCell);
  for (int i = 0; i < count; ++i)
    for (const auto &[from, to] : letters[size_t(i)].lines) {
      const glm::vec2 a = letters[size_t(i)].points[from] * float(kSize - 1),
                      b = letters[size_t(i)].points[to] * float(kSize - 1);
      const int steps = std::max(
          1,
          int(std::ceil(std::max(std::abs(b.x - a.x), std::abs(b.y - a.y)))));
      for (int s = 0; s <= steps; ++s) {
        const glm::vec2 p = a + (b - a) * (float(s) / float(steps));
        std::fill_n(out.pixel(i % kPerRow * kCell + int(std::lround(p.x)),
                              i / kPerRow * kCell + int(std::lround(p.y))),
                    4, uint8_t(255));
      }
    }
  return out;
}

} // namespace fu
