#include "fuview/FuModel.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "fuview/LgImage.h"

namespace fu93::fuview {

namespace {

// Header layout (docs/FORMATS.md).
constexpr size_t kName = 0x0a, kNameLen = 8;
constexpr size_t kPolygons = 0x4a, kPoints = 0x4c, kParameters = 0x4e,
                 kVectorCount = 0x51;
constexpr size_t kVectors = 0x68, kVectorSize = 12;

// Nesting of branches and sub-objects. Long runs of jnorm instructions nest one
// level each (two of the real models need more than 64); the limit bounds stack
// use on hostile input.
constexpr int kMaxDepth = 4096;
constexpr size_t kMaxPoints = 65536; // point indices are 16-bit
constexpr Rgba kMissingTexture{255, 0, 255};

double fix(ByteView b, size_t off) { return readI32(b, off) / 65536.0; }

struct D3 {
  double x = 0, y = 0, z = 0;
};
D3 operator+(D3 a, D3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

struct Transform {
  D3 origin;
  std::array<D3, 3> rows{D3{1, 0, 0}, D3{0, 1, 0}, D3{0, 0, 1}};

  D3 rotate(D3 d) const {
    auto dot = [&](const D3 &r) { return r.x * d.x + r.y * d.y + r.z * d.z; };
    return {dot(rows[0]), dot(rows[1]), dot(rows[2])};
  }
  D3 apply(D3 p) const { return origin + rotate(p); }
  // this ∘ (a + R·p) with R given by its rows.
  Transform compose(D3 a, const std::array<D3, 3> &r) const {
    Transform t;
    t.origin = apply(a);
    // M' = M·R: row i of M' is rows[i] (a row of M) times R.
    for (int i = 0; i < 3; ++i) {
      const D3 &m = rows[i];
      t.rows[i] = {m.x * r[0].x + m.y * r[1].x + m.z * r[2].x,
                   m.x * r[0].y + m.y * r[1].y + m.z * r[2].y,
                   m.x * r[0].z + m.y * r[1].z + m.z * r[2].z};
    }
    return t;
  }
};

// Instruction length in bytes, from FLIGHT.EXE's handlers; 0 = unknown opcode.
size_t instructionSize(ByteView b, size_t o) {
  const uint16_t op = readU16(b, o);
  auto count = [&](size_t at) {
    return static_cast<size_t>(readU16(b, o + at));
  };
  switch (op) {
  case 0:
  case 7:
  case 46:
  case 47:
    return 2;
  case 1:
  case 45:
  case 50:
    return 28;
  case 2:
  case 28:
  case 32:
  case 34:
  case 35:
    return 6;
  case 23:
  case 24:
  case 39:
    return 8;
  case 3:
    return 6 + 12 * count(2);
  case 4:
    return 4 + 2 * count(2);
  case 5:
  case 9:
  case 20:
  case 25:
  case 26:
  case 27:
  case 30:
  case 31:
    return 4;
  case 6:
    return 34;
  case 8:
    return 4 + 4 * count(2);
  case 10:
  case 11:
  case 12:
    return 10;
  case 13:
  case 14:
  case 15:
    return 14;
  case 16:
  case 17:
  case 18:
    return 20;
  case 21:
  case 42:
  case 44:
    return 16;
  case 22:
    return 18;
  case 29:
    return 4 + 10 * count(2);
  case 36:
    return 12;
  case 37:
    return 4 + 10 * count(2);
  case 38:
    return 6 + 2 * count(4);
  case 40:
  case 41:
    return 52;
  case 43:
    return 4 + 2 * count(2);
  case 48:
  case 49:
    return 3;
  default:
    return 0; // 19 (null), 33 (scaleres) and anything else: not seen in the
              // data
  }
}

class Decoder {
public:
  Decoder(ByteView b, std::span<const Rgba> vcolors,
          std::span<const Material> textures)
      : b_(b), vcolors_(vcolors), visited_(b.size(), 0), points_(kMaxPoints),
        defined_(kMaxPoints, 0), pointJoint_(kMaxPoints, -1), uvs_(kMaxPoints),
        hasUv_(kMaxPoints, 0) {
    mesh_.materials.assign(textures.begin(), textures.end());
  }

  Mesh run(const ModelHeader &h) {
    mesh_.name = h.name;
    walk(h.programStart, Transform{}, 0, -1);
    return std::move(mesh_);
  }

  RiggedModel runRigged(const ModelHeader &h) {
    RiggedModel m;
    m.rig.parameterCount = h.parameters;
    m.mesh = run(h);
    m.rig.joints = std::move(joints_);
    m.rig.callbacks = std::move(callbacks_);
    m.rig.vertexJoint = std::move(vertexJoint_);
    return m;
  }

private:
  [[noreturn]] void fail(size_t o, const std::string &what) {
    char at[32];
    std::snprintf(at, sizeof at, " at 0x%zx", o);
    throw FormatError("model " + mesh_.name + ": " + what + at);
  }

  D3 vec(size_t at) { return {fix(b_, at), fix(b_, at + 4), fix(b_, at + 8)}; }

  void define(size_t o, size_t index, D3 p) {
    if (index >= kMaxPoints) fail(o, "point index out of range");
    points_[index] = p;
    defined_[index] = 1;
    pointJoint_[index] = joint_; // points move with the frame they were made in
  }

  // A mesh vertex for point `index`, remembering its joint.
  uint32_t vertex(size_t o, int index) {
    const uint32_t v = mesh_.addVertex(toViewer(point(o, index)));
    vertexJoint_.push_back(pointJoint_[index]);
    return v;
  }

  const D3 &point(size_t o, int index) {
    if (index < 0 || static_cast<size_t>(index) >= kMaxPoints ||
        !defined_[index])
      fail(o, "undefined point");
    return points_[index];
  }

  static Vec3 toViewer(const D3 &p) {
    // FU: x tail, y right wing, z up -> viewer: x right wing, y up, z tail. A
    // rotation (cyclic permutation of the axes), so handedness is preserved.
    return {static_cast<float>(p.y), static_cast<float>(p.z),
            static_cast<float>(p.x)};
  }

  Rgba colorOf(int index) const {
    if (index >= 0 && static_cast<size_t>(index) < vcolors_.size())
      return vcolors_[index];
    return {160, 160, 160};
  }

  void addFace(size_t o, std::span<const int> idx, int material,
               std::span<const Uv> uv, Rgba color) {
    if (idx.size() < 3) return;
    std::vector<uint32_t> v;
    v.reserve(idx.size());
    for (int i : idx) v.push_back(vertex(o, i));
    for (size_t k = 2; k < v.size(); ++k) {
      Triangle t;
      t.v = {v[0], v[k - 1], v[k]};
      t.color = color;
      t.material = material;
      if (!uv.empty()) t.uv = {uv[0], uv[k - 1], uv[k]};
      mesh_.triangles.push_back(t);
    }
  }

  // Follows the program from `o`. Branches are walked first (depth-first, as
  // the Python prototype does); the current colour is per path, so a branch
  // can't change the colour of what follows it. Points and uvs are shared, as
  // in the interpreter.
  void walk(size_t o, const Transform &x, int depth, int color) {
    if (depth > kMaxDepth) fail(o, "nesting too deep");
    for (;;) {
      if (o + 2 > b_.size()) fail(o, "jump outside the model");
      if (visited_[o]) return;
      visited_[o] = 1;
      const uint16_t op = readU16(b_, o);
      const size_t n = instructionSize(b_, o);
      if (n == 0) fail(o, "unknown opcode " + std::to_string(op));
      if (o + n > b_.size()) fail(o, "instruction past the end");

      switch (op) {
      case 0:
      case 7:
        return; // eof, debug
      case 1:   // jnorm: the skipped part is reachable too
        walk(branch(o, readI16(b_, o + 2)), x, depth + 1, color);
        break;
      case 2:
        addLine(o, readU16(b_, o + 2), readU16(b_, o + 4), color);
        break;
      case 3: {
        const size_t count = readU16(b_, o + 2), first = readU16(b_, o + 4);
        for (size_t k = 0; k < count; ++k)
          define(o, first + k, x.apply(vec(o + 6 + 12 * k)));
        break;
      }
      case 4: {
        const size_t count = readU16(b_, o + 2);
        std::vector<int> idx(count);
        for (size_t k = 0; k < count; ++k) idx[k] = readU16(b_, o + 4 + 2 * k);
        addFace(o, idx, -1, {}, colorOf(color));
        break;
      }
      case 5:
      case 27:
        color = readU16(b_, o + 2);
        break; // setcolor, getvcolor
      case 6:  // sortnorm: both halves
        walk(branch(o, readI32(b_, o + 26)), x, depth + 1, color);
        walk(branch(o, readI32(b_, o + 30)), x, depth + 1, color);
        break;
      case 10:
      case 11:
      case 12:
      case 13:
      case 14:
      case 15: {
        static constexpr int kAxes[6][2] = {{0, -1}, {1, -1}, {2, -1},
                                            {0, 1},  {0, 2},  {1, 2}};
        double d[3] = {0, 0, 0};
        for (int k = 0; k < 2 && kAxes[op - 10][k] >= 0; ++k)
          d[kAxes[op - 10][k]] = fix(b_, o + 6 + 4 * k);
        const D3 p =
            point(o, readI16(b_, o + 4)) + x.rotate({d[0], d[1], d[2]});
        const int dst = readI16(b_, o + 2);
        if (dst < 0) fail(o, "point index out of range");
        define(o, static_cast<size_t>(dst), p);
        break;
      }
      case 20:
        walk(branch(o, readI16(b_, o + 2)), x, depth + 1, color);
        break; // sfcal
      case 21:
      case 22:
        define(o, readU16(b_, o + 2), x.apply(vec(o + 4)));
        break;
      // 44 stores a special point outside the vertex pool: the smoke emitter
      // (under the nose of the powered aircraft, at both wing tips of the
      // glider). Writing it into the pool would move the vertex with the same
      // index, which polygons after it still use.
      case 36:
        setUv(o, readU16(b_, o + 2), readI32(b_, o + 4), readI32(b_, o + 8));
        break;
      case 37:
        for (size_t k = 0, count = readU16(b_, o + 2); k < count; ++k) {
          const size_t p = o + 4 + 10 * k;
          setUv(o, readU16(b_, p), readI32(b_, p + 2), readI32(b_, p + 6));
        }
        break;
      case 38: {
        const int tex = readU16(b_, o + 2);
        const size_t count = readU16(b_, o + 4);
        std::vector<int> idx(count);
        std::vector<Uv> uv(count);
        for (size_t k = 0; k < count; ++k) {
          idx[k] = readI16(b_, o + 6 + 2 * k);
          if (idx[k] >= 0 && static_cast<size_t>(idx[k]) < kMaxPoints &&
              hasUv_[idx[k]])
            uv[k] = uvs_[idx[k]];
        }
        const bool known = static_cast<size_t>(tex) < mesh_.materials.size();
        addFace(o, idx, known ? tex : -1, uv,
                known ? mesh_.materials[tex].color : kMissingTexture);
        break;
      }
      case 40:
      case 41: { // sub-object: nested program follows inline, then the parent
                 // ends. A joint: the game turns (40) or slides (41) it along
                 // its local x by parameter @2.
        const std::array<D3, 3> r{vec(o + 16), vec(o + 28), vec(o + 40)};
        const Transform child = x.compose(vec(o + 4), r);
        ModelJoint j;
        j.parent = joint_;
        j.parameter = readU16(b_, o + 2);
        j.slides = op == 41;
        j.origin = toViewer(child.origin);
        // Viewer axes are (y, z, x) of the model's: the matrix from local to
        // viewer coordinates is the child's with its rows reordered.
        const auto &R = child.rows;
        const D3 viewerRows[3] = {R[1], R[2], R[0]};
        for (int i = 0; i < 3; ++i)
          j.rows[i] = {static_cast<float>(viewerRows[i].x),
                       static_cast<float>(viewerRows[i].y),
                       static_cast<float>(viewerRows[i].z)};
        const Vec3 h{j.rows[0].x, j.rows[1].x, j.rows[2].x};
        const float len = std::sqrt(h.x * h.x + h.y * h.y + h.z * h.z);
        j.hinge = len > 0 ? Vec3{h.x / len, h.y / len, h.z / len} : h;
        const int saved = joint_;
        joint_ = static_cast<int>(joints_.size());
        joints_.push_back(j);
        walk(o + n, child, depth + 1, color);
        joint_ = saved;
        return;
      }
      case 42: // callback: u16 index, fix point[3]
        callbacks_.push_back(
            {readU16(b_, o + 2), toViewer(x.apply(vec(o + 4))), joint_});
        break;
      case 43: { // polyline: n points, joined in order
        const size_t count = readU16(b_, o + 2);
        for (size_t k = 0; k + 1 < count; ++k)
          addLine(o, readU16(b_, o + 4 + 2 * k), readU16(b_, o + 6 + 2 * k),
                  color);
        break;
      }
      default:
        break; // shading, normals, callbacks: no geometry
      }
      o += n;
    }
  }

  size_t branch(size_t o, int64_t delta) {
    const int64_t target = static_cast<int64_t>(o) + delta;
    if (target < 0 || static_cast<uint64_t>(target) + 2 > b_.size())
      fail(o, "branch outside the model");
    return static_cast<size_t>(target);
  }

  void setUv(size_t o, size_t index, int32_t u, int32_t v) {
    if (index >= kMaxPoints) fail(o, "uv index out of range");
    uvs_[index] = {static_cast<float>(u / 65536.0),
                   static_cast<float>(v / 65536.0)};
    hasUv_[index] = 1;
  }

  void addLine(size_t o, int a, int c, int color) {
    const uint32_t va = vertex(o, a);
    const uint32_t vc = vertex(o, c);
    mesh_.lines.push_back({{va, vc}, colorOf(color)});
  }

  ByteView b_;
  std::span<const Rgba> vcolors_;
  Mesh mesh_;
  std::vector<uint8_t> visited_;
  std::vector<D3> points_;
  std::vector<uint8_t> defined_;
  std::vector<int> pointJoint_;
  std::vector<ModelJoint> joints_;
  std::vector<ModelCallback> callbacks_;
  std::vector<int> vertexJoint_;
  int joint_ = -1;
  std::vector<Uv> uvs_;
  std::vector<uint8_t> hasUv_;
};

std::string lower(std::string s) {
  for (auto &c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

} // namespace

ModelHeader parseModelHeader(ByteView d) {
  if (d.size() < kVectors || readU16(d, 0) != 1 || readU16(d, 2) != 10)
    throw FormatError("not a 3D interpreter model");
  ModelHeader h;
  ByteView name = subspan(d, kName, kNameLen);
  for (uint8_t c : name) {
    if (c == 0) break;
    h.name.push_back(static_cast<char>(c));
  }
  h.polygons = readU16(d, kPolygons);
  h.points = readU16(d, kPoints);
  h.parameters = readU16(d, kParameters);
  h.programStart = kVectors + kVectorSize * d[kVectorCount];
  if (h.programStart + 2 > d.size())
    throw FormatError("model " + h.name + ": program start past the end");
  return h;
}

Mesh decodeModel(ByteView data, std::span<const Rgba> vcolors,
                 std::span<const Material> textures) {
  const ModelHeader h = parseModelHeader(data);
  return Decoder(data, vcolors, textures).run(h);
}

RiggedModel decodeRiggedModel(ByteView data, std::span<const Rgba> vcolors,
                              std::span<const Material> textures) {
  const ModelHeader h = parseModelHeader(data);
  return Decoder(data, vcolors, textures).runRigged(h);
}

namespace {

// Affine 3x4 (row-major: 3 rows of [r0 r1 r2 t]) helpers for the rig.
using Affine = std::array<double, 12>;

Affine affineIdentity() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}; }

Affine affineMul(const Affine &a, const Affine &b) {
  Affine c{};
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 4; ++j) {
      double s = j == 3 ? a[i * 4 + 3] : 0.0;
      for (int k = 0; k < 3; ++k) s += a[i * 4 + k] * b[k * 4 + j];
      c[i * 4 + j] = s;
    }
  }
  return c;
}

// Inverse of a transform whose 3x3 part is orthonormal (a rotation, or a
// rotation with a reflection).
Affine affineInverseRigid(const Affine &a) {
  Affine c{};
  for (int i = 0; i < 3; ++i)
    for (int k = 0; k < 3; ++k) c[i * 4 + k] = a[k * 4 + i];
  for (int i = 0; i < 3; ++i)
    c[i * 4 + 3] =
        -(c[i * 4 + 0] * a[3] + c[i * 4 + 1] * a[7] + c[i * 4 + 2] * a[11]);
  return c;
}

Affine jointRest(const ModelJoint &j) {
  return {j.rows[0].x, j.rows[0].y, j.rows[0].z, j.origin.x,
          j.rows[1].x, j.rows[1].y, j.rows[1].z, j.origin.y,
          j.rows[2].x, j.rows[2].y, j.rows[2].z, j.origin.z};
}

} // namespace

