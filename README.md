# Flight Unlimited 1993

Flight Unlimited 1993: asset extraction and a software-rendered viewer for **[Flight
Unlimited](https://en.wikipedia.org/wiki/Flight_Unlimited)** (Looking Glass Technologies, 1995).

![Playing back demo 26 with a the Pitts over Sedona](docs/playback.png)

> Note: I got the release year wrong. Renaming is on the TODO list but not very high.

The code is organised as the `fuview` project (library, tools and viewer).
Rendering uses the [gfx1993](https://github.com/broecker/gfx1993) software
rasterizer as a library; everything else lives here.

> Required: You need the DOS Flight Unlimited CD/iso to look at these assets.
> Nothing is included.

Status:

- Load and play back demos and tracks found in the ISO file.

- **Working:**
  - Game files are read from a folder or straight from the CD image (ISO 9660).
  - The Looking Glass resource container (LG Res File v2, with LZW and compound resources),
    verified against Looking Glass's original code.
  - LG bitmaps and palettes.
  - **Models:** all 46 models in `MODELRES.RES` (the five aircraft, their variants and
    wireframes, and furniture) decode with textures. The decoder runs the programs for
    Looking Glass's 3D interpreter. Their moving parts (control surfaces, the glider's
    airbrakes, and its wings, which flex with the g load) are decoded as joints and posed
    the way the game drives them.
  - **Terrain:** all six scenery areas load whole, with their tiles in place (stored row
    by row). Each tile is a heightmap draped with its aerial photo.
  - **Terrain rendering:**
    - Each tile has 3 detail levels by default, each halving the resolution.
    - Each tile's level is chosen by its distance from the camera.
    - Tiles outside the view are culled with gfx1993's frustum test.
    - Skirts hide cracks between neighbours drawn at different levels.
    - Optionally, as in the game, the area continues mirrored beyond its edges.
      A window of cells around the orbit point follows the camera, each cell
      drawing one of the area's tiles, reflected as needed; haze hides the
      window's edge.
  - **Flight recordings:** the demo flights, tow-plane paths, saved flights and hoop
    ghosts (`RECORD/*`, `GENPILE/HOOP*.REC`) decode: time, position, orientation,
    velocity, controls and RPM. The viewer replays them with the aircraft flying over
    its area, moving its control surfaces as recorded.
  - The viewer renders all of it textured. Meshes export to OBJ/MTL with PNG textures, and
    to PLY.
- **Scale — the game's own:** metres throughout, 3 m per texel (768 m tiles), and a
  height step of 3·s m with s from each area's header (3–6 m). Found in FLIGHT.EXE and
  confirmed by the recordings; see `docs/FORMATS.md`.

The format notes are in [`docs/FORMATS.md`](docs/FORMATS.md). You need your own copy of the
game. With no game data, the viewer shows placeholder demo content (clearly labelled, not
game data).

![Decathlon Pulling a Loop](docs/decathlon_loop.png)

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

The programs (`fu_viewer`, `fu_res`) and the test executables end up in `build/bin`.

The first configure downloads gfx1993 (pinned to a commit) and the libraries it needs
(glm, abseil, and SDL2 if it isn't installed), plus Dear ImGui for the viewer's panel.
glm (header-only) does the vector maths everywhere, the decoders included; a system copy
is used if CMake finds one.

| CMake option | Default | |
|---|---|---|
| `FUVIEW_WITH_SDL` | `ON` | build the interactive window (headless rendering always works) |
| `FUVIEW_BUILD_TESTS` | `ON` | unit tests |
| `FUVIEW_WITH_FIXES` | `ON` | fixes for bugs found in the game's data (`src/fixes`); the viewer applies them unless run with `--no-fixes` |
| `FUVIEW_GFX1993_TAG` | (empty: pinned commit) | gfx1993 revision to build against |
| `FETCHCONTENT_SOURCE_DIR_GFX1993` | – | use a local gfx1993 checkout instead of fetching |

## Viewing the game

`DATA` below is the game: the CD image (`FlightU.iso`) or a folder with the CD's files. An
installed copy alone isn't enough, because the models and most scenery stay on the CD.

```sh
# The five aircraft (Tab / arrow keys switch between them).
build/bin/fu_viewer --data FlightU.iso

# Particular models, by name or resource id; 'all' for every model.
build/bin/fu_viewer --data FlightU.iso --model pitts --model 0x1a93

# The six areas: denali, sugarloaf, sedona, springfield, skybryce, dinan
# (or 0..5, CAT00LG..CAT05LG, CATnnSM).
build/bin/fu_res areas FlightU.iso

# A whole area, with per-tile detail levels and frustum culling.
build/bin/fu_viewer --data FlightU.iso --area sedona
build/bin/fu_viewer --data FlightU.iso --area springfield --terrain-lods 4 --lod-distance 0.5
build/bin/fu_viewer --data FlightU.iso --area denali --look-at airfield --zoom 10 \
    --pitch 20 --headless --out low.png   # prints tiles drawn per level

# Single terrain tiles (tile numbers or 'all').
build/bin/fu_viewer --data FlightU.iso --scenery dinan --tile 28 --tile 29
build/bin/fu_viewer --data FlightU.iso --tile 15 --tile-size 768 --height-scale 4 --lod 1

# Endless terrain, mirrored beyond the edges as in the game (8 cells each way).
build/bin/fu_viewer --data FlightU.iso --area dinan --look-at airfield --mirror 8

# Flight recordings: list them, replay one over its area (Space pauses).
build/bin/fu_res recordings FlightU.iso
build/bin/fu_viewer --data FlightU.iso --replay TOWPLANE.2
build/bin/fu_viewer --data FlightU.iso --replay REC4.11 --replay-time 240 --chase --mirror

# First person: the replay from the pilot's eye, in the cockpit model. In the
# window, F toggles it; drag, arrows and A/D look around (round to straight back,
# straight up and down), the wheel sets the field of view, double-click or Home
# looks ahead again. The panel adjusts the eye height, head motion and head roll.
# The instruments' needles are painted into the panel's texture, as the game does;
# the g-meter's red and green telltales keep the lowest and highest load since the
# replay started. The Grob's slip string trails in the air passing its tape on the
# canopy (the panel sets its segments; 1 is the game's straight line).
build/bin/fu_viewer --data FlightU.iso --replay DEMO.19 --cockpit --mirror
build/bin/fu_viewer --data FlightU.iso --replay DEMO.21 --replay-time 8 --cockpit \
    --look 180,0 --headless --out back.png

# Hoop courses: replaying a hoop ghost (HOOPnnnG.REC) draws its course.
build/bin/fu_viewer --data FlightU.iso --replay HOOP012G.REC --chase --mirror

# Control surfaces: elevator, aileron (> 0 rolls left), rudder; the glider's airbrakes.
build/bin/fu_viewer --data FlightU.iso --model sukhoi --controls 0.6,0.25,0.5
build/bin/fu_viewer --data FlightU.iso --model grob --airbrakes 1 --g-load 3.5

# The game's bugs (panel: Game bugs). Springfield's airfield is stored at 51 ft
# instead of 577; --no-fixes shows the game as it ships.
build/bin/fu_viewer --data FlightU.iso --area springfield --look-at airfield --no-fixes

# Screenshots without a window.
build/bin/fu_viewer --data FlightU.iso --model sukhoi --headless --out sukhoi.png
build/bin/fu_viewer --data FlightU.iso --model grob --headless --turntable 12 --out spin.png
```

The window has a control panel (Dear ImGui; F1 hides it):
- **Scene:**
  - *objects / terrain areas* switches what the *game* list offers: every model
    on the CD, or the six areas. Picking one loads it on first use.
  - *loaded* lists what is in memory; arrows step through it. An item picked
    again is reused rather than rebuilt.
- **Control surfaces** (an aircraft shown on its own): elevator, aileron and rudder
  sliders, the glider's airbrakes and g load (wing flex), *neutral*, and *sweep* to move
  them all.
- **Flight recordings:** pick one to replay it over its area (the area opens if
  needed). Play/pause, time, speed, follow (orbit around the aircraft), chase (from
  behind), the track (amber: flown, white: to come, with a line down to the ground),
  the aircraft, and its surfaces (moved as recorded). Shows height above ground,
  speed, RPM and the control inputs, and warns when a recording was made on an older
  terrain layout or leaves the area.
- **Performance:**
  - render and frame time, with a graph of recent render times;
  - triangles drawn;
  - for areas, how many tiles were drawn at each detail level and how many were
    culled.
- **Rendering:** lighting, textures, wireframe, sky and the light direction.
- **Camera:** yaw, pitch, distance, reset view, screenshot.
- **Terrain:**
  - culling, level tint and the full-detail distance, which apply immediately;
  - *mirror beyond edges* (M): endless mirrored terrain, with the window size,
    a tint for the mirrored copies and haze; the Performance section then
    shows the window's centre cell and how often it was refilled;
  - number of detail levels, skirts, tile size and height step, which rebuild
    the terrain when you release the control; *game scale* goes back to the game's
    768 m tiles and height step.

The mouse and keys still work outside the panel:
- **Mouse:** drag to orbit, wheel to zoom, right-drag to pan across an area.
- **Switching:** Tab/arrow keys move between meshes.
- **Keys:** W wireframe, L lighting, T textures, B sky, C culling, V tint tiles by detail
  level, M mirrored terrain, `[`/`]` terrain detail distance, Space pause the replay,
  R reset view, S screenshot, Esc/Q quit.
- **Cockpit view (replays):** F toggles it. Drag, Up/Down and A/D look around (round
  to straight back, straight up and down), the wheel sets the field of view,
  double-click or Home looks along the nose again.

`fu_viewer --help` lists all options. Headless runs print the same statistics.

**Speed:** a full-detail terrain tile has 8192 triangles. On a 2-core machine, a whole area
seen from afar takes about 140 ms per frame, and about 80 ms with 4 detail levels
(`--terrain-lods 4`, or the panel). Lowering the full-detail distance
(`--lod-distance` below 1) also helps. Mirrored terrain draws more tiles: about
200-300 ms per frame near the ground with the default window of 13 x 13 cells.

## Tools

```sh
# Models: list them, export as OBJ (+MTL, PNG textures) and PLY.
build/bin/fu_res models FlightU.iso
build/bin/fu_res export-models FlightU.iso out/            # the five aircraft
build/bin/fu_res export-models FlightU.iso out/ all
build/bin/fu_res export-models FlightU.iso out/ pitts 0x1aa9

# Flight recordings: list them (area, aircraft, length, extent), dump one as CSV.
build/bin/fu_res recordings FlightU.iso
build/bin/fu_res export-track FlightU.iso DEMO.03 demo03.csv

# Terrain tiles of one scenery file (all tiles unless listed).
build/bin/fu_res export-tiles FlightU.iso denali out/ 15 38

# A whole area as one mesh, at a detail level (0 = full, each step halves it).
build/bin/fu_res export-area FlightU.iso sedona out/ 1

# List / extract files on the game CD image.
build/bin/fu_res iso-list FlightU.iso
build/bin/fu_res iso-extract FlightU.iso out/

# Survey a game directory: file kinds, and a summary of every LG resource file.
build/bin/fu_res scan /path/to/FLIGHT

# List / extract the resources of one file.
build/bin/fu_res list FILE.RES
build/bin/fu_res extract FILE.RES out/

# View any PLY/OBJ files; with no files or data it shows the demo content.
build/bin/fu_viewer [mesh.ply ...]
build/bin/fu_viewer --headless --out shot.png --yaw 30 --pitch 15 mesh.ply
```

## Layout

```
src/core     fuview_core: ISO 9660, LZW, LG resource files and bitmaps, game file lookup,
             model, terrain, recording and hoop-course decoders, mesh/image types,
             PLY/OBJ/PNG I/O
             (no renderer dependency; glm for vectors and matrices)
src/fixes    fuview_fixes (optional): a catalogue of bugs found in the game, and fixes
             for those that affect what fuview shows; fuview_core itself always
             reads the data as it is
src/tools    fu_res command-line tool
src/viewer   fu_viewer: gfx1993 renderer + optional SDL2 window
tests        unit tests: container fixtures generated with Looking Glass's original code;
             synthetic models and scenery; FU_DATA=<game> also decodes the real files
cmake        dependency setup (gfx1993, glm, SDL2, Dear ImGui)
docs         FORMATS.md: what is known about the game's data formats
research     Python prototypes used to work the formats out
```

## Code style

C++ is formatted with clang-format (`.clang-format`: LLVM style, 2-space indent, 80
columns). Before committing:

```sh
clang-format -i $(git ls-files '*.cpp' '*.h')
```

## Notes on the gfx1993 dependency

gfx1993 is consumed unmodified, pinned to commit `5086b82` or later. Earlier revisions need
workarounds.

fuview builds gfx1993 with `GFX1993_ENABLE_TRACY`, `GFX1993_BUILD_EXAMPLES` and
`GFX1993_BUILD_TESTS` **off**.

## Format knowledge

The resource-file layout and LZW variant were documented from the System Shock source
release (Night Dive Studios, GPL-3). fuview contains its own implementation; the test
fixtures in `tests/fixtures` were produced by the original code (see the README there).
You need your own copy of Flight Unlimited; no game data is included.

## Future Work (TODO)

- The biggest (and least defined) task is to decompile and rebuild the initial
physics engine. It is legendarily complex and all we have is the compiled code.
Maybe we can use the existing tracks as verification for this game

- The second biggest item is the virtual flight instructor that monitors how you
fly and gives suggestions. No idea yet how to even approach this.

- Add sound and controller support.

- Add the FBOs.

- Compile and build releases on Windows

- Create a custom terrains. I rally want Reid-Hillview and Samedan (CH) in it.

## AI Declaration

I used Claude 5.5 extensively to write decode the original data and write the
viewer. My gfx1993 library was mostly written by hand over the last couple of
years but even here Claude helped my recently to write unit tests and improve
render performance.

No AI art is included in this project.

## License

MIT, see [LICENSE](LICENSE).
