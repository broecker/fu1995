#include "MapLabel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "DevonshireFont.h" // made by CMake

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <imstb_truetype.h>
#pragma GCC diagnostic pop

namespace fu {
namespace {

constexpr float kWider = 1.3f;
constexpr float kBolder = 0.022f; // on every side, of the capitals' height
constexpr int kFine = 4;          // drawn this much larger first

// The characters of a UTF-8 text; one that isn't valid ends it.
std::vector<int> characters(const std::string &text) {
  std::vector<int> out;
  for (size_t i = 0; i < text.size();) {
    const auto first = static_cast<uint8_t>(text[i++]);
    const int more = first < 0x80             ? 0
                     : (first & 0xe0) == 0xc0 ? 1
                     : (first & 0xf0) == 0xe0 ? 2
                     : (first & 0xf8) == 0xf0 ? 3
                                              : -1;
    if (more < 0 || i + more > text.size()) break;
    int c = more ? first & (0x3f >> more) : first;
    for (int k = 0; k < more; ++k)
      c = c << 6 | (static_cast<uint8_t>(text[i++]) & 0x3f);
    out.push_back(c);
  }
  return out;
}

// `picture` moved by (dx, dy) onto `img`, which is kIconEdge larger all around.
void lay(Image &img, const Image &picture, int dx, int dy) {
  for (int y = 0; y < picture.height; ++y)
    for (int x = 0; x < picture.width; ++x) {
      const uint8_t *from = picture.pixel(x, y);
      uint8_t *to = img.pixel(x + kIconEdge + dx, y + kIconEdge + dy);
      const float a = from[3] / 255.f, under = to[3] / 255.f * (1 - a),
                  sum = a + under;
      if (sum <= 0) continue;
      for (int c = 0; c < 3; ++c)
        to[c] = static_cast<uint8_t>(
            std::lround((from[c] * a + to[c] * under) / sum));
      to[3] = static_cast<uint8_t>(std::lround(sum * 255));
    }
}

} // namespace

Image mapLabel(const std::string &name, float height) {
  stbtt_fontinfo font;
  if (!stbtt_InitFont(&font, kDevonshireFont, 0)) return {};
  int x0, y0, x1, y1;
  stbtt_GetCodepointBox(&font, 'H', &x0, &y0, &x1, &y1);
  const float scaleY = height * kFine / float(y1), scaleX = scaleY * kWider;

  struct Letter {
    int glyph;
    float x;
    int left, top, right, bottom;
  };
  std::vector<Letter> letters;
  float x = 0;
  int left = 0, top = 0, right = 0, bottom = 0, before = 0;
  for (const int c : characters(name)) {
    const int glyph = stbtt_FindGlyphIndex(&font, c);
    if (before) x += stbtt_GetGlyphKernAdvance(&font, before, glyph) * scaleX;
    Letter l{glyph, x, 0, 0, 0, 0};
    stbtt_GetGlyphBitmapBox(&font, glyph, scaleX, scaleY, &l.left, &l.top,
                            &l.right, &l.bottom);
    const int at = static_cast<int>(std::lround(x));
    l.left += at, l.right += at;
    if (l.right > l.left) {
      left = std::min(left, l.left), right = std::max(right, l.right);
      top = std::min(top, l.top), bottom = std::max(bottom, l.bottom);
      letters.push_back(l);
    }
    int advance = 0;
    stbtt_GetGlyphHMetrics(&font, glyph, &advance, nullptr);
    x += advance * scaleX;
    before = glyph;
  }
  if (letters.empty()) return {};

  const float bold = height * kFine * kBolder;
  const int reach = static_cast<int>(std::ceil(bold));
  Image img((right - left + 2 * reach + kFine - 1) / kFine,
            (bottom - top + 2 * reach + kFine - 1) / kFine);
  const int wide = img.width * kFine, high = img.height * kFine;
  std::vector<uint8_t> fine(size_t(wide) * high);
  std::vector<uint8_t> shape;
  for (const Letter &l : letters) {
    const int w = l.right - l.left, h = l.bottom - l.top;
    shape.assign(size_t(w) * h, 0);
    stbtt_MakeGlyphBitmap(&font, shape.data(), w, h, w, scaleX, scaleY,
                          l.glyph);
    // Bolder: each of its pixels covers those within `bold` of it.
    for (int dy = -reach; dy <= reach; ++dy)
      for (int dx = -reach; dx <= reach; ++dx) {
        if (dx * dx + dy * dy > bold * bold) continue;
        for (int y = 0; y < h; ++y) {
          uint8_t *to = &fine[size_t(y + l.top - top + reach + dy) * wide +
                              (l.left - left + reach + dx)];
          const uint8_t *from = &shape[size_t(y) * w];
          for (int i = 0; i < w; ++i) to[i] = std::max(to[i], from[i]);
        }
      }
  }
  for (int y = 0; y < img.height; ++y)
    for (int i = 0; i < img.width; ++i) {
      int sum = 0;
      for (int v = 0; v < kFine; ++v)
        for (int u = 0; u < kFine; ++u)
          sum += fine[size_t(y * kFine + v) * wide + i * kFine + u];
      const uint8_t colour[4] = {184, 12, 12,
                                 static_cast<uint8_t>(sum / (kFine * kFine))};
      std::copy_n(colour, 4, img.pixel(i, y));
    }
  return img;
}

void writeGreetings(Image &picture, const std::string &name) {
  // Heights and places are a picture's of 480 lines.
  const float unit = picture.height / 480.f;
  const auto lay = [&picture](const Image &text, int left, int top, Rgba c) {
    for (int y = 0; y < text.height; ++y)
      for (int x = 0; x < text.width; ++x) {
        const int px = left + x, py = top + y;
        if (px < 0 || py < 0 || px >= picture.width || py >= picture.height)
          continue;
        const int a = text.pixel(x, y)[3];
        uint8_t *to = picture.pixel(px, py);
        const uint8_t from[] = {c.r, c.g, c.b};
        for (int i = 0; i < 3; ++i)
          to[i] = static_cast<uint8_t>((from[i] * a + to[i] * (255 - a)) / 255);
      }
  };
  // Smaller if there is no room for it.
  const auto write = [&](const std::string &text, float height, float middle,
                         Rgba colour) {
    const float widest = picture.width * 0.9f;
    Image line = mapLabel(text, height * unit);
    if (line.width > widest)
      line = mapLabel(text, height * unit * widest / float(line.width));
    const int left = (picture.width - line.width) / 2,
              top = static_cast<int>(middle * unit) - line.height / 2;
    for (int i = std::max(1, static_cast<int>(4 * unit)); i > 0; --i)
      lay(line, left + i, top + i, {0, 0, 0, 255});
    lay(line, left, top, colour);
  };
  write("Greetings from", 40, 70, {255, 255, 255, 255});
  write(name, 72, 390, {255, 200, 40, 255});
}

Image raisedIcon(const Image &picture) {
  Image img(picture.width + 2 * kIconEdge, picture.height + 2 * kIconEdge);
  // The shadow: 3 to the right and 4 down, with an edge of two pixels.
  for (int y = 0; y < img.height; ++y)
    for (int x = 0; x < img.width; ++x) {
      int sum = 0;
      for (int v = -1; v <= 1; ++v)
        for (int u = -1; u <= 1; ++u) {
          const int px = x - kIconEdge - 3 + u, py = y - kIconEdge - 4 + v;
          if (px >= 0 && py >= 0 && px < picture.width && py < picture.height)
            sum += picture.pixel(px, py)[3];
        }
      const uint8_t shadow[4] = {15, 25, 25,
                                 static_cast<uint8_t>(sum / 9 * 0.6f)};
      std::copy_n(shadow, 4, img.pixel(x, y));
    }
  lay(img, picture, 0, 0);
  return img;
}

Image pressedIcon(const Image &picture) {
  Image img(picture.width + 2 * kIconEdge, picture.height + 2 * kIconEdge);
  lay(img, picture, 2, 3);
  return img;
}

} // namespace fu
