# fu1993

Flight Unlimited 1993: asset extraction and a software-rendered viewer for **Flight
Unlimited** (Looking Glass Technologies, 1995). The code is organised as the `fuview`
project (library, tools and viewer). Rendering uses
[gfx1993](https://github.com/broecker/gfx1993) as a library; everything else lives here.

Status:

- **Done in C++:**
  - Game files can be read straight from the CD image (ISO 9660).
  - The Looking Glass resource container (LG Res File v2, with LZW and compound resources)
    is implemented and verified against Looking Glass's original code.
  - LG bitmaps and palettes decode.
  - Meshes export to PLY and to OBJ/MTL with PNG textures.
- **Done in Python, being ported:** the aircraft format, the 3D interpreter byte-code
  (`research/`).
- **Open:** how the scenery tiles are placed.

The format notes are in [`docs/FORMATS.md`](docs/FORMATS.md). With no input files, the
viewer shows placeholder demo content (clearly labelled, not game data).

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

## Tools

```sh
# List / extract files on the game CD image.
build/src/tools/fu_res iso-list FlightU.iso
build/src/tools/fu_res iso-extract FlightU.iso out/

# Survey a game directory: file kinds, and a summary of every LG resource file.
build/src/tools/fu_res scan /path/to/FLIGHT

# List / extract the resources of one file.
build/src/tools/fu_res list FILE.RES
build/src/tools/fu_res extract FILE.RES out/

# View meshes (PLY/OBJ); with no files it shows the demo content.
build/src/viewer/fu_viewer [mesh.ply ...]
build/src/viewer/fu_viewer --headless --out shot.png --yaw 30 --pitch 15 mesh.ply
build/src/viewer/fu_viewer --headless --turntable 12 --out spin.png mesh.ply
```

Viewer controls: drag to orbit, mouse wheel to zoom, Tab/arrow keys to switch meshes,
W wireframe, L lighting, B sky, R reset view, S screenshot, Esc/Q quit.
`fu_viewer --help` lists all options.

## Layout

```
src/core     fuview_core: ISO 9660, LZW, LG resource files and bitmaps, mesh/image types,
             PLY/OBJ/PNG I/O
             (no renderer dependency)
src/tools    fu_res command-line tool
src/viewer   fu_viewer: gfx1993 renderer + optional SDL2 window
tests        unit tests; fixtures generated with Looking Glass's original code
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
