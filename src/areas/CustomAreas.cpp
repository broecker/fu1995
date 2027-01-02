#include "fu/CustomAreas.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <locale>
#include <map>
#include <memory>
#include <numbers>
#include <sstream>
#include <system_error>

#include <glm/geometric.hpp>

#include "AreaFiles.h"
#include "Stb.h"
#include "fu/FindGame.h"

namespace fs = std::filesystem;

namespace fu::areas {
namespace {

constexpr int kSquares = kTileSamples - 1; // per tile edge
constexpr int kDetailLevels = TerrainOptions{}.lodCount;
constexpr int kMostTiles = 4096; // as a scenery file may have

std::string lower(std::string s) {
  for (char &c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string text(const ConfigValues &values, const char *key) {
  const auto it = values.find(key);
  return it == values.end() ? "" : it->second;
}

std::string required(const ConfigValues &values, const char *key) {
  const std::string value = text(values, key);
  if (value.empty()) throw FormatError(std::string("no ") + key);
  return value;
}

// Exactly `count` numbers with spaces between them, the same in every locale.
std::vector<double> numbers(const ConfigValues &values, const char *key,
                            size_t count) {
  std::istringstream in(required(values, key));
  in.imbue(std::locale::classic());
  std::vector<double> out;
  for (double x; in >> x;) out.push_back(x);
  if (!in.eof() || out.size() != count)
    throw FormatError(std::string(key) + " can't be \"" + text(values, key) +
                      "\"");
  return out;
}

int wholeNumber(const ConfigValues &values, const char *key, int least,
                int most) {
  const double x = numbers(values, key, 1)[0];
  if (x != std::floor(x) || x < least || x > most)
    throw FormatError(std::string(key) + " must be a whole number from " +
                      std::to_string(least) + " to " + std::to_string(most));
  return static_cast<int>(x);
}

// Pixels stb_image has unpacked.
template <class T> struct Pixels {
  std::unique_ptr<T, void (*)(void *)> data{nullptr, stbi_image_free};
  int width = 0, height = 0;
};

void checkPicture(const char *name, bool read, int width, int height,
                  int wantWidth, int wantHeight) {
  if (!read)
    throw FormatError(std::string(name) + ": " + stbi_failure_reason());
  if (width != wantWidth || height != wantHeight)
    throw FormatError(std::string(name) + " is " + std::to_string(width) +
                      " x " + std::to_string(height) + ", not " +
                      std::to_string(wantWidth) + " x " +
                      std::to_string(wantHeight));
}

Pixels<uint16_t> readHeights(const AreaFiles &files, const AreaInfo &a) {
  constexpr const char *kName = "heights.png";
  const Bytes file = files.read(kName);
  if (!stbi_is_16_bit_from_memory(file.data(), static_cast<int>(file.size())))
    throw FormatError(std::string(kName) + " is not a 16-bit picture");
  Pixels<uint16_t> p;
  int channels = 0;
  p.data.reset(stbi_load_16_from_memory(file.data(),
                                        static_cast<int>(file.size()), &p.width,
                                        &p.height, &channels, 1));
  checkPicture(kName, p.data != nullptr, p.width, p.height,
               a.columns * kSquares + 1, a.rows * kSquares + 1);
  return p;
}

Pixels<uint8_t> readPhoto(const AreaFiles &files, const AreaInfo &a) {
  const char *name = files.has("photo.png") ? "photo.png" : "photo.jpg";
  const Bytes file = files.read(name);
  Pixels<uint8_t> p;
  int channels = 0;
  p.data.reset(stbi_load_from_memory(file.data(), static_cast<int>(file.size()),
                                     &p.width, &p.height, &channels, 3));
  checkPicture(name, p.data != nullptr, p.width, p.height,
               a.columns * a.photoPixels, a.rows * a.photoPixels);
  return p;
}

WaterMask readLakes(const AreaFiles &files, const AreaInfo &a) {
  constexpr const char *kName = "water.png";
  constexpr int kPerTile = 128;
  if (!files.has(kName)) return {};
  const Bytes file = files.read(kName);
  Pixels<uint8_t> p;
  int channels = 0;
  p.data.reset(stbi_load_from_memory(file.data(), static_cast<int>(file.size()),
                                     &p.width, &p.height, &channels, 1));
  checkPicture(kName, p.data != nullptr, p.width, p.height,
               a.columns * kPerTile, a.rows * kPerTile);
  WaterMask m{p.width, p.height, TerrainOptions::kGameTileSize / kPerTile, {}};
  const size_t count = size_t(p.width) * size_t(p.height);
  m.water.resize(count);
  for (size_t i = 0; i < count; ++i) m.water[i] = p.data.get()[i] > 127;
  return m;
}

std::shared_ptr<Image> cutTile(const Pixels<uint8_t> &photo, int side,
                               int column, int row) {
  auto tile = std::make_shared<Image>(side, side);
  for (int y = 0; y < side; ++y) {
    const uint8_t *from =
        photo.data.get() +
        (size_t(row * side + y) * photo.width + size_t(column) * side) * 3;
    uint8_t *to = tile->pixel(0, y);
    for (int x = 0; x < side; ++x, from += 3, to += 4) {
      std::copy_n(from, 3, to);
      to[3] = 255;
    }
  }
  return tile;
}

// Half the size, each pixel the average of four.
std::shared_ptr<Image> halved(const Image &img) {
  auto half = std::make_shared<Image>(img.width / 2, img.height / 2);
  for (int y = 0; y < half->height; ++y)
    for (int x = 0; x < half->width; ++x)
      for (int c = 0; c < 4; ++c)
        half->pixel(x, y)[c] = static_cast<uint8_t>(
            (img.pixel(2 * x, 2 * y)[c] + img.pixel(2 * x + 1, 2 * y)[c] +
             img.pixel(2 * x, 2 * y + 1)[c] +
             img.pixel(2 * x + 1, 2 * y + 1)[c] + 2) /
            4);
  return half;
}

// The first of these files that is there, at most `most` pixels wide and high;
// nothing if there is none.
std::optional<Image> readPicture(const AreaInfo &info,
                                 std::initializer_list<const char *> names,
                                 int most) {
  try {
    const AreaFiles files(info.path);
    for (const char *name : names) {
      if (!files.has(name)) continue;
      const Bytes file = files.read(name);
      const int size = static_cast<int>(file.size());
      int width = 0, height = 0, channels = 0;
      // Its size first: a small file can be a huge picture.
      if (!stbi_info_from_memory(file.data(), size, &width, &height, &channels))
        throw FormatError(std::string(name) + ": " + stbi_failure_reason());
      if (width > most || height > most)
        throw FormatError(std::string(name) + " is larger than " +
                          std::to_string(most) + " x " + std::to_string(most));
      const std::unique_ptr<uint8_t, void (*)(void *)> data(
          stbi_load_from_memory(file.data(), size, &width, &height, &channels,
                                4),
          stbi_image_free);
      if (!data)
        throw FormatError(std::string(name) + ": " + stbi_failure_reason());
      Image out(width, height);
      std::copy_n(data.get(), out.rgba.size(), out.rgba.begin());
      return out;
    }
    return std::nullopt;
  } catch (const std::exception &e) {
    throw FormatError(info.path.string() + ": " + e.what());
  }
}

constexpr const char *kTowplaneFile = "towplane.rec";

// Nothing if it has no area.conf: a zip file of something else.
std::optional<AreaInfo> readInfo(const fs::path &path, const std::string &id) {
  const AreaFiles files(path);
  if (!files.has("area.conf")) return std::nullopt;
  const Bytes conf = files.read("area.conf");
  AreaInfo a = parseAreaInfo(parseConfig({conf.begin(), conf.end()}));
  a.path = path;
  a.towplane = files.has(kTowplaneFile);
  a.id = id;
  return a;
}

bool namedAsZip(const fs::path &file) {
  return lower(file.extension().string()) == ".zip";
}

// Every zip file and every folder with an area.conf, and links to them: its id
// and its path. Folder by folder, sorted in each.
std::vector<std::pair<std::string, fs::path>>
candidates(const std::vector<fs::path> &folders) {
  std::vector<std::pair<std::string, fs::path>> out;
  for (const fs::path &folder : folders) {
    const auto before = static_cast<std::ptrdiff_t>(out.size());
    std::error_code error; // no folder: no areas
    for (fs::directory_iterator it(folder, error), end; !error && it != end;
         it.increment(error)) {
      const fs::path &p = it->path();
      std::error_code unreadable;
      const bool link = it->is_symlink(unreadable);
      if (it->is_directory(unreadable)) {
        if (fs::exists(p / "area.conf", unreadable))
          out.emplace_back(p.filename().string(), p);
      } else if (link || it->is_regular_file(unreadable)) {
        if (namedAsZip(p)) // also a link to nothing: reading it says so
          out.emplace_back(p.stem().string(), p);
        else if (link && namedAsZip(fs::canonical(p, unreadable)))
          out.emplace_back(p.filename().string(), p);
      }
    }
    std::sort(out.begin() + before, out.end());
  }
  return out;
}

[[noreturn]] void wrongTowplane(const std::string &why) {
  throw FormatError(std::string(kTowplaneFile) + " " + why);
}

// The tow plane waits for the glider on the ground.
void checkOnGround(const Recording &towplane, const TerrainArea &terrain) {
  const glm::vec3 from = towplane.samples.front().position;
  const glm::vec3 p = gameToArea(terrain, from);
  const float over = from.z - terrain.heightAt(p.x, p.z).value_or(0.f) *
                                  terrain.gameHeightScale();
  if (std::abs(over) > 5.f)
    wrongTowplane("starts " + std::to_string(std::lround(over)) +
                  " m over the ground");
}

} // namespace

std::string AreaInfo::displayName() const {
  return region.empty() ? name : name + ", " + region;
}

AreaInfo parseAreaInfo(const ConfigValues &values) {
  if (text(values, "format") != "1")
    throw FormatError("area.conf is not of format 1");
  AreaInfo a;
  a.name = required(values, "name");
  a.region = text(values, "region");
  a.airport = text(values, "airport");
  a.credit = text(values, "credit");
  a.season = text(values, "season");
  a.photoDate = text(values, "photo.date");
  a.columns = wholeNumber(values, "columns", 1, kMostTiles);
  a.rows = wholeNumber(values, "rows", 1, kMostTiles / a.columns);
  a.photoPixels = wholeNumber(values, "photo.pixels", 32, 2048);
  if (a.photoPixels & (a.photoPixels - 1))
    throw FormatError("photo.pixels must be a power of two");
  a.heightBase = static_cast<float>(numbers(values, "height.base", 1)[0]);
  a.heightStep = static_cast<float>(numbers(values, "height.step", 1)[0]);
  if (!(a.heightStep > 0 && a.heightStep <= 1))
    throw FormatError("height.step must be more than 0 and at most 1");
  if (values.count("airfield")) {
    const auto p = numbers(values, "airfield", 2);
    if (std::abs(p[0]) > 90 || std::abs(p[1]) > 180)
      throw FormatError("airfield must be a latitude and a longitude");
    a.position = glm::dvec2(p[0], p[1]);
  }
  if (values.count("sun")) {
    const auto p = numbers(values, "sun", 2);
    if (!(p[0] >= 0 && p[0] <= 360 && p[1] > 0 && p[1] <= 90))
      throw FormatError("sun must be degrees from north and degrees up");
    a.sun = glm::vec2(p[0], p[1]);
  }
  if (values.count("map.offset")) {
    const auto p = numbers(values, "map.offset", 2);
    if (std::abs(p[0]) > 640 || std::abs(p[1]) > 480)
      throw FormatError("map.offset is larger than the map");
    a.mapOffset = {std::lround(p[0]), std::lround(p[1])};
  }
  // x, y, and a direction, inside the area.
  const auto placed = [&](const char *key) {
    const auto n = numbers(values, key, 4);
    constexpr float kTile = TerrainOptions::kGameTileSize;
    const double length = std::hypot(n[2], n[3]);
    if (n[0] < 0 || n[0] > a.columns * kTile || n[1] > 0 ||
        n[1] < -a.rows * kTile || !(length > 0))
      throw FormatError(std::string(key) +
                        " is outside the area, or has no direction");
    return StartPosition{static_cast<float>(n[0]), static_cast<float>(n[1]),
                         static_cast<float>(n[2] / length),
                         static_cast<float>(n[3] / length)};
  };
  if (values.count("start.taxiway") || values.count("start.runway")) {
    AirfieldInfo field;
    field.elevationFeet = wholeNumber(values, "elevation.feet", -2000, 30000);
    const char *const keys[] = {"start.taxiway", "start.runway"};
    for (size_t i = 0; i < AirfieldInfo::kStarts; ++i)
      field.starts[i] = placed(keys[i]);
    a.airfield = field;
  }
  if (values.count("fbo")) {
    const StartPosition p = placed("fbo");
    a.fbo = {{p.x, p.y}, {p.headingX, p.headingY}, 0.f};
  }
  if (values.count("fbo.height")) {
    if (!a.fbo) throw FormatError("fbo.height without fbo");
    a.fbo->height = static_cast<float>(numbers(values, "fbo.height", 1)[0]);
    if (!(a.fbo->height >= 0 && a.fbo->height <= 100))
      throw FormatError("fbo.height must be from 0 to 100 metres");
  }
  return a;
}

FboPlace fboPlace(const AreaInfo &a) {
  if (a.fbo) return *a.fbo;
  FboPlace p;
  constexpr float kTile = TerrainOptions::kGameTileSize;
  if (!a.airfield) {
    p.position = glm::vec2(a.columns, -a.rows) * (kTile / 2);
    return p;
  }
  // As far from the runway as buildings are, on the taxiway's side of it.
  constexpr float kFromTaxiway = 40, kFromRunway = 100;
  const StartPosition &taxiway = a.airfield->starts[0],
                      &runway = a.airfield->starts[1];
  const glm::vec2 along(runway.headingX, runway.headingY),
      from(taxiway.x - runway.x, taxiway.y - runway.y);
  glm::vec2 away(-along.y, along.x);
  if (glm::dot(from, away) < 0) away = -away;
  const float off = glm::dot(from, away);
  p.position = glm::vec2(taxiway.x, taxiway.y) +
               away * std::max(kFromTaxiway, kFromRunway - off);
  p.position = glm::clamp(p.position, glm::vec2(0.f, -a.rows * kTile),
                          glm::vec2(a.columns * kTile, 0.f));
  p.front = -away;
  return p;
}

std::vector<fs::path> areaFolders(const std::string &named) {
  if (!named.empty()) return {named};
  std::vector<fs::path> out;
  const auto add = [&](const fs::path &folder) {
    std::error_code error; // one that isn't there is no other's equal
    if (std::none_of(out.begin(), out.end(), [&](const fs::path &f) {
          return f == folder || fs::equivalent(f, folder, error);
        }))
      out.push_back(folder);
  };
  std::error_code error;
  if (const fs::path current = fs::current_path(error); !error) add(current);
  for (const fs::path &folder : programFolders()) add(folder);
  if (const auto data = dataFolder()) add(*data / "areas");
  return out;
}

std::vector<AreaInfo> findAreas(const std::vector<fs::path> &folders,
                                std::vector<std::string> *problems) {
  std::vector<AreaInfo> out;
  for (const auto &[id, path] : candidates(folders)) {
    try {
      const auto info = readInfo(path, id);
      if (!info) continue;
      const auto same =
          std::find_if(out.begin(), out.end(), [&](const AreaInfo &a) {
            return lower(a.id) == lower(info->id);
          });
      if (same == out.end()) {
        out.push_back(*info);
        continue;
      }
      std::error_code error; // a link to the one we have is no problem
      if (!fs::equivalent(same->path, path, error))
        throw FormatError("there is another area \"" + id + "\", " +
                          same->path.string());
    } catch (const std::exception &e) {
      if (problems) problems->push_back(path.string() + ": " + e.what());
    }
  }
  std::sort(out.begin(), out.end(), [](const AreaInfo &a, const AreaInfo &b) {
    return a.name < b.name;
  });
  return out;
}

std::optional<AreaInfo> findArea(const std::vector<fs::path> &folders,
                                 const std::string &id) {
  std::string problem; // the first
  for (const auto &[its, path] : candidates(folders))
    if (lower(its) == lower(id)) try {
        if (auto info = readInfo(path, its)) return info;
      } catch (const std::exception &e) {
        if (problem.empty()) problem = path.string() + ": " + e.what();
      }
  if (!problem.empty()) throw FormatError(problem);
  return std::nullopt;
}

std::optional<Image> readMapPicture(const AreaInfo &info) {
  return readPicture(info, {"map.png"}, 64);
}

std::optional<Image> readLoadingPicture(const AreaInfo &info) {
  return readPicture(info, {"loading.png", "loading.jpg"}, 4096);
}

std::string listing(const std::vector<fs::path> &folders,
                    const std::vector<AreaInfo> &areas,
                    const std::vector<std::string> &problems) {
  std::string out = "custom areas are looked for in\n";
  for (const fs::path &folder : folders) out += "  " + folder.string() + "\n";
  out += areas.empty() ? "and there are none\n" : "and these are there\n";
  std::map<std::string, std::vector<std::string>> named;
  for (const AreaInfo &a : areas) {
    std::error_code error;
    const fs::path file = fs::absolute(a.path, error).lexically_normal(),
                   real = fs::canonical(a.path, error);
    out += "  " + a.displayName() + ": " + a.path.string();
    if (!error && real != file) out += " -> " + real.string();
    out += "\n";
    named[a.displayName()].push_back(a.path.string());
  }
  for (const auto &[name, paths] : named) {
    if (paths.size() < 2) continue;
    out += "warning: " + std::to_string(paths.size()) + " areas are called \"" +
           name + "\":";
    for (const std::string &p : paths)
      out += (&p == &paths.front() ? " " : ", ") + p;
    out += "\n";
  }
  for (const std::string &p : problems)
    out += "warning: custom area left out: " + p + "\n";
  return out;
}

std::string describe(const AreaInfo &info) {
  return info.displayName() + ": " + info.path.string() + ", " +
         (info.towplane ? "with" : "without") + " a tow plane (" +
         kTowplaneFile + ")\n  photos and heights: " +
         (info.credit.empty() ? "source not named" : info.credit);
}

std::shared_ptr<const Recording> readTowplane(const AreaInfo &info) {
  if (!info.towplane) return nullptr;
  try {
    auto r = std::make_shared<Recording>(Recording::parse(
        AreaFiles(info.path).read(kTowplaneFile), kTowplaneFile));
    r->name = info.id + "-" + kTowplaneFile;
    if (r->area != Recording::kOtherArea ||
        !r->matches(info.columns, info.rows))
      wrongTowplane("was recorded over other terrain");
    if (isGlider(r->aircraft)) wrongTowplane("is a flight of the glider");
    if (!info.airfield) wrongTowplane("needs start.runway in area.conf");
    r->unwrap();
    constexpr float kNear = 100;
    const StartPosition &runway = info.airfield->starts[1];
    const glm::vec3 from = r->samples.front().position;
    const float away = std::hypot(from.x - runway.x, from.y - runway.y);
    if (away > kNear)
      wrongTowplane("starts " + std::to_string(std::lround(away)) +
                    " m from the runway's start");
    return r;
  } catch (const std::exception &e) {
    throw FormatError(info.path.string() + ": " + e.what());
  }
}

LoadedArea loadArea(const AreaInfo &info) {
  try {
    const AreaFiles files(info.path);
    const auto samples = readHeights(files, info);
    const auto photo = readPhoto(files, info);
    auto area = std::make_shared<TerrainArea>();
    area->name = info.displayName();
    area->columns = info.columns;
    area->rows = info.rows;
    area->tileSize = TerrainOptions::kGameTileSize;
    area->heightUnit = 1.f;
    area->heightStep = 3.f; // one game metre per unit of height
    float highest = -std::numeric_limits<float>::infinity();
    for (int row = 0; row < info.rows; ++row)
      for (int column = 0; column < info.columns; ++column) {
        TileSource tile;
        tile.areaName = info.id;
        tile.index = row * info.columns + column;
        tile.heights.reserve(size_t(kTileSamples) * kTileSamples);
        for (int j = 0; j < kTileSamples; ++j)
          for (int i = 0; i < kTileSamples; ++i) {
            const uint16_t s =
                samples.data.get()[size_t(row * kSquares + j) * samples.width +
                                   column * kSquares + i];
            tile.heights.push_back(info.heightBase + s * info.heightStep);
            highest = std::max(highest, tile.heights.back());
          }
        std::vector<std::shared_ptr<Image>> photos{
            cutTile(photo, info.photoPixels, column, row)};
        while (photos.size() < size_t(kDetailLevels))
          photos.push_back(halved(*photos.back()));
        tile.photo = [&photos](int lod) { return photos[size_t(lod)]; };
        // To the bottom of the largest crack, and a little further.
        area->addTile(tile, kDetailLevels,
                      tileEdgeGap(tile.heights, kDetailLevels) +
                          area->tileSize / 256.f);
      }
    if (info.airfield) {
      area->setAltimeter(*info.airfield);
      const StartPosition &p = info.airfield->starts[1];
      area->airfieldTile =
          std::min(int(-p.y / area->tileSize), info.rows - 1) * info.columns +
          std::min(int(p.x / area->tileSize), info.columns - 1);
    }
    LoadedArea loaded{area, info.airfield,         std::floor(highest), true,
                      {},   readLakes(files, info)};
    loaded.towplane = readTowplane(info);
    if (loaded.towplane) checkOnGround(*loaded.towplane, *area);
    if (info.sun) {
      const glm::vec2 a = *info.sun * (std::numbers::pi_v<float> / 180.f);
      loaded.sunDirection =
          glm::vec3(std::sin(a.x) * std::cos(a.y), std::sin(a.y),
                    -std::cos(a.x) * std::cos(a.y));
    }
    return loaded;
  } catch (const std::exception &e) {
    throw FormatError(info.path.string() + ": " + e.what());
  }
}

} // namespace fu::areas
