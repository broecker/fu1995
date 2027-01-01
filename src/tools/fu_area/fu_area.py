#!/usr/bin/env python3
"""Makes custom areas for flight_unlimited from open photos and heights.

  fu_area.py build samedan                     one of the recipes in recipes/
  fu_area.py build my-field.toml               your own
  fu_area.py build my-field.toml --photo a.tif --heights b.tif
  fu_area.py check samedan.zip                 reads an area back
  fu_area.py towplane samedan.zip flight.rec   puts a recorded flight in, to tow the glider
"""

import argparse
import os
import pathlib
import sys

import area
import sources

RECIPES = pathlib.Path(__file__).parent / "recipes"


def areas_folder():
    if local := os.environ.get("LOCALAPPDATA", ""):  # Windows
        return pathlib.Path(local) / "fu1995/areas"
    base = os.environ.get("XDG_DATA_HOME", "")
    base = pathlib.Path(base) if base.startswith("/") else pathlib.Path.home() / ".local/share"
    return base / "fu1995/areas"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    build = commands.add_parser("build", help="download what a recipe needs and make its area")
    names = ", ".join(sorted(p.stem for p in RECIPES.glob("*.toml")))
    build.add_argument("recipe", help=f"{names}, or a .toml file")
    build.add_argument("--out", type=pathlib.Path, help=f"the folder for it (default {areas_folder()})")
    build.add_argument("--photo", nargs="+", default=[], metavar="FILE", help="your own photos, GeoTIFFs")
    build.add_argument("--heights", nargs="+", default=[], metavar="FILE", help="your own heights in metres, GeoTIFFs")
    build.add_argument("--photo-pixels", type=int, help="per tile of 768 m, instead of the recipe's")
    checking = commands.add_parser("check", help="read an area back and say what is in it")
    checking.add_argument("area", help="the zip file")
    towing = commands.add_parser("towplane", help="put a recorded flight into an area, to tow the glider")
    towing.add_argument("area", help="the zip file")
    towing.add_argument("recording", help="the flight, a .rec file from the runway's start")
    args = parser.parse_args()
    try:
        if args.command == "towplane":
            area.add_towplane(args.area, args.recording)
        if args.command in ("check", "towplane"):
            print("\n".join(area.check(args.area)))
            return 0
        path = pathlib.Path(args.recipe)
        if path.suffix != ".toml":
            path = RECIPES / f"{args.recipe}.toml"
        if not path.exists():
            raise area.AreaError(f'no recipe "{args.recipe}"; there are: {names}')
        recipe = area.Recipe.load(path)
        if args.photo_pixels:
            recipe.photo_pixels = args.photo_pixels
            recipe.check()
        out = (args.out or areas_folder()) / f"{recipe.id}.zip"
        area.build(recipe, out, args.photo, args.heights)
        print(f"wrote {out}\n  " + "\n  ".join(area.check(out)))
        return 0
    except (area.AreaError, sources.SourceError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