std::vector<std::array<float, 12>>
ModelRig::pose(std::span<const float> params) const {
  // The change D of each joint from rest: D = D_parent · R · motion · R^-1,
  // with R the joint's absolute rest frame and the motion along its local x.
  // Joints come after their parents.
  std::vector<Affine> delta(joints.size());
  std::vector<std::array<float, 12>> out(joints.size());
  for (size_t i = 0; i < joints.size(); ++i) {
    const ModelJoint &j = joints[i];
    const Affine rest = jointRest(j);
    Affine motion = affineIdentity();
    const float v =
        j.parameter >= 0 && static_cast<size_t>(j.parameter) < params.size()
            ? params[j.parameter]
            : 0.f;
    if (j.slides) {
      motion[3] = v;
    } else {
      // Right-handed about local x: y' = y cos - z sin, z' = y sin + z cos.
      const double a = v * 3.14159265358979323846 / 180.0;
      motion[5] = std::cos(a);
      motion[6] = -std::sin(a);
      motion[9] = std::sin(a);
      motion[10] = std::cos(a);
    }
    const bool root = j.parent < 0 || static_cast<size_t>(j.parent) >= i;
    const Affine own =
        affineMul(affineMul(rest, motion), affineInverseRigid(rest));
    delta[i] = root ? own : affineMul(delta[j.parent], own);
    for (int k = 0; k < 12; ++k) out[i][k] = static_cast<float>(delta[i][k]);
  }
  return out;
}

