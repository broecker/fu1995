#!/usr/bin/env python3
"""fu_area on made-up photos and heights: no downloads. Run it from anywhere;
it needs what is in requirements.txt."""

import io
import pathlib
import subprocess
import sys
import tempfile
import unittest
import zipfile

import numpy as np
import rasterio
from PIL import Image

HERE = pathlib.Path(__file__).parent
sys.path.insert(0, str(HERE))

import area  # noqa: E402

RECIPE = """
name = "Test"
airfield = [46.5, 9.9]
elevation_feet = 5000
columns = 3
rows = 2
tiles_west = 1
tiles_north = 1
photo_pixels = 64
credit = "nobody"
lakes = false
[[runways]]
ends = [[46.5, 9.9], [46.5, 9.91]]
width = 30
[start]
runway = [46.5, 9.9005, 90]
taxiway = [46.5005, 9.9095, 270]
"""


def write(path, data, grid, west, north, size):
    data = np.atleast_3d(data).transpose(2, 0, 1)
    with rasterio.open(
        path, "w", driver="GTiff", crs=grid.crs, count=data.shape[0], dtype=data.dtype,
        height=data.shape[1], width=data.shape[2],
        transform=rasterio.transform.from_origin(west, north, size, size),
    ) as out:  # fmt: skip
        out.write(data)


class Build(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = pathlib.Path(folder.name)
        self.recipe_file = self.folder / "test.toml"
        self.recipe_file.write_text(RECIPE)
        self.recipe = area.Recipe.load(self.recipe_file)
        grid = self.grid = area.Grid(self.recipe)
        # 4 m pixels, 100 m more than the area on every side. The ground rises
        # by 0.1 m a metre to the east; the photo is red west of the airfield.
        rows, columns = (2 * 768 + 200) // 4, (3 * 768 + 200) // 4
        self.west, self.north = grid.west - 100, grid.north + 100
        x = self.west + (np.arange(columns) + 0.5) * 4
        self.heights = np.tile(1000 + 0.1 * x, (rows, 1)).astype(np.float32)
        self.photo = np.zeros((rows, columns, 3), np.uint8)
        self.photo[:, x < 0] = (200, 30, 30)
        self.photo[:, x >= 0] = (30, 30, 200)

    def write(self):
        write(self.folder / "h.tif", self.heights, self.grid, self.west, self.north, 4)
        # The photo in two files.
        half = self.photo.shape[1] // 2
        write(self.folder / "a.tif", self.photo[:, :half], self.grid, self.west, self.north, 4)
        write(self.folder / "b.tif", self.photo[:, half:], self.grid, self.west + 4 * half, self.north, 4)

    def run_tool(self, *arguments):
        return subprocess.run(
            [sys.executable, HERE / "fu_area.py", *map(str, arguments)], capture_output=True, text=True
        )

    def test_build(self):
        self.write()
        f = self.folder
        done = self.run_tool(
            "build", self.recipe_file, "--out", f, "--photo", f / "a.tif", f / "b.tif", "--heights", f / "h.tif"
        )
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("credit: nobody", done.stdout)
        with zipfile.ZipFile(f / "test.zip") as z:
            conf = area.read_conf(z.read("area.conf").decode())
            samples = np.asarray(Image.open(io.BytesIO(z.read("heights.png"))))
            photo = np.asarray(Image.open(io.BytesIO(z.read("photo.jpg"))))
            self.assertNotIn("water.png", z.namelist())
        self.assertEqual(samples.dtype, np.uint16)
        self.assertEqual(samples.shape, (129, 193))
        self.assertEqual(photo.shape, (128, 192, 3))
        heights = samples * float(conf["height.step"]) + float(conf["height.base"])
        # The ground along the north edge, far from the runway: x is 0 at the
        # airfield, which is one tile from the west edge.
        for column in (0, 64, 192):
            self.assertAlmostEqual(heights[0, column], 1000 + 0.1 * (column * 12 - 768), delta=0.11)
        # The runway is 767 m long and level, at the height of its middle.
        strip = heights[64, 64:129]
        self.assertEqual(strip.min(), strip.max())
        self.assertAlmostEqual(strip[0], 1000 + 0.1 * 767 / 2, delta=0.2)
        self.assertGreater(photo[10, 60, 0], 150)
        self.assertGreater(photo[10, 68, 2], 150)
        x, y, east, north = map(float, conf["start.runway"].split())
        self.assertAlmostEqual(x, 768 + 38.4, delta=0.2)
        self.assertAlmostEqual(y, -768, delta=0.2)
        self.assertEqual((east, north), (1, 0))

        self.assertEqual(self.run_tool("check", f / "test.zip").returncode, 0)
        data = bytearray((f / "test.zip").read_bytes())
        data[len(data) // 2] ^= 0xFF
        (f / "test.zip").write_bytes(data)
        self.assertEqual(self.run_tool("check", f / "test.zip").returncode, 1)

    def test_holes(self):
        self.photo = self.photo[:, :-100]
        self.write()
        with self.assertRaisesRegex(area.AreaError, "photos cover only"):
            area.build_photo(self.grid, [self.folder / "a.tif", self.folder / "b.tif"], 64)
        self.heights[50, 50] = np.nan
        self.write()
        area.build_heights(self.grid, [self.folder / "h.tif"])  # one is nothing
        self.heights[:100] = np.nan
        self.write()
        with self.assertRaisesRegex(area.AreaError, "heights cover only"):
            area.build_heights(self.grid, [self.folder / "h.tif"])

    def test_lakes(self):
        # A lake a kilometre across, in 30 m pixels, on ground that slopes.
        mask = np.zeros((70, 90), np.uint8)
        mask[20:50, 30:60] = 2
        mask[60:65, 10:80] = 3  # a river
        write(self.folder / "w.tif", mask, self.grid, self.grid.west - 100, self.grid.north + 100, 30)
        self.write()
        lakes = area.build_lakes(self.grid, [self.folder / "w.tif"])
        self.assertEqual(lakes.shape, (256, 384))
        self.assertAlmostEqual(lakes.sum() * 36, 900 * 900, delta=20000)
        heights = area.build_heights(self.grid, [self.folder / "h.tif"])
        before = heights.copy()
        (level,) = area.level_lakes(heights, lakes)
        rows, columns = np.nonzero(lakes)
        # The corners of every square with water in it.
        for i in (0, 1):
            for j in (0, 1):
                self.assertTrue((heights[rows // 2 + i, columns // 2 + j] == np.float32(level)).all())
        self.assertAlmostEqual(level, before[64, int((-100 + 45 * 30) / 12)], delta=1.5)
        self.assertTrue((heights[:20, :20] == before[:20, :20]).all())

    def test_recipes(self):
        for path in (HERE / "recipes").glob("*.toml"):
            area.Recipe.load(path)

        def refused(old, new, why, name="test"):
            path = self.folder / f"{name}.toml"
            path.write_text(RECIPE.replace(old, new))
            with self.assertRaisesRegex(area.AreaError, why):
                area.Recipe.load(path)

        refused("", "", "the game has", name="sedona")
        refused("columns = 3", "columns = 0", "tiles")
        refused("columns = 3", "colums = 3", "colums")
        refused("photo_pixels = 64", "photo_pixels = 100", "power of two")
        refused("[46.5, 9.91]", "[46.5, 9.99]", "outside")
        refused("columns = 3", "columns =", "test.toml")


if __name__ == "__main__":
    unittest.main()
