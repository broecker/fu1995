"""Turns photos and heights into an area: a grid of the game's tiles around an
airfield, and the zip file flight_unlimited reads."""

import dataclasses
import io
import math
import os
import pathlib
import re
import struct
import tomllib
import unicodedata
import zipfile

import numpy as np
import rasterio
import rasterio.merge
import rasterio.warp
from PIL import Image, ImageDraw
from rasterio.enums import Resampling
from scipy import ndimage

import sources
import sunlight

TILE = 768.0  # metres
SQUARES = 64  # heights per tile edge, without the shared last one
STEP = TILE / SQUARES
WATER_PIXELS = 128  # per tile
HEIGHT_STEP = 0.1  # metres
JPEG_QUALITY = 90
JOIN = 400.0  # metres over which one source of heights turns into the next
SMALLEST_LAKE = 5000.0  # square metres
LARGE_LAKE = 1e6
TOWPLANE = "towplane.rec"
TOWPLANES = ("Extra 300S", "Decathlon", "Pitts S-2B", "Sukhoi Su-31")  # by the game's number

# What --area already means (sceneryFileName in src/core/FuTerrain.cpp).
GAME_AREAS = (
    "denali sugarloaf sedona springfield skybryce dinan "
    "frontroyal glacier newhampshire bordeaux california"
).split()


class AreaError(Exception):
    """The recipe or the data won't do; the text says why."""


@dataclasses.dataclass
class Recipe:
    id: str
    name: str
    airfield: tuple  # latitude, longitude
    elevation_feet: int
    columns: int
    rows: int
    tiles_west: float
    tiles_north: float
    runways: list
    start: dict
    region: str = ""
    airport: str = ""
    photo_pixels: int = 256
    photo: str = ""
    photo_year: int = 0  # 0: the latest
    photo_date: str = ""
    heights: str | list = ""  # or several, the best first
    season: str = ""
    sun: tuple = ()  # in the photo: degrees clockwise from north, degrees up
    credit: str = ""
    lakes: bool = True
    remove_sunlight: bool = False  # and shadows from the photo; needs `sun`
    other_suns: list = dataclasses.field(default_factory=list)  # parts photographed on other days
    even_lakes: bool = False  # one colour for large lakes, off the shore
    map_picture: str = ""  # a file beside the recipe, up to 64 x 64 pixels
    map_offset: tuple = (0, 0)  # of its picture on the game's map, in pixels
    loading_picture: str = ""  # a .jpg or .png beside the recipe, shown while the area loads
    fbo: str = ""  # a glTF file beside the recipe, .glb: docs/CUSTOM_FBO.md
    fbo_height: float = 0.0  # of its floor over the ground, in metres
    towplane: str = ""  # a flight recorded by flight_unlimited beside the recipe, .rec
    blend: float = 150.0  # metres from a level runway to the ground as it is

    @staticmethod
    def load(path):
        path = pathlib.Path(path)
        with open(path, "rb") as f:
            try:
                values = tomllib.load(f)
            except tomllib.TOMLDecodeError as e:
                raise AreaError(f"{path}: {e}") from e
        try:
            recipe = Recipe(id=path.stem.lower(), **values)
            if recipe.map_picture:
                recipe.map_picture = str(path.parent / recipe.map_picture)
            if recipe.loading_picture:
                recipe.loading_picture = str(path.parent / recipe.loading_picture)
            if recipe.fbo:
                recipe.fbo = str(path.parent / recipe.fbo)
            if recipe.towplane:
                recipe.towplane = str(path.parent / recipe.towplane)
        except TypeError as e:
            raise AreaError(f"{path}: {str(e).replace('Recipe.__init__() ', '')}") from e
        recipe.check()
        return recipe

    def check(self):
        if not re.fullmatch(r"[a-z0-9_-]+", self.id) or self.id.isdigit():
            raise AreaError(f'"{self.id}" can\'t be an area\'s id: use letters, digits, - and _')
        if re.sub("[_-]", "", self.id) in GAME_AREAS:
            raise AreaError(f"the game has an area called {self.id}")
        if self.columns < 1 or self.rows < 1 or self.columns * self.rows > 4096:
            raise AreaError("an area has 1 to 4096 tiles")
        if self.photo_pixels not in (64, 128, 256, 512, 1024, 2048):
            raise AreaError("photo_pixels must be a power of two from 64 to 2048")
        for part in self.other_suns:
            if set(part) != {"sun", "outline"} or len(part["outline"]) < 3:
                raise AreaError("each of other_suns has a sun, and an outline of three places or more")
        for sun in filter(len, [self.sun, *(part["sun"] for part in self.other_suns)]):
            if not (len(sun) == 2 and 0 <= sun[0] <= 360 and 0 < sun[1] <= 90):
                raise AreaError("sun is two numbers: degrees from north, and degrees up")
        if self.remove_sunlight and not self.sun:
            raise AreaError("remove_sunlight needs to know where the sun was: sun = [155, 45]")
        if self.fbo_height and "fbo" not in self.start:
            raise AreaError("fbo_height needs a place for the FBO: fbo in [start]")
        if not 0 <= self.fbo_height <= 100:
            raise AreaError("fbo_height must be from 0 to 100 metres")
        if not self.runways:
            raise AreaError("the airfield needs a runway")
        for text in (self.name, self.region, self.airport, self.credit, self.season):
            if "\n" in text:
                raise AreaError("a text goes over more than one line")
        for place in [*(end for r in self.runways for end in r["ends"]), *self.start.values()]:
            x, y = Grid(self).metres(place[0], place[1])
            if not (0 < x < self.columns * TILE and -self.rows * TILE < y < 0):
                raise AreaError(f"{place} is outside the area")


