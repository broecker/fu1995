"""Where the photos, heights and lakes come from.

Each source is a function that yields Pieces: the files that cover a part of the
world, and how much detail of them is needed. A piece is downloaded once, at that
detail, and kept in the cache.
"""

import concurrent.futures
import dataclasses
import functools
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


# --- NAIP and 3DEP, the United States ----------------------------------------

NAIP_CREDIT = "USDA National Agriculture Imagery Program"
USGS_CREDIT = "USGS 3D Elevation Program"
PLANETARY = "https://planetarycomputer.microsoft.com/api"


def newest_quads(items, year):
    """NAIP comes in quarter quads, each photographed every two or three years,
    some by two states. Of each the latest, or not later than `year`."""
    quads = {}
    for item in items:
        # m_4010563_sw_13_030_20230925 or ca_m_3912001_ne_10_060_20220721
        quad = "_".join(item["id"].split("_m_")[1].split("_")[:2])
        date = item["properties"]["datetime"][:10]
        if year and int(date[:4]) > year:
            continue
        if quad not in quads or quads[quad]["properties"]["datetime"][:10] < date:
            quads[quad] = item
    return [quads[q] for q in sorted(quads)]


def naip_photo(bounds, resolution, year):
    items = []
    body = {"collections": ["naip"], "bbox": list(bounds), "limit": 500}
    while body:
        page = read_json(f"{PLANETARY}/stac/v1/search", body)
        items += page["features"]
        body = next((l.get("body") for l in page["links"] if l["rel"] == "next"), None)
    items = newest_quads(items, year)
    if not items:
        raise SourceError("NAIP has no photos here")
    # Lets anyone read the files, for about an hour.
    token = read_json(f"{PLANETARY}/sas/v1/token/naip")["token"]
    pieces = [Piece(f"{i['assets']['image']['href']}?{token}", i["id"], resolution, bounds, 3) for i in items]
    return pieces, sorted({i["properties"]["datetime"][:10] for i in items}), NAIP_CREDIT


def usgs_heights(bounds, resolution):
    """1/3 arc-second, about 10 m; the files are named by their north-west corner."""
    pieces = []
    for lat, lon in degrees(bounds):
        square = f"{'n' if lat + 1 >= 0 else 's'}{abs(lat + 1):02d}{'e' if lon >= 0 else 'w'}{abs(lon):03d}"
        url = f"https://prd-tnm.s3.amazonaws.com/StagedProducts/Elevation/13/TIFF/current/{square}/USGS_13_{square}.tif"
        pieces.append(Piece(url, f"USGS_13_{square}", 1, bounds))
    return pieces, USGS_CREDIT


# --- LINZ, New Zealand -------------------------------------------------------

LINZ = "https://{}.s3.ap-southeast-2.amazonaws.com/{}/2193/"  # bucket, survey
NZTM = "EPSG:2193"
# The rows of the Topo50 map sheets, from the north: AS, AT ... CK, without I and O.
SHEET_ROWS = [a + b for a in "ABC" for b in "ABCDEFGHJKLMNPQRSTUVWXYZ"]
# How many files there are across and down a sheet, by the scale in their names.
SHEET_PARTS = {"10000": 5, "5000": 10, "2000": 25, "1000": 50, "500": 100}


def sheet_bounds(name):
    """What a file covers, in metres of NZTM: west, south, east, north. CA13 is
    a whole sheet, CA13_5000_0502 the piece in its 5th row and 2nd column."""
    sheet, *part = name.split("_")
    width, height = 24000.0, 36000.0
    west = 988000 + width * int(sheet[2:])
    north = 6234000 - height * (SHEET_ROWS.index(sheet[:2]) - SHEET_ROWS.index("AS"))
    if part:
        scale, place = part
        width /= SHEET_PARTS[scale]
        height /= SHEET_PARTS[scale]
        half = len(place) // 2
        west += width * (int(place[half:]) - 1)
        north -= height * (int(place[:half]) - 1)
    return west, north - height, west + width, north


def linz(bucket, survey, bounds, resolution, bands):
    """The files of a survey that touch the bounds, and what it says of itself."""
    folder = LINZ.format(bucket, survey)
    about = read_json(folder + "collection.json")
    names = [l["href"].removeprefix("./").removesuffix(".json") for l in about["links"] if l["rel"] == "item"]
    west, south, east, north = rasterio.warp.transform_bounds("EPSG:4326", NZTM, *bounds)
    pieces = []
    for name in sorted(names):
        w, s, e, n = sheet_bounds(name)
        if w < east and e > west and s < north and n > south:
            id = f"{survey.replace('/', '_')}_{name}"
            pieces.append(Piece(f"{folder}{name}.tiff", id, resolution, bounds, bands))
    if not pieces:
        raise SourceError(f"LINZ's {survey} has nothing here")
    return pieces, about


def linz_credit(about):
    """The licence asks for the owner's name, and to say that it was changed."""
    owners = dict.fromkeys(p["name"] for role in ("licensor", "producer") for p in about["providers"] if role in p["roles"])
    return f"{about['title']}: {', '.join(owners)}; from the LINZ Data Service, CC BY 4.0, modified"


def linz_photo(survey, bounds, resolution, year):
    """`survey` is a folder of the nz-imagery bucket: otago/otago_2017-2019_0.3m"""
    if not survey:
        raise SourceError('say which survey: photo = "linz:otago/otago_2017-2019_0.3m"')
    pieces, about = linz("nz-imagery", f"{survey}/rgb", bounds, resolution, 3)
    # Only the first and last day of the whole survey are published.
    return pieces, [t[:10] for t in about["extent"]["temporal"]["interval"][0]], linz_credit(about)


def linz_lidar(bounds, resolution):
    """All laser scans in one, 1 m; with holes, as they don't cover the country."""
    pieces, about = linz("nz-elevation", "new-zealand/new-zealand/dem_1m", bounds, resolution, 1)
    return pieces, linz_credit(about)


def linz_contours(bounds, resolution):
    """8 m, from the maps' 20 m contours; without holes."""
    pieces, about = linz("nz-elevation", "new-zealand/new-zealand-contour/dem_8m", bounds, resolution, 1)
    return pieces, linz_credit(about)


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


PHOTOS = {"swisstopo": swisstopo_photo, "naip": naip_photo, "linz": linz_photo}
HEIGHTS = {
    "swisstopo": swisstopo_heights,
    "usgs": usgs_heights,
    "linz-lidar": linz_lidar,
    "linz-contours": linz_contours,
    "copernicus": copernicus_heights,
}


def photo_source(name):
    """The function for a recipe's `photo`: "naip", or "linz:" and a survey."""
    name, _, survey = name.partition(":")
    if name not in PHOTOS:
        raise SourceError(f'no photo source "{name}"; there are: {", ".join(PHOTOS)}')
    return functools.partial(PHOTOS[name], survey) if name == "linz" else PHOTOS[name]
