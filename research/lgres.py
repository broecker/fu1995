#!/usr/bin/env python3
"""Reader for Looking Glass "LG Res File v2" resource archives (System Shock era, 1993-95).

Format (from the System Shock source release, src/Libraries/RES):
  header   128 bytes: signature[16] "LG Res File v2\\r\\n", comment[96], reserved[12], u32 dirOffset
  data     resources back to back, each start aligned to 4 bytes
  dir      at dirOffset: u16 numEntries, u32 dataOffset, then numEntries x 10-byte entries:
             u16 id, u24 size (uncompressed), u8 flags, u24 csize (on disk), u8 type
  flags    0x01 LZW-compressed, 0x02 compound (has a ref table of sub-items)
  compound u16 numRefs, (numRefs+1) x u32 offsets from the resource start; with LZW, only the
           data after the ref table is compressed.
  LZW      14-bit codes, MSB-first; 0x3FFE flushes the table, 0x3FFF ends the stream.

Usage:
  lgres.py list FILE.RES
  lgres.py extract FILE.RES OUTDIR
"""
from __future__ import annotations

import os
import struct
import sys
from dataclasses import dataclass, field

SIGNATURE = b"LG Res File v2\r\n"

RDF_LZW = 0x01
RDF_COMPOUND = 0x02

TYPE_NAMES = {
    0: "unknown", 1: "string", 2: "image", 3: "font", 4: "anim", 5: "palette",
    6: "shadetable", 7: "voc", 8: "shape", 9: "pict", 10: "b2extern", 11: "b2reloc",
    12: "b2code", 13: "b2header", 14: "b2reserved", 15: "obj3d", 16: "stencil",
    17: "movie", 18: "rect",
}

LZW_BITS = 14
LZW_END = (1 << LZW_BITS) - 1      # 0x3FFF
LZW_FLUSH = LZW_END - 1            # 0x3FFE
LZW_MAX_CODE = LZW_END - 2         # 0x3FFD


def type_name(t: int) -> str:
    if t >= 48:
        return f"app{t - 48}"
    return TYPE_NAMES.get(t, f"type{t}")


def lzw_expand(src: bytes, expected_size: int | None = None) -> bytes:
    """Port of LzwExpand() from the LG res library."""
    pos = 0
    bitbuf = 0
    bitcount = 0
    n = len(src)

    def code() -> int:
        nonlocal pos, bitbuf, bitcount
        while bitcount <= 24:
            byte = src[pos] if pos < n else 0
            pos += 1
            bitbuf |= byte << (24 - bitcount)
            bitcount += 8
        value = bitbuf >> (32 - LZW_BITS)
        bitbuf = (bitbuf << LZW_BITS) & 0xFFFFFFFF
        bitcount -= LZW_BITS
        return value

    prefix = [0] * (1 << LZW_BITS)
    append = [0] * (1 << LZW_BITS)

    def decode(c: int) -> bytearray:
        out = bytearray()
        while c > 255:
            out.append(append[c])
            c = prefix[c]
        out.append(c)
        out.reverse()
        return out

    out = bytearray()
    limit = expected_size if expected_size is not None else 1 << 31
    next_code = 256
    old = code()
    char = old
    out.append(old)
    while len(out) < limit:
        new = code()
        if new == LZW_END:
            break
        if new == LZW_FLUSH:
            next_code = 256
            old = code()
            char = old
            out.append(old)
            continue
        if new >= next_code:
            s = decode(old)
            s.append(char)
        else:
            s = decode(new)
        char = s[0]
        out += s
        if next_code <= LZW_MAX_CODE:
            prefix[next_code] = old
            append[next_code] = char
            next_code += 1
        old = new
        if pos > n + 8:
            raise ValueError("LZW stream ran past end of input")
    return bytes(out[:limit]) if expected_size is not None else bytes(out)