class Grid:
    """The area's tiles on the ground. Metres are the game's: x east of the west
    edge, y north of the north edge, so negative."""

    def __init__(self, recipe):
        lat, lon = recipe.airfield
        # North up and true to scale at the airfield; 30 km away a metre is
        # still within 0.01 mm of one.
        self.crs = rasterio.CRS.from_proj4(f"+proj=tmerc +lat_0={lat} +lon_0={lon} +k=1 +datum=WGS84 +units=m")
        self.columns, self.rows = recipe.columns, recipe.rows
        self.west = -recipe.tiles_west * TILE
        self.north = recipe.tiles_north * TILE

    def metres(self, lat, lon):
        (x,), (y,) = rasterio.warp.transform("EPSG:4326", self.crs, [lon], [lat])
        return x - self.west, y - self.north

    def pixels(self, per_tile):
        """The transform and shape of a picture with so many pixels per tile."""
        size = TILE / per_tile
        return (
            rasterio.transform.from_origin(self.west, self.north, size, size),
            (self.rows * per_tile, self.columns * per_tile),
        )

    def samples(self):
        """The same for the heights, which stand on the corners of the squares."""
        return (
            rasterio.transform.from_origin(self.west - STEP / 2, self.north + STEP / 2, STEP, STEP),
            (self.rows * SQUARES + 1, self.columns * SQUARES + 1),
        )

    def bounds(self):
        """In degrees, with a little to spare: west, south, east, north."""
        spare = 200.0
        return rasterio.warp.transform_bounds(
            self.crs,
            "EPSG:4326",
            self.west - spare,
            self.north - self.rows * TILE - spare,
            self.west + self.columns * TILE + spare,
            self.north + spare,
        )


def inside(grid, outline):
    """True within an outline of places, WATER_PIXELS per tile."""
    _, (rows, columns) = grid.pixels(WATER_PIXELS)
    corners = [grid.metres(*place) for place in outline]
    size = TILE / WATER_PIXELS
    mask = Image.new("L", (columns, rows))
    ImageDraw.Draw(mask).polygon([(x / size, -y / size) for x, y in corners], fill=1)
    return np.asarray(mask) > 0


