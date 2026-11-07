#include "fuview/MeshIO.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace fu93::fuview {
namespace fs = std::filesystem;

// ---------------------------------------------------------------------------------------
// Export

void writePly(const Mesh &mesh, const std::string &path) {
    std::ofstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot write " + path);
    const bool vcol = mesh.vertexColors.size() == mesh.positions.size() && !mesh.positions.empty();
    f << "ply\nformat binary_little_endian 1.0\ncomment exported by fuview: " << mesh.name << "\n"
      << "element vertex " << mesh.positions.size() << "\n"
      << "property float x\nproperty float y\nproperty float z\n";
    if (vcol) f << "property uchar red\nproperty uchar green\nproperty uchar blue\n";
    f << "element face " << mesh.triangles.size() << "\n"
      << "property list uchar uint vertex_indices\n"
      << "property uchar red\nproperty uchar green\nproperty uchar blue\nend_header\n";
    auto put = [&](const void *p, size_t n) { f.write(static_cast<const char *>(p), static_cast<std::streamsize>(n)); };
    for (size_t i = 0; i < mesh.positions.size(); ++i) {
        put(&mesh.positions[i], 12);
        if (vcol) put(&mesh.vertexColors[i], 3);
    }
    for (const auto &t : mesh.triangles) {
        const uint8_t three = 3;
        put(&three, 1);
        put(t.v.data(), 12);
        const Rgba &c = t.material >= 0 ? mesh.materials[static_cast<size_t>(t.material)].color : t.color;
        put(&c, 3);
    }
}

void writeObj(const Mesh &mesh, const std::string &path) {
    const fs::path objPath(path);
    const fs::path mtlPath = fs::path(path).replace_extension(".mtl");
    std::ofstream obj(objPath), mtl(mtlPath);
    if (!obj || !mtl) throw std::runtime_error("cannot write " + path);
    obj.precision(9); // enough digits to round-trip a float exactly
    const std::string stem = objPath.stem().string();

    // Materials: the mesh's own (textures written as PNG next to the OBJ), then one per
    // distinct flat colour of triangles/lines without a material.
    std::vector<std::string> matNames;
    for (size_t i = 0; i < mesh.materials.size(); ++i) {
        const Material &m = mesh.materials[i];
        std::string name = "mat" + std::to_string(i) + (m.name.empty() ? "" : "_" + m.name);
        for (char &ch : name)
            if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '_' && ch != '-') ch = '_';
        matNames.push_back(name);
        mtl << "newmtl " << name << "\nKd " << m.color.r / 255.f << " " << m.color.g / 255.f << " " << m.color.b / 255.f << "\n";
        if (m.texture) {
            const std::string tex = stem + "_" + name + ".png";
            writePng(*m.texture, (objPath.parent_path() / tex).string());
            mtl << "map_Kd " << tex << "\n";
        }
        mtl << "\n";
    }
    std::map<uint32_t, std::string> colorMats;
    auto key = [](Rgba c) { return (uint32_t(c.r) << 16) | (uint32_t(c.g) << 8) | c.b; };
    auto colorMat = [&](Rgba c) -> const std::string & {
        const uint32_t k = key(c);
        auto it = colorMats.find(k);
        if (it != colorMats.end()) return it->second;
        char name[32];
        std::snprintf(name, sizeof name, "col_%06x", k);
        mtl << "newmtl " << name << "\nKd " << c.r / 255.f << " " << c.g / 255.f << " " << c.b / 255.f << "\n\n";
        return colorMats.emplace(k, name).first->second;
    };

    obj << "# exported by fuview: " << mesh.name << "\nmtllib " << mtlPath.filename().string() << "\n";
    for (const auto &p : mesh.positions) obj << "v " << p.x << " " << p.y << " " << p.z << "\n";

    // Group faces by material; textured faces get one vt per corner (OBJ's v is bottom-up).
    std::vector<size_t> order(mesh.triangles.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    auto groupOf = [&](const Triangle &t) {
        return t.material >= 0 ? matNames[static_cast<size_t>(t.material)] : colorMat(t.color);
    };
    std::vector<std::string> groups(mesh.triangles.size());
    for (size_t i = 0; i < order.size(); ++i) groups[i] = groupOf(mesh.triangles[i]);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return groups[a] < groups[b]; });

    size_t vt = 0;
    std::string current;
    for (size_t i : order) {
        const Triangle &t = mesh.triangles[i];
        if (groups[i] != current) {
            current = groups[i];
            obj << "usemtl " << current << "\n";
        }
        const bool textured = t.material >= 0 && mesh.materials[static_cast<size_t>(t.material)].texture;
        if (textured)
            for (const Uv &uv : t.uv) obj << "vt " << uv[0] << " " << 1.f - uv[1] << "\n";
        obj << "f";
        for (int k = 0; k < 3; ++k) {
            obj << " " << t.v[k] + 1;
            if (textured) obj << "/" << vt + k + 1;
        }
        obj << "\n";
        if (textured) vt += 3;
    }
    for (const Line &l : mesh.lines) {
        const std::string &m = colorMat(l.color);
        if (m != current) {
            current = m;
            obj << "usemtl " << current << "\n";
        }
        obj << "l " << l.v[0] + 1 << " " << l.v[1] + 1 << "\n";
    }
}

