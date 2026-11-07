// fu_res: inspect and extract Looking Glass resource files (and survey a game directory).
//
//   fu_res scan DIR              survey every file: size, kind, LG resource summary
//   fu_res list FILE.RES...      list resources (id, flags, type, sizes, sub-item counts)
//   fu_res extract FILE.RES OUT  write every resource / sub-item to OUT as raw .bin files
//   fu_res iso-list IMAGE.ISO    list the files on a CD image
//   fu_res iso-extract IMAGE OUT copy every file from a CD image to OUT

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>

#include "fuview/IsoImage.h"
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
    for (uint8_t c : head) printable += (c >= 32 && c < 127) || c == '\n' || c == '\r' || c == '\t';
    if (!head.empty() && printable * 100 / head.size() > 95) return "text";
    return "unknown binary";
}

int cmdList(const std::string &path) {
    ResFile rf = ResFile::open(path);
    std::printf("%s: %zu resources, comment: \"%s\"\n", path.c_str(), rf.entries().size(), rf.comment().c_str());
    for (const auto &e : rf.entries()) {
        std::printf("  id=0x%04x %c%c type=%-10s size=%8u disk=%8u", e.id, e.compound() ? 'C' : '-',
                    e.compressed() ? 'Z' : '-', resTypeName(e.type).c_str(), e.size, e.diskSize);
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
        std::snprintf(base, sizeof base, "%04x_%s", e.id, resTypeName(e.type).c_str());
        try {
            auto items = rf.items(e);
            for (size_t i = 0; i < items.size(); ++i) {
                char name[96];
                if (e.compound()) std::snprintf(name, sizeof name, "%s_%03zu.bin", base, i);
                else std::snprintf(name, sizeof name, "%s.bin", base);
                writeFile((fs::path(outDir) / name).string(), items[i]);
                ++count;
            }
        } catch (const std::exception &ex) {
            std::fprintf(stderr, "  id=0x%04x: %s\n", e.id, ex.what());
            ++failed;
        }
    }
    std::printf("extracted %zu items from %zu resources to %s%s\n", count, rf.entries().size(), outDir.c_str(),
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
            if (f) { head.resize(std::fread(head.data(), 1, head.size(), f)); std::fclose(f); }
        }
        std::string kind = identify(head, size);
        std::printf("%10ju  %-24s %s\n", size, kind.c_str(), fs::relative(p, dir).c_str());
        auto &t = totals[kind];
        t.first++;
        t.second += size;
        if (kind == "LG resource file") {
            try {
                ResFile rf = ResFile::open(p.string());
                std::map<std::string, int> types;
                for (const auto &e : rf.entries()) types[resTypeName(e.type)]++;
                std::printf("            %zu resources:", rf.entries().size());
                for (const auto &[name, n] : types) std::printf(" %s=%d", name.c_str(), n);
                if (!rf.comment().empty()) std::printf("  \"%s\"", rf.comment().c_str());
                std::printf("\n");
            } catch (const std::exception &ex) {
                std::printf("            (unreadable: %s)\n", ex.what());
            }
        }
    }
    std::printf("\nsummary:\n");
    for (const auto &[kind, t] : totals) std::printf("  %-24s %4d files %12ju bytes\n", kind.c_str(), t.first, t.second);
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
    std::printf("extracted %zu files from \"%s\" to %s\n", files, iso.volumeId().c_str(), outDir.c_str());
    return 0;
}

void usage() {
    std::fprintf(stderr,
                 "usage:\n"
                 "  fu_res scan DIR              survey a game directory\n"
                 "  fu_res list FILE.RES...      list resources\n"
                 "  fu_res extract FILE.RES OUT  extract all resources as .bin files\n"
                 "  fu_res iso-list IMAGE.ISO    list the files on a CD image\n"
                 "  fu_res iso-extract IMAGE OUT copy all files from a CD image to OUT\n");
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
        if (argc == 4 && std::strcmp(argv[1], "extract") == 0) return cmdExtract(argv[2], argv[3]);
        if (argc == 3 && std::strcmp(argv[1], "scan") == 0) return cmdScan(argv[2]);
        if (argc == 3 && std::strcmp(argv[1], "iso-list") == 0) return cmdIsoList(argv[2]);
        if (argc == 4 && std::strcmp(argv[1], "iso-extract") == 0) return cmdIsoExtract(argv[2], argv[3]);
    } catch (const std::exception &ex) {
        std::fprintf(stderr, "error: %s\n", ex.what());
        return 1;
    }
    usage();
    return 2;
}