@dataclass
class Entry:
    id: int
    size: int
    flags: int
    csize: int
    type: int
    offset: int

    @property
    def compressed(self) -> bool:
        return bool(self.flags & RDF_LZW)

    @property
    def compound(self) -> bool:
        return bool(self.flags & RDF_COMPOUND)


@dataclass
class ResFile:
    path: str
    comment: str
    entries: list[Entry] = field(default_factory=list)

    @classmethod
    def open(cls, path: str) -> "ResFile":
        with open(path, "rb") as f:
            data = f.read()
        return cls.parse(data, path)

    @classmethod
    def parse(cls, data: bytes, path: str = "<memory>") -> "ResFile":
        if data[:16] != SIGNATURE:
            raise ValueError(f"{path}: not an LG Res File v2 (starts with {data[:16]!r})")
        comment = data[16:112].split(b"\x1a")[0].split(b"\0")[0].decode("latin-1").strip()
        (dir_offset,) = struct.unpack_from("<i", data, 124)
        num, data_offset = struct.unpack_from("<Hi", data, dir_offset)
        rf = cls(path, comment)
        rf._data = data
        off = data_offset
        p = dir_offset + 6
        for _ in range(num):
            rid, a, b = struct.unpack_from("<HII", data, p)
            p += 10
            e = Entry(rid, a & 0xFFFFFF, a >> 24, b & 0xFFFFFF, b >> 24, off)
            off = (off + e.csize + 3) & ~3
            if rid:
                rf.entries.append(e)
        return rf

    def raw(self, e: Entry) -> bytes:
        return self._data[e.offset:e.offset + e.csize]

    def load(self, e: Entry) -> bytes:
        """Full resource as it sits in memory: ref table (if compound) + decompressed data."""
        raw = self.raw(e)
        head = b""
        if e.compound:
            (nrefs,) = struct.unpack_from("<H", raw, 0)
            hlen = 2 + 4 * (nrefs + 1)
            head, raw = raw[:hlen], raw[hlen:]
        if e.compressed:
            raw = lzw_expand(raw, e.size - len(head))
        return head + raw

    def items(self, e: Entry) -> list[bytes]:
        """Sub-items of a compound resource (or [whole resource] if not compound)."""
        blob = self.load(e)
        if not e.compound:
            return [blob]
        (nrefs,) = struct.unpack_from("<H", blob, 0)
        offs = struct.unpack_from(f"<{nrefs + 1}I", blob, 2)
        return [blob[offs[i]:offs[i + 1]] for i in range(nrefs)]


def cmd_list(path: str) -> None:
    rf = ResFile.open(path)
    print(f"{path}: {len(rf.entries)} resources; comment: {rf.comment!r}")
    for e in rf.entries:
        kind = ("C" if e.compound else "-") + ("Z" if e.compressed else "-")
        extra = ""
        if e.compound:
            (n,) = struct.unpack_from("<H", rf.raw(e), 0)
            extra = f" refs={n}"
        print(f"  id=0x{e.id:04x} {kind} type={type_name(e.type):<10} size={e.size:>8} disk={e.csize:>8}{extra}")


def cmd_extract(path: str, outdir: str) -> None:
    rf = ResFile.open(path)
    os.makedirs(outdir, exist_ok=True)
    count = 0
    for e in rf.entries:
        base = f"{e.id:04x}_{type_name(e.type)}"
        for i, item in enumerate(rf.items(e)):
            name = f"{base}_{i:03d}.bin" if e.compound else f"{base}.bin"
            with open(os.path.join(outdir, name), "wb") as f:
                f.write(item)
            count += 1
    print(f"extracted {count} items from {len(rf.entries)} resources to {outdir}")


if __name__ == "__main__":
    if len(sys.argv) >= 3 and sys.argv[1] == "list":
        for p in sys.argv[2:]:
            cmd_list(p)
    elif len(sys.argv) == 4 and sys.argv[1] == "extract":
        cmd_extract(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)
        sys.exit(1)
