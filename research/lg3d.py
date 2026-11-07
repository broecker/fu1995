"""Disassembler / geometry walker for Looking Glass 3D interpreter objects (System Shock era
3D library, libsrc/3d/interp.asm). Follows every branch so all polygons are collected."""
import struct

NAMES = ['eof', 'jnorm', 'lnres', 'multires', 'polyres', 'setcolor', 'sortnorm', 'debug', 'setshade',
         'goursurf', 'x_rel', 'y_rel', 'z_rel', 'xy_rel', 'xz_rel', 'yz_rel', 'icall_p', 'icall_b', 'icall_h',
         'op19', 'sfcal', 'defres', 'defres_i', 'getparms', 'getparms_i', 'gour_p', 'gour_vc', 'getvcolor',
         'getvscolor', 'rgbshades', 'draw_mode', 'getpcolor', 'getpscolor', 'scaleres', 'vpnt_p', 'vpnt_v',
         'setuv', 'uvlist', 'tmap_op', 'dbg']
FIXED = {0: 2, 1: 28, 2: 6, 5: 4, 6: 34, 7: 2, 9: 4, 10: 10, 11: 10, 12: 10, 13: 14, 14: 14, 15: 14, 16: 20, 17: 20,
         18: 20, 20: 4, 21: 16, 22: 18, 23: 8, 24: 8, 25: 4, 26: 4, 27: 4, 28: 6, 30: 4, 31: 4, 32: 6, 34: 6,
         35: 6, 36: 12, 39: 8,
         # Flight Unlimited's interp.asm r1.38 (lengths read from FLIGHT.EXE's handlers):
         40: 52, 41: 52,   # sub-object with an animated angle; the nested object follows inline
         42: 16,           # callback through a function table
         44: 16,           # point definition
         45: 28,           # vertex normal: u16 vertex, fix normal[3], fix position[3]
         46: 2, 47: 2, 48: 3, 49: 3, 50: 28}
NAMES += ['subobj_a', 'subobj_b', 'callback', 'polyline', 'defres_c', 'vnormal', 'op46', 'op47', 'op48', 'op49', 'lnormal']

def u16(b, o): return struct.unpack_from('<H', b, o)[0]
def s16(b, o): return struct.unpack_from('<h', b, o)[0]
def fix(b, o): return struct.unpack_from('<i', b, o)[0] / 65536.0

def size_of(b, o):
    op = u16(b, o)
    if op in FIXED: return FIXED[op]
    if op == 3: return 6 + 12 * u16(b, o + 2)
    if op == 4: return 4 + 2 * u16(b, o + 2)
    if op == 8: return 4 + 4 * u16(b, o + 2)
    if op == 29: return 4 + 10 * u16(b, o + 2)
    if op == 37: return 4 + 10 * u16(b, o + 2)
    if op == 38: return 6 + 2 * u16(b, o + 4)
    if op == 43: return 4 + 2 * u16(b, o + 2)
    raise ValueError(f'unknown opcode {op} at 0x{o:x}')

class Walker:
    """Visits every reachable instruction once, tracking vertices, colours and uvs."""
    def __init__(self, b, start):
        self.b, self.start = b, start
        self.points, self.polys, self.uv, self.lines = {}, [], {}, []
        self.color, self.visited, self.ops = None, set(), {}
        self.walk(start)

    def walk(self, o):
        b = self.b
        while True:
            if o in self.visited: return
            if o < 0 or o + 2 > len(b): raise ValueError(f'jump out of range 0x{o:x}')
            self.visited.add(o)
            op = u16(b, o); n = size_of(b, o)
            self.ops[op] = self.ops.get(op, 0) + 1
            if op in (0, 7): return
            if op == 3:
                cnt, first = u16(b, o + 2), u16(b, o + 4)
                for k in range(cnt): self.points[first + k] = tuple(fix(b, o + 6 + 12 * k + 4 * a) for a in range(3))
            elif op == 44:
                self.points[u16(b, o + 2)] = tuple(fix(b, o + 4 + 4 * a) for a in range(3))
            elif op == 21 or op == 22:
                self.points[u16(b, o + 2)] = tuple(fix(b, o + 4 + 4 * a) for a in range(3))
            elif 10 <= op <= 15:
                dst, src = s16(b, o + 2), s16(b, o + 4)
                p = list(self.points.get(src, (0, 0, 0)))
                axes = {10: (0,), 11: (1,), 12: (2,), 13: (0, 1), 14: (0, 2), 15: (1, 2)}[op]
                for k, a in enumerate(axes): p[a] += fix(b, o + 6 + 4 * k)
                self.points[dst] = tuple(p)
            elif op == 5: self.color = ('flat', u16(b, o + 2))
            elif op == 27: self.color = ('vcolor', u16(b, o + 2))
            elif op == 28: self.color = ('vscolor', u16(b, o + 2), s16(b, o + 4))
            elif op == 43:
                idx = [u16(b, o + 4 + 2 * k) for k in range(u16(b, o + 2))]
                self.lines += list(zip(idx, idx[1:]))
            elif op == 9: self.color = ('gour', s16(b, o + 2))
            elif op == 4:
                cnt = u16(b, o + 2)
                self.polys.append(('poly', self.color, [u16(b, o + 4 + 2 * k) for k in range(cnt)], None))
            elif op == 38:
                tex, cnt = u16(b, o + 2), u16(b, o + 4)
                idx = [s16(b, o + 6 + 2 * k) for k in range(cnt)]
                self.polys.append(('tmap', tex, idx, [self.uv.get(i) for i in idx]))
            elif op == 37:
                for k in range(u16(b, o + 2)):
                    p = o + 4 + 10 * k
                    self.uv[u16(b, p)] = (struct.unpack_from('<I', b, p + 2)[0] / 65536.0, struct.unpack_from('<I', b, p + 6)[0] / 65536.0)
            elif op == 36:
                self.uv[u16(b, o + 2)] = (struct.unpack_from('<I', b, o + 4)[0] / 65536.0, struct.unpack_from('<I', b, o + 8)[0] / 65536.0)
            elif op == 2: self.lines.append((u16(b, o + 2), u16(b, o + 4)))
            elif op == 1:
                self.walk(o + s16(b, o + 2))           # branch target (surface hidden) also reachable
            elif op == 6:
                self.walk(o + struct.unpack_from('<i', b, o + 26)[0]); self.walk(o + struct.unpack_from('<i', b, o + 30)[0])
            elif op == 20:
                self.walk(o + u16(b, o + 2))
            o += n
