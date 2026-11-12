#include "fuview/FuMovie.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace fuview {

namespace {

constexpr size_t kHeader = 0x100, kPalette = 0x100, kIndex = 0x400;

// An index entry's fourth byte: the chunk's type in bits 0-2, its flags in
// bits 3-6.
enum Chunk {
  kEnd = 0,
  kVideo = 1,
  kAudio = 2,
  kText = 3,
  kPal = 4,
  kTable = 5
};
constexpr int kVideo4x4 = 0xf;             // a video chunk's flags
constexpr int kColorSet = 0, kHuffman = 1; // a table chunk's flags

// A token: bits 0-16 its parameter, 17-19 its type, 20-23 the bits of the
// stream its code takes (0: look on in a 16-entry table at the parameter).
enum Token {
  kSolid = 0,   // the parameter's two bytes, alternating across the tile
  kTwo = 1,     // two colours, the parameter's bytes; 1 bit a pixel
  kFour = 2,    // 4 colours at the parameter in the colour set; 2 bits
  kEight = 3,   // 8 colours; 3 bits
  kSixteen = 4, // 16 colours; 4 bits
  kSkip = 5,    // leave tiles as they are; 5 more bits say how many
  kRepeat = 6,  // the token before, again (with a mask of its own)
};
constexpr uint32_t kParam = 0x1ffff;
int typeOf(uint32_t token) { return (token >> 17) & 7; }
int bitsOf(uint32_t token) { return (token >> 20) & 15; }

// The token stream: bits from the top of each byte down. Reading past the
// end gives zeros, as the 12-bit look-ahead does at a frame's last token.
class BitReader {
public:
  explicit BitReader(ByteView data) : data_(data) {}
  uint32_t peek(int n) {
    while (count_ < n) {
      acc_ = (acc_ << 8) | (pos_ < data_.size() ? data_[pos_] : 0);
      ++pos_;
      count_ += 8;
    }
    return static_cast<uint32_t>(acc_ >> (count_ - n)) & ((1u << n) - 1);
  }
  void take(int n) { count_ -= n; }

private:
  ByteView data_;
  size_t pos_ = 0;
  uint64_t acc_ = 0;
  int count_ = 0;
};

// The token table, stored as runs: its size in bytes (3 a token), then
// dwords of a 24-bit token and how many times it comes (0xD4xxx expands it).
std::vector<uint32_t> expandTokens(ByteView chunk) {
  if (chunk.size() < 4) throw FormatError("MOVI: short token table");
  const size_t count = readU32(chunk, 0) / 3;
  if (count > (1u << 20)) throw FormatError("MOVI: token table too large");
  std::vector<uint32_t> tokens;
  tokens.reserve(count);
  for (size_t at = 4; tokens.size() < count; at += 4) {
    if (at + 4 > chunk.size()) throw FormatError("MOVI: token table cut off");
    const uint32_t run = readU32(chunk, at);
    tokens.insert(tokens.end(),
                  std::min<size_t>(run >> 24, count - tokens.size()),
                  run & 0xffffff);
  }
  return tokens;
}

struct Decoder {
  int width = 0, height = 0;
  std::vector<uint8_t> pixels;
  std::vector<uint32_t> tokens;
  ByteView colors;

  uint32_t token(size_t i) const {
    if (i >= tokens.size()) throw FormatError("MOVI: token past the table");
    return tokens[i];
  }

  // One frame (0xD517C): a u16 offset to the masks, then the token stream.
  // A row of tiles' tokens is read first (0xD49F4), then drawn (0xD4C6C).
  void frame(ByteView chunk) {
    if (chunk.size() < 2) throw FormatError("MOVI: short frame");
    size_t mask = readU16(chunk, 0);
    if (mask < 2 || mask > chunk.size())
      throw FormatError("MOVI: bad mask offset");
    BitReader bits(chunk.subspan(2));
    const int across = width / 4;
    std::vector<uint32_t> row;
    uint32_t last = 0;
    for (int ty = 0; ty < height / 4; ++ty) {
      row.clear();
      for (int left = across; left > 0;) {
        uint32_t t = token(bits.peek(12));
        if (bitsOf(t) == 0) {
          bits.take(12);
          for (;;) {
            t = token((t & 0xffffff) + bits.peek(4));
            if (bitsOf(t)) break;
            bits.take(4);
          }
        }
        bits.take(bitsOf(t));
        --left;
        if (typeOf(t) == kSkip) {
          // This tile and n more; 31: the rest of the row.
          uint32_t n = bits.peek(5);
          bits.take(5);
          if (n == 31) n = static_cast<uint32_t>(left);
          t = (kSkip << 17) | n;
          left -= static_cast<int>(n);
        } else if (typeOf(t) >= kRepeat) {
          t = last;
        } else {
          t &= 0xffffff;
        }
        row.push_back(last = t);
      }
      int tx = 0;
      for (const uint32_t t : row) {
        if (tx >= across) break;
        if (typeOf(t) == kSkip) {
          tx += static_cast<int>(t & kParam) + 1;
          continue;
        }
        tile(t, tx++, ty, chunk, mask);
      }
    }
  }

