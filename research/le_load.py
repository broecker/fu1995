"""Minimal loader for 32-bit LE executables (DOS/4GW): maps objects at their preferred base
addresses (or at `bases`, {object number: address}, as a loader might place them) and applies
internal fixups, so data tables hold real addresses."""
import struct

class LEImage:
    def __init__(self, path, bases=None):
        d = open(path, 'rb').read()
        self.raw = d
        le = struct.unpack_from('<I', d, 0x3c)[0]
        if d[le:le+2] != b'LE':  # bound DOS/4GW stub: search for the real header
            le = d.find(b'LE\x00\x00', 0x1000)
            while struct.unpack_from('<HH', d, le + 8) != (2, 1): le = d.find(b'LE\x00\x00', le + 1)
        self.le = le
        H = lambda off, fmt='<I': struct.unpack_from(fmt, d, le + off)[0]
        self.page_size = H(0x28); npages = H(0x14); self.entry_obj = H(0x18); self.entry_eip = H(0x1c)
        obj_tab, nobj, page_tab = H(0x40), H(0x44), H(0x48)
        fix_pages, fix_recs = H(0x68), H(0x6c)
        # data pages offset is relative to the start of the bound file's MZ header in a stub-bound exe;
        # try both conventions and keep the one whose first page isn't zero.
        # In a bound DOS/4GW executable the data-pages offset is relative to the inner MZ stub
        # whose e_lfanew points at this LE header.
        stub = 0
        for o in range(le - 0x40, -1, -2):
            if d[o:o + 2] == b'MZ' and struct.unpack_from('<I', d, o + 0x3c)[0] == le - o:
                stub = o; break
        data_pages = H(0x80) + stub
        self.objects = []
        for i in range(nobj):
            vsize, base, flags, pidx, pcount, _ = struct.unpack_from('<6I', d, le + obj_tab + 24 * i)
            if bases and (i + 1) in bases: base = bases[i + 1]
            self.objects.append(dict(vsize=vsize, base=base, flags=flags, pidx=pidx, pcount=pcount))
        def page_file_offset(p):  # p is 1-based logical page
            e = d[le + page_tab + 4 * (p - 1): le + page_tab + 4 * p]
            num = (e[0] << 16) | (e[1] << 8) | e[2]  # LE: 3-byte big-endian page number
            return data_pages + (num - 1) * self.page_size
        self.mem = {}
        for i, o in enumerate(self.objects):
            buf = bytearray(o['vsize'] + 16)
            for k in range(o['pcount']):
                off = page_file_offset(o['pidx'] + k)
                chunk = d[off:off + self.page_size]
                buf[k * self.page_size:k * self.page_size + len(chunk)] = chunk[:max(0, len(buf) - k * self.page_size)]
            self.mem[i + 1] = buf
        # fixups
        self.fixups = 0
        for i, o in enumerate(self.objects):
            for k in range(o['pcount']):
                p = o['pidx'] + k
                a, b = struct.unpack_from('<II', d, le + fix_pages + 4 * (p - 1))
                r = le + fix_recs + a; end = le + fix_recs + b
                while r < end:
                    src, flg = d[r], d[r + 1]; r += 2
                    if src & 0x20:  # source list
                        n = d[r]; r += 1; srcoffs = None
                    else:
                        srcoffs = [struct.unpack_from('<h', d, r)[0]]; r += 2
                    tt = flg & 3
                    if tt != 0: raise ValueError(f'unsupported fixup target type {tt}')
                    if flg & 0x40: tobj = struct.unpack_from('<H', d, r)[0]; r += 2
                    else: tobj = d[r]; r += 1
                    if (src & 0xf) == 2: toff = 0          # 16-bit selector: no offset
                    elif flg & 0x10: toff = struct.unpack_from('<I', d, r)[0]; r += 4
                    else: toff = struct.unpack_from('<H', d, r)[0]; r += 2
                    if src & 0x20:
                        srcoffs = [struct.unpack_from('<h', d, r + 2 * j)[0] for j in range(n)]; r += 2 * n
                    target = self.objects[tobj - 1]['base'] + toff
                    for so in srcoffs:
                        at = k * self.page_size + so
                        if (src & 0xf) == 7 and 0 <= at <= len(self.mem[i + 1]) - 4:
                            struct.pack_into('<I', self.mem[i + 1], at, target & 0xffffffff); self.fixups += 1
                        elif (src & 0xf) == 8 and 0 <= at <= len(self.mem[i + 1]) - 4:
                            rel = target - (o['base'] + at + 4)
                            struct.pack_into('<i', self.mem[i + 1], at, rel); self.fixups += 1

    def obj_of(self, addr):
        for i, o in enumerate(self.objects):
            if o['base'] <= addr < o['base'] + o['vsize']: return i + 1
        return None

    def read(self, addr, n):
        i = self.obj_of(addr); o = self.objects[i - 1]
        return bytes(self.mem[i][addr - o['base']: addr - o['base'] + n])
