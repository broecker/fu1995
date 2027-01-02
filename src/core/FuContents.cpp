#include "fu/FuContents.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "fu/FuModel.h"
#include "fu/FuScreens.h"
#include "fu/FuStrings.h"
#include "fu/FuTerrain.h"
#include "fu/LgFont.h"
#include "fu/Logbook.h"

namespace fu {
namespace {

// ResEntry::type
constexpr uint8_t kString = 1, kImage = 2, kFont = 3, kVoc = 7, kMovie = 17,
                  kRect = 18, kTexture = 53;
constexpr size_t kScreenHeader = 28, kRectSize = 8;

std::string upperBase(const std::string &path) {
  const auto slash = path.find_last_of("/\\");
  std::string s = slash == std::string::npos ? path : path.substr(slash + 1);
  for (char &c : s)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

bool startsWith(ByteView data, std::string_view what) {
  return data.size() >= what.size() &&
         std::memcmp(data.data(), what.data(), what.size()) == 0;
}

// Letters, line ends and what DOS has for the accents; no zeros.
bool looksLikeText(ByteView data) {
  size_t plain = 0;
  for (const uint8_t c : data) {
    if (c == 0) return false;
    plain += (c >= 32 && c < 127) || c == '\n' || c == '\r' || c == '\t';
  }
  return !data.empty() && plain * 100 >= data.size() * 90;
}

std::string sizeNote(int w, int h) {
  return std::to_string(w) + " x " + std::to_string(h);
}

// An item of a compound resource, to the resource's end (as FuLayout.cpp).
ByteView itemOf(ByteView all, int item) {
  if (item < 0 || item >= readU16(all, 0))
    throw FormatError("no item " + std::to_string(item));
  const size_t at = readU32(all, 2 + 4 * size_t(item));
  return subspan(all, at, all.size() - std::min(at, all.size()));
}

// The items' true ends, for the ones with no length of their own.
ByteView itemOnly(ByteView all, int item) {
  const ByteView rest = itemOf(all, item);
  const size_t from = readU32(all, 2 + 4 * size_t(item)),
               to = readU32(all, 6 + 4 * size_t(item));
  if (to < from) throw FormatError("items out of order");
  return subspan(rest, 0, to - from);
}

Palette grays() {
  Palette p;
  for (int i = 0; i < 256; ++i) {
    const auto v = static_cast<uint8_t>(i);
    p[size_t(i)] = {v, v, v, 255};
  }
  return p;
}

Image swatches(const Palette &palette) {
  constexpr int kCell = 16;
  Image out(16 * kCell, 16 * kCell);
  for (int y = 0; y < out.height; ++y)
    for (int x = 0; x < out.width; ++x) {
      const Rgba c = palette[size_t(y / kCell * 16 + x / kCell)];
      uint8_t *p = out.pixel(x, y);
      p[0] = c.r, p[1] = c.g, p[2] = c.b, p[3] = 255;
    }
  return out;
}

// The header and the pixels, which the scenery files keep apart.
IndexedImage splitBitmap(ByteView all) {
  const ByteView head = itemOnly(all, 0), pixels = itemOnly(all, 1);
  Bytes whole(head.begin(), head.end());
  whole.insert(whole.end(), pixels.begin(), pixels.end());
  return decodeLgBitmap(whole);
}

// LAYRES.RES: words and where they go, as shares of something, until a -1.
std::vector<std::string> captions(ByteView all) {
  std::vector<std::string> out;
  for (size_t at = 2; readI32(all, at) != -1;) {
    const float x = readI32(all, at) / 65536.f,
                y = readI32(all, at + 4) / 65536.f;
    at += 8;
    const std::string word = utf8FromCp437(all.subspan(at));
    while (subspan(all, at, 1)[0]) ++at;
    ++at;
    char line[80];
    std::snprintf(line, sizeof line, "%5.3f, %5.3f  %.48s", x, y, word.c_str());
    out.push_back(line);
  }
  return out;
}

int sideOf(size_t pixels) {
  for (int side = 1; side <= 256; side *= 2)
    if (size_t(side) * size_t(side) == pixels) return side;
  return 0;
}

} // namespace

FileInfo fileInfo(const std::string &path, ByteView head) {
  const std::string name = upperBase(path);
  const auto dot = name.rfind('.');
  const std::string ext = dot == std::string::npos ? "" : name.substr(dot + 1);
  const auto known = [](const char *what) {
    return FileInfo{FileKind::Known, what};
  };
  if (ResFile::hasSignature(head)) return {FileKind::Resources, "resources"};
  if (startsWith(head, "Creative Voice File"))
    return {FileKind::Sound, "sound"};
  if (startsWith(head, "MZ")) return known("program");
  if (startsWith(head, "RIFF")) return known("Windows sound data");
  if (startsWith(head, "SZDD")) return known("packed installer file");
  if (name.starts_with("DEMO.") || name.starts_with("TOWPLANE.") ||
      name.starts_with("SUPER.") || name == "PLANE.TOW" || ext == "REC" ||
      (name.starts_with("REC") && name.size() > 4 && name[4] == '.'))
    return {FileKind::Recording, "flight recording"};
  if (name.starts_with("HOOP") && ext == "DAT")
    return {FileKind::HoopCourse, "hoop course"};
  if (name.starts_with("FBOREC") && ext == "RAW")
    return {FileKind::Numbers, "recorded walk in an FBO"};
  if (name.starts_with("PILOT") && ext == "LOG")
    return {FileKind::PilotLog, "pilot's log"};
  if (ext == "DIG") return known("DOS sound driver");
  if (ext == "BMP") return known("Windows bitmap");
  if (ext == "ICO") return known("icon");
  if (ext == "HLP") return known("Windows help");
  if (ext == "ADV") return {FileKind::Text, "joystick settings"};
  if (name.starts_with("SETUP.") || name.starts_with("_SETUP.") ||
      name.starts_with("_INST32I."))
    return known("installer");
  if (looksLikeText(head)) return {FileKind::Text, "text"};
  return {};
}

const char *contentKindName(ContentKind kind) {
  static constexpr const char *kNames[kContentKinds] = {
      "picture", "palette",  "font",   "sound",       "movie", "text",
      "places",  "3D model", "lesson", "FBO's scene", "table", "?"};
  return kNames[static_cast<size_t>(kind)];
}

ResourceContents::ResourceContents(ResFile file)
    : file_(std::move(file)), base_(upperBase(file_.name())) {
  for (const ResEntry &e : file_.entries()) {
    Content c;
    c.id = e.id;
    c.bytes = e.size;
    contents_.push_back(c);
  }
  std::stable_sort(
      contents_.begin(), contents_.end(),
      [](const Content &a, const Content &b) { return a.id < b.id; });
  details_.resize(contents_.size());
  for (size_t i = 0; i < contents_.size(); ++i) {
    try {
      classify(i);
    } catch (const FormatError &e) {
      contents_[i].kind = ContentKind::Unknown;
      contents_[i].note = e.what();
      details_[i] = {};
    }
  }
  matchPalettes();
}

Bytes ResourceContents::load(size_t at) const {
  if (at >= contents_.size()) throw FormatError("no such resource");
  const ResEntry *e = file_.find(contents_[at].id);
  if (!e) throw FormatError("no such resource");
  return file_.load(*e);
}

void ResourceContents::classify(size_t at) {
  Content &c = contents_[at];
  Detail &d = details_[at];
  const ResEntry &e = *file_.find(c.id);
  const auto picture = [&](Form form, ByteView bitmap) {
    c.kind = ContentKind::Picture;
    c.note = sizeNote(readI16(bitmap, 8), readI16(bitmap, 10));
    d.form = form;
  };

  if (e.type == kMovie && !e.compressed()) { // big: only its header
    const ByteView head = file_.raw(e);
    if (readU16(head, 0x18) == 0) {
      c.kind = ContentKind::Sound;
      c.empty = readU32(head, 0x0c) == 0; // the size of its data
      if (c.empty) c.note = "empty: not recorded";
    } else {
      c.kind = ContentKind::Movie;
      c.note = sizeNote(readU16(head, 0x18), readU16(head, 0x1a));
    }
    return;
  }
  const Bytes all = load(at);
  if (e.compound()) {
    c.items = readU16(all, 0);
    if (c.items == 0) {
      c.kind = ContentKind::Table;
      c.note = "empty";
      c.empty = true;
      return;
    }
  }
  const bool scenery = base_.starts_with("CAT") && base_.ends_with(".RES");
  const bool models = base_ == "MODELRES.RES";
  if (e.type == kString && e.compound()) {
    c.kind = ContentKind::Strings;
  } else if (e.type == kFont) {
    const LgFont font = decodeFont(all);
    c.kind = ContentKind::Font;
    c.note = std::to_string(font.height) + " pixels high";
  } else if (e.type == kVoc) {
    c.kind = ContentKind::Sound;
  } else if (e.type == kRect && e.compound()) {
    c.kind = ContentKind::Rectangles;
  } else if (e.type == kImage && e.compound()) {
    const ByteView first = itemOf(all, 0);
    picture(Form::Screen, first);
    d.ownPalette = readU32(first, 24) != 0;
  } else if (models && c.id >= ModelLibrary::kFirstModel &&
             c.id <= ModelLibrary::kLastModel) {
    c.kind = ContentKind::Model;
  } else if (scenery && e.type == kTexture) {
    const int side = sideOf(all.size());
    if (!side) throw FormatError("not a square texture");
    c.kind = ContentKind::Picture;
    c.note = sizeNote(side, side);
    d.form = Form::Bare;
  } else if (scenery && e.compound() && c.items == 2) {
    picture(Form::Split, itemOnly(all, 0));
    c.items = 1;
    // A tile's heights, or indices like any picture's.
    const int part = (c.id - Scenery::kFirstTile) % int(Scenery::kTileStride);
    d.gray = c.id >= Scenery::kFirstTile && part >= 1 && part <= Scenery::kLods;
    if (d.gray) c.note += " heights";
  } else if (!e.compound() && isLgBitmap(all)) {
    picture(Form::Plain, all);
  } else if (all.size() == 768 && !e.compound()) {
    c.kind = ContentKind::Palette;
    c.note = "256 colours";
  } else if (base_ == "LESSRES.RES") {
    c.kind = ContentKind::Lesson;
  } else if (base_.starts_with("FBO") && c.id == 0x14) {
    c.kind = ContentKind::Room;
  } else if (all.size() == 32768 && !e.compound()) {
    c.kind = ContentKind::Table;
    c.note = "a colour for each 15-bit one";
  } else if (base_ == "FONTRES.RES") {
    c.kind = ContentKind::Font;
    c.items = int(decodeStrokeFont(all).size());
    c.note = "letters of lines";
    d.form = Form::Strokes;
  } else if (base_ == "LAYRES.RES") {
    c.kind = ContentKind::Strings;
    c.items = int(captions(all).size());
    c.note = "a caption, with places";
  } else if (scenery || models || base_ == "GRSCHOOL.RES" ||
             base_ == "JELLO.RES" || base_ == "PANEL4.RES") {
    c.kind = ContentKind::Table;
  } else if (all.size() == 1) {
    c.kind = ContentKind::Table;
    c.note = "a marker";
  }
}

// The files keep pictures and palettes apart in several ways: as many palettes
// after the pictures as there are of those, each its own (models, cockpits,
// panoramas); one before them; or one after them all (the FBO's rooms).
void ResourceContents::matchPalettes() {
  const auto needs = [&](size_t i) {
    return contents_[i].kind == ContentKind::Font ||
           (contents_[i].kind == ContentKind::Picture &&
            !details_[i].ownPalette && !details_[i].gray);
  };
  const auto has = [&](size_t i) {
    return contents_[i].kind == ContentKind::Palette || details_[i].ownPalette;
  };
  int last = -1;
  for (size_t i = 0; i < contents_.size(); ++i) {
    if (has(i)) last = int(i);
    if (needs(i)) details_[i].palette = last;
  }
  const auto runEnd = [&](size_t from, auto &&belongs) {
    size_t i = from;
    while (i < contents_.size() && belongs(i)) ++i;
    return i;
  };
  for (size_t i = 0; i < contents_.size();) {
    const auto plain = [&](size_t k) {
      return details_[k].form == Form::Plain;
    };
    const size_t end = runEnd(i, plain);
    if (end == i) {
      ++i;
      continue;
    }
    const auto isPalette = [&](size_t k) {
      return contents_[k].kind == ContentKind::Palette;
    };
    const size_t pictures = end - i, after = runEnd(end, isPalette) - end;
    size_t before = 0;
    while (before < i && isPalette(i - before - 1)) ++before;
    // The title's (FuScreens.h) comes before it, though one follows as well.
    if (after == pictures &&
        contents_[i].id != static_cast<uint16_t>(FirstScreen::Title))
      before = 0;
    else if (before + after != pictures) // as SCRNRES.RES's 0x124 to 0x127
      before = pictures;
    for (size_t k = i + before; k < end; ++k)
      details_[k].palette = int(end + (k - i - before));
    i = end;
  }
  const auto next = [&](size_t i) {
    while (i < contents_.size() && !has(i)) ++i;
    return i < contents_.size() ? int(i) : -1;
  };
  for (size_t i = 0; i < contents_.size(); ++i)
    if (needs(i) && details_[i].palette < 0) details_[i].palette = next(i);
}

Palette ResourceContents::paletteOf(size_t at) const {
  const int from = details_[at].ownPalette ? int(at) : details_[at].palette;
  if (from < 0) return grays();
  const Bytes all = load(size_t(from));
  return contents_[size_t(from)].kind == ContentKind::Palette
             ? decodePalette(all)
             : colourTable(all, readU32(itemOf(all, 0), 24));
}

// Of several pictures in a resource each can bring its own; one without has
// that of the one before, if they are stored the same way (JELLO.RES: faces, and
// after them names in the room's colours).
Palette ResourceContents::paletteOf(ByteView all, size_t at, int item) const {
  if (details_[at].form == Form::Screen) {
    const uint8_t form = subspan(itemOf(all, item), 0, kScreenHeader)[4];
    for (int i = item; i >= 0; --i) {
      const ByteView at = subspan(itemOf(all, i), 0, kScreenHeader);
      const size_t own = readU32(at, 24);
      if (own && at[4] == form) return colourTable(all, own);
    }
  }
  return paletteOf(at);
}

Image ResourceContents::picture(size_t at, int item) const {
  const Bytes all = load(at);
  switch (contents_[at].kind) {
  case ContentKind::Palette:
    return swatches(decodePalette(all));
  case ContentKind::Font:
    if (details_[at].form == Form::Strokes)
      return strokeSheet(decodeStrokeFont(all));
    return fontSheet(decodeFont(all), paletteOf(at));
  case ContentKind::Picture:
    break;
  default:
    throw FormatError("not a picture");
  }
  const Palette palette = paletteOf(all, at, item);
  switch (details_[at].form) {
  case Form::Screen:
    return screenBitmap(itemOf(all, item), palette);
  case Form::Split:
    return toRgba(splitBitmap(all), palette);
  case Form::Bare: {
    const int side = sideOf(all.size());
    return toRgba({side, side, all}, palette);
  }
  default:
    return toRgba(decodeLgBitmap(all), palette);
  }
}

std::shared_ptr<const Sound> ResourceContents::sound(size_t at) const {
  const Bytes all = load(at);
  if (contents_[at].kind != ContentKind::Sound)
    throw FormatError("not a sound");
  return std::make_shared<const Sound>(
      startsWith(all, "MOVI") ? decodeMovi(all) : decodeVoc(all));
}

Movie ResourceContents::movie(size_t at) const {
  if (at < contents_.size() && contents_[at].kind != ContentKind::Movie)
    throw FormatError("not a movie");
  return decodeMovie(load(at));
}

std::vector<std::string> ResourceContents::text(size_t at, size_t limit) const {
  const Bytes all = load(at);
  std::vector<std::string> out;
  if (contents_[at].kind == ContentKind::Strings && base_ == "LAYRES.RES") {
    out = captions(all);
  } else if (contents_[at].kind == ContentKind::Strings) {
    for (int i = 0; i < contents_[at].items; ++i)
      out.push_back(utf8FromCp437(itemOnly(all, i)));
  } else if (contents_[at].kind == ContentKind::Rectangles) {
    for (int i = 0; i < contents_[at].items; ++i) {
      const ByteView r = subspan(itemOf(all, i), 0, kRectSize);
      char line[64];
      std::snprintf(line, sizeof line, "%4d, %4d to %4d, %4d", readI16(r, 0),
                    readI16(r, 2), readI16(r, 4), readI16(r, 6));
      out.push_back(line);
    }
  } else {
    out = hexDump(all, limit);
  }
  return out;
}

std::vector<std::string> hexDump(ByteView data, size_t limit) {
  std::vector<std::string> out;
  for (size_t at = 0; at < std::min(data.size(), limit); at += 16) {
    char head[32];
    std::snprintf(head, sizeof head, "%06zx ", at);
    std::string line = head, letters;
    for (size_t i = at; i < at + 16; ++i) {
      char byte[16] = "   ";
      if (i < data.size()) {
        std::snprintf(byte, sizeof byte, " %02x", data[i]);
        letters += data[i] >= 32 && data[i] < 127 ? char(data[i]) : '.';
      }
      line += byte;
    }
    out.push_back(line + "  " + letters);
  }
  return out;
}

std::vector<std::string> textLines(ByteView data) {
  std::vector<std::string> out;
  size_t from = 0;
  for (size_t i = 0; i <= data.size(); ++i) {
    // 0x1a: DOS's end of a text.
    const bool end = i == data.size() || data[i] == 0x1a;
    if (!end && data[i] != '\n') continue;
    size_t to = i;
    if (to > from && data[to - 1] == '\r') --to;
    if (!end || to > from)
      out.push_back(utf8FromCp437(data.subspan(from, to - from)));
    if (end) break;
    from = i + 1;
  }
  return out;
}

std::vector<std::string> fileText(const std::string &path, ByteView data) {
  const FileInfo info =
      fileInfo(path, data.first(std::min<size_t>(data.size(), 512)));
  if (info.kind == FileKind::Text) return textLines(data);
  if (info.kind == FileKind::PilotLog) {
    std::vector<std::string> out;
    for (const LogEntry &e : gameLogbook(data)) {
      char line[80];
      std::snprintf(line, sizeof line, "%-10s  %-8s %-6s %-9s %4d min  ",
                    e.date.c_str(), e.aircraft.c_str(), e.ident.c_str(),
                    e.airport.c_str(), e.minutes);
      out.push_back(line + e.remarks);
    }
    return out;
  }
  constexpr size_t kStep = 23;
  if (!upperBase(path).starts_with("FBOREC") || data.size() % kStep)
    return hexDump(data);
  std::vector<std::string> out{"  time      x      y      z  heading"};
  for (size_t at = 0; at < data.size(); at += kStep) {
    char line[80];
    std::snprintf(line, sizeof line, "%6d %6.2f %6.2f %6.2f  %6.1f",
                  readI32(data, at + 1), readI32(data, at + 5) / 65536.,
                  readI32(data, at + 9) / 65536.,
                  readI32(data, at + 13) / 65536.,
                  readU16(data, at + 21) * 360. / 65536.);
    out.push_back(line);
  }
  return out;
}

} // namespace fu
