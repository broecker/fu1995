#include "fu/FuLayout.h"

#include <cmath>
#include <stdexcept>
#include <string>

#include "fu/FuScreens.h"
#include "fu/LgImage.h"

namespace fu {
namespace {

// A layout's resources, counted from its first.
constexpr int kUp = 1, kDown = 2, kPlaces = 3, kActions = 5,
              kChosen = 6; // the maps only
// The aircraft share theirs; only the picture is another.
constexpr uint16_t kAircraftPictures = 0x47e, kAircraftButtons = 0x483;
constexpr uint16_t kLessonMarks = 0x468; // none, a tick, a star

const ResEntry &entry(const ResFile &file, int id) {
  const ResEntry *e = file.find(static_cast<uint16_t>(id));
  if (!e)
    throw std::runtime_error(file.name() + ": no resource " +
                             std::to_string(id));
  return *e;
}

// One of a compound resource, to the resource's end: like the game, this only
// goes by where it starts.
ByteView item(ByteView all, int index) {
  const size_t at = readU32(all, 2 + 4 * size_t(index));
  if (at > all.size()) throw FormatError("an item outside its resource");
  return all.subspan(at);
}

// The buttons' own pictures, in the screen's colours. One that this can't
// read stays empty: the screen's picture has the button too.
std::vector<Image> pictures(const ResFile &file, int id,
                            const Palette &palette) {
  std::vector<Image> out;
  const ResEntry *e = file.find(static_cast<uint16_t>(id));
  if (!e) return out;
  const Bytes all = file.load(*e);
  const int count = readU16(all, 0);
  for (int i = 0; i < count; ++i) {
    try {
      out.push_back(screenBitmap(item(all, i), palette));
    } catch (const FormatError &) {
      out.emplace_back();
    }
  }
  return out;
}

Layout read(const ResFile &file, uint16_t picture, uint16_t buttons) {
  const Bytes screen = file.load(entry(file, picture));
  Layout out;
  out.picture = screenPicture(screen);
  const Palette palette = screenPalette(screen);
  const Bytes places = file.load(entry(file, buttons + kPlaces));
  const size_t count = readU16(places, 0);
  const Bytes actions = file.load(entry(file, buttons + kActions));
  const std::vector<Image> up = pictures(file, buttons + kUp, palette),
                           down = pictures(file, buttons + kDown, palette);
  for (size_t i = 0; i < count; ++i) {
    LayoutButton b;
    const ByteView place = item(places, static_cast<int>(i));
    b.left = readI16(place, 0);
    b.top = readI16(place, 2);
    b.right = readI16(place, 4);
    b.bottom = readI16(place, 6);
    if (i < up.size()) b.up = up[i];
    if (i < down.size()) b.down = down[i];
    const ByteView a = subspan(actions, 4 * i, 4);
    b.action = layoutAction({a[0], a[1], a[2], a[3]});
    out.buttons.push_back(std::move(b));
  }
  return out;
}

} // namespace

LayoutAction layoutAction(const std::array<uint8_t, 4> &b) {
  using Kind = LayoutAction::Kind;
  LayoutAction a;
  switch (b[0]) {
  case 1:
    a.kind = Kind::Open;
    a.value = b[1] | b[2] << 8;
    return a;
  case 2: // picks
    if (b[1] == 0) {
      a.kind = Kind::Area;
      a.value = b[2];
      return a;
    }
    if (b[1] == 1) {
      a.kind = Kind::Lesson;
      a.value = b[2];
      return a;
    }
    if (b[1] == 2) {
      a.kind = Kind::Aircraft;
      // 0x60908: record 1 of the airfield, or record 0.
      a.start = b[3] & 4   ? LayoutAction::Start::Runway
                : b[3] & 8 ? LayoutAction::Start::Taxiway
                           : LayoutAction::Start::Air;
      return a;
    }
    break;
  case 3: // the one that is picked already
    return a;
  case 0xff: // the screen's own (0x73230)
    if (b[1] == 1) {
      a.kind = Kind::Turn;
      a.value = b[2] ? 1 : -1;
      return a;
    }
    break;
  default:
    break;
  }
  a.kind = Kind::Leave;
  return a;
}

ResFile openLayouts(const GameFiles &files) {
  std::string tried;
  std::vector<std::string> paths = files.findAll(kLayoutFile);
  // The pictures have text in them: English first.
  if (const auto path = files.find("ENGPILE", kLayoutFile))
    paths.insert(paths.begin(), *path);
  for (const std::string &path : paths) {
    ResFile file = ResFile::fromBytes(files.read(path), path);
    if (file.find(kAircraftPictures)) return file;
    tried += (tried.empty() ? "" : ", ") + path;
  }
  throw std::runtime_error(tried.empty()
                               ? std::string(kLayoutFile) + " not found"
                               : "no selection screens in " + tried);
}

Layout readLayout(const ResFile &file, uint16_t id) {
  return read(file, id, id);
}

Layout mapLayout(const ResFile &file, int map) {
  const uint16_t id = mapLayoutId(map);
  Layout out = read(file, id, id);
  const Palette palette = screenPalette(file.load(entry(file, id)));
  std::vector<Image> chosen = pictures(file, id + kChosen, palette);
  const Bytes actions = file.load(entry(file, id + kActions));
  for (size_t i = 0; i < out.buttons.size(); ++i) {
    if (i < chosen.size()) out.buttons[i].chosen = std::move(chosen[i]);
    // The game marks the area it is in as picked, and undoes that (0x5716C).
    if (actions[4 * i] == 3)
      out.buttons[i].action =
          layoutAction({2, actions[4 * i + 1], actions[4 * i + 2], 0});
  }
  return out;
}

std::optional<MapPlace> placeOnMap(double latitude, double longitude) {
  constexpr double kDegree = 3.14159265358979323846 / 180;
  if (!(std::abs(latitude) < 85)) return std::nullopt;
  const double north =
      std::log(std::tan((45 + latitude / 2) * kDegree)) / kDegree;
  // x and y, each per degree of longitude, per degree of `north`, and at 0.
  constexpr double kFits[kMapLayouts][2][3] = {
      {{10.8197, -0.3814, 1380.5644}, {-0.2583, -10.7123, 605.2753}},
      {{16.6742, -0.0494, 238.9768}, {0.0736, -15.8952, 1151.0049}}};
  for (int map = 0; map < kMapLayouts; ++map) {
    const auto at = [&](const double(&f)[3]) {
      return static_cast<float>(f[0] * longitude + f[1] * north + f[2]);
    };
    const MapPlace p{map, at(kFits[map][0]), at(kFits[map][1])};
    // Alaska has a map of its own in America's south-west corner.
    const bool alaska = map == 0 && p.x < 190 && p.y > 283;
    if (p.x >= 0 && p.x < 640 && p.y >= 0 && p.y < 480 && !alaska) return p;
  }
  return std::nullopt;
}

LessonMarks lessonMarks(const ResFile &file, uint16_t id) {
  std::vector<Image> all =
      pictures(file, kLessonMarks, screenPalette(file.load(entry(file, id))));
  all.resize(3);
  return {std::move(all[1]), std::move(all[2])};
}

Layout aircraftLayout(const ResFile &file, Aircraft aircraft) {
  return read(
      file, static_cast<uint16_t>(kAircraftPictures + aircraftIndex(aircraft)),
      kAircraftButtons);
}

} // namespace fu
