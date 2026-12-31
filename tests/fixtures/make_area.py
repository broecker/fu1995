#!/usr/bin/env python3
"""Writes areas/madeup.zip, the custom area of the tests: 2 x 1 tiles of a
slope that rises 32 m per tile to the east, with a level strip for the runway.
Needs numpy and Pillow."""

import io
import pathlib
import zipfile

import numpy as np
from PIL import Image

CONF = """\
# Not a real place.
format = 1
name = Madeup
region = Nowhere
airport = Madeup Field
columns = 2
rows = 1
photo.pixels = 64
photo.date = 2023-07
season = summer
sun = 90 30
height.base = 1500
height.step = 0.1
airfield = 40 -105
elevation.feet = 5000
start.taxiway = 200 -384 1 0
start.runway = 1200 -384 -1 0
map.offset = 5 -10
credit = nobody; made up
"""

x = np.arange(129)
heights = np.tile(1000 + 5 * x, (65, 1))  # 0.5 m per sample
heights[28:37] = 1200  # 1,620 m
photo = np.zeros((64, 128, 3), np.uint8)
photo[:, :64] = (200, 40, 40)
photo[:, 64:] = (40, 40, 200)
sign = np.zeros((24, 32, 4), np.uint8)
sign[4:20, 4:28] = (30, 160, 60, 255)  # clear around it

water = np.zeros((128, 256), np.uint8)
water[32:64, 128:192] = 255  # a lake of 384 x 192 m


def picture(array, form, **options):
    out = io.BytesIO()
    Image.fromarray(array).save(out, form, **options)
    return out.getvalue()


path = pathlib.Path(__file__).parent / "areas" / "madeup.zip"
with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
    for name, data in [
        ("area.conf", CONF),
        ("heights.png", picture(heights.astype(np.uint16), "PNG")),
        ("photo.jpg", picture(photo, "JPEG", quality=95, subsampling=0)),
        ("map.png", picture(sign, "PNG")),
        ("water.png", picture(water, "PNG")),
    ]:
        z.writestr(zipfile.ZipInfo(name), data, zipfile.ZIP_DEFLATED)
print(path, path.stat().st_size, "bytes")