// ---------------------------------------------------------------------------------------
// Import

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s;
}

size_t plyTypeSize(const std::string &t) {
    if (t == "char" || t == "uchar" || t == "int8" || t == "uint8") return 1;
    if (t == "short" || t == "ushort" || t == "int16" || t == "uint16") return 2;
    if (t == "int" || t == "uint" || t == "float" || t == "int32" || t == "uint32" || t == "float32") return 4;
    if (t == "double" || t == "float64") return 8;
    throw std::runtime_error("PLY: unknown type " + t);
}

double plyReadBinary(const uint8_t *p, const std::string &t) {
    if (t == "char" || t == "int8") return *reinterpret_cast<const int8_t *>(p);
    if (t == "uchar" || t == "uint8") return *p;
    int16_t s; uint16_t us; int32_t i; uint32_t u; float f; double d;
    if (t == "short" || t == "int16") { std::memcpy(&s, p, 2); return s; }
    if (t == "ushort" || t == "uint16") { std::memcpy(&us, p, 2); return us; }
    if (t == "int" || t == "int32") { std::memcpy(&i, p, 4); return i; }
    if (t == "uint" || t == "uint32") { std::memcpy(&u, p, 4); return u; }
    if (t == "float" || t == "float32") { std::memcpy(&f, p, 4); return f; }
    std::memcpy(&d, p, 8);
    return d;
}

struct PlyProperty {
    std::string name, type, countType; // countType set for list properties
};
struct PlyElement {
    std::string name;
    size_t count = 0;
    std::vector<PlyProperty> props;
};

