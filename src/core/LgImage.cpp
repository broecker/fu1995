#include "fuview/LgImage.h"

#include <algorithm>

namespace fu93::fuview {

namespace {
constexpr uint8_t kBitmapFlat8 = 2;
constexpr size_t kBitmapHeader = 16;
} // namespace

bool isLgBitmap(ByteView d) {
    return d.size() >= kBitmapHeader && readU32(d, 0) == 0 && d[4] == kBitmapFlat8;
}

IndexedImage decodeLgBitmap(ByteView d) {
    if (!isLgBitmap(d)) throw FormatError("not an 8-bit LG bitmap");
    const int w = readI16(d, 8), h = readI16(d, 10);
    const int row = readU16(d, 12);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || row < w) throw FormatError("bad bitmap dimensions");
    ByteView px = subspan(d, kBitmapHeader, static_cast<size_t>(row) * (h - 1) + w);
    IndexedImage img;
    img.width = w;
    img.height = h;
    img.pixels.resize(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y)
        std::copy_n(px.begin() + static_cast<std::ptrdiff_t>(y) * row, w, img.pixels.begin() + static_cast<std::ptrdiff_t>(y) * w);
    return img;
}

Palette decodePalette(ByteView d) {
    if (d.size() != 768) throw FormatError("palette must be 768 bytes");
    Palette p;
    for (size_t i = 0; i < 256; ++i) p[i] = {d[3 * i], d[3 * i + 1], d[3 * i + 2], 255};
    return p;
}

Image toRgba(const IndexedImage &img, const Palette &palette) {
    Image out(img.width, img.height);
    for (size_t i = 0; i < img.pixels.size(); ++i) {
        const Rgba &c = palette[img.pixels[i]];
        out.rgba[i * 4 + 0] = c.r;
        out.rgba[i * 4 + 1] = c.g;
        out.rgba[i * 4 + 2] = c.b;
        out.rgba[i * 4 + 3] = 255;
    }
    return out;
}

Rgba averageColor(const Image &img) {
    uint64_t r = 0, g = 0, b = 0;
    const size_t n = static_cast<size_t>(img.width) * img.height;
    if (n == 0) return {};
    for (size_t i = 0; i < n; ++i) {
        r += img.rgba[i * 4];
        g += img.rgba[i * 4 + 1];
        b += img.rgba[i * 4 + 2];
    }
    return {static_cast<uint8_t>(r / n), static_cast<uint8_t>(g / n), static_cast<uint8_t>(b / n), 255};
}

} // namespace fu93::fuview
