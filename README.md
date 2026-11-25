# Flight Unlimited 1995

Flight Unlimited 1995: asset extraction and a software-rendered viewer for **[Flight
Unlimited](https://en.wikipedia.org/wiki/Flight_Unlimited)** (Looking Glass Technologies, 1995).

![Playing back demo 26 with a the Pitts over Sedona](docs/playback.png)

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
    - Each tile has 5 detail levels by default, each halving the resolution (65x65
      down to 5x5 samples).
    - Each tile's level is chosen by its distance from the camera: full detail
      within 0.9 tile sizes by default, one level coarser each time the distance
      doubles.
    - Tiles outside the view are culled with gfx1993's frustum test.
    - Skirts hide cracks between neighbours drawn at different levels.
    - Optionally, as in the game, the area continues mirrored beyond its edges.
      A window of cells around the orbit point (by default 10 on each side)
      follows the camera, each cell
      drawing one of the area's tiles, reflected as needed; haze hides the
      window's edge.
  - **Flight recordings:** the demo flights, tow-plane paths, saved flights and hoop
    ghosts (`RECORD/*`, `GENPILE/HOOP*.REC`) decode: time, position, orientation,
    velocity, controls and RPM. The viewer replays them with the aircraft flying over
    its area, moving its control surfaces as recorded.
  - **Sound:** the 55 effects in `SOUNDFX.RES` (Creative Voice files) and the
    instructor's 1,571 voice clips in three languages (`AUDINSTR.RES`, Looking Glass
    movies holding only sound) decode; the viewer plays them through its own small
    mixer, and replays get the engine and the wind as the game plays them.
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
With SDL2, `build/bin/fu_joytest` is also built: a small tool that lists every joystick
(including ones plugged in while it runs), shows its axes, buttons and hats live, and
prints each input event to the terminal.

The first configure downloads gfx1993 (pinned to a commit) and the libraries it needs
(glm, abseil, and SDL2 if it isn't installed), plus Dear ImGui for the viewer's panel.
glm (header-only) does the vector maths everywhere, the decoders included; a system copy
is used if CMake finds one.

| CMake option | Default | |
|---|---|---|
| `FUVIEW_WITH_SDL` | `ON` | build the interactive window (headless rendering always works) |
| `FUVIEW_BUILD_TESTS` | `ON` | unit tests |
| `FUVIEW_WITH_FIXES` | `ON` | fixes for bugs found in the game's data (`src/fixes`); the viewer applies them unless switched off in its panel |
| `FUVIEW_GFX1993_TAG` | (empty: pinned commit) | gfx1993 revision to build against |
| `FETCHCONTENT_SOURCE_DIR_GFX1993` | – | use a local gfx1993 checkout instead of fetching |

### A portable release (AppImage)

`packaging/linux/build-appimage.sh` builds `fu_viewer` and `fu_res` and packs them into
one file, `dist/fu_viewer-<version>-x86_64.AppImage`, which runs without installing
anything:

```sh
chmod +x fu_viewer-*.AppImage
./fu_viewer-*.AppImage --data FlightU.iso          # the viewer
./fu_viewer-*.AppImage fu_res models FlightU.iso   # fu_res: "fu_res" as the first argument
ln -s fu_viewer-*.AppImage fu_res                  # ...or through a link named fu_res
```

It holds the two programs, SDL2 (built from source) and libgomp; libstdc++ is linked in.
SDL loads the display and sound libraries from the system it runs on. The one thing it
needs from that system is a glibc at least as new as the build machine's, so the script
is meant to run on an old distribution: the `release` workflow
(`.github/workflows/release.yml`) builds it on Ubuntu 22.04 (glibc 2.35), tests it in a
bare container and attaches it to a GitHub release when a tag `v*` is pushed. No game
data is included.

## Viewing the game

`DATA` below is the game: the CD image (`FlightU.iso`) or a folder with the CD's files. An
installed copy alone isn't enough, because the models and most scenery stay on the CD.

```sh
# The five aircraft (Tab / arrow keys switch between them); everything else is
# picked in the window's panel.
build/bin/fu_viewer --data FlightU.iso

# Without a window: an image of the first aircraft.
build/bin/fu_viewer --data FlightU.iso --headless --out extra.png

# What the panel offers, from the command line.
build/bin/fu_res models FlightU.iso       # every model
build/bin/fu_res areas FlightU.iso        # the six areas
build/bin/fu_res recordings FlightU.iso   # demos, tow planes, saved flights, ghosts, ...
```

The window has a control panel (Dear ImGui; F1 hides it):
- **Scene:** *loaded* lists what is in memory; arrows step through it. Below it, one
  tab each for what the game has; picking something loads it on first use, and an
  item picked again is reused rather than rebuilt. The tab follows what is shown.
  - *Objects:* every model on the CD. For an aircraft, its control surfaces:
    elevator, aileron and rudder sliders, the glider's airbrakes and g load (wing
    flex), *neutral*, and *sweep* to move them all.
  - *Terrain areas:* the six areas.
  - *Flight recordings:* pick one to replay it over its area (the area opens if
    needed). Play/pause, time, speed, the track (amber: flown, white: to come, with
    a line down to the ground), the aircraft, *animate* (its control surfaces move
    as recorded) and *sound*: as the game plays it, the engine (two loops pitched by
    the recorded RPM and cross-faded) and the wind (louder with airspeed; for the
    glider, which has no engine, also higher). Shows height above ground, speed, RPM and the control inputs,
    and warns when a recording was made on an older terrain layout or leaves the
    area. A hoop ghost (HOOPnnnG.REC) also draws its course. In the cockpit: the
    instruments' needles, painted into the panel's texture as the game does; the
    g-meter's red and green telltales keep the lowest and highest load since the
    replay started (*reset g*); the Grob's slip string, which trails in the air
    passing its tape on the canopy, and its segments (1 is the game's straight
    line).
  - *Sounds:* every sound effect, with what it is as far as known; click one to play
    it. Volume, pitch (the game pitches its engine loops by RPM), loop and stop.
    Needs a sound device; without one the list is still there.
  - *Instructor:* the flight instructor's 1,571 voice clips, in English, French or
    German; click one to play it, *play on* to go on through the next ones. Below,
    the game's text in the same language (`STRINGS.RES`), one table at a time. Clips
    and lines are linked through FLIGHT.EXE's lesson tables: playing a clip selects
    its line, clicking a line plays its clip. Clips without a line, and lines
    without a clip, are marked.
  - *Lessons:* a lesson's script (`LESSRES.RES`) step by step, with the lines the
    instructor says; click a line to hear it.
  - *Briefings:* the whiteboard the game shows before a lesson (`GRSCHOOL.RES`,
    "ground school"), in English, French or German. Pick a lesson and step through
    it: the English boards add a sketch and its text a step at a time, the French
    and German ones show the whole board at once. The board is drawn over the scene,
    beside the panel.