Mesh readPly(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path);
    std::string line, format;
    std::vector<PlyElement> elements;
    std::getline(f, line);
    if (line.rfind("ply", 0) != 0) throw std::runtime_error(path + ": not a PLY file");
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream ss(line);
        std::string word;
        ss >> word;
        if (word == "format") ss >> format;
        else if (word == "element") { PlyElement e; ss >> e.name >> e.count; elements.push_back(e); }
        else if (word == "property" && !elements.empty()) {
            PlyProperty p;
            ss >> p.type;
            if (p.type == "list") ss >> p.countType >> p.type;
            ss >> p.name;
            elements.back().props.push_back(p);
        } else if (word == "end_header") break;
    }
    const bool ascii = format == "ascii";
    if (!ascii && format != "binary_little_endian") throw std::runtime_error(path + ": unsupported PLY format " + format);

    Mesh mesh;
    mesh.name = fs::path(path).filename().string();
    std::vector<uint8_t> buf(64);

    auto readScalar = [&](const std::string &type) -> double {
        if (ascii) { double v; f >> v; return v; }
        size_t n = plyTypeSize(type);
        f.read(reinterpret_cast<char *>(buf.data()), static_cast<std::streamsize>(n));
        return plyReadBinary(buf.data(), type);
    };

    for (const auto &e : elements) {
        for (size_t i = 0; i < e.count; ++i) {
            if (!f) throw std::runtime_error(path + ": truncated PLY");
            Vec3 pos;
            Rgba col;
            bool hasCol = false;
            std::vector<uint32_t> idx;
            for (const auto &p : e.props) {
                if (!p.countType.empty()) {
                    size_t n = static_cast<size_t>(readScalar(p.countType));
                    std::vector<uint32_t> values(n);
                    for (auto &v : values) v = static_cast<uint32_t>(readScalar(p.type));
                    if (p.name == "vertex_indices" || p.name == "vertex_index") idx = std::move(values);
                    continue;
                }
                double v = readScalar(p.type);
                if (p.name == "x") pos.x = float(v);
                else if (p.name == "y") pos.y = float(v);
                else if (p.name == "z") pos.z = float(v);
                else if (p.name == "red") { col.r = uint8_t(v); hasCol = true; }
                else if (p.name == "green") col.g = uint8_t(v);
                else if (p.name == "blue") col.b = uint8_t(v);
            }
            if (e.name == "vertex") {
                mesh.positions.push_back(pos);
                if (hasCol) mesh.vertexColors.push_back(col);
            } else if (e.name == "face" && idx.size() >= 3) {
                for (uint32_t v : idx)
                    if (v >= mesh.positions.size()) throw std::runtime_error(path + ": face index out of range");
                // Faces without their own colour take the first vertex colour (or white).
                if (!hasCol && !mesh.vertexColors.empty()) col = mesh.vertexColors[idx[0]];
                mesh.addPolygon(idx, col);
            }
        }
    }
    if (mesh.vertexColors.size() != mesh.positions.size()) mesh.vertexColors.clear();
    return mesh;
}

Mesh readObj(const std::string &path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open " + path);
    Mesh mesh;
    mesh.name = fs::path(path).filename().string();
    std::map<std::string, Rgba> materials;
    Rgba current{200, 200, 200};
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream ss(line);
        std::string word;
        ss >> word;
        if (word == "v") {
            Vec3 p;
            ss >> p.x >> p.y >> p.z;
            mesh.positions.push_back(p);
        } else if (word == "f") {
            std::vector<uint32_t> idx;
            std::string tok;
            while (ss >> tok) {
                long v = std::stol(tok.substr(0, tok.find('/')));
                if (v < 0) v += static_cast<long>(mesh.positions.size()) + 1;
                if (v < 1 || v > static_cast<long>(mesh.positions.size()))
                    throw std::runtime_error(path + ": face index out of range");
                idx.push_back(static_cast<uint32_t>(v - 1));
            }
            mesh.addPolygon(idx, current);
        } else if (word == "mtllib") {
            std::string name;
            std::getline(ss >> std::ws, name);
            std::ifstream mtl(fs::path(path).parent_path() / name);
            std::string ml, mat;
            while (std::getline(mtl, ml)) {
                std::istringstream ms(ml);
                std::string w;
                ms >> w;
                if (w == "newmtl") ms >> mat;
                else if (w == "Kd") {
                    float r, g, b;
                    ms >> r >> g >> b;
                    auto to8 = [](float v) { return uint8_t(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); };
                    materials[mat] = {to8(r), to8(g), to8(b)};
                }
            }
        } else if (word == "usemtl") {
            std::string mat;
            ss >> mat;
            if (materials.count(mat)) current = materials[mat];
        }
    }
    return mesh;
}

} // namespace

Mesh readMesh(const std::string &path) {
    const std::string ext = lower(fs::path(path).extension().string());
    if (ext == ".ply") return readPly(path);
    if (ext == ".obj") return readObj(path);
    throw std::runtime_error(path + ": unsupported mesh format (use .ply or .obj)");
}

} // namespace fu93::fuview
