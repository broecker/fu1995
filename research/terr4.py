"""Decode TERR4.RES: (bitmap, palette) pairs -> PNG. Tests 6-bit vs 8-bit palette scaling."""
import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lgres import ResFile
from PIL import Image
rf = ResFile.open(sys.argv[1]); out = sys.argv[2]
ents = {e.id: e for e in rf.entries}
for bid in sorted(ents):
    bm = rf.load(ents[bid])
    if len(bm) < 16 or bm[4] != 2: continue
    w, h, row = struct.unpack_from('<hhH', bm, 8)
    pal = rf.load(ents[bid + 1])
    mx = max(pal)
    scale = 255 / 63 if mx < 64 else 1
    print(f'0x{bid:04x}: {w}x{h} row={row} log2={bm[14]},{bm[15]}  palette max={mx} -> {"6-bit VGA" if mx < 64 else "8-bit"}')
    img = Image.frombytes('P', (w, h), bytes(bm[16:16 + row * h]))
    img.putpalette([min(255, round(v * scale)) for v in pal])
    img.convert('RGB').save(f'{out}/terr4_{bid:04x}.png')