def remove_sunlight(photo, heights, recipe, grid, lakes):
    """Takes each sun out of the part of the photo that was taken under it.
    Yields the suns, and how much of their ground lay in mountains' shadows."""
    rest = np.ones(grid.pixels(WATER_PIXELS)[1], bool)
    parts = []
    for other in recipe.other_suns:
        part = inside(grid, other["outline"]) & rest
        rest &= ~part
        parts.append((other["sun"], part))
    for sun, part in [(recipe.sun, rest), *parts]:
        leave = ~part if lakes is None else ~part | lakes
        if not leave.all():
            yield sun, sunlight.remove(photo, heights, sun, recipe.columns * TILE, leave)


def missing(mask, what):
    share = mask.mean()
    if share > 0:
        raise AreaError(f"{what} cover only {100 * (1 - share):.1f}% of the area")


def build_photo(grid, files, per_tile):
    """The photos on the grid: rows x columns x 3."""
    _, shape = grid.pixels(per_tile)
    out = np.zeros((*shape, 3), np.uint8)
    empty = np.ones(shape, bool)
    for path in files:
        with rasterio.open(path) as file:
            # Only where this one lies on the picture.
            left, bottom, right, top = rasterio.warp.transform_bounds(file.crs, grid.crs, *file.bounds)
            size = TILE / per_tile
            c0 = max(0, math.floor((left - grid.west) / size))
            c1 = min(shape[1], math.ceil((right - grid.west) / size))
            r0 = max(0, math.floor((grid.north - top) / size))
            r1 = min(shape[0], math.ceil((grid.north - bottom) / size))
            if r0 >= r1 or c0 >= c1:
                continue
            here = rasterio.transform.from_origin(grid.west + c0 * size, grid.north - r0 * size, size, size)
            finer = file.res[0] < size
            source = np.concatenate([file.read([1, 2, 3]), file.dataset_mask()[None]])
            part = np.zeros((4, r1 - r0, c1 - c0), np.uint8)
            rasterio.warp.reproject(
                source,
                part,
                src_transform=file.transform,
                src_crs=file.crs,
                dst_transform=here,
                dst_crs=grid.crs,
                resampling=Resampling.average if finer else Resampling.bilinear,
            )
            # The last band says where the file has a picture at all.
            fresh = empty[r0:r1, c0:c1] & (part[3] > 127)
            out[r0:r1, c0:c1][fresh] = part[:3].transpose(1, 2, 0)[fresh]
            empty[r0:r1, c0:c1] &= ~fresh
    missing(empty, "the photos")
    return out


def on_grid(files, transform, shape, crs, resampling, only=None):
    """One band of the files, joined, on another grid; NaN where there is none.
    `only`: 1 where the band has this value, else 0."""
    out = np.full(shape, np.nan, np.float32)
    by_crs = {}
    for path in files:
        with rasterio.open(path) as file:
            by_crs.setdefault(file.crs.to_wkt(), []).append(path)
    for wkt, paths in by_crs.items():
        opened = [rasterio.open(p) for p in paths]
        try:
            nodata = opened[0].nodata
            joined, its_transform = rasterio.merge.merge(opened, indexes=[1], nodata=-9999, dtype="float32")
        finally:
            for file in opened:
                file.close()
        joined = joined[0]
        joined[joined == (-9999 if nodata is None else nodata)] = np.nan
        joined[joined == -9999] = np.nan
        if only is not None:
            joined = np.where(np.isnan(joined), np.nan, joined == only).astype(np.float32)
        part = np.full(shape, np.nan, np.float32)
        rasterio.warp.reproject(
            joined,
            part,
            src_transform=its_transform,
            src_crs=rasterio.CRS.from_wkt(wkt),
            src_nodata=np.nan,
            dst_nodata=np.nan,
            dst_transform=transform,
            dst_crs=crs,
            resampling=resampling,
        )
        out = np.where(np.isnan(out), part, out)
    return out


