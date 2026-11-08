#!/usr/bin/env python3
"""Hoop courses: HD/GENPILE/HOOPnnn.DAT (see docs/FORMATS.md).

  hoops.py GENPILE_DIR            one line per course, checked against its ghost
  hoops.py GENPILE_DIR HOOP000    the course's high scores and hoops

Positions are printed in game metres (x east, y north, as the recordings use
them): the file's texels times 3, its y negated, plus its wrap counts times
4608 m.
"""
import math
import os
import struct
import sys

HEADER, HOOP = 0x134, 0x44
WORLD = 1536  # texels: the repeat of an SM-sized world (2 x 3 tiles x 256)
AIRCRAFT = ['Extra', 'Decathlon', 'Pitts', 'Sukhoi', 'Grob']
AREAS = ['Denali', 'Sugarloaf', 'Sedona', 'Springfield', 'Sky Bryce', 'Dinan']


def course(path):
    d = open(path, 'rb').read()
    scores = []
    for i in range(5):
        row = struct.unpack_from('<4ii', d, 20 * i)
        name = d[0x64 + 20 * i:0x78 + 20 * i].split(b'\0')[0].decode('latin1')
        craft = struct.unpack_from('<i', d, 0xC8 + 4 * i)[0]
        scores.append(dict(splits=[t / 65536 for t in row[:4]], misses=row[4],
                           pilot=name, aircraft=(craft - 6) // 16))
    count = struct.unpack_from('<h', d, 0xDC)[0]
    hoops = []
    for k in range(count):
        v = struct.unpack_from('<4i3i9i2h', d, HEADER + HOOP * k)
        x, y, z = (t / 65536 for t in v[4:7])
        wx, wy = v[16], v[17]
        m = [t / 65536 for t in v[7:16]]
        hoops.append(dict(position=((x + wx * WORLD) * 3, -(y + wy * WORLD) * 3,
                                    z * 3),
                          matrix=m, wraps=(wx, wy),
                          scale=math.sqrt(sum(t * t for t in m[0:3]))))
    assert len(d) == HEADER + HOOP * count, path
    return scores, hoops


def ghost(path):
    """(area, aircraft, [(time, x, y, z)]) of a recording."""
    b = open(path, 'rb').read()
    area, craft = struct.unpack_from('<ii', b, 1)
    samples = []
    for k in range((len(b) - 18) // 4008):
        o = 18 + 4008 * k
        last = struct.unpack_from('<i', b, o + 4004)[0]
        for r in range(last + 1):
            samples.append([t / 65536
                            for t in struct.unpack_from('<4i', b, o + 80 * r)])
    return area, craft, samples


def misses(hoops, samples):
    """Closest approach of the ghost to each hoop (horizontal, vertical; m),
    comparing positions modulo the world's repeat (the ghost wraps)."""
    w = WORLD * 3

    def wd(a, b):
        d = (a - b) % w
        return min(d, w - d)

    out = []
    for h in hoops:
        x, y, z = h['position']
        best = min((math.hypot(wd(s[1], x), wd(s[2], y)), abs(s[3] - z))
                   for s in samples)
        out.append(best)
    return out


def main():
    folder = sys.argv[1]
    names = sorted(f[:-4] for f in os.listdir(folder)
                   if f.upper().startswith('HOOP') and f.upper().endswith('.DAT'))
    if len(sys.argv) > 2:
        names = [n for n in names if n.upper() == sys.argv[2].upper()]
    for n in names:
        scores, hoops = course(os.path.join(folder, n + '.DAT'))
        area, craft, samples = ghost(os.path.join(folder, n + 'G.REC'))
        m = sorted(h for h, v in misses(hoops, samples))
        mv = sorted(v for h, v in misses(hoops, samples))
        print(f'{n} course {int(n[4:], 8):3d}  {AREAS[area]:11s} '
              f'{len(hoops):2d} hoops  ghost {AIRCRAFT[craft]:9s} '
              f'best {scores[0]["splits"][3]:5.1f} s ({scores[0]["pilot"]})  '
              f'misses median {m[len(m) // 2]:.0f} / {mv[len(mv) // 2]:.0f} m, '
              f'worst {m[-1]:.0f} / {mv[-1]:.0f} m')
        if len(sys.argv) > 2:
            for s in scores:
                print(f'    {s["pilot"]:12s} {AIRCRAFT[s["aircraft"]]:9s} '
                      + ' '.join(f'{t:6.2f}' for t in s['splits'])
                      + f'  missed {s["misses"]}')
            for k, h in enumerate(hoops):
                x, y, z = h['position']
                print(f'    hoop {k:2d} ({x:7.1f}, {y:7.1f}, {z:6.1f}) m  '
                      f'scale {h["scale"]:.3f}  wraps {h["wraps"]}  facing '
                      f'({-h["matrix"][0]:+.2f}, {h["matrix"][1]:+.2f}, '
                      f'{-h["matrix"][2]:+.2f})')


if __name__ == '__main__':
    main()
