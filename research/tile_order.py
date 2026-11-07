"""Find the arrangement of the 77 detailed 65x65 height tiles by edge continuity."""
import os, sys, struct
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lgres import ResFile
rf = ResFile.open(sys.argv[1]); ents = {e.id: e for e in rf.entries}
cols, rows = struct.unpack_from('<ii', rf.load(ents[0x0808]))[:2]
tiles = [np.frombuffer(rf.items(ents[0x0909 + 19 * t])[1], np.uint8).reshape(65, 65).astype(int) for t in range(cols * rows)]
def score(W, H, colmajor, flipx=False, flipy=False):
    idx = lambda x, y: (x * H + y) if colmajor else (y * W + x)
    seams = []
    for y in range(H):
        for x in range(W):
            a = tiles[idx(x, y)]
            if x + 1 < W:
                b = tiles[idx(x + 1, y)]
                seams.append(np.abs(a[:, -1] - b[:, 0]).mean() if not flipx else np.abs(a[:, 0] - b[:, -1]).mean())
            if y + 1 < H:
                b = tiles[idx(x, y + 1)]
                seams.append(np.abs(a[-1, :] - b[0, :]).mean() if not flipy else np.abs(a[0, :] - b[-1, :]).mean())
    return np.mean(seams), np.max(seams)
print('header: cols', cols, 'rows', rows)
for W, H in ((cols, rows), (rows, cols)):
    for cm in (False, True):
        for fx in (False, True):
            for fy in (False, True):
                m, mx = score(W, H, cm, fx, fy)
                print(f'{W}x{H} {"col" if cm else "row"}-major flipx={fx:d} flipy={fy:d}: mean seam diff {m:6.2f}  max {mx:6.2f}')
