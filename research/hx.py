#!/usr/bin/env python3
"""hx.py FILE [offset] [length] [width] : hex + ascii dump."""
import sys
data = open(sys.argv[1], 'rb').read()
off = int(sys.argv[2], 0) if len(sys.argv) > 2 else 0
n = int(sys.argv[3], 0) if len(sys.argv) > 3 else 128
w = int(sys.argv[4], 0) if len(sys.argv) > 4 else 16
for p in range(off, min(off + n, len(data)), w):
    chunk = data[p:p + w]
    print(f"{p:08x}  {' '.join(f'{b:02x}' for b in chunk):<{w*3}} {''.join(chr(b) if 32 <= b < 127 else '.' for b in chunk)}")
