#include "fu/FuStrings.h"

#include <algorithm>

namespace fu {

namespace {

constexpr uint8_t kStringType = 1; // RTYPE_STRING

// Code page 437, 0x80..0xff, as Unicode.
constexpr uint16_t kCp437[128] = {
    0x00c7, 0x00fc, 0x00e9, 0x00e2, 0x00e4, 0x00e0, 0x00e5, 0x00e7, 0x00ea,
    0x00eb, 0x00e8, 0x00ef, 0x00ee, 0x00ec, 0x00c4, 0x00c5, 0x00c9, 0x00e6,
    0x00c6, 0x00f4, 0x00f6, 0x00f2, 0x00fb, 0x00f9, 0x00ff, 0x00d6, 0x00dc,
    0x00a2, 0x00a3, 0x00a5, 0x20a7, 0x0192, 0x00e1, 0x00ed, 0x00f3, 0x00fa,
    0x00f1, 0x00d1, 0x00aa, 0x00ba, 0x00bf, 0x2310, 0x00ac, 0x00bd, 0x00bc,
    0x00a1, 0x00ab, 0x00bb, 0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561,
    0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255d, 0x255c, 0x255b,
    0x2510, 0x2514, 0x2534, 0x252c, 0x251c, 0x2500, 0x253c, 0x255e, 0x255f,
    0x255a, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256c, 0x2567, 0x2568,
    0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256b, 0x256a, 0x2518,
    0x250c, 0x2588, 0x2584, 0x258c, 0x2590, 0x2580, 0x03b1, 0x00df, 0x0393,
    0x03c0, 0x03a3, 0x03c3, 0x00b5, 0x03c4, 0x03a6, 0x0398, 0x03a9, 0x03b4,
    0x221e, 0x03c6, 0x03b5, 0x2229, 0x2261, 0x00b1, 0x2265, 0x2264, 0x2320,
    0x2321, 0x00f7, 0x2248, 0x00b0, 0x2219, 0x00b7, 0x221a, 0x207f, 0x00b2,
    0x25a0, 0x00a0,
};

void appendUtf8(std::string &out, uint32_t c) {
  if (c < 0x80) {
    out += static_cast<char>(c);
  } else if (c < 0x800) {
    out += static_cast<char>(0xc0 | c >> 6);
    out += static_cast<char>(0x80 | (c & 0x3f));
  } else {
    out += static_cast<char>(0xe0 | c >> 12);
    out += static_cast<char>(0x80 | (c >> 6 & 0x3f));
    out += static_cast<char>(0x80 | (c & 0x3f));
  }
}

} // namespace

std::string utf8FromCp437(ByteView text) {
  std::string out;
  out.reserve(text.size());
  for (uint8_t b : text) {
    if (b == 0) break;
    appendUtf8(out, b < 0x80 ? b : kCp437[b - 0x80]);
  }
  return out;
}

std::string cp437FromUtf8(const std::string &text) {
  std::string out;
  for (size_t i = 0; i < text.size();) {
    size_t length = 1;
    while (i + length < text.size() && (text[i + length] & 0xc0) == 0x80)
      ++length;
    const std::string letter = text.substr(i, length);
    i += length;
    if (length == 1 && static_cast<unsigned char>(letter[0]) < 0x80) {
      out += letter;
      continue;
    }
    int code = 0x80;
    for (; code < 0x100; ++code) {
      std::string one;
      appendUtf8(one, kCp437[code - 0x80]);
      if (one == letter) break;
    }
    out += code < 0x100 ? static_cast<char>(code) : '?';
  }
  return out;
}

StringLibrary::StringLibrary(ResFile res) : res_(std::move(res)) {
  for (const ResEntry &e : res_.entries())
    if (e.type == kStringType) ids_.push_back(e.id);
  std::sort(ids_.begin(), ids_.end());
}

const std::vector<std::string> &StringLibrary::table(uint16_t id) const {
  if (auto it = cache_.find(id); it != cache_.end()) return it->second;
  const ResEntry *e = res_.find(id);
  if (!e || e->type != kStringType)
    throw FormatError(res_.name() + ": no string table " + std::to_string(id));
  std::vector<std::string> strings;
  for (const Bytes &item : res_.items(*e))
    strings.push_back(utf8FromCp437(item));
  return cache_[id] = std::move(strings);
}

std::string StringLibrary::get(uint16_t id, size_t index) const {
  if (!std::binary_search(ids_.begin(), ids_.end(), id)) return {};
  const auto &t = table(id);
  return index < t.size() ? t[index] : std::string();
}

} // namespace fu