std::vector<Vec3> ModelRig::posed(std::span<const Vec3> restPositions,
                                  std::span<const float> params) const {
  std::vector<Vec3> out(restPositions.begin(), restPositions.end());
  if (joints.empty()) return out;
  const auto m = pose(params);
  for (size_t i = 0; i < out.size() && i < vertexJoint.size(); ++i) {
    const int j = vertexJoint[i];
    if (j < 0 || static_cast<size_t>(j) >= m.size()) continue;
    const auto &a = m[j];
    const Vec3 p = restPositions[i];
    out[i] = {a[0] * p.x + a[1] * p.y + a[2] * p.z + a[3],
              a[4] * p.x + a[5] * p.y + a[6] * p.z + a[7],
              a[8] * p.x + a[9] * p.y + a[10] * p.z + a[11]};
  }
  return out;
}

std::optional<Vec3> eyeOffset(const ModelRig &exterior,
                              const ModelRig &cockpit) {
  auto rudder = [](const ModelRig &rig) -> const ModelJoint * {
    for (const ModelJoint &j : rig.joints)
      if (j.parameter == 3 && j.parent < 0) return &j;
    return nullptr;
  };
  const ModelJoint *a = rudder(exterior), *b = rudder(cockpit);
  if (!a || !b) return std::nullopt;
  return Vec3{a->origin.x - b->origin.x, a->origin.y - b->origin.y,
              a->origin.z - b->origin.z};
}

