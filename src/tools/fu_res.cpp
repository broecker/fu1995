// fu_res: inspect and extract Looking Glass resource files, and export Flight
// Unlimited's models and terrain.
//
//   fu_res scan DIR                 survey every file: size, kind, resources
//   fu_res list FILE.RES...         list resources (id, flags, type, sizes)
//   fu_res extract FILE.RES OUT     write every resource / sub-item as .bin
//   fu_res iso-list IMAGE.ISO       list the files on a CD image
//   fu_res iso-extract IMAGE OUT    copy every file from a CD image to OUT
//
// DATA below is the game: the CD image or a folder with the CD's files.
//   fu_res models DATA              list the 3D models
//   fu_res export-models DATA OUT [MODEL...]
//                                   OBJ (+MTL, PNG textures) and PLY per
//                                   model; default: the five aircraft
//   fu_res areas DATA               list the scenery areas
//   fu_res export-tiles DATA AREA OUT [TILE...]
//                                   terrain tiles as OBJ (+MTL, PNG) and PLY
//   fu_res export-area DATA AREA OUT [LOD]
//                                   a whole area as one OBJ (+MTL, PNG per
//                                   tile) and PLY
//   fu_res recordings DATA          list the flight recordings (RECORD/*,
//                                   GENPILE/HOOP*.REC, GENPILE/SUPER.n)
//   fu_res export-track DATA FILE OUT.csv
//                                   one recording's samples as CSV
//   fu_res lessons DATA [LESSON]    the lessons' scripts (LESSRES.RES), with
//                                   the lines they say
//   fu_res briefing DATA LESSON OUT [eng|frn|ger]
//                                   a lesson's briefing (GRSCHOOL.RES), one
//                                   PNG a step, into the folder OUT
//   fu_res check DATA               reads everything in every file, and says
//                                   what it is and what can't be read
//   fu_res pictures DATA FILE OUT   every picture, palette and font of a
//                                   resource file (ENGPILE/PANEL4.RES) as PNG

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "fu/FuBriefing.h"
#include "fu/FuContents.h"
#include "fu/FuHoops.h"
#include "fu/FuInstructor.h"
#include "fu/FuLessons.h"
#include "fu/FuModel.h"
#include "fu/FuRecording.h"
#include "fu/FuSound.h"
#include "fu/FuStrings.h"
#include "fu/FuTerrain.h"
#include "fu/GameData.h"
#include "fu/IsoImage.h"
#include "fu/MeshIO.h"
#include "fu/ResFile.h"

namespace fs = std::filesystem;