def filled(best, rest, size):
    """The best heights, and the rest where there are none. Two sources differ by
    some metres: next to the best ones the rest are moved by as much as they are
    off there, less and less over JOIN metres, so that there is no step."""
    holes = np.isnan(best)
    if holes.all():
        return rest
    known = ~holes & ~np.isnan(rest)
    if not known.any():
        return np.where(holes, rest, best)
    distance, (row, column) = ndimage.distance_transform_edt(~known, return_indices=True)
    off = np.where(known, best - rest, 0)
    # At the edge, what the nearest one is off; farther away, what those around
    # it are, or every bump on the edge would draw a line across the ground.
    around = ndimage.gaussian_filter(off, 60 / size)
    around /= np.maximum(ndimage.gaussian_filter(known.astype(np.float32), 60 / size), 1e-3)
    away = np.clip(distance * size / JOIN, 0, 1)
    near = np.clip(1 - distance * size / 80, 0, 1)
    move = off[row, column] * near + around[row, column] * (1 - near)
    return np.where(holes, rest + move * (1 - away * away * (3 - 2 * away)), best).astype(np.float32)


def ground(grid, layers, transform, shape):
    """The heights on a grid, from one or more sources' files, the best first."""
    out = None
    for files in layers:
        if out is not None and not np.isnan(out).any():
            break
        if not files:
            continue
        with rasterio.open(files[0]) as file:
            metres = file.res[1] * (111320 if file.crs.is_geographic else 1)
        resampling = Resampling.average if metres < transform.a / 2 else Resampling.bilinear
        layer = on_grid(files, transform, shape, grid.crs, resampling)
        out = layer if out is None else filled(out, layer, transform.a)
    if out is None:
        raise AreaError("there are no heights here")
    missing(np.isnan(out), "the heights")
    return out


def build_heights(grid, layers):
    return ground(grid, layers, *grid.samples())


def build_lakes(grid, files):
    """True on lakes, WATER_PIXELS per tile. The shore runs between the source's
    larger pixels, not along them."""
    transform, shape = grid.pixels(WATER_PIXELS)
    lakes = np.nan_to_num(on_grid(files, transform, shape, grid.crs, Resampling.cubic_spline, only=2)) > 0.5
    labels, count = ndimage.label(lakes)
    sizes = np.bincount(labels.ravel()) * (TILE / WATER_PIXELS) ** 2
    return lakes & (sizes >= SMALLEST_LAKE)[labels]


def level_lakes(heights, lakes):
    """Sets the ground under each lake to its water level. Returns the levels."""
    labels, count = ndimage.label(lakes)
    if not count:
        return []
    # Each height stands between four of the mask's pixels, or 16 with the next
    # ones; one that touches a lake belongs to it.
    k = WATER_PIXELS // SQUARES
    padded = np.pad(labels, k)
    grown = ndimage.maximum_filter(padded, 2 * k + 1)[k::k, k::k]
    own = ndimage.minimum_filter(np.pad(labels, k, mode="edge"), k + 1)[k::k, k::k]
    rows, columns = heights.shape
    grown, own = grown[:rows, :columns], own[:rows, :columns]
    levels = []
    for lake in range(1, count + 1):
        inside = heights[own == lake]
        if not len(inside):
            inside = heights[grown == lake]
        levels.append(float(np.median(inside)))
        heights[grown == lake] = levels[-1]
    return levels


def even_lakes(photo, lakes):
    """Photos of large lakes are a patchwork: every picture has its own blue, and
    the sun glares in some. Gives each the middle colour of its open water, from
    300 m off the shore on; nearer, only the glare goes, and the shallows stay.
    Returns how many lakes it changed."""
    per = photo.shape[0] // lakes.shape[0]  # photo pixels to one of the mask's
    if per < 1:
        raise AreaError(f"even_lakes needs photo_pixels of {WATER_PIXELS} or more")
    size = TILE / WATER_PIXELS
    labels, _ = ndimage.label(lakes)
    padded = np.pad(labels, 1, mode="edge")  # the area's edge is no shore
    changed = 0
    for lake, (rows, columns) in enumerate(ndimage.find_objects(labels), 1):
        around = padded[rows.start : rows.stop + 2, columns.start : columns.stop + 2] == lake
        inside = around[1:-1, 1:-1]
        if inside.sum() * size**2 < LARGE_LAKE:
            continue
        shore = ndimage.distance_transform_edt(around)[1:-1, 1:-1].astype(np.float32) * size
        part = photo[rows.start * per : rows.stop * per, columns.start * per : columns.stop * per]
        small = part[::per, ::per].astype(np.float32)
        open_water = shore > 300
        if not open_water.any():
            continue
        colour = np.median(small[open_water], axis=0)
        # Glare is gray, and water, shallow or deep, has little red.
        red = ndimage.gaussian_filter(small[..., 0], 2)
        glare = np.clip((red - colour[0] - 15) / 25, 0, 1) * np.clip((shore - 20) / 40, 0, 1)
        weight = np.maximum(np.clip((shore - 60) / 240, 0, 1), glare) * inside
        weight = ndimage.zoom(weight, per, order=1, mode="nearest", grid_mode=True)[..., None]
        part[...] = np.round(part + (colour - part) * weight).astype(np.uint8)
        changed += 1
    return changed


