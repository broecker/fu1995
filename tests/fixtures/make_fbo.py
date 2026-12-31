#!/usr/bin/env python3
"""Writes a custom area's FBO, fbo.glb: a plain box with
a place for everything that can be clicked, to test with and to start one's own
from (docs/CUSTOM_FBO.md). Needs numpy and Pillow.

  make_fbo.py [FILE]    default: fbo.glb beside this script"""

import io
import json
import math
import pathlib
import struct
import sys

import numpy as np
from PIL import Image

# In metres, glTF's way: x to the east, y up, z to the south.
WIDTH, DEPTH, HEIGHT = 8.0, 6.0, 2.7
W, N = WIDTH / 2, DEPTH / 2

blob = bytearray()
views, accessors, meshes, nodes = [], [], [], []


def view(data):
    blob.extend(b"\0" * (-len(blob) % 4))
    views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data)})
    blob.extend(data)
    return len(views) - 1


def accessor(array, kind, form):
    a = {"bufferView": view(array.tobytes()), "componentType": form,
         "count": len(array), "type": kind}
    if kind == "VEC3":
        a |= {"min": array.min(0).tolist(), "max": array.max(0).tolist()}
    accessors.append(a)
    return len(accessors) - 1


def mesh(quads, material):
    """Quads of four corners; the texture is a metre wide and high."""
    corners, uvs, triangles = [], [], []
    for q in quads:
        q = np.array(q, float)
        first = len(corners)
        across, down = q[1] - q[0], q[3] - q[0]
        size = np.linalg.norm(across), np.linalg.norm(down)
        corners += q.tolist()
        uvs += [[0, 0], [size[0], 0], [size[0], size[1]], [0, size[1]]]
        triangles += [first, first + 1, first + 2, first, first + 2, first + 3]
    meshes.append({"primitives": [{
        "attributes": {
            "POSITION": accessor(np.array(corners, np.float32), "VEC3", 5126),
            "TEXCOORD_0": accessor(np.array(uvs, np.float32), "VEC2", 5126)},
        "indices": accessor(np.array(triangles, np.uint16), "SCALAR", 5123),
        "material": material}]})
    return len(meshes) - 1


def upright(x0, z0, x1, z1, low, high):
    return [[x0, high, z0], [x1, high, z1], [x1, low, z1], [x0, low, z0]]


def level(x0, z0, x1, z1, y):
    return [[x0, y, z0], [x1, y, z0], [x1, y, z1], [x0, y, z1]]


def box(x0, z0, x1, z1, low, high):
    return [upright(x0, z0, x1, z0, low, high), upright(x1, z0, x1, z1, low, high),
            upright(x1, z1, x0, z1, low, high), upright(x0, z1, x0, z0, low, high),
            level(x0, z0, x1, z1, high)]


def node(name, x=0.0, y=0.0, z=0.0, heading=0.0, **more):
    """`heading`: degrees clockwise from north, where its front points."""
    half = math.radians(-heading) / 2
    nodes.append({"name": name, "translation": [x, y, z],
                  "rotation": [0, math.sin(half), 0, math.cos(half)]} | more)


FLOOR, WALLS, GLASS, WOOD = range(4)
node("floor", mesh=mesh([level(-W, -N, W, N, 0)], FLOOR))
node("walls", mesh=mesh([
    level(-W, -N, W, N, HEIGHT),
    upright(-W, N, -W, -N, 0, HEIGHT), upright(W, -N, W, N, 0, HEIGHT),
    upright(W, N, -W, N, 0, HEIGHT),
    # The north wall has a window from side to side.
    upright(-W, -N, W, -N, 0, 0.8), upright(-W, -N, W, -N, 2.3, HEIGHT)], WALLS))
node("window", mesh=mesh([upright(-W, -N, W, -N, 0.8, 2.3)], GLASS))
node("table", mesh=mesh(box(-3.3, -0.7, -0.1, 0.1, 0, 0.75), WOOD))

node("fbo_start", 1.5, 0, 1.5, heading=-20)
for i, plane in enumerate(["extra", "decathlon", "pitts", "sukhoi", "grob"]):
    node("fbo_" + plane, -3.0 + 0.62 * i, 0.75, -0.3, heading=-30)
node("fbo_map", 3.3, 0, -2.2)
node("fbo_lessons", -W, 1.6, 1.5, heading=90)
node("fbo_logbook", W, 1.6, -0.8, heading=270)
node("fbo_hoops", W, 1.7, 0.6, heading=270)
node("fbo_options", -0.6, 1.7, N, heading=0)
node("fbo_exit", 0.8, 2.4, N, heading=0)
node("fbo_drink", 3.4, 0, 2.5, heading=0)
node("fbo_credits", -2.6, 0, 2.5, heading=0)

checks = np.full((64, 64, 3), 150, np.uint8)
checks[:32, :32] = checks[32:, 32:] = 120
picture = io.BytesIO()
Image.fromarray(checks).save(picture, "PNG")

gltf = {
    "asset": {"version": "2.0", "generator": "make_fbo.py"},
    "scene": 0,
    "scenes": [{"nodes": list(range(len(nodes)))}],
    "nodes": nodes, "meshes": meshes, "accessors": accessors,
    "materials": [
        {"name": "floor", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}},
        {"name": "walls", "pbrMetallicRoughness": {
            "baseColorFactor": [0.75, 0.7, 0.55, 1]}},
        {"name": "glass", "alphaMode": "BLEND", "pbrMetallicRoughness": {
            "baseColorFactor": [0.8, 0.9, 1, 0.1]}},
        {"name": "wood", "extensions": {"KHR_materials_unlit": {}},
         "pbrMetallicRoughness": {"baseColorFactor": [0.25, 0.13, 0.06, 1]}}],
    "textures": [{"source": 0}],
    "images": [{"bufferView": view(picture.getvalue()), "mimeType": "image/png"}],
    "extensionsUsed": ["KHR_materials_unlit"],
}
blob.extend(b"\0" * (-len(blob) % 4))
gltf |= {"bufferViews": views, "buffers": [{"byteLength": len(blob)}]}
text = json.dumps(gltf, separators=(",", ":")).encode()
text += b" " * (-len(text) % 4)
path = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else (
    pathlib.Path(__file__).parent / "fbo.glb")
path.write_bytes(
    struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(text) + 8 + len(blob)) +
    struct.pack("<I4s", len(text), b"JSON") + text +
    struct.pack("<I4s", len(blob), b"BIN\0") + blob)
print(path, path.stat().st_size, "bytes")
