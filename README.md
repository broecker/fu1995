# fu1993

Flight Unlimited 1993: asset extraction and a software-rendered viewer for **Flight
Unlimited** (Looking Glass Technologies, 1995). The code is organised as the `fuview`
project (library, tools and viewer). Rendering uses
[gfx1993](https://github.com/broecker/gfx1993) as a library; everything else lives here.

Status:

- **Working:**
  - Game files are read from a folder or straight from the CD image (ISO 9660).
  - The Looking Glass resource container (LG Res File v2, with LZW and compound resources),
    verified against Looking Glass's original code.
  - LG bitmaps and palettes.
  - **Models:** all 46 models in `MODELRES.RES` (the five aircraft, their variants and
    wireframes, and furniture) decode with textures. The decoder runs the programs for
    Looking Glass's 3D interpreter.
  - **Terrain:** each tile of the six scenery areas decodes as a heightmap draped with its
    aerial photo.
  - The viewer renders all of it textured. Meshes export to OBJ/MTL with PNG textures, and
    to PLY.
- **Open:**
  - How the terrain tiles are arranged into an area.
  - Real-world tile size and height units. Both are adjustable and default to guesses.

The format notes are in [`docs/FORMATS.md`](docs/FORMATS.md). You need your own copy of the
game. With no game data, the viewer shows placeholder demo content (clearly labelled, not
game data).

## Building (Linux)

Requirements: CMake 3.24+, a C++20 compiler (GCC 11+ or Clang 14+), git. For the
interactive window, install SDL2's development package (`libsdl2-dev` on Debian/Ubuntu,
`SDL2-devel` on Fedora, `sdl2` on Arch); without it CMake fetches SDL2 from source, which
only gets X11/Wayland support if their development headers are installed.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
```

The first configure downloads gfx1993 (pinned to a commit) and its dependencies.

| CMake option | Default | |
|---|---|---|
| `FUVIEW_WITH_SDL` | `ON` | build the interactive window (headless rendering always works) |
| `FUVIEW_BUILD_TESTS` | `ON` | unit tests |
| `FUVIEW_GFX1993_TAG` | (empty: pinned commit) | gfx1993 revision to build against |
| `FETCHCONTENT_SOURCE_DIR_GFX1993` | – | use a local gfx1993 checkout instead of fetching |

## Viewing the game

`DATA` below is the game: the CD image (`FlightU.iso`) or a folder with the CD's files. An
installed copy alone isn't enough, because the models and most scenery stay on the CD.

```sh
# The five aircraft (Tab / arrow keys switch between them).
build/src/viewer/fu_viewer --data FlightU.iso

# Particular models, by name or resource id; 'all' for every model.
build/src/viewer/fu_viewer --data FlightU.iso --model pitts --model 0x1a93

# Terrain tiles: scenery 0..5 (CAT00LG..CAT05LG, or e.g. CAT00SM), tile numbers or 'all'.
build/src/viewer/fu_viewer --data FlightU.iso --scenery 0 --tile 15 --tile 38
build/src/viewer/fu_viewer --data FlightU.iso --tile 15 --tile-size 2048 --height-scale 4 --lod 1

# Screenshots without a window.
build/src/viewer/fu_viewer --data FlightU.iso --model sukhoi --headless --out sukhoi.png
build/src/viewer/fu_viewer --data FlightU.iso --model grob --headless --turntable 12 --out spin.png
```

Viewer controls: drag to orbit, mouse wheel to zoom, Tab/arrow keys to switch meshes,
W wireframe, L lighting, T textures, B sky, R reset view, S screenshot, Esc/Q quit.
`fu_viewer --help` lists all options.

Terrain tiles have 8192 triangles each at full detail. gfx1993's per-triangle cost
dominates there, so `--lod 1` (2048 triangles) is noticeably faster.

## Tools

```sh
# Models: list them, export as OBJ (+MTL, PNG textures) and PLY.
build/src/tools/fu_res models FlightU.iso
build/src/tools/fu_res export-models FlightU.iso out/            # the five aircraft
build/src/tools/fu_res export-models FlightU.iso out/ all
build/src/tools/fu_res export-models FlightU.iso out/ pitts 0x1aa9

# Terrain tiles of one scenery file (all tiles unless listed).
build/src/tools/fu_res export-tiles FlightU.iso 0 out/ 15 38

# List / extract files on the game CD image.
build/src/tools/fu_res iso-list FlightU.iso
build/src/tools/fu_res iso-extract FlightU.iso out/

# Survey a game directory: file kinds, and a summary of every LG resource file.
build/src/tools/fu_res scan /path/to/FLIGHT

# List / extract the resources of one file.
build/src/tools/fu_res list FILE.RES
build/src/tools/fu_res extract FILE.RES out/

# View any PLY/OBJ files; with no files or data it shows the demo content.
build/src/viewer/fu_viewer [mesh.ply ...]
build/src/viewer/fu_viewer --headless --out shot.png --yaw 30 --pitch 15 mesh.ply
```

## Layout

```
src/core     fuview_core: ISO 9660, LZW, LG resource files and bitmaps, game file lookup,
             model and terrain decoders, mesh/image types, PLY/OBJ/PNG I/O
             (no renderer dependency)
src/tools    fu_res command-line tool
src/viewer   fu_viewer: gfx1993 renderer + optional SDL2 window
tests        unit tests: container fixtures generated with Looking Glass's original code;
             synthetic models and scenery; FU_DATA=<game> also decodes the real files
cmake        dependency setup (gfx1993, SDL2)
docs         FORMATS.md: what is known about the game's data formats
research     Python prototypes used to work the formats out
```

## Notes on the gfx1993 dependency

gfx1993 is consumed unmodified, pinned to commit `3610070` or later. Earlier revisions need
workarounds (undeclared glm/OpenMP dependencies, Tracy not optional, back faces dropped with
culling off); those were fixed upstream in broecker/gfx1993#13, #14 and #15. fuview builds
gfx1993 with `GFX1993_ENABLE_TRACY=OFF`.

## Format knowledge

The resource-file layout and LZW variant were documented from the System Shock source
release (Night Dive Studios, GPL-3). fuview contains its own implementation; the test
fixtures in `tests/fixtures` were produced by the original code (see the README there).
You need your own copy of Flight Unlimited; no game data is included.

## License

MIT, see [LICENSE](LICENSE).