def distance_to_strip(grid, a, b, reach):
    """Metres from each height to the line from a to b, for those within reach:
    a slice of the heights and the distances in it."""
    ax, ay = a
    bx, by = b
    c0 = max(0, math.floor((min(ax, bx) - reach) / STEP))
    c1 = min(grid.columns * SQUARES + 1, math.ceil((max(ax, bx) + reach) / STEP) + 1)
    r0 = max(0, math.floor((-max(ay, by) - reach) / STEP))
    r1 = min(grid.rows * SQUARES + 1, math.ceil((-min(ay, by) + reach) / STEP) + 1)
    x, y = np.meshgrid(np.arange(c0, c1) * STEP, -np.arange(r0, r1) * STEP)
    dx, dy = bx - ax, by - ay
    t = np.clip(((x - ax) * dx + (y - ay) * dy) / max(dx * dx + dy * dy, 1e-9), 0, 1)
    return np.s_[r0:r1, c0:c1], np.hypot(x - ax - t * dx, y - ay - t * dy)


def height_at(heights, x, y):
    return float(ndimage.map_coordinates(heights, [[-y / STEP], [x / STEP]], order=1)[0])


def level_runways(grid, heights, recipe):
    """All ground under the runways, and from the taxiway's start to the first of
    them, gets one height: the average of the first runway at its two ends.
    Returns it, and how high those ends were."""
    strips = []
    for runway in recipe.runways:
        a, b = (np.array(grid.metres(*end)) for end in runway["ends"])
        strips.append((a, b, runway["width"] / 2))
    a, b, half = strips[0]
    ends = [height_at(heights, *a), height_at(heights, *b)]
    level = sum(ends) / 2
    taxiway = np.array(grid.metres(*recipe.start["taxiway"][:2]))
    t = np.clip(np.dot(taxiway - a, b - a) / np.dot(b - a, b - a), 0, 1)
    strips.append((taxiway, a + t * (b - a), 15.0))

    # 1 on the strips, falling to 0 at `blend` metres from them. The strip is a
    # square's diagonal wider, so every triangle that touches it is level.
    weight = np.zeros_like(heights)
    for a, b, half in strips:
        flat = half + STEP * math.sqrt(2)
        part, d = distance_to_strip(grid, a, b, flat + recipe.blend)
        w = np.clip(1 - (d - flat) / recipe.blend, 0, 1)
        weight[part] = np.maximum(weight[part], w * w * (3 - 2 * w))
    heights += (level - heights) * weight
    return level, ends


def conf(recipe, base, credit, date):
    grid = Grid(recipe)
    lines = [
        ("format", 1),
        ("name", recipe.name),
        ("region", recipe.region),
        ("airport", recipe.airport),
        ("columns", recipe.columns),
        ("rows", recipe.rows),
        ("photo.pixels", recipe.photo_pixels),
        ("photo.date", date),
        ("season", recipe.season),
        ("sun", " ".join(f"{x:g}" for x in recipe.sun)),
        ("height.base", base),
        ("height.step", HEIGHT_STEP),
        ("airfield", "{:.6f} {:.6f}".format(*recipe.airfield)),
        ("elevation.feet", recipe.elevation_feet),
    ]
    for place, key in (("taxiway", "start.taxiway"), ("runway", "start.runway"), ("fbo", "fbo")):
        if place == "fbo" and place not in recipe.start:
            continue
        lat, lon, heading = recipe.start[place]
        x, y = grid.metres(lat, lon)
        h = math.radians(heading)
        lines.append((key, f"{x:.1f} {y:.1f} {math.sin(h):.5f} {math.cos(h):.5f}"))
    if recipe.fbo_height:
        lines.append(("fbo.height", f"{recipe.fbo_height:g}"))
    if any(recipe.map_offset):
        lines.append(("map.offset", "{} {}".format(*recipe.map_offset)))
    lines.append(("credit", credit))
    return readable("".join(f"{key} = {value}\n" for key, value in lines if value != ""))


