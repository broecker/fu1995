"""Where the photos, heights and lakes come from.

Each source is a function that yields Pieces: the files that cover a part of the
world, and how much detail of them is needed. A piece is downloaded once, at that
detail, and kept in the cache.
"""

import concurrent.futures
import dataclasses
import json
import math
import os
import pathlib
import urllib.parse
import urllib.request

import rasterio
import rasterio.enums
import rasterio.warp
import rasterio.windows

COPERNICUS_CREDIT = (
    "produced using Copernicus WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus "
    "Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European "
    "Union and ESA; all rights reserved"
)

# Remote files are read piece by piece; don't look for others beside them.
GDAL_OPTIONS = {
    "GDAL_DISABLE_READDIR_ON_OPEN": "EMPTY_DIR",
    "GDAL_HTTP_MAX_RETRY": "5",
    "GDAL_HTTP_RETRY_DELAY": "2",
}


class SourceError(Exception):
    """A source has nothing here, or can't be reached."""


@dataclasses.dataclass
class Piece:
    url: str
    id: str  # unique, and good for a file name
    resolution: float  # wanted, in metres
    bounds: tuple  # wanted: west, south, east, north in degrees
    bands: int = 1
    average: bool = True  # while reading coarser; else the nearest pixel


def cache_folder():
    base = os.environ.get("XDG_CACHE_HOME", "")
    base = pathlib.Path(base) if base.startswith("/") else pathlib.Path.home() / ".cache"
    return base / "fu1995"