float cockpitEyeHeight(const Mesh &m) {
  constexpr float kAbovePanel = 0.15f, kFallback = 0.35f;
  float top = -1e30f;
  for (const Triangle &t : m.triangles) {
    if (t.material < 0 || !m.materials[static_cast<size_t>(t.material)].texture)
      continue;
    const Vec3 &a = m.positions[t.v[0]], &b = m.positions[t.v[1]],
               &c = m.positions[t.v[2]];
    const Vec3 u{b.x - a.x, b.y - a.y, b.z - a.z},
        w{c.x - a.x, c.y - a.y, c.z - a.z};
    const Vec3 n{u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z,
                 u.x * w.y - u.y * w.x};
    const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    const float cx = (a.x + b.x + c.x) / 3, cz = (a.z + b.z + c.z) / 3;
    // Viewer axes: the nose is at -z; the panel faces along z.
    if (len <= 0 || std::abs(n.z) < 0.7f * len || std::abs(cx) > 0.6f ||
        cz < -1.2f || cz > -0.3f)
      continue;
    top = std::max({top, a.y, b.y, c.y});
  }
  return top > -1e29f ? top + kAbovePanel : kFallback;
}

std::vector<float> aircraftParameters(int aircraft,
                                      std::span<const float, 3> controls,
                                      float lastField, float load) {
  const float elevator = controls[0], aileron = controls[1],
              rudder = controls[2];
  // The game passes 16.16 values whose low 16 bits are angles (65536 = one
  // turn): aileron / 4, elevator / 6, rudder / 4.
  const float turn = 360.f;
  std::vector<float> p{aileron / 4.f * turn, -aileron / 4.f * turn,
                       elevator / 6.f * turn, rudder / 4.f * turn};
  if (aircraft == 4) { // Grob: wing bend (4..7), airbrakes (8, 9)
    p.resize(10, 0.f);
    const float open =
        std::clamp((127.f - lastField) * 513.f / 65536.f, 0.f, 1.f);
    p[8] = p[9] = open / 8.f;
    // FLIGHT.EXE 0x11764: [0x1ACA95] (the load, 16.16 m/s²) * 0xA7 >> 16,
    // then / 12 at 0x67A08: one angle for all four wing hinges.
    const float bend = load * 167.f / 65536.f / 12.f * turn;
    for (int i = 4; i < 8; ++i) p[i] = bend;
  } else {
    p.push_back(p[0]); // the Pitts' upper ailerons
    p.push_back(p[1]);
  }
  return p;
}