def readable(text):
    """The simulator's font ends at U+00FF: it has the ü, but not the ā of Wānaka.
    Such letters lose what is above or below them."""
    return "".join(c if c <= "\u00ff" else unicodedata.normalize("NFD", c)[0] for c in text)


def encoded(array, form, **options):
    out = io.BytesIO()
    Image.fromarray(array).save(out, form, **options)
    return out.getvalue()


def pack(path, recipe, photo, heights, lakes, credit, date):
    """Writes the zip file, whole or not at all."""
    base = math.floor(heights.min())
    samples = np.round((heights - base) / HEIGHT_STEP)
    if samples.max() > 65535:
        raise AreaError("the heights differ by more than 6,553 m")
    files = {
        "area.conf": conf(recipe, base, credit, date).encode(),
        "heights.png": encoded(samples.astype(np.uint16), "PNG"),
        "photo.jpg": encoded(photo, "JPEG", quality=JPEG_QUALITY),
    }
    if lakes is not None and lakes.any():
        files["water.png"] = encoded((lakes * 255).astype(np.uint8), "PNG")
    if recipe.map_picture:
        picture = Image.open(recipe.map_picture)
        if max(picture.size) > 64:
            raise AreaError(f"{recipe.map_picture} is larger than 64 x 64 pixels")
        files["map.png"] = encoded(np.asarray(picture.convert("RGBA")), "PNG")
    if recipe.loading_picture:
        # As it is: the simulator reads both kinds.
        with Image.open(recipe.loading_picture) as picture:
            if picture.format not in ("JPEG", "PNG"):
                raise AreaError(f"{recipe.loading_picture} is not a JPEG or PNG picture")
            if max(picture.size) > 4096:
                raise AreaError(f"{recipe.loading_picture} is larger than 4096 x 4096 pixels")
            name = "loading.jpg" if picture.format == "JPEG" else "loading.png"
        files[name] = pathlib.Path(recipe.loading_picture).read_bytes()
    if recipe.fbo:
        room = pathlib.Path(recipe.fbo).read_bytes()
        if room[:4] != b"glTF":
            raise AreaError(f"{recipe.fbo} is not a binary glTF file (.glb)")
        files["fbo.glb"] = room
    if recipe.towplane:
        files[TOWPLANE] = pathlib.Path(recipe.towplane).read_bytes()
    write_zip(path, files)


def write_zip(path, files):
    """Writes an area's files, if they fit together."""
    path = pathlib.Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    fresh = path.with_name(path.name + ".new")
    try:
        with zipfile.ZipFile(fresh, "w") as z:
            for name, data in files.items():
                small = name in ("area.conf", TOWPLANE)
                z.writestr(name, data, zipfile.ZIP_DEFLATED if small else zipfile.ZIP_STORED)
        check(fresh)
        os.replace(fresh, path)
    finally:
        fresh.unlink(missing_ok=True)


def add_towplane(path, recording):
    """Puts the tow plane's flight into an area that is already made, in the
    place of the one it has."""
    try:
        with zipfile.ZipFile(path) as z:
            files = {name: z.read(name) for name in z.namelist()}
    except zipfile.BadZipFile as e:
        raise AreaError(f"{path}: {e}") from e
    files[TOWPLANE] = pathlib.Path(recording).read_bytes()
    write_zip(path, files)


