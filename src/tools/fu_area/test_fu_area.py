#!/usr/bin/env python3
"""fu_area on made-up photos and heights: no downloads. Run it from anywhere;
it needs what is in requirements.txt."""

import io
import pathlib
import struct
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
import sources  # noqa: E402
import sunlight  # noqa: E402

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


def recording(x, y, z, number=-1, aircraft=1, size=(18, 12), climb=10):
    """A minute's flight to the east, in the game's format: two blocks."""
    data = struct.pack("<BiIBII", 1, number, aircraft, 0, *size)
    for first in (0, 50):
        block = b""
        for i in range(first, first + (50 if first == 0 else 11)):
            values = [i, x + 20 * i, y, z + climb * i, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0]
            block += struct.pack("<20i", *(round(v * 65536) for v in values))
        data += block.ljust(4000, b"\0") + struct.pack("<2i", 50, len(block) // 80 - 1)
    return data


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
        sign = Image.new("RGBA", (40, 30), (0, 90, 0, 255))
        sign.save(f / "sign.png")
        sign.convert("RGB").save(f / "greetings.jpeg")
        placed = 'credit = "nobody"\nmap_picture = "sign.png"\nmap_offset = [3, -4]\nsun = [155, 45.5]\nremove_sunlight = true'
        placed += '\nloading_picture = "greetings.jpeg"'
        placed += '\ntowplane = "tow.rec"'
        (f / "tow.rec").write_bytes(recording(768 + 38.4 + 25, -768, 1000 + 0.1 * 767 / 2, aircraft=2))
        placed += '\nfbo = "room.glb"\nfbo_height = 2.5'
        room = (HERE.parents[2] / "tests/fixtures/fbo.glb").read_bytes()
        (f / "room.glb").write_bytes(room)
        self.recipe_file.write_text(
            RECIPE.replace('credit = "nobody"', placed) + "fbo = [46.5, 9.9, 180]\n"
        )
        done = self.run_tool(
            "build", self.recipe_file, "--out", f, "--photo", f / "a.tif", f / "b.tif", "--heights", f / "h.tif"
        )
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("credit: nobody", done.stdout)
        self.assertIn("sunlight removed", done.stdout)
        self.assertIn("tow plane: Pitts S-2B, starts 25 m", done.stdout)
        with zipfile.ZipFile(f / "test.zip") as z:
            conf = area.read_conf(z.read("area.conf").decode())
            samples = np.asarray(Image.open(io.BytesIO(z.read("heights.png"))))
            photo = np.asarray(Image.open(io.BytesIO(z.read("photo.jpg"))))
            self.assertNotIn("water.png", z.namelist())
            self.assertEqual(z.read("fbo.glb"), room)
            self.assertEqual(z.read("loading.jpg"), (f / "greetings.jpeg").read_bytes())
            self.assertEqual(Image.open(io.BytesIO(z.read("map.png"))).size, (40, 30))
        self.assertEqual(conf["map.offset"], "3 -4")
        self.assertEqual(conf["sun"], "155 45.5")
        self.assertEqual(conf["fbo"], "768.0 -768.0 0.00000 -1.00000")
        self.assertEqual(conf["fbo.height"], "2.5")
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

        # A flight for the tow plane, 30 m ahead of the glider; then some that
        # can't be it, which leave the area as it was.
        flight = f / "flight.rec"
        good = (x + 30, y, strip[0] + 1)
        flight.write_bytes(recording(*good))
        done = self.run_tool("towplane", f / "test.zip", flight)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("tow plane: Decathlon, starts 30 m from the glider, 1:00 min, up to 600 m", done.stdout)
        whole = (f / "test.zip").read_bytes()
        for wrong, why in (
            (recording(*good, number=2), "other terrain"),
            (recording(*good, size=(12, 12)), "other terrain"),
            (recording(*good, aircraft=4), "the glider"),
            (recording(x + 300, y, good[2]), "300 m from"),
            (recording(*good[:2], good[2] + 50), "51 m over the ground"),
            (recording(*good)[:-9], "not a recorded flight"),
        ):
            flight.write_bytes(wrong)
            done = self.run_tool("towplane", f / "test.zip", flight)
            self.assertEqual(done.returncode, 1)
            self.assertIn(why, done.stderr)
            self.assertEqual((f / "test.zip").read_bytes(), whole)
        with zipfile.ZipFile(f / "test.zip") as z:
            self.assertEqual(z.read("towplane.rec"), recording(*good))
            self.assertEqual(z.read("fbo.glb"), room)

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
        area.build_heights(self.grid, [[self.folder / "h.tif"]])  # one is nothing
        self.heights[:100] = np.nan
        self.write()
        with self.assertRaisesRegex(area.AreaError, "heights cover only"):
            area.build_heights(self.grid, [[self.folder / "h.tif"]])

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
        heights = area.build_heights(self.grid, [[self.folder / "h.tif"]])
        before = heights.copy()
        (level,) = area.level_lakes(heights, lakes)
        rows, columns = np.nonzero(lakes)
        # The corners of every square with water in it.
        for i in (0, 1):
            for j in (0, 1):
                self.assertTrue((heights[rows // 2 + i, columns // 2 + j] == np.float32(level)).all())
        self.assertAlmostEqual(level, before[64, int((-100 + 45 * 30) / 12)], delta=1.5)
        self.assertTrue((heights[:20, :20] == before[:20, :20]).all())

    def test_even_lakes(self):
        # Blue water with glare in it, over the area's south edge; a pond.
        lakes = np.zeros((256, 384), bool)
        lakes[56:, 100:300] = True
        lakes[10:20, 10:20] = True
        photo = np.full((512, 768, 3), (90, 80, 60), np.uint8)
        photo[np.kron(lakes, np.ones((2, 2), bool))] = (10, 50, 90)
        photo[300:400, 200:400] = (200, 200, 200)
        photo[480:, 400:420] = (150, 150, 160)
        photo[112:118, 300:500] = (60, 140, 130)  # shallows, 18 m of them
        before = photo.copy()
        self.assertEqual(area.even_lakes(photo, lakes), 1)
        self.assertTrue((photo[250:, 320:480] == (10, 50, 90)).all())
        # Glare goes nearer to the shore too; land, ponds and shallows stay.
        self.assertLess(photo[350, 240].max(), 100)
        land = ~np.kron(lakes, np.ones((2, 2), bool))
        self.assertTrue((photo[land] == before[land]).all())
        self.assertTrue((photo[:112] == before[:112]).all())
        self.assertTrue((photo[112:118, 300:500] == before[112:118, 300:500]).all())

    def test_sunlight(self):
        # A steep mountain and a lake, 3 m a pixel, photographed under a low sun.
        size, sun = 3.0, (155, 35)
        y, x = np.mgrid[0:600, 0:600] * size
        away = np.hypot(x - 900, y - 1000)
        heights = np.maximum(0, 700 - 1.2 * away).astype(np.float32)
        random = np.random.default_rng(1)
        ground = 0.2 * np.exp(0.15 * random.standard_normal(x.shape))
        facing, sky = sunlight.slopes(heights, size, sun)
        lit = sunlight.in_sun(heights, size, sun)
        # In the north-north-west of it lies its shadow.
        self.assertEqual(lit[int(1000 - 750) // 3, int(900 - 350) // 3], 0)
        self.assertEqual(lit[int(1000 + 750) // 3, int(900 + 350) // 3], 1)
        colours = []
        for open_sky, shade in ((0.3, 0.1), (0.3, 0.12), (0.5, 0.25)):
            light = lit * (np.clip(facing, 0, 1) + open_sky * sky) + (1 - lit) * shade * sky
            colours.append(sunlight.from_linear(ground * light))
        photo = np.round(np.stack(colours, -1) * 255).astype(np.uint8)
        lakes = np.zeros((300, 300), bool)
        lakes[250:290, 20:80] = True
        before = photo.copy()
        shaded = sunlight.remove(photo, heights, sun, 1800, lakes)
        self.assertAlmostEqual(shaded, 1 - lit.mean(), delta=0.03)
        self.assertTrue((photo[502:578, 42:158] == before[502:578, 42:158]).all())

        def middles(picture):
            """Of the sunny slope, the other slope or shadow, and flat ground."""
            linear = sunlight.to_linear(picture[20:480, :, 1])
            here, face = lit[20:480], facing[20:480]
            flat = np.sin(np.radians(sun[1]))
            return [np.median(linear[p]) for p in ((face > flat + 0.2), here < 0.02, (here > 0.98) & (abs(face - flat) < 0.01))]

        sunny, dark, flat = middles(before)
        self.assertGreater(sunny / flat, 1.3)
        self.assertLess(dark / flat, 0.25)
        sunny, dark, flat = middles(photo)
        self.assertAlmostEqual(sunny / flat, 1, delta=0.1)
        self.assertAlmostEqual(dark / flat, 1, delta=0.2)

    def test_american_sources(self):
        def item(name, date):
            return {"id": name, "properties": {"datetime": f"{date}T16:00:00Z"}}

        items = [
            item("ca_m_3912001_ne_10_060_20220721", "2022-07-21"),
            item("nv_m_3912001_ne_10_060_20220614", "2022-06-14"),
            item("ca_m_3912001_ne_10_030_20240727", "2024-07-27"),
            item("co_m_4010563_sw_13_030_20230925_20240104", "2023-09-25"),
        ]
        names = lambda year: [i["id"][:2] + i["properties"]["datetime"][:4] for i in sources.newest_quads(items, year)]  # noqa: E731
        self.assertEqual(names(0), ["ca2024", "co2023"])
        self.assertEqual(names(2022), ["ca2022"])
        pieces, _ = sources.usgs_heights((-120.1, 39.2, -119.9, 39.3), 4)
        self.assertEqual([p.id for p in pieces], ["USGS_13_n40w121", "USGS_13_n40w120"])

    def test_new_zealand(self):
        # As the files say themselves.
        self.assertEqual(sources.sheet_bounds("CA13"), (1300000, 5046000, 1324000, 5082000))
        self.assertEqual(sources.sheet_bounds("AS21"), (1492000, 6198000, 1516000, 6234000))
        self.assertEqual(sources.sheet_bounds("CA11_5000_0203"), (1256800, 5074800, 1259200, 5078400))
        with self.assertRaisesRegex(sources.SourceError, "no photo source"):
            sources.photo_source("nobody")
        with self.assertRaisesRegex(sources.SourceError, "which survey"):
            sources.photo_source("linz")((169, -45, 169.1, -44.9), 2, 0)
        self.assertEqual(area.readable("Wānaka, Graubünden ©"), "Wanaka, Graubünden ©")

    def test_two_heights(self):
        # The better source covers the west, 20 m above the other one.
        y, x = np.mgrid[0:100, 0:200]
        other = (500 + 0.5 * x + 0.2 * y).astype(np.float32)
        best = np.where(x < 80, other + 20, np.nan).astype(np.float32)
        joined = area.filled(best, other, 12)
        self.assertTrue((joined[:, :80] == best[:, :80]).all())
        off = joined - other
        self.assertLess(np.abs(np.diff(off, axis=1)).max(), 1.5)
        far = 80 + int(area.JOIN / 12) + 1
        np.testing.assert_allclose(off[:, far:], 0, atol=1e-3)
        self.assertTrue((area.filled(np.full_like(other, np.nan), other, 12) == other).all())

    def test_other_suns(self):
        # Everything is as bright as the slope to the east; only the outline, the
        # area's west tile, has another sun.
        corners = [[46.52, 9.88], [46.52, 9.9], [46.48, 9.9], [46.48, 9.88]]
        self.recipe.sun, self.recipe.remove_sunlight = (90, 40), True
        self.recipe.other_suns = [{"sun": (270, 40), "outline": corners}]
        self.recipe.check()
        mask = area.inside(self.grid, corners)
        self.assertEqual(mask.shape, (256, 384))
        self.assertTrue(mask[:, :127].all() and not mask[:, 129:].any())
        x = np.arange(384) * 6
        heights = np.tile(1000 + 0.3 * x, (256, 1)).astype(np.float32)
        photo = np.full((512, 768, 3), 100, np.uint8)
        done = list(area.remove_sunlight(photo, heights, self.recipe, self.grid, None))
        self.assertEqual([sun for sun, _ in done], [(90, 40), (270, 40)])
        # The ground rises to the east: it faces the western sun, and got more of it.
        self.assertLess(photo[256, 100, 1], 100)
        self.assertGreater(photo[256, 500, 1], 100)
        self.recipe.other_suns = [{"sun": (270, 40)}]
        with self.assertRaisesRegex(area.AreaError, "outline"):
            self.recipe.check()

    def test_recipes(self):
        for path in (HERE / "recipes").glob("*.toml"):
            recipe = area.Recipe.load(path)
            if recipe.towplane:  # over that area, by a powered airplane
                number, aircraft, size, _ = area.read_recording(pathlib.Path(recipe.towplane).read_bytes())
                self.assertEqual((number, size), (-1, (6 * recipe.columns, 6 * recipe.rows)))
                self.assertLess(aircraft, len(area.TOWPLANES))

        def refused(old, new, why, name="test"):
            path = self.folder / f"{name}.toml"
            path.write_text(RECIPE.replace(old, new))
            with self.assertRaisesRegex(area.AreaError, why):
                area.Recipe.load(path)

        refused("", "", "the game has", name="sedona")
        refused("columns = 3", "columns = 0", "tiles")
        refused("columns = 3", "colums = 3", "colums")
        refused("photo_pixels = 64", "photo_pixels = 100", "power of two")
        refused("lakes = false", "remove_sunlight = true", "where the sun was")
        refused("[46.5, 9.91]", "[46.5, 9.99]", "outside")
        refused("columns = 3", "columns =", "test.toml")


if __name__ == "__main__":
    unittest.main()