ModelLibrary::ModelLibrary(ResFile res) : res_(std::move(res)) {
  if (const ResEntry *e = res_.find(kColorTable)) {
    const auto items = res_.items(*e);
    ByteView t = items.at(0);
    for (size_t off = 0; off + 6 <= t.size(); off += 6) {
      const uint16_t r = readU16(t, off);
      if (r == 0xffff) break;
      vcolors_.push_back(
          {static_cast<uint8_t>(std::min<uint16_t>(r, 255)),
           static_cast<uint8_t>(std::min<uint16_t>(readU16(t, off + 2), 255)),
           static_cast<uint8_t>(std::min<uint16_t>(readU16(t, off + 4), 255)),
           255});
    }
  }
  for (uint32_t id = kFirstModel; id <= kLastModel; ++id) {
    const ResEntry *e = res_.find(static_cast<uint16_t>(id));
    if (!e) continue;
    try {
      const Bytes data = res_.load(*e);
      const ModelHeader h = parseModelHeader(data);
      models_.push_back(
          {static_cast<uint16_t>(id), h.name, h.polygons, h.points});
    } catch (const FormatError &) {
      // 0x1a9a..0x1a9e use a different, not yet understood layout
    }
  }
}

std::optional<uint16_t> ModelLibrary::lookup(const std::string &s) const {
  if (!s.empty() && std::isdigit(static_cast<unsigned char>(s[0]))) {
    try {
      size_t used = 0;
      const unsigned long v = std::stoul(s, &used, 0);
      if (used == s.size() && v <= 0xffff) return static_cast<uint16_t>(v);
    } catch (const std::exception &) {
    }
  }
  const std::string want = lower(s);
  for (const auto &m : models_)
    if (lower(m.name) == want) return m.id;
  for (const auto &m : models_) // prefix, so "decathlon" finds "decathl"
    if (!m.name.empty() && want.rfind(lower(m.name), 0) == 0) return m.id;
  return std::nullopt;
}