def fetch(piece):
    """The local file with the piece, downloaded if it isn't there yet; None if
    the file doesn't reach into the piece's bounds."""
    corners = "_".join(f"{x:.4f}" for x in piece.bounds)
    path = cache_folder() / f"{piece.id}_{piece.resolution:g}m_{corners}.tif"
    if path.exists():
        return path
    with rasterio.Env(**GDAL_OPTIONS), rasterio.open(piece.url) as file:
        bounds = rasterio.warp.transform_bounds("EPSG:4326", file.crs, *piece.bounds)
        inside = (
            max(bounds[0], file.bounds.left),
            max(bounds[1], file.bounds.bottom),
            min(bounds[2], file.bounds.right),
            min(bounds[3], file.bounds.top),
        )
        if inside[0] >= inside[2] or inside[1] >= inside[3]:
            return None
        metres = 111320.0 if file.crs.is_geographic else 1.0
        factor = max(1, int(piece.resolution / (file.res[1] * metres)))
        # Whole pixels, and a multiple of the factor, so neighbours line up.
        window = file.window(*inside)
        col = int(window.col_off) // factor * factor
        row = int(window.row_off) // factor * factor
        width = min(math.ceil((window.col_off + window.width - col) / factor), (file.width - col) // factor)
        height = min(math.ceil((window.row_off + window.height - row) / factor), (file.height - row) // factor)
        if width < 1 or height < 1:
            return None
        window = rasterio.windows.Window(col, row, width * factor, height * factor)
        resampling = rasterio.enums.Resampling.average if piece.average else rasterio.enums.Resampling.nearest
        data = file.read(
            list(range(1, piece.bands + 1)),
            window=window,
            out_shape=(piece.bands, height, width),
            resampling=resampling,
        )
        t = file.window_transform(window)
        profile = {
            "driver": "GTiff",
            "count": piece.bands,
            "dtype": data.dtype,
            "width": width,
            "height": height,
            "crs": file.crs,
            "transform": rasterio.Affine(t.a * factor, t.b, t.c, t.d, t.e * factor, t.f),
            "nodata": file.nodata,
            "compress": "deflate",
        }
    path.parent.mkdir(parents=True, exist_ok=True)
    fresh = path.with_suffix(f".{os.getpid()}.new")
    with rasterio.open(fresh, "w", **profile) as out:
        out.write(data)
    fresh.rename(path)
    return path


def fetch_all(pieces, say=lambda text: None):
    """The local files of the pieces, in the same order."""
    pieces = list(pieces)
    done = 0
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        files = []
        for path in pool.map(fetch, pieces):
            files.append(path)
            done += 1
            if done % 20 == 0 or done == len(pieces):
                say(f"  {done} of {len(pieces)} files")
    return [f for f in files if f]


def read_json(url, body=None):
    request = urllib.request.Request(url, headers={"Content-Type": "application/json", "User-Agent": "fu_area"})
    if body is not None:
        request.data = json.dumps(body).encode()
    try:
        with urllib.request.urlopen(request, timeout=60) as answer:
            return json.load(answer)
    except OSError as e:
        raise SourceError(f"{urllib.parse.urlparse(url).hostname}: {e}") from e


# --- swisstopo ---------------------------------------------------------------

SWISS_CREDIT = "Federal Office of Topography swisstopo"


def swisstopo(product, bounds, resolution, year, file_resolution, bands):
    """The files of a swisstopo product, 1 km squares, each from the latest year
    there is, or not later than `year`."""
    url = (
        f"https://data.geo.admin.ch/api/stac/v0.9/collections/ch.swisstopo.{product}/items"
        f"?bbox={','.join(f'{x:.6f}' for x in bounds)}&limit=100"
    )
    squares = {}
    while url:
        page = read_json(url)
        for item in page["features"]:
            _, its_year, square = item["id"].rsplit("_", 2)
            its_year = int(its_year)
            if year and its_year > year:
                continue
            if square in squares and squares[square][0] >= its_year:
                continue
            for name, asset in item["assets"].items():
                if name.endswith(".tif") and asset.get("eo:gsd") == file_resolution:
                    squares[square] = (its_year, item["id"], asset["href"])
        url = next((l["href"] for l in page["links"] if l["rel"] == "next"), None)
    if not squares:
        raise SourceError(f"swisstopo has no {product} here")
    pieces = [Piece(href, item, resolution, bounds, bands) for _, item, href in sorted(squares.values())]
    return pieces, sorted({y for y, _, _ in squares.values()})


def swisstopo_photo(bounds, resolution, year):
    pieces, years = swisstopo("swissimage-dop10", bounds, resolution, year, 0.1, 3)
    # Only the year is published.
    return pieces, [str(y) for y in years], SWISS_CREDIT


def swisstopo_heights(bounds, resolution):
    pieces, _ = swisstopo("swissalti3d", bounds, resolution, None, 2.0, 1)
    return pieces, SWISS_CREDIT


# --- Copernicus --------------------------------------------------------------


def degrees(bounds):
    """The whole degrees, latitude and longitude, that the bounds touch."""
    west, south, east, north = bounds
    for lat in range(math.floor(south), math.ceil(north)):
        for lon in range(math.floor(west), math.ceil(east)):
            yield lat, lon


def copernicus(bounds, kind):
    for lat, lon in degrees(bounds):
        name = (
            f"Copernicus_DSM_COG_10_{'N' if lat >= 0 else 'S'}{abs(lat):02d}_00_"
            f"{'E' if lon >= 0 else 'W'}{abs(lon):03d}_00"
        )
        path = f"AUXFILES/{name}_WBM.tif" if kind == "WBM" else f"{name}_DEM.tif"
        yield Piece(
            f"https://copernicus-dem-30m.s3.amazonaws.com/{name}_DEM/{path}",
            f"{name}_{kind}",
            1,  # all there is
            bounds,
            average=False,
        )


def copernicus_heights(bounds, resolution):
    return list(copernicus(bounds, "DEM")), COPERNICUS_CREDIT


def copernicus_lakes(bounds):
    """Files with 2 on lakes (1 is the sea, 3 rivers)."""
    return list(copernicus(bounds, "WBM")), COPERNICUS_CREDIT


PHOTOS = {"swisstopo": swisstopo_photo}
HEIGHTS = {"swisstopo": swisstopo_heights, "copernicus": copernicus_heights}
