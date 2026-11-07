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
//   fu_res areas DATA               list the six scenery areas
//   fu_res export-tiles DATA AREA OUT [TILE...]
//                                   terrain tiles as OBJ (+MTL, PNG) and PLY
//   fu_res export-area DATA AREA OUT [LOD]
//                                   a whole area as one OBJ (+MTL, PNG per
//                                   tile) and PLY

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "fuview/FuModel.h"
#include "fuview/FuTerrain.h"
#include "fuview/GameData.h"
#include "fuview/IsoImage.h"
#include "fuview/MeshIO.h"
#include "fuview/ResFile.h"

namespace fs = std::filesystem;

namespace fu93::fuview {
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
      std::FILE *f = std::fopen(p.c_str(), "rb");
      if (f) {
        head.resize(std::fread(head.data(), 1, head.size(), f));
        std::fclose(f);
      }
    }
    std::string kind = identify(head, size);
    std::printf("%10ju  %-24s %s\n", size, kind.c_str(),
                fs::relative(p, dir).c_str());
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
                m.id < ModelLibrary::kFirstModel + ModelLibrary::kAircraftCount
                    ? "  (aircraft)"
                    : "");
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
    for (uint16_t k = 0; k < ModelLibrary::kAircraftCount; ++k)
      ids.push_back(ModelLibrary::kFirstModel + k);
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
  std::printf("area  file     location               grid    airfield\n");
  for (int i = 0; i < kSceneryCount; ++i) {
    const SceneryLocation &l = sceneryLocation(i);
    const std::string file = sceneryFileName(std::to_string(i));
    const std::string where = std::string(l.name) + ", " + l.region;
    if (!files.find(file)) {
      std::printf("%-5d %-8.7s %-22s (missing)\n", i, file.c_str(),
                  where.c_str());
      continue;
    }
    Scenery sc(files.openRes(file));
    std::printf("%-5d %-8s %-22s %dx%-5d %s\n", i, sc.shortName().c_str(),
                where.c_str(), sc.columns(), sc.rows(), l.airport);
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
  for (const auto &tile : area.tiles) appendMesh(mesh, tile.lods.back());
  std::printf("%s: %d x %d tiles\n", area.name.c_str(), area.columns,
              area.rows);
  fs::create_directories(outDir);
  exportMesh(mesh,
             fs::path(outDir) / (safeName(sc.shortName()) +
                                 (lod ? "_lod" + std::to_string(lod) : "")));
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
      "  fu_res areas DATA               list the six scenery areas\n"
      "  fu_res export-tiles DATA AREA OUT [TILE...]\n"
      "                                  terrain tiles\n"
      "  fu_res export-area DATA AREA OUT [LOD]\n"
      "                                  a whole area as one mesh; LOD 0..3\n"
      "                                  halves the resolution each step\n"
      "AREA = 0..5, a name (sedona, skybryce, ...) or CATnnLG / CATnnSM\n");
}

} // namespace
} // namespace fu93::fuview

int main(int argc, char **argv) {
  using namespace fu93::fuview;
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