  void tile(uint32_t t, int tx, int ty, ByteView chunk, size_t &mask) {
    uint8_t *at = &pixels[static_cast<size_t>(ty) * 4 * width + tx * 4];
    const uint32_t param = t & kParam;
    const int type = typeOf(t);
    if (type == kSolid) {
      for (int y = 0; y < 4; ++y, at += width)
        for (int x = 0; x < 4; ++x)
          at[x] = static_cast<uint8_t>(x & 1 ? param >> 8 : param);
      return;
    }
    // Bits a pixel, and the colours: the parameter's own two, or a run of
    // the colour set. The mask holds the 16 pixels' indices, low bits first.
    const int depth = type; // kTwo..kSixteen: 1..4 bits
    const size_t bytes = static_cast<size_t>(depth) * 2;
    if (mask + bytes > chunk.size()) throw FormatError("MOVI: masks cut off");
    uint64_t m = 0;
    for (size_t i = 0; i < bytes; ++i)
      m |= static_cast<uint64_t>(chunk[mask + i]) << (8 * i);
    mask += bytes;
    uint8_t own[2] = {static_cast<uint8_t>(param),
                      static_cast<uint8_t>(param >> 8)};
    const uint8_t *set = own;
    // The last runs of the colour set are cut short: only what's used counts.
    size_t have = 2;
    if (type != kTwo) {
      if (param >= colors.size())
        throw FormatError("MOVI: colours past the colour set");
      set = colors.data() + param;
      have = colors.size() - param;
    }
    // A first colour of 0 makes index 0 see-through: the tile keeps those
    // pixels from the frame before.
    const bool clear = set[0] == 0;
    const uint32_t each = (1u << depth) - 1;
    for (int y = 0; y < 4; ++y, at += width)
      for (int x = 0; x < 4; ++x, m >>= depth) {
        const uint32_t i = static_cast<uint32_t>(m) & each;
        if (i >= have) throw FormatError("MOVI: colours past the colour set");
        if (i || !clear) at[x] = set[i];
      }
  }
};

} // namespace

Movie decodeMovie(ByteView d) {
  if (d.size() < kIndex || std::memcmp(d.data(), "MOVI", 4) != 0)
    throw FormatError("not a Looking Glass movie");
  Movie movie;
  movie.width = readU16(d, 0x18);
  movie.height = readU16(d, 0x1a);
  movie.seconds = readI32(d, 0x10) / 65536.f;
  const uint32_t entries = readU32(d, 4);
  if (movie.width <= 0 || movie.height <= 0)
    throw FormatError("MOVI: no picture");
  if (movie.width % 4 || movie.height % 4 || movie.width > 4096 ||
      movie.height > 4096 || readU16(d, 0x1c) != 8)
    throw FormatError("MOVI: unsupported picture format");
  if (entries > (d.size() - kIndex) / 8)
    throw FormatError("MOVI: index past the end");
  auto palette = [&](ByteView rgb) {
    for (size_t i = 0; i < 256 && 3 * i + 2 < rgb.size(); ++i)
      movie.palette[i] = {rgb[3 * i], rgb[3 * i + 1], rgb[3 * i + 2], 255};
  };
  palette(d.subspan(kHeader, kPalette * 3));

  Decoder dec;
  dec.width = movie.width;
  dec.height = movie.height;
  dec.pixels.assign(static_cast<size_t>(movie.width) * movie.height, 0);
  for (uint32_t i = 0; i < entries; ++i) {
    const size_t e = kIndex + 8 * i;
    const int type = d[e + 3] & 7, flags = (d[e + 3] >> 3) & 15;
    if (type == kEnd) break;
    const uint32_t from = readU32(d, e + 4);
    const uint32_t to =
        i + 1 < entries ? readU32(d, e + 12) : static_cast<uint32_t>(d.size());
    if (to < from || to > d.size())
      throw FormatError("MOVI: chunks out of order");
    const ByteView chunk = d.subspan(from, to - from);
    switch (type) {
    case kTable:
      if (flags == kColorSet)
        dec.colors = chunk;
      else if (flags == kHuffman)
        dec.tokens = expandTokens(chunk);
      break;
    case kPal:
      if (chunk.size() >= 768) palette(chunk);
      break;
    case kVideo: {
      if (flags != kVideo4x4)
        throw FormatError("MOVI: a picture format other than 4x4");
      dec.frame(chunk);
      MovieFrame f;
      f.time = (readU32(d, e) & 0xffffff) / 65536.f;
      f.image.width = movie.width;
      f.image.height = movie.height;
      f.image.pixels = dec.pixels;
      movie.frames.push_back(std::move(f));
      break;
    }
    default: // sound, text
      break;
    }
  }
  if (movie.frames.empty()) throw FormatError("MOVI: no picture");
  return movie;
}

BriefingLibrary::BriefingLibrary(ResFile res) : res_(std::move(res)) {}

bool BriefingLibrary::has(int lesson) const {
  return lesson >= 0 && lesson < kLessons &&
         res_.find(static_cast<uint16_t>(kFirst + lesson));
}

Movie BriefingLibrary::briefing(int lesson) const {
  const ResEntry *e = lesson >= 0 && lesson < kLessons
                          ? res_.find(static_cast<uint16_t>(kFirst + lesson))
                          : nullptr;
  if (!e)
    throw FormatError(res_.name() + ": no briefing for lesson " +
                      std::to_string(lesson));
  return decodeMovie(res_.load(*e));
}

// u16s up to a 0x20, which every list ends with.
std::vector<int> BriefingLibrary::pageStarts(int lesson) const {
  std::vector<int> starts;
  const ResEntry *e =
      lesson >= 0 && lesson < kLessons
          ? res_.find(static_cast<uint16_t>(kFirstPages + lesson))
          : nullptr;
  if (!e) return starts;
  const Bytes b = res_.load(*e);
  for (size_t at = 0; at + 2 <= b.size(); at += 2) {
    const int frame = readU16(b, at);
    if (frame == 0x20) break;
    starts.push_back(frame);
  }
  return starts;
}

} // namespace fuview
