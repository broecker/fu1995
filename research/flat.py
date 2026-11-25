"""Write a flat image of linear memory 0..size from a DOSBox dump (file offset 0 = linear base)."""
import sys, os
src, dst, base = sys.argv[1], sys.argv[2], int(sys.argv[3], 0)
size = int(sys.argv[4], 0) if len(sys.argv) > 4 else 0x4000000
with open(src, 'rb') as f:
    data = f.read(size - base) if base < size else b''
img = bytearray(size)
img[base:base + len(data)] = data
open(dst, 'wb').write(img)