def read_recording(data):
    """A recording in the game's format (docs/FORMATS.md): the area's number, the
    aircraft's, the size in the game's 128 m, and a row of seconds, x, y and
    height for each sample."""
    header, block, slots, slot = 18, 4008, 50, 80
    if len(data) < header + block or (len(data) - header) % block or data[0] != 1:
        raise AreaError(f"{TOWPLANE} is not a recorded flight")
    number, aircraft, _, width, depth = struct.unpack_from("<iIBII", data, 1)
    samples = []
    for start in range(header, len(data), block):
        last = struct.unpack_from("<i", data, start + 4004)[0]
        if not 0 <= last < slots:
            raise AreaError(f"{TOWPLANE} is damaged")
        samples.append(np.frombuffer(data, "<i4", (last + 1) * slot // 4, start).reshape(-1, slot // 4))
    return number, aircraft, (width, depth), np.concatenate(samples)[:, :4] / 65536


def check_towplane(data, size, runway, ground):
    """Whether a glider at the runway's start can be towed by this flight; what
    there is to say about it. The simulator asks the same (readTowplane)."""
    number, aircraft, recorded, samples = read_recording(data)
    if number != -1 or recorded != tuple(6 * n for n in size):
        raise AreaError(f"{TOWPLANE} was recorded over other terrain")
    if aircraft >= len(TOWPLANES):
        raise AreaError(f"{TOWPLANE} is a flight of the glider")
    _, x, y, z = samples[0]
    away = math.hypot(x - runway[0], y - runway[1])
    if away > 100:
        raise AreaError(f"{TOWPLANE} starts {away:.0f} m from the runway's start")
    if abs(z - ground(x, y)) > 5:
        raise AreaError(f"{TOWPLANE} starts {z - ground(x, y):.0f} m over the ground")
    seconds = round(samples[-1, 0] - samples[0, 0])
    return (
        f"tow plane: {TOWPLANES[aircraft]}, starts {away:.0f} m from the glider, "
        f"{seconds // 60}:{seconds % 60:02} min, up to {samples[:, 3].max() - z:,.0f} m over the runway"
    )


def read_conf(text):
    values = {}
    for line in text.splitlines():
        if "=" in line and not line.lstrip().startswith("#"):
            key, value = line.split("=", 1)
            values[key.strip()] = value.strip()
    return values


def check(path):
    """Reads an area back and compares its files with each other. Returns what
    there is to say about it."""
    Image.MAX_IMAGE_PIXELS = None
    try:
        with zipfile.ZipFile(path) as z:
            if damaged := z.testzip():
                raise AreaError(f"{damaged} is damaged")
            names = z.namelist()
            values = read_conf(z.read("area.conf").decode())
            columns, rows = int(values["columns"]), int(values["rows"])
            pixels = int(values["photo.pixels"])
            pictures = {n: Image.open(io.BytesIO(z.read(n))) for n in names if n.endswith((".png", ".jpg"))}
            packed = {i.filename: i.compress_size for i in z.infolist()}
            towplane = z.read(TOWPLANE) if TOWPLANE in names else None
    except (KeyError, ValueError, OSError, zipfile.BadZipFile) as e:
        raise AreaError(f"{path}: {e}") from e
    photo = "photo.png" if "photo.png" in names else "photo.jpg"
    wanted = {
        "heights.png": (columns * SQUARES + 1, rows * SQUARES + 1),
        photo: (columns * pixels, rows * pixels),
    }
    if "water.png" in names:
        wanted["water.png"] = (columns * WATER_PIXELS, rows * WATER_PIXELS)
    for name, size in wanted.items():
        if name not in pictures:
            raise AreaError(f"no {name}")
        if pictures[name].size != size:
            raise AreaError(f"{name} is {pictures[name].size}, not {size}")
    if not values.get("credit"):
        raise AreaError("no credit: say whose photos and heights these are")

    heights = np.asarray(pictures["heights.png"], np.float64) * float(values["height.step"])
    heights += float(values["height.base"])
    starts = {}
    for place in ("taxiway", "runway"):
        x, y, *_ = (float(v) for v in values[f"start.{place}"].split())
        starts[place] = height_at(heights, x, y)
    report = [
        f"{values['name']}, {values.get('region', '')}: {columns} x {rows} tiles, "
        f"{columns * TILE / 1000:.1f} x {rows * TILE / 1000:.1f} km",
        f"ground from {heights.min():,.0f} to {heights.max():,.0f} m",
        f"runway at {starts['runway']:,.1f} m ({starts['runway'] / 0.3048:,.0f} ft; "
        f"published: {int(values['elevation.feet']):,} ft), taxiway at {starts['taxiway']:,.1f} m",
        f"photo of {values.get('photo.date', 'an unknown date')}, {TILE / pixels:g} m a pixel",
    ]
    if "water.png" in names:
        report.append(f"lakes on {100 * (np.asarray(pictures['water.png']) > 0).mean():.1f}% of it")
    if towplane is not None:
        x, y, *_ = (float(v) for v in values["start.runway"].split())
        report.append(check_towplane(towplane, (columns, rows), (x, y), lambda x, y: height_at(heights, x, y)))
    report.append("files: " + ", ".join(f"{n} {s / 1e6:.1f} MB" for n, s in packed.items()))
    report.append("credit: " + values["credit"])
    return report


def build(recipe, out, photo_files=(), height_files=(), say=print):
    """Makes the area and writes it to `out`. Own files, if given, take the place
    of the recipe's sources."""
    grid = Grid(recipe)
    bounds = grid.bounds()
    credits = [recipe.credit] if recipe.credit else []

    if photo_files:
        date = recipe.photo_date
    else:
        source = sources.photo_source(recipe.photo)
        say(f"photos from {recipe.photo}")
        pieces, dates, credit = source(
            bounds, TILE / recipe.photo_pixels / 1.5, recipe.photo_year
        )
        photo_files = sources.fetch_all(pieces, say)
        credits.append(credit)
        say("  taken " + (dates[0] if len(dates) == 1 else f"{dates[0]} to {dates[-1]}"))
        date = recipe.photo_date or dates[-1]
    layers = [height_files]
    if not height_files:
        layers = []
        for source in [recipe.heights] if isinstance(recipe.heights, str) else recipe.heights:
            if source not in sources.HEIGHTS:
                raise AreaError(f'no height source "{source}"; there are: {", ".join(sources.HEIGHTS)}')
            say(f"heights from {source}")
            pieces, credit = sources.HEIGHTS[source](bounds, STEP / 3)
            layers.append(sources.fetch_all(pieces, say))
            credits.append(credit)
    lake_files = []
    if recipe.lakes:
        say("lakes from copernicus")
        pieces, credit = sources.copernicus_lakes(bounds)
        lake_files = sources.fetch_all(pieces, say)
        credits.append(credit)
    if not credits:
        raise AreaError("the recipe needs a credit: say whose photos and heights these are")

    say("putting them on the grid")
    heights = build_heights(grid, layers)
    lakes = None
    if lake_files:
        lakes = build_lakes(grid, lake_files)
        levels = level_lakes(heights, lakes)
        say(f"  {len(levels)} lakes, {100 * lakes.mean():.1f}% of the area")
    level, ends = level_runways(grid, heights, recipe)
    say(f"  runways levelled at {level:.1f} m; the first one's ends were at {ends[0]:.1f} and {ends[1]:.1f} m")
    photo = build_photo(grid, photo_files, recipe.photo_pixels)
    if recipe.remove_sunlight:
        # Finer than the area's own heights, and as they were on the day.
        transform, shape = grid.pixels(recipe.photo_pixels // 2)
        fine = ground(grid, layers, transform, shape)
        for (azimuth, up), shaded in remove_sunlight(photo, fine, recipe, grid, lakes):
            say(f"  sunlight removed, from {azimuth}°, {up}° up; {100 * shaded:.1f}% lay in mountains' shadows")
    if recipe.even_lakes and lakes is not None:
        say(f"  {even_lakes(photo, lakes)} large lakes in one colour")
    pack(out, recipe, photo, heights, lakes, " | ".join(dict.fromkeys(credits)), date)
