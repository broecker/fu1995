#!/usr/bin/env python3
"""The FBO's rooms (CDROM/GENPILE/FBOnnRES.RES): lists each scene's cubes, walls and objects.

    fbo.py FBO00RES.RES...

The format is in docs/FORMATS.md, "The FBO".
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lgres import ResFile

SCENE = 0x14
END = 3  # object kind that closes the list
MAX_CUBES, MAX_WALLS, MAX_OBJECTS = 16, 6, 20
SIDES = ("north", "south", "east", "west", "ceiling", "floor")


def parse(data: bytes) -> dict:
    pos = 0

    def take(fmt: str) -> tuple:
        nonlocal pos
        values = struct.unpack_from("<" + fmt, data, pos)
        pos += struct.calcsize("<" + fmt)
        return values

    def count(limit: int, what: str) -> int:
        n = take("H")[0]
        if n > limit:
            raise ValueError(f"{n} {what}, at most {limit} expected")
        return n

    def fixes(n: int) -> tuple:
        return tuple(v / 65536 for v in take(f"{n}i"))

    scene = {"start": fixes(3), "angles": take("3H"), "cubes": [], "objects": []}
    for _ in range(count(MAX_CUBES, "cubes")):
        corner = take("3i")
        walls = [take("3H") for _ in range(count(MAX_WALLS, "walls"))]
        count(0, "objects in a cube")
        scene["cubes"].append((corner, walls))
    scene["size"] = fixes(2)
    for _ in range(MAX_OBJECTS):
        kind = take("H")[0]
        if kind == END:
            break
        group, model, action = take("BIB")
        position = fixes(3)
        heading = take("H")[0] * 360 / 65536
        scene["objects"].append(dict(kind=kind, group=group, model=model, action=action,
                                     position=position, heading=heading, flags=take("5B"),
                                     scale=fixes(1)[0]))
    return scene


def main() -> None:
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for path in sys.argv[1:]:
        res = ResFile.open(path)
        scene = parse(res.load(next(e for e in res.entries if e.id == SCENE)))
        x, y, z = scene["start"]
        print(f"{path}: start ({x:.3f}, {y:.3f}, {z:.3f}), "
              f"heading {scene['angles'][2] * 360 / 65536:.0f}")
        for corner, walls in scene["cubes"]:
            print(f"  cube {corner}: " + ", ".join(
                f"{SIDES[side]} {texture:#x}{' see-through' if clear else ''}"
                for side, clear, texture in walls))
        for i, o in enumerate(scene["objects"]):
            x, y, z = o["position"]
            print(f"  object {i:2}: model {o['model']:#x} at ({x:.3f}, {y:.3f}, {z:.3f}), "
                  f"heading {o['heading']:3.0f}, scale {o['scale']:.3f}, group {o['group']:#x}, "
                  f"action {o['action']}, flags {o['flags']}")


if __name__ == "__main__":
    main()
