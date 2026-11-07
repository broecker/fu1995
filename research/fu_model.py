"""Prototype extractor for Flight Unlimited models (MODELRES.RES) -> PLY with face colours."""
import os, struct, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lgres import ResFile
from lg3d import size_of, u16, s16, fix

class Model:
    def __init__(self, rf, ents, rid):
        self.b = b = rf.load(ents[rid])
        self.name = b[10:18].split(b'\0')[0].decode('latin-1')
        self.npolys, self.npoints = struct.unpack_from('<HH', b, 0x4a)
        nvec = b[0x51]
        self.hardpoints = [np.array([fix(b, 0x68 + 12 * k + 4 * a) for a in range(3)]) for k in range(nvec)]
        self.start = 0x68 + 12 * nvec
        self.points, self.uv = {}, {}
        self.faces = []   # (kind, value, [xyz...], [uv...] or None)
        self.color = ('none', 0)
        self.visited = set()
        self.walk(self.start, np.zeros(3), np.eye(3))

    def walk(self, o, origin, M):
        b = self.b
        while True:
            if o in self.visited: return
            self.visited.add(o)
            op = u16(b, o); n = size_of(b, o)
            vec = lambda off: np.array([fix(b, o + off + 4 * a) for a in range(3)])
            if op in (0, 7): return
            if op == 3:
                cnt, first = u16(b, o + 2), u16(b, o + 4)
                for k in range(cnt): self.points[first + k] = origin + M @ vec(6 + 12 * k)
            elif op in (21, 22, 44): self.points[u16(b, o + 2)] = origin + M @ vec(4)
            elif 10 <= op <= 15:
                dst, src = s16(b, o + 2), s16(b, o + 4)
                d = np.zeros(3); axes = {10: (0,), 11: (1,), 12: (2,), 13: (0, 1), 14: (0, 2), 15: (1, 2)}[op]
                for k, a in enumerate(axes): d[a] = fix(b, o + 6 + 4 * k)
                self.points[dst] = self.points[src] + M @ d
            elif op == 5: self.color = ('flat', u16(b, o + 2))
            elif op == 27: self.color = ('vcolor', u16(b, o + 2))
            elif op == 4:
                idx = [u16(b, o + 4 + 2 * k) for k in range(u16(b, o + 2))]
                self.faces.append((self.color[0], self.color[1], [self.points[i] for i in idx], None))
            elif op == 38:
                tex, cnt = u16(b, o + 2), u16(b, o + 4)
                idx = [s16(b, o + 6 + 2 * k) for k in range(cnt)]
                self.faces.append(('tex', tex, [self.points[i] for i in idx], [self.uv.get(i) for i in idx]))
            elif op == 37:
                for k in range(u16(b, o + 2)):
                    p = o + 4 + 10 * k
                    self.uv[u16(b, p)] = (struct.unpack_from('<i', b, p + 2)[0] / 65536.0, struct.unpack_from('<i', b, p + 6)[0] / 65536.0)
            elif op == 1: self.walk(o + s16(b, o + 2), origin, M)
            elif op == 6:
                self.walk(o + struct.unpack_from('<i', b, o + 26)[0], origin, M)
                self.walk(o + struct.unpack_from('<i', b, o + 30)[0], origin, M)
            elif op == 20: self.walk(o + s16(b, o + 2), origin, M)
            elif op in (40, 41):
                R = np.array([vec(16), vec(28), vec(40)])     # rows B, C, D
                self.walk(o + 52, origin + M @ vec(4), M @ R)
                return
            o += n

def load_palette(rf, ents, rid):
    p = rf.load(ents[rid]); return [tuple(p[3 * i:3 * i + 3]) for i in range(256)]

def write_ply(path, faces):
    verts, tris = [], []
    for col, pts in faces:
        base = len(verts); verts += pts
        for k in range(2, len(pts)): tris.append((base, base + k - 1, base + k, col))
    with open(path, 'wb') as f:
        f.write(f'ply\nformat binary_little_endian 1.0\nelement vertex {len(verts)}\nproperty float x\nproperty float y\nproperty float z\n'
                f'element face {len(tris)}\nproperty list uchar uint vertex_indices\nproperty uchar red\nproperty uchar green\nproperty uchar blue\nend_header\n'.encode())
        for v in verts: f.write(struct.pack('<3f', *v))
        for a, bb, c, col in tris: f.write(struct.pack('<B3I3B', 3, a, bb, c, *col))
    return len(verts), len(tris)

if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit('usage: fu_model.py CDROM/GENPILE/MODELRES.RES OUTDIR [id ...]   (default ids: the five aircraft 0x1a90-0x1a94)')
    rf = ResFile.open(sys.argv[1]); ents = {e.id: e for e in rf.entries}
    vtab = struct.unpack(f'<{len(rf.items(ents[0x1ac7])[0]) // 2}H', rf.items(ents[0x1ac7])[0])
    vcolors = [tuple(vtab[3 * i:3 * i + 3]) for i in range(len(vtab) // 3) if vtab[3 * i] != 0xffff]
    out = sys.argv[2]
    for k, rid in enumerate([int(x, 0) for x in sys.argv[3:]] or range(0x1a90, 0x1a95)):
        m = Model(rf, ents, rid)
        texset = [x for x in struct.unpack('<' + 'I' * (len(rf.items(ents[0x1af4 + rid - 0x1a90])[0]) // 4), rf.items(ents[0x1af4 + rid - 0x1a90])[0]) if x]
        avg = {}
        for t, tid in enumerate(texset):
            bm = rf.load(ents[tid]); w, h = struct.unpack_from('<hh', bm, 8)
            pal = np.array(load_palette(rf, ents, tid + 200)); px = np.frombuffer(bytes(bm[16:16 + w * h]), np.uint8)
            avg[t] = tuple(int(c) for c in pal[px].mean(axis=0))
        faces = []
        for kind, val, pts, uvs in m.faces:
            col = vcolors[val] if kind == 'vcolor' and val < len(vcolors) else avg.get(val, (200, 0, 200)) if kind == 'tex' else (128, 128, 128)
            faces.append((tuple(int(c) for c in col), [tuple(float(x) for x in p) for p in pts]))
        nv, nt = write_ply(f'{out}/{rid:04x}_{m.name}.ply', faces)
        print(f'0x{rid:04x} {m.name:8}: {len(m.faces)} faces -> {nt} triangles; textures {texset and [hex(t) for t in texset]}')