namespace fu {
namespace {

std::string identify(ByteView head, uintmax_t size) {
  auto starts = [&](const char *magic) {
    size_t n = std::strlen(magic);
    return head.size() >= n && std::memcmp(head.data(), magic, n) == 0;
  };
  if (ResFile::hasSignature(head)) return "LG resource file";
  if (starts("MZ")) return "DOS/Windows executable";
  if (starts("Creative Voice File")) return "VOC sound";
  if (starts("RIFF")) return "RIFF (WAV/AVI)";
  if (starts("FORM")) return "IFF";
  if (starts("\x89PNG")) return "PNG";
  if (starts("GIF8")) return "GIF";
  if (starts("BM")) return "BMP?";
  if (head.size() >= 1 && head[0] == 0x0A && size > 128) return "PCX?";
  if (starts("MThd")) return "MIDI";
  size_t printable = 0;
  for (uint8_t c : head)
    printable += (c >= 32 && c < 127) || c == '\n' || c == '\r' || c == '\t';
  if (!head.empty() && printable * 100 / head.size() > 95) return "text";
  return "unknown binary";
}

int cmdList(const std::string &path) {
  ResFile rf = ResFile::open(path);
  std::printf("%s: %zu resources, comment: \"%s\"\n", path.c_str(),
              rf.entries().size(), rf.comment().c_str());
  for (const auto &e : rf.entries()) {
    std::printf("  id=0x%04x %c%c type=%-10s size=%8u disk=%8u", e.id,
                e.compound() ? 'C' : '-', e.compressed() ? 'Z' : '-',
                resTypeName(e.type).c_str(), e.size, e.diskSize);
    if (e.compound()) std::printf(" items=%zu", rf.itemCount(e));
    std::printf("\n");
  }
  return 0;
}

int cmdExtract(const std::string &path, const std::string &outDir) {
  ResFile rf = ResFile::open(path);
  fs::create_directories(outDir);
  size_t count = 0, failed = 0;
  for (const auto &e : rf.entries()) {
    char base[64];
    std::snprintf(base, sizeof base, "%04x_%s", e.id,
                  resTypeName(e.type).c_str());
    try {
      auto items = rf.items(e);
      for (size_t i = 0; i < items.size(); ++i) {
        char name[96];
        if (e.compound())
          std::snprintf(name, sizeof name, "%s_%03zu.bin", base, i);
        else
          std::snprintf(name, sizeof name, "%s.bin", base);
        writeFile((fs::path(outDir) / name).string(), items[i]);
        ++count;
      }
    } catch (const std::exception &ex) {
      std::fprintf(stderr, "  id=0x%04x: %s\n", e.id, ex.what());
      ++failed;
    }
  }
  std::printf("extracted %zu items from %zu resources to %s%s\n", count,
              rf.entries().size(), outDir.c_str(),
              failed ? " (some failed, see above)" : "");
  return failed ? 1 : 0;
}

int cmdScan(const std::string &dir) {
  std::map<std::string, std::pair<int, uintmax_t>> totals;
  std::vector<fs::path> files;
  for (const auto &de : fs::recursive_directory_iterator(dir))
    if (de.is_regular_file()) files.push_back(de.path());
  std::sort(files.begin(), files.end());
  for (const auto &p : files) {
    const uintmax_t size = fs::file_size(p);
    Bytes head(std::min<uintmax_t>(size, 512));
    {
      std::FILE *f = std::fopen(p.string().c_str(), "rb");
      if (f) {
        head.resize(std::fread(head.data(), 1, head.size(), f));
        std::fclose(f);
      }
    }
    std::string kind = identify(head, size);
    std::printf("%10ju  %-24s %s\n", size, kind.c_str(),
                fs::relative(p, dir).string().c_str());
    auto &t = totals[kind];
    t.first++;
    t.second += size;
    if (kind == "LG resource file") {
      try {
        ResFile rf = ResFile::open(p.string());
        std::map<std::string, int> types;
        for (const auto &e : rf.entries()) types[resTypeName(e.type)]++;
        std::printf("            %zu resources:", rf.entries().size());
        for (const auto &[name, n] : types)
          std::printf(" %s=%d", name.c_str(), n);
        if (!rf.comment().empty())
          std::printf("  \"%s\"", rf.comment().c_str());
        std::printf("\n");
      } catch (const std::exception &ex) {
        std::printf("            (unreadable: %s)\n", ex.what());
      }
    }
  }
  std::printf("\nsummary:\n");
  for (const auto &[kind, t] : totals)
    std::printf("  %-24s %4d files %12ju bytes\n", kind.c_str(), t.first,
                t.second);
  return 0;
}

int cmdIsoList(const std::string &path) {
  IsoImage iso(path);
  uintmax_t total = 0;
  size_t files = 0;
  std::printf("%s: volume \"%s\"\n", path.c_str(), iso.volumeId().c_str());
  for (const auto &e : iso.entries()) {
    if (e.directory) {
      std::printf("%10s  %s/\n", "<dir>", e.path.c_str());
    } else {
      std::printf("%10u  %s\n", e.size, e.path.c_str());
      total += e.size;
      ++files;
    }
  }
  std::printf("%zu files, %ju bytes\n", files, total);
  return 0;
}

int cmdIsoExtract(const std::string &path, const std::string &outDir) {
  IsoImage iso(path);
  size_t files = 0;
  iso.extractAll(outDir, [&](const IsoEntry &) { ++files; });
  std::printf("extracted %zu files from \"%s\" to %s\n", files,
              iso.volumeId().c_str(), outDir.c_str());
  return 0;
}

std::string safeName(const std::string &s) {
  std::string out;
  for (char c : s)
    out.push_back(std::isalnum(static_cast<unsigned char>(c)) ? c : '_');
  return out.empty() ? "model" : out;
}

void exportMesh(const Mesh &mesh, const fs::path &base) {
  writeObj(mesh, base.string() + ".obj");
  writePly(mesh, base.string() + ".ply");
  std::printf(
      "  %-28s %6zu triangles %5zu lines %2zu materials -> %s.{obj,ply}\n",
      mesh.name.c_str(), mesh.triangles.size(), mesh.lines.size(),
      mesh.materials.size(), base.string().c_str());
}

int cmdModels(const std::string &data) {
  GameFiles files(data);
  ModelLibrary lib(files.openRes("MODELRES.RES"));
  std::printf("%zu models (%zu colours in the shared colour table)\n",
              lib.models().size(), lib.colorTable().size());
  for (const auto &m : lib.models()) {
    std::printf("  0x%04x  %-8s %5u polygons %5u points%s\n", m.id,
                m.name.c_str(), m.polygons, m.points,
                aircraftOfModel(m.id) ? "  (aircraft)" : "");
  }
  return 0;
}

int cmdExportModels(const std::string &data, const std::string &outDir,
                    const std::vector<std::string> &which) {
  GameFiles files(data);
  ModelLibrary lib(files.openRes("MODELRES.RES"));
  std::vector<uint16_t> ids;
  for (const auto &w : which) {
    if (w == "all") {
      for (const auto &m : lib.models()) ids.push_back(m.id);
    } else if (auto id = lib.lookup(w)) {
      ids.push_back(*id);
    } else {
      throw std::runtime_error("no model \"" + w + "\" (see fu_res models)");
    }
  }
  if (which.empty())
    for (Aircraft a : kAllAircraft) ids.push_back(aircraftModel(a));
  fs::create_directories(outDir);
  int failed = 0;
  for (uint16_t id : ids) {
    try {
      const Mesh mesh = lib.load(id);
      char prefix[8];
      std::snprintf(prefix, sizeof prefix, "%04x_", id);
      exportMesh(mesh, fs::path(outDir) / (prefix + safeName(mesh.name)));
    } catch (const std::exception &ex) {
      std::fprintf(stderr, "  0x%04x: %s\n", id, ex.what());
      ++failed;
    }
  }
  return failed ? 1 : 0;
}

int cmdExportTiles(const std::string &data, const std::string &scenery,
                   const std::string &outDir,
                   const std::vector<std::string> &which) {
  GameFiles files(data);
  Scenery sc(files.openRes(sceneryFileName(scenery)));
  std::printf("%s: %d tiles (grid %dx%d)\n", sc.name().c_str(), sc.tileCount(),
              sc.columns(), sc.rows());
  std::vector<int> tiles;
  for (const auto &w : which) tiles.push_back(std::stoi(w));
  if (tiles.empty())
    for (int t = 0; t < sc.tileCount(); ++t) tiles.push_back(t);
  fs::create_directories(outDir);
  const std::string stem =
      safeName(fs::path(sceneryFileName(scenery)).stem().string());
  for (int t : tiles) {
    char name[32];
    std::snprintf(name, sizeof name, "_tile%02d", t);
    exportMesh(sc.tileMesh(t), fs::path(outDir) / (stem + name));
  }
  return 0;
}

int cmdAreas(const std::string &data) {
  GameFiles files(data);
  std::printf("area  file     location               grid  height  "
              "airfield\n");
  for (int i = 0; i < kSceneryCount; ++i) {
    const SceneryLocation &l = sceneryLocation(i);
    const std::string file = sceneryFileName(std::to_string(i));
    const std::string where = sceneryDisplayName(file);
    if (!files.find(file)) {
      if (i >= kDosSceneryCount) continue; // not on the DOS edition's CD
      std::printf("%-5d %-8.7s %-22s (missing)\n", i, file.c_str(),
                  where.c_str());
      continue;
    }
    Scenery sc(files.openRes(file));
    // Height unit: texels per height step, so 3 m x unit per step.
    std::printf("%-5d %-8s %-22s %dx%-3d %4.2f m  %s\n", i,
                sc.shortName().c_str(), where.c_str(), sc.columns(), sc.rows(),
                3.f * sc.heightUnit(), l.airport);
  }
  return 0;
}

int cmdExportArea(const std::string &data, const std::string &scenery,
                  const std::string &outDir, int lod) {
  GameFiles files(data);
  Scenery sc(files.openRes(sceneryFileName(scenery)));
  TerrainOptions o;
  o.lodCount = lod + 1;
  o.skirts = false; // one level everywhere: no cracks to hide
  const TerrainArea area = sc.area(o);
  Mesh mesh;
  mesh.name = area.name + (lod ? " LOD" + std::to_string(lod) : "");
  for (const auto &tile : area.tiles)
    appendMesh(mesh, area.tileMesh(tile, lod));
  std::printf("%s: %d x %d tiles\n", area.name.c_str(), area.columns,
              area.rows);
  fs::create_directories(outDir);
  exportMesh(mesh,
             fs::path(outDir) / (safeName(sc.shortName()) +
                                 (lod ? "_lod" + std::to_string(lod) : "")));
  return 0;
}

std::string baseName(const std::string &path) {
  const auto slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

// "recorded on 9x6 tiles": the terrain size in the header, in tiles.
std::string layout(const Recording &r) {
  char buf[48];
  if (!r.complete) return "of an older kind, aircraft and terrain not named";
  if (r.onAirfieldTiles()) return "recorded on the airfield's 3x3 (SM)";
  std::snprintf(buf, sizeof buf, "recorded on %gx%g tiles", r.width / 6.0,
                r.depth / 6.0);
  return buf;
}

int cmdRecordings(const std::string &data) {
  GameFiles files(data);
  std::map<int, std::pair<int, int>> grids; // area -> columns, rows
  for (int i = 0; i < kSceneryCount; ++i) {
    if (!files.find(sceneryFileName(std::to_string(i)))) continue;
    Scenery sc(files.openRes(sceneryFileName(std::to_string(i))));
    grids[i] = {sc.columns(), sc.rows()};
  }
  std::printf("file        area          aircraft            time  samples  "
              "range (m)                top (m)\n");
  for (const std::string &path : recordingPaths(files)) {
    const std::string name = baseName(path);
    try {
      Recording r = Recording::parse(files.read(path), name);
      const int wraps = r.unwrap();
      bool matches = true;
      if (auto g = grids.find(r.area); g != grids.end())
        matches =
            r.width == g->second.first * 6 && r.depth == g->second.second * 6;
      const Bounds b = r.bounds();
      // Outside the area: over the game's mirrored copies of it.
      bool outside = false;
      if (auto g = grids.find(r.area); g != grids.end()) {
        const float w = g->second.first * TerrainOptions::kGameTileSize,
                    h = g->second.second * TerrainOptions::kGameTileSize;
        outside = b.min.x < 0 || b.max.x > w || b.max.y > 0 || b.min.y < -h;
      }
      std::printf("%-11s %-13s %-18.18s %5.0fs  %7zu  %5.0f x %-5.0f %s %s"
                  "  %6.0f  %s\n",
                  name.c_str(), sceneryName(r.area), aircraftName(r.aircraft),
                  r.endTime() - r.startTime(), r.samples.size(),
                  b.max.x - b.min.x, b.max.y - b.min.y, outside ? "out" : "   ",
                  wraps ? "wraps" : "     ", b.max.z,
                  matches ? "" : layout(r).c_str());
    } catch (const FormatError &e) {
      std::printf("%-11s (%s)\n", name.c_str(), e.what());
    }
  }
  std::printf("time: length of the flight; range: east-west x north-south "
              "extent\n(unwrapped); out: leaves the area, over its mirrored "
              "copies; wraps: the game\nwrapped the position at twice the "
              "area's size; top: highest altitude; \"recorded on\":\n"
              "made on another layout of the terrain (does not meet today's "
              "ground)\n");
  return 0;
}

int cmdExportTrack(const std::string &data, const std::string &file,
                   const std::string &out) {
  GameFiles files(data);
  const auto path = files.find(file);
  if (!path) throw std::runtime_error(file + " not found in " + data);
  const Recording r = Recording::parse(files.read(*path), file);
  // As stored: positions are wrapped at twice the area's size.
  FILE *f = std::fopen(out.c_str(), "w");
  if (!f) throw std::runtime_error("cannot write " + out);
  // Game coordinates: metres, x east, y north (0 at the area's north-west
  // corner), z up; axes are the rows of the plane's rotation.
  std::fprintf(f, "# %s: area %d (%s), aircraft %d (%s)\n", file.c_str(),
               r.area, sceneryName(r.area), aircraftIndex(r.aircraft),
               aircraftName(r.aircraft));
  std::fprintf(f, "time,x,y,z,vx,vy,vz,right_x,right_y,right_z,forward_x,"
                  "forward_y,forward_z,up_x,up_y,up_z,elevator,aileron,"
                  "rudder,rpm\n");
  for (const auto &s : r.samples) {
    std::fprintf(f, "%.4f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f", s.time, s.position.x,
                 s.position.y, s.position.z, s.velocity.x, s.velocity.y,
                 s.velocity.z);
    for (int a = 0; a < 3; ++a)
      std::fprintf(f, ",%.5f,%.5f,%.5f", s.axes[a].x, s.axes[a].y, s.axes[a].z);
    std::fprintf(f, ",%.4f,%.4f,%.4f,%.1f\n", s.controls[0], s.controls[1],
                 s.controls[2], s.rpm);
  }
  std::fclose(f);
  std::printf("%s: %zu samples, %.0f s -> %s\n", file.c_str(), r.samples.size(),
              r.endTime() - r.startTime(), out.c_str());
  return 0;
}

int cmdLessons(const std::string &data, int only) {
  GameFiles files(data);
  LessonLibrary lessons(files.openRes(LessonLibrary::kFile));
  std::optional<StringLibrary> strings;
  if (auto p = files.find("ENGPILE", StringLibrary::kFile))
    strings.emplace(ResFile::fromBytes(files.read(*p), *p));
  std::optional<InstructorScript> script;
  if (auto p = files.find(InstructorScript::kFile)) {
    try {
      script = InstructorScript::fromExe(files.read(*p));
    } catch (const FormatError &) {
    }
  }
  auto text = [&](TextLine t) {
    return strings ? strings->get(t.table, t.line) : std::string();
  };
  for (int l = 0; l < LessonLibrary::kLessons; ++l) {
    if (only >= 0 && l != only) continue;
    const LessonScript &ls = lessons.lessons()[l];
    std::printf("lesson %d: %s (%zu segments, %d m above the highest ground)\n",
                l, strings ? text({kLessonNames, uint16_t(l)}).c_str() : "",
                ls.segments.size(), ls.minAltitude);
    for (size_t i = 0; i < ls.segments.size(); ++i) {
      const LessonSegment &g = ls.segments[i];
      std::printf("  %2zu %2d %-24s param %-8x value %-8.4g", i, g.type,
                  segmentName(g.type).c_str(), unsigned(g.param), g.seconds());
      if (g.option) std::printf(" option %d", g.option);
      if (g.score >= 0)
        std::printf(" score %d x %.3g", g.score, g.weightValue());
      std::printf("\n");
      if (g.type != uint8_t(SegmentType::Say) || !script) continue;
      for (int r = 0; r < InstructorScript::kSayRuns; ++r) {
        if (g.demoOnly() && r + 1 < InstructorScript::kSayRuns) continue;
        if (auto s = script->say(l, g.line(), r))
          std::printf("       %c %04x %03x #%-3x %s\n", "abd"[r], s -> clip,
                      s -> text.table, s->text.line, text(s->text).c_str());
      }
    }
  }
  std::printf("say: a, b = the runs the game picks by the student's scores, "
              "d = the\ndemonstration's; value: seconds or degrees (16.16)\n");
  return 0;
}

int cmdBriefing(const std::string &data, int lesson, const std::string &out,
                const std::string &language) {
  GameFiles files(data);
  const char *folder = nullptr;
  std::string want = language;
  for (char &c : want) c = static_cast<char>(std::toupper(c));
  for (const auto &l : kInstructorLanguages)
    if (want.empty() || want == std::string(l.folder, 3)) {
      folder = l.folder;
      break;
    }
  if (!folder) throw std::runtime_error("no language " + language);
  const auto path = files.find(folder, BriefingLibrary::kFile);
  if (!path)
    throw std::runtime_error(std::string("no ") + folder + "/" +
                             BriefingLibrary::kFile);
  const BriefingLibrary lib(ResFile::fromBytes(files.read(*path), *path));
  const Movie movie = lib.briefing(lesson);
  fs::create_directories(out);
  for (size_t i = 0; i < movie.frames.size(); ++i) {
    char name[64];
    std::snprintf(name, sizeof name, "lesson%02d_step%zu.png", lesson, i);
    writePng(toRgba(movie.frames[i].image, movie.palette),
             (fs::path(out) / name).string());
  }
  std::printf("lesson %d: %zu steps, %d x %d, written to %s\n", lesson,
              movie.frames.size(), movie.width, movie.height, out.c_str());
  return 0;
}

// Decodes one resource whole; throws if it can't.
void readContent(const ResourceContents &file, size_t at,
                 const ModelLibrary *models) {
  const Content &c = file.contents()[at];
  if (c.empty) return;
  switch (c.kind) {
  case ContentKind::Picture:
    for (int i = 0; i < c.items; ++i) file.picture(at, i);
    break;
  case ContentKind::Palette:
  case ContentKind::Font:
    file.picture(at);
    break;
  case ContentKind::Sound:
    file.sound(at);
    break;
  case ContentKind::Movie:
    file.movie(at);
    break;
  case ContentKind::Strings:
  case ContentKind::Rectangles:
    file.text(at);
    break;
  case ContentKind::Model:
    if (!models) break;
    if (c.id >= ModelLibrary::kFirstParts &&
        c.id < ModelLibrary::kFirstParts + kAllAircraft.size())
      models->parts(kAllAircraft[c.id - ModelLibrary::kFirstParts]);
    else
      models->load(c.id);
    break;
  default:
    break;
  }
}

int cmdCheck(const std::string &data) {
  GameFiles files(data);
  std::optional<ModelLibrary> models;
  if (files.find("MODELRES.RES")) models.emplace(files.openRes("MODELRES.RES"));
  int unknown = 0, failed = 0;
  std::map<std::string, int> others;
  const auto fail = [&](const std::string &where, const std::exception &e) {
    std::printf("  CAN'T READ %s: %s\n", where.c_str(), e.what());
    ++failed;
  };
  for (const std::string &path : files.paths()) {
    try {
      const Bytes bytes = files.read(path);
      const FileInfo info = fileInfo(
          path, ByteView(bytes).first(std::min<size_t>(bytes.size(), 512)));
      switch (info.kind) {
      case FileKind::Recording:
        Recording::parse(bytes, baseName(path));
        break;
      case FileKind::HoopCourse:
        HoopCourse::parse(bytes, HoopCourse::numberFromName(baseName(path)));
        break;
      case FileKind::Sound:
        decodeVoc(bytes);
        break;
      case FileKind::Unknown:
        std::printf("%s: unknown, %zu bytes\n", path.c_str(), bytes.size());
        ++unknown;
        break;
      default:
        break;
      }
      if (info.kind != FileKind::Resources) {
        if (info.kind != FileKind::Unknown) ++others[info.what];
        continue;
      }
      const ResourceContents file(ResFile::fromBytes(bytes, path));
      std::map<ContentKind, int> kinds;
      for (const Content &c : file.contents()) ++kinds[c.kind];
      std::printf("%s:", path.c_str());
      for (const auto &[kind, n] : kinds)
        std::printf(" %d x %s", n,
                    kind == ContentKind::Unknown ? "unknown"
                                                 : contentKindName(kind));
      std::printf("\n");
      for (size_t i = 0; i < file.contents().size(); ++i) {
        const Content &c = file.contents()[i];
        if (c.kind == ContentKind::Unknown) {
          std::printf("  unknown: %04x, %zu bytes %s\n", c.id, c.bytes,
                      c.note.c_str());
          ++unknown;
        }
        try {
          readContent(file, i, models ? &*models : nullptr);
        } catch (const std::exception &e) {
          char id[16];
          std::snprintf(id, sizeof id, "%04x", c.id);
          fail(id, e);
        }
      }
    } catch (const std::exception &e) {
      fail(path, e);
    }
  }
  std::printf("\nother files:\n");
  for (const auto &[what, n] : others)
    std::printf("  %4d x %s\n", n, what.c_str());
  std::printf("%d unknown, %d can't be read\n", unknown, failed);
  return failed ? 1 : 0;
}

int cmdPictures(const std::string &data, const std::string &name,
                const std::string &out) {
  GameFiles files(data);
  const auto slash = name.find_last_of("/\\");
  const auto path =
      slash == std::string::npos
          ? files.find(name)
          : files.find(baseName(name.substr(0, slash)), name.substr(slash + 1));
  if (!path) throw std::runtime_error(name + " not found in " + data);
  const ResourceContents file(ResFile::fromBytes(files.read(*path), *path));
  fs::create_directories(out);
  int written = 0;
  for (size_t at = 0; at < file.contents().size(); ++at) {
    const Content &c = file.contents()[at];
    const bool several = c.kind == ContentKind::Picture;
    if (!several && c.kind != ContentKind::Palette &&
        c.kind != ContentKind::Font)
      continue;
    for (int i = 0; i < (several ? c.items : 1); ++i) {
      char png[48];
      std::snprintf(png, sizeof png, "%04x_%02d.png", c.id, i);
      try {
        writePng(file.picture(at, i), (fs::path(out) / png).string());
        ++written;
      } catch (const FormatError &e) {
        std::fprintf(stderr, "  %s: %s\n", png, e.what());
      }
    }
  }
  std::printf("%s: %d pictures written to %s\n", path->c_str(), written,
              out.c_str());
  return 0;
}

void usage() {
  std::fprintf(
      stderr,
      "usage:\n"
      "  fu_res scan DIR              survey a game directory\n"
      "  fu_res list FILE.RES...      list resources\n"
      "  fu_res extract FILE.RES OUT  extract all resources as .bin files\n"
      "  fu_res iso-list IMAGE.ISO    list the files on a CD image\n"
      "  fu_res iso-extract IMAGE OUT copy all files from a CD image to OUT\n"
      "\n"
      "DATA = the CD image or a folder with the CD's files:\n"
      "  fu_res models DATA              list the 3D models\n"
      "  fu_res export-models DATA OUT [MODEL...]\n"
      "                                  OBJ+MTL+PNG and PLY; MODEL = id,\n"
      "                                  name or all (default: the aircraft)\n"
      "  fu_res areas DATA               list the scenery areas\n"
      "  fu_res export-tiles DATA AREA OUT [TILE...]\n"
      "                                  terrain tiles\n"
      "  fu_res export-area DATA AREA OUT [LOD]\n"
      "                                  a whole area as one mesh; LOD 0..3\n"
      "                                  halves the resolution each step\n"
      "  fu_res recordings DATA          list the flight recordings\n"
      "  fu_res export-track DATA FILE OUT.csv\n"
      "                                  a recording (DEMO.03, TOWPLANE.2,\n"
      "                                  ...) as CSV in game metres\n"
      "  fu_res lessons DATA [LESSON]    the lessons' scripts, with what "
      "they say\n"
      "  fu_res briefing DATA LESSON OUT [eng|frn|ger]\n"
      "                                  a lesson's briefing, one PNG a step\n"
      "  fu_res check DATA               read everything, and say what can't "
      "be\n"
      "  fu_res pictures DATA FILE OUT   a resource file's pictures as PNG\n"
      "AREA = 0..10, a name (sedona, skybryce, ...) or CATnnLG / CATnnSM\n");
}

} // namespace
} // namespace fu

int main(int argc, char **argv) {
  using namespace fu;
  try {
    if (argc >= 3 && std::strcmp(argv[1], "list") == 0) {
      int rc = 0;
      for (int i = 2; i < argc; ++i) rc |= cmdList(argv[i]);
      return rc;
    }
    if (argc == 4 && std::strcmp(argv[1], "extract") == 0)
      return cmdExtract(argv[2], argv[3]);
    if (argc == 3 && std::strcmp(argv[1], "scan") == 0) return cmdScan(argv[2]);
    if (argc == 3 && std::strcmp(argv[1], "iso-list") == 0)
      return cmdIsoList(argv[2]);
    if (argc == 4 && std::strcmp(argv[1], "iso-extract") == 0)
      return cmdIsoExtract(argv[2], argv[3]);
    if (argc == 3 && std::strcmp(argv[1], "models") == 0)
      return cmdModels(argv[2]);
    if (argc >= 4 && std::strcmp(argv[1], "export-models") == 0)
      return cmdExportModels(argv[2], argv[3],
                             std::vector<std::string>(argv + 4, argv + argc));
    if (argc == 3 && std::strcmp(argv[1], "areas") == 0)
      return cmdAreas(argv[2]);
    if ((argc == 5 || argc == 6) && std::strcmp(argv[1], "export-area") == 0)
      return cmdExportArea(argv[2], argv[3], argv[4],
                           argc == 6 ? std::clamp(std::atoi(argv[5]), 0, 3)
                                     : 0);
    if (argc == 3 && std::strcmp(argv[1], "recordings") == 0)
      return cmdRecordings(argv[2]);
    if ((argc == 5 || argc == 6) && std::strcmp(argv[1], "briefing") == 0)
      return cmdBriefing(argv[2], std::atoi(argv[3]), argv[4],
                         argc == 6 ? argv[5] : "");
    if ((argc == 3 || argc == 4) && std::strcmp(argv[1], "lessons") == 0)
      return cmdLessons(argv[2], argc == 4 ? std::atoi(argv[3]) : -1);
    if (argc == 3 && std::strcmp(argv[1], "check") == 0)
      return cmdCheck(argv[2]);
    if (argc == 5 && std::strcmp(argv[1], "pictures") == 0)
      return cmdPictures(argv[2], argv[3], argv[4]);
    if (argc == 5 && std::strcmp(argv[1], "export-track") == 0)
      return cmdExportTrack(argv[2], argv[3], argv[4]);
    if (argc >= 5 && std::strcmp(argv[1], "export-tiles") == 0)
      return cmdExportTiles(argv[2], argv[3], argv[4],
                            std::vector<std::string>(argv + 5, argv + argc));
  } catch (const std::exception &ex) {
    std::fprintf(stderr, "error: %s\n", ex.what());
    return 1;
  }
  usage();
  return 2;
}