- **Performance:**
  - render and frame time, with a graph of recent render times;
  - triangles drawn;
  - for areas, how many tiles were drawn at each detail level and how many were
    culled.
- **Rendering:** lighting, textures, wireframe, sky and the light direction.
- **Camera:** during a replay, the *view*: free orbit, follow (orbit around the
  aircraft), chase (from behind, along its heading) or cockpit (F: first person, from
  the pilot's eye in the cockpit model). Yaw, pitch and distance, or in the cockpit
  where the pilot looks, the field of view, head motion and head roll. Reset view,
  screenshot.
- **Terrain:**
  - culling, level tint and the full-detail distance, which apply immediately;
  - *mirror beyond edges* (M): endless mirrored terrain, with the window size,
    a tint for the mirrored copies and haze; the Performance section then
    shows the window's centre cell and how often it was refilled;
  - number of detail levels, skirts, tile size and height step, which rebuild
    the terrain when you release the control; *game scale* goes back to the game's
    768 m tiles and height step.
- **Game bugs:** the bugs found in the game's data, and *fix game bugs* (with
  `FUVIEW_WITH_FIXES`). Springfield's airfield, for one, is stored at 51 ft instead
  of 577.

The mouse and keys still work outside the panel:
- **Mouse:** drag to orbit, wheel to zoom, right-drag to pan across an area.
- **Switching:** Tab/arrow keys move between meshes.
- **Keys:** W wireframe, L lighting, T textures, B sky, C culling, V tint tiles by detail
  level, M mirrored terrain, `[`/`]` terrain detail distance, Space pause the replay,
  R reset view, S screenshot, Esc/Q quit.
- **Cockpit view (replays):** F toggles it. Drag, Up/Down and A/D look around (round
  to straight back, straight up and down), the wheel sets the field of view,
  double-click or Home looks along the nose again.

`fu_viewer --help` lists the options and keys. Headless runs print the same
statistics.

**Speed:** a full-detail terrain tile has 8192 triangles. More detail levels and a shorter
full-detail distance draw fewer of them; a larger mirror window draws more tiles. Near the
ground in Springfield, the defaults (5 levels, 0.9 tiles, a 21 x 21 window) draw about
50,000 triangles, against about 69,000 with 3 levels, 1 tile and 13 x 13, at about the
same render time (a little more tiles, a little less detail).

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

# The lessons' scripts (LESSRES.RES), with the lines they say; all or one.
build/bin/fu_res lessons FlightU.iso
build/bin/fu_res lessons FlightU.iso 6

# A lesson's briefing (GRSCHOOL.RES): one PNG a step; eng (default), frn or ger.
build/bin/fu_res briefing FlightU.iso 6 out/briefing
build/bin/fu_res briefing FlightU.iso 6 out/briefing ger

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
```

## Layout

```
src/core     fuview_core: ISO 9660, LZW, LG resource files and bitmaps, game file lookup,
             model, terrain, recording and hoop-course decoders, mesh/image types,
             PLY/OBJ/PNG I/O
             (no renderer dependency; glm for vectors and matrices)
src/core/FuAudio
             fuview_audio: a small software mixer (voices with loop, pitch, gain and
             pan, mixed to stereo floats); the viewer feeds SDL's audio from it
src/fixes    fuview_fixes (optional): a catalogue of bugs found in the game, and fixes
             for those that affect what fuview shows; fuview_core itself always
             reads the data as it is
src/tools    fu_res command-line tool
src/viewer   fu_viewer: gfx1993 renderer + optional SDL2 window
tests        unit tests: container fixtures generated with Looking Glass's original code;
             synthetic models and scenery; FU_DATA=<game> also decodes the real files
cmake        dependency setup (gfx1993, glm, SDL2, Dear ImGui)
packaging    the Linux AppImage: build script, desktop entry, icon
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

- Sound during replays: the engine loops pitched by RPM, the wind, creaks under load
  (see FORMATS.md). The sounds and a mixer are there; controller support is not.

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