std::shared_ptr<Image> ModelLibrary::texture(uint32_t id) const {
  if (auto it = textureCache_.find(id); it != textureCache_.end())
    return it->second;
  std::shared_ptr<Image> img;
  const ResEntry *bm =
      id <= 0xffff ? res_.find(static_cast<uint16_t>(id)) : nullptr;
  const ResEntry *pal =
      id + kPaletteOffset <= 0xffff
          ? res_.find(static_cast<uint16_t>(id + kPaletteOffset))
          : nullptr;
  if (bm && pal) {
    try {
      img = std::make_shared<Image>(toRgba(decodeLgBitmap(res_.load(*bm)),
                                           decodePalette(res_.load(*pal))));
    } catch (const FormatError &) {
    }
  }
  textureCache_[id] = img;
  return img;
}

std::vector<Material> ModelLibrary::textureMaterials(uint16_t modelId) const {
  std::vector<Material> out;
  if (modelId < kFirstModel || modelId > kLastModel) return out;
  const ResEntry *list =
      res_.find(static_cast<uint16_t>(kTextureLists + (modelId - kFirstModel)));
  if (!list) return out;
  const auto items = res_.items(*list);
  ByteView ids = items.at(0);
  for (size_t off = 0; off + 4 <= ids.size(); off += 4) {
    const uint32_t id = readU32(ids, off);
    if (id == 0) break;
    char name[16];
    std::snprintf(name, sizeof name, "tex%04x", id);
    Material m;
    m.name = name;
    m.texture = texture(id);
    m.color = m.texture ? averageColor(*m.texture) : kMissingTexture;
    out.push_back(std::move(m));
  }
  return out;
}

Mesh ModelLibrary::load(uint16_t id) const {
  const ResEntry *e = res_.find(id);
  if (!e) throw FormatError("no resource " + std::to_string(id));
  const Bytes data = res_.load(*e);
  const auto materials = textureMaterials(id);
  return decodeModel(data, vcolors_, materials);
}

RiggedModel ModelLibrary::loadRigged(uint16_t id) const {
  const ResEntry *e = res_.find(id);
  if (!e) throw FormatError("no resource " + std::to_string(id));
  const Bytes data = res_.load(*e);
  const auto materials = textureMaterials(id);
  return decodeRiggedModel(data, vcolors_, materials);
}

} // namespace fu93::fuview
