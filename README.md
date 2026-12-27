# Flight Unlimited 1995

Flight Unlimited 1995: asset extraction and a software-rendered viewer for **[Flight
Unlimited](https://en.wikipedia.org/wiki/Flight_Unlimited)** (Looking Glass Technologies, 1995).

![Playing back demo 26 with a the Pitts over Sedona](docs/playback.png)

The code is organised as the `fuview` project (libraries, tools and viewer).
Rendering uses the [gfx1993](https://github.com/broecker/gfx1993) software
rasterizer as a library; everything else lives here.

> Required: You need the Flight Unlimited CD/iso, for DOS or for Windows 95, to look at
> these assets.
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
  - **Terrain:** all scenery areas load whole, with their tiles in place (stored row
    by row). Each tile is a heightmap draped with its aerial photo.
  - **Terrain rendering:**
    - Each tile has 5 detail levels by default, each halving the resolution (65x65
      down to 5x5 samples).
    - Each tile's level is chosen by its distance from the camera: full detail
      within 0.9 tile sizes by default, one level coarser each time the distance
      doubles.
    - Tiles outside the view are culled with gfx1993's frustum test, and triangles
      facing away from the eye by their winding (counter-clockwise is the front).
    - The ground is lit smoothly (Gouraud shading: the light at each vertex, blended
      across the triangles), or flat, one shade per triangle.
    - The airplane casts shadows, by a shadow map of 512x512 texels drawn from the sun:
      on itself or in its cockpit, and on the ground, where the edge gets softer and the
      shadow fainter with height, since the sun isn't a point. The cockpit around the
      pilot has a map of its own, with texels of 5 mm.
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
  - **Flight engines** (`src/engine`): generic pilot controls (keyboard now, joysticks
    later), an interface any flight model implements, switchable in flight, and a
    harness that scores a model against the game's recordings. The game's own flight
    model isn't decoded yet; until it is, a textbook model flies (spins and
    hammerheads included). See [Flight engines](#flight-engines).
  - **Lesson analyzers** (`src/instructor`): the flight instructor's judgement of a
    maneuver (where the pilot is along it, what the instructor says and shows, the
    grade) behind one interface, so the game's own can be replaced by homegrown ones.
    The game's follows every lesson as the game does, its demos and a student's
    flight, and grades the student. See [docs/INSTRUCTOR.md](docs/INSTRUCTOR.md).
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

The programs (`fu_viewer`, `flight_unlimited`, `fu_res`, `fu_engine_cli`) and the test
executables end up in `build/bin`.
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
| `FUVIEW_WITH_AREAS` | `ON` | areas that aren't the game's (`src/areas`), see [Custom areas](#custom-areas) |
| `FUVIEW_VERSION` | (empty: from `git describe`) | the version `flight_unlimited` shows, looked up at every build: `0.1.0` for the tag `v0.1.0`, `0.1.0-124-g8d5b33f` for the 124th commit after it, `-dirty` with uncommitted changes |
| `FUVIEW_GFX1993_TAG` | (empty: pinned commit) | gfx1993 revision to build against |
| `FETCHCONTENT_SOURCE_DIR_GFX1993` | – | use a local gfx1993 checkout instead of fetching |

## Building (Windows)

With [MSYS2](https://www.msys2.org), in its **UCRT64** shell:

```sh
pacman -S --needed git mingw-w64-ucrt-x86_64-{gcc,cmake,ninja}
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXE_LINKER_FLAGS=-static
cmake --build build
ctest --test-dir build
```

`-static` links GCC's libraries in, so that the programs start outside that shell too; they
need the `SDL2.dll` next to them in `build/bin`. Clone with `git -c core.autocrlf=false clone`:
the tests' files must keep their line ends. Visual Studio's compiler isn't supported: the
CMake files pass GCC's options. The CPU graphs of the Performance section are missing on
Windows.

On Linux, the same programs come from GCC for Windows (`g++-mingw-w64-x86-64-posix` on
Debian/Ubuntu) with `-DCMAKE_TOOLCHAIN_FILE=packaging/windows/mingw-w64.cmake`.

### A Windows release (zip)

`packaging/windows/build-zip.sh` builds `flight_unlimited` and `fu_res`, in either of those two
ways, and packs them with `SDL2.dll` into `dist/flight_unlimited-<version>-windows-x86_64.zip`.
The `release` workflow does so on Windows, and attaches it to a release next to the AppImage.

### A portable release (AppImage)

`packaging/linux/build-appimage.sh` builds `flight_unlimited` and `fu_res` and packs them into
one file, `dist/flight_unlimited-<version>-linux-x86_64.AppImage`, which runs without installing
anything:

```sh
chmod +x flight_unlimited-*.AppImage
./flight_unlimited-*.AppImage --data FlightU.iso          # the simulator
./flight_unlimited-*.AppImage fu_res models FlightU.iso   # fu_res: "fu_res" as the first argument
ln -s flight_unlimited-*.AppImage fu_res                  # ...or through a link named fu_res
```

It holds the two programs, SDL2 (built from source); libstdc++ is linked in.
SDL loads the display and sound libraries from the system it runs on. The one thing it
needs from that system is a glibc at least as new as the build machine's, so the script
is meant to run on an old distribution: the `release` workflow
(`.github/workflows/release.yml`) builds it on Ubuntu 22.04 (glibc 2.35), tests it in a
bare container and attaches it to a GitHub release when a tag `v*` is pushed. No game
data is included.

## Viewing the game

`DATA` below is the game: the CD image (`FlightU.iso`) or a folder with the CD's files. The
DOS edition's CD and the Windows 95 edition's both do, without telling the programs which it
is; the latter has five more sceneries (Front Royal, Glacier, New Hampshire, Bordeaux and
California). An
installed copy alone isn't enough, because the models and most scenery stay on the CD.

```sh
# The five aircraft (Tab / arrow keys switch between them); everything else is
# picked in the window's panel.
build/bin/fu_viewer --data FlightU.iso

# Without a window: an image of the first aircraft.
build/bin/fu_viewer --data FlightU.iso --headless --out extra.png

# What the panel offers, from the command line.
build/bin/fu_res models FlightU.iso       # every model
build/bin/fu_res areas FlightU.iso        # the scenery areas
build/bin/fu_res recordings FlightU.iso   # demos, tow planes, saved flights, ghosts, ...
```

The window has a control panel (Dear ImGui; F1 hides it):
- **Scene:** *loaded* lists what is in memory; arrows step through it. Below it, one
  tab each for what the game has; picking something loads it on first use, and an
  item picked again is reused rather than rebuilt. The tab follows what is shown.
  - *Objects:* every model on the CD. For an aircraft, its control surfaces:
    elevator, aileron and rudder sliders, the glider's airbrakes and g load (wing
    flex), *neutral*, and *sweep* to move them all.
  - *Terrain areas:* the areas on the CD.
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
- **Rendering:** lighting, textures, wireframe, sky, the replayed aircraft's shadows and the light direction.
- **Camera:** during a replay, the *view*: free orbit, follow (orbit around the
  aircraft), chase (from behind, along its heading) or cockpit (F: first person, from
  the pilot's eye in the cockpit model). Yaw, pitch and distance, or in the cockpit
  where the pilot looks, the field of view, head motion and head roll. Reset view,
  screenshot.
- **Terrain:**
  - frustum and backface culling, smooth or flat shading, level tint, drawing by tiles and the full-detail distance, which apply immediately;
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

## Flying

`flight_unlimited` flies one of the aircraft over one of the areas with a flight engine (see
[Flight engines](#flight-engines)), seen from the cockpit. The aircraft starts well above the terrain, 300 m
above the area's highest ground, over the runway and along it, in level flight at its
cruise speed and power.

```sh
build/bin/flight_unlimited --data FlightU.iso --area sedona --aircraft pitts
build/bin/flight_unlimited --data FlightU.iso --area denali --aircraft grob --view chase
build/bin/flight_unlimited --data FlightU.iso --headless --seconds 10 --out flight.png
```

Areas: `denali`, `sugarloaf`, `sedona` (the default), `springfield`, `skybryce`, `dinan`
or 0–5, and with the Windows 95 edition's CD `frontroyal`, `glacier`, `newhampshire`,
`bordeaux`, `california` or 6–10. Aircraft: `extra` (the default outside lessons), `decathlon`, `pitts`, `sukhoi`, `grob`
or 0–4. `--engine` picks the flight engine (`fu1995`, the game's own and the default with its
data, `simple`, the default without, or `ballistic`: see below), `--height` the start height above the
highest ground, `--start runway` or `taxiway` a start on the ground instead, `--speed` the
start speed and `--view` the view (`cockpit`, the default, `chase` or `orbit`). `--human` picks what the g and the sun do to your sight
(`fu1995`, the default, or `none`), and `--no-flare` turns off the lens flare.

Without `--data` it looks for the game's CD image in its own folder (for the AppImage, the
folder with the `.AppImage` file): any `*.iso` that holds Flight Unlimited, whatever its name,
and the Windows 95 edition's before the DOS one's. The image may be a symbolic link, and a
program started through one looks in the link's folder too. Without one, or with `--data none`, a
placeholder flies over placeholder hills. `flight_unlimited --help` lists it all.

It starts with the logo and the game's startup sound, for three seconds or until you press
something, then a menu over the title picture, a stand-in until there is a 3D FBO:
- **Free flight** opens the game's magazine at the page about an aircraft. Its arrows, left
  and right or the wheel turn to the next one. "Fly now" (or Enter) starts in the air,
  "Start on runway" and "Start on taxiway" on the ground, with the engine picked if it has
  wheels (`fu1995` and the textbook one do). The glider has no tow plane yet.
- **Lessons** shows the game's boards to select a lesson from. "Previous" and "Next", page
  up and down or the wheel go to another group. Picking a lesson shows its briefing, and
  that board's FLY sign (or T) flies it, in the airplane of the lesson's demonstration (the
  Decathlon if it has none) unless you pick another below the board.
- **Map** has the game's two maps, with the bullseye on the area to fly over. Picking
  another goes back to where you came from: the button below the aircraft and the lessons
  opens them too.
- **Options** has the settings, the graphics (the resolution, textured or not, lit or not,
  the detail of the terrain and how far you see it, with a preview beside them: a camera
  circles the airplane over the area picked, and the frame rate is below), and the controls on a picture of the
  keyboard and the gamepad.

An FBO sign on any screen goes back to the top of the menu, and Esc one screen back. The
arrows and Enter, or a gamepad's cross and A, press the buttons without a mouse.
`--fly` skips the menu and flies the aircraft, area and engine of the command line at once,
and so does `--lesson N`. 
What you change in the options, on the pause screen or with F1 to F4 is kept in
`~/.config/fu1995/settings.conf` (or in `$XDG_CONFIG_HOME/fu1995`), a text file with a
`key = value` on each line. Only what you changed is in it: the command line's options count
for one run, and deleting a line, or the file, brings the default back. `--headless` neither
reads nor writes it. On Windows it is in `%APPDATA%\fu1995`.

The window opens at the resolution set there (`picture_width`, `picture_height`) or with
`--resolution`. One too small for the menu, under 800x500, is enlarged by a whole number:
640x400, the default, opens at 1280x800. `--scale N` sets that number. Changing the
resolution in the options leaves the open window as it is.

Esc (or Start on the gamepad) stops the flight and shows the pause screen: resume, start
over, the FBO sign, quit, the same settings and graphics, and the controls. Those are drawn from the
bindings in use, and light up while you press them.

The keys are fuengine's default layout, not the game's: the arrows and WASD are
the stick (up/W pushes it forward), Z / X the rudder, = / - the throttle (the glider's
airbrakes), 1 … 9, 0 set it to 10 … 100 %, PgUp / PgDn trim the nose up and down (the
trim stays where it is left), B holds both wheel brakes, `,` and `.` the
left and right one, and I J K L look around while held. C changes
the view (chase, orbit, cockpit), R starts again, P pauses, M turns the sound on and off,
PrtSc takes a screenshot, T starts the chosen lesson, F1 shows the panel, F2 the lesson
window, F3 the view of the flight path, F4 the notepad. Only the last two show by themselves, in lessons. Drag to look or turn the camera, the wheel zooms.

With the game's data and a sound device it sounds as the game does (and as the viewer
replays): the engine's two loops, each pitched by the RPM it was recorded at and
cross-faded around 1300 RPM, and the wind, louder with the airspeed (the glider has only
the wind, which also rises in pitch). The time scale pitches the engine; a wreck's engine
is silent.

The panel (F1; Dear ImGui, smaller than the viewer's):
- **Flight:** the engine (switching takes over in mid-air), restart, pause, the time
  scale, whether the physics runs on its own thread or is stepped from the frame loop,
  and the sound: on or off, the volume, and what the loops are playing at.
- **Physics:** height above the ground and the altimeter, airspeed, climb, heading, pitch
  and bank, angle of attack and sideslip, turn rates, the load (with a graph, the lowest
  and the highest), engine RPM, the controls and the control surfaces.
- **Camera:** chase, orbit or cockpit (with the instruments' needles and the
  glider's yaw string, which trails to the side in a slip), and their distance,
  angles or field of view. The cockpit eye sways with the g: with `fu1995` on the game's own
  head springs, with `simple` on springs like them; a checkbox turns it off.
- **Pilot:** the human factors, what flying does to your sight. `fu1995` is the game's own:
  over 5.1 g the colours go, then the picture turns dark gray, sooner the harder you pull,
  and looking at the sun dazzles. The game has no red-out. `none` keeps the sight clear.
  The lens flare has a switch of its own. See [HUMAN_FACTORS.md](docs/HUMAN_FACTORS.md).
- **Performance:** render time, triangles and tiles, as in the viewer; where the rest of the
  frame goes, by stage (what is left at the end is the wait for the display); on Linux what the
  processor's cores and the program's threads are busy with; and the memory: a graph of the
  last four minutes and a table of what takes it (the terrain's heights and photos, the
  renderer's meshes, the airplane, the sounds, the picture), with how much each has
  grown since the flight began.
- **Graphics**, as in the viewer: lighting, textures, wireframe, sky, culling,
  the airplane's shadows, smooth terrain, detail distance, *draw by tiles* (each
  processor core draws whole tiles of the picture; off: one triangle after the other, for
  comparison) and mirrored terrain, which is on (the ground goes on, as in the game) and
  the setting that costs the most.

A crash is announced over the picture; R starts again.

### Lessons

A second window (F2) flies one of the game's lessons with a lesson analyzer judging it:
pick the grading engine (`fu1995`, the game's own; see
[INSTRUCTOR.md](docs/INSTRUCTOR.md)) and the maneuver, and press start (T; again to start
over). The aircraft goes back over the runway at the altitude the lesson wants, or, with
"start at altitude" off, flies on from where it is and climbs there first. While it is
flown the window shows the step and what to do in it, how far along the maneuver is, what
to correct ("roll left", with a bar for how much), the instructor's lines as text and, at
the end, the score. The instructor speaks the lines too (the game's English recordings;
"voice" turns it off, M all sound), and what was said last stays on the notepad at the lower
right, as in the game: yellow or white paper, by the aircraft. Drag it where you like, pull
its corner to resize it, F4 hides it. What to do and the score also go over the picture as
captions, with the instructor's words while the notepad is hidden, so the window can be hidden. If you crash in a lesson, the instructor screams, as in the game. Under
50 m and sinking fast, you are warned first; the game has that line and looks for the
danger, but never says it.

The first time you start a lesson its whiteboard comes first, as in the game: a stage of its
own over the whole window, with the flight stopped behind it. The sketches and the text come
at the game's pace and stay; Space, the right arrow or a click brings the next at once (and
the second board, where there is one), the left arrow goes back. T, Enter or a click on the
board's FLY sign starts the lesson (if you only looked the board up again while flying that
lesson, the sign takes you back to it), Esc goes back to the flight and the FBO sign to the menu. "whiteboard" shows it
again, and "whiteboard first" (or `--no-briefing`) turns it off. `--headless` never shows
it.

Every lesson but the level game (2) opens with the instructor's words, as in the game: a
welcome, then a tip, or the announcement of the demo; after the demo, that it is your turn.
Once you have tried a lesson it is one of three "welcome back"s, also when T starts it again
after a try. You fly on meanwhile, and the first step waits until they are said; T goes on
at once, and in the middle of a try it starts over without them.
Once a try is graded, the notepad also says that T restarts the lesson.

After that the instructor flies the lesson, the first time, as in the game: the
lesson's recorded demonstration (`DEMO.nn`) is replayed in the instructor's airplane, with
the words for it, and then it is your turn. T takes over at once, "watch the demo" shows it
again, and "demo first" (or `--no-demo`) turns it off. Over the area it was recorded on, the
demo flies where it was flown; over any other it starts over the runway, high enough to stay
clear. The landing (3) can only be shown over Sedona. Lessons 3 and 34 are only
demonstrations.

While you fly, a solid arrow floats before the airplane, as in the game: it points where
the nose should go and rolls the way to roll. Seen straight from behind (a blue triangle
between green on the left and red on the right) there is nothing to correct. From 8
degrees off, symbols of the stick and the pedals show what to do. "arrow and stick
symbols" in the window turns both off.

The black box at the lower left (F3) is the game's view of the path you flew, the last 15
seconds of it, from a camera that circles it: green where all the errors were small (or nothing is judged), red
where not, in a cube of 300 m (its floor and ceiling are the white squares) with the
airplane in green lines. It starts afresh with every try.

The level game (2) sets three targets, picked anew each time you start it: an airspeed and
an altitude, on the notepad, and a heading, which the game only gives as how far to
turn. Over the picture is what is left to correct, red until it is near enough (10°,
19 mph, 99 feet), then blue. Hold all three for 9 seconds. The altitude is the
altimeter's, not the height above the ground. The corrections go with "captions".

After a failed maneuver the lesson starts again from its first step after a moment, with a
tip from the instructor, wherever you are; so it does once you have climbed back when you
got lower than 100 m above the area's highest ground. "try again" turns that off.

`--lesson N` starts with lesson N (0–34), also `--headless`, which prints how it
went. The lessons and their text come from the game's data; without it there are three
placeholders, straight and level (0), the level game (2) and a loop (6).

The judgement is closest to the game's with `--engine fu1995`, but any flight
engine will do; without the game's data `fu1995` can't fly, and a lesson doesn't start. The corrections are fu1995's own wording of the errors the game's checks measure, not
the game's hints.

### Custom areas

`flight_unlimited` can fly over areas that aren't the game's, with or without its data.
Each is one zip file (or a folder with the same files) in `~/.local/share/fu1995/areas`
(`$XDG_DATA_HOME/fu1995/areas`; on Windows `%LOCALAPPDATA%\fu1995\areas`), or in the folder given with `--areas`. The menu shows them
only with **custom content** switched on in the options, which it isn't at first; the map
then has a list of them, and the game's own map shows each where its airfield is, with its
picture or a pin. `--area NAME`, the file's name without `.zip`, flies over one
either way. One that can't be read is named on the console and left out.
Whose photos and heights they are stands on the map and on the **Credits** page of the main
menu. `fu_viewer` lists the areas in that folder too, under Terrain areas.

`src/tools/fu_area` makes them from open aerial photos and heights. There are
recipes for Samedan in Switzerland, Boulder in Colorado and Truckee with Lake Tahoe in
California:

```sh
pip install -r src/tools/fu_area/requirements.txt     # Python 3.11 or later
python src/tools/fu_area/fu_area.py build samedan     # downloads, and writes samedan.zip
build/bin/flight_unlimited --data FlightU.iso --area samedan --start runway
```

[Its README](src/tools/fu_area/README.md) says how to make your own.

What the files hold is in `src/areas/include/fu/CustomAreas.h`. Tiles have the game's size
and shape, 768 m with 65 x 65 heights, but the photo can be finer, and heights come in steps
of about 0.1 m instead of the game's 3 to 6 m.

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

`fu_engine_cli` runs the flight engines from the command line: see
[Flight engines](#flight-engines).

## Flight engines

`src/engine` (`fuview_engine`) is where the flight model lives: a generic definition of
the pilot's controls, an interface that any flight model can implement, a host that
switches models while the aircraft flies, and a harness that scores a model against the
game's own flight recordings. It uses `fuview_core` for the recordings, the game files
and the terrain, and has no renderer, window or device code.

**Status.** The interface, the controls, the host and the validation are in place and
tested on made-up data. Flight Unlimited's own flight model is ported as `fu1995`
([docs/FLIGHT_MODEL.md](docs/FLIGHT_MODEL.md)): the frame's controls, the integrator, the
aerodynamics and the propeller, checked against `FLIGHT.EXE`'s own code to the bit. Its
parameters come from your own game (below). It stands, rolls and brakes on the game's
undercarriage; the game's wind and the thermals are not ported yet. The other engines are a textbook model (which does fly spins
and hammerheads), a null model and recording playback. Nothing here has been run against the real game files
yet. `flight_unlimited` flies them ([Flying](#flying)); the viewer doesn't use them yet.

### Files

The headers are in `src/engine/include/fuengine/`, their sources in `src/engine/`.

| | |
|---|---|
| `Controls.h` | `Controls`: roll, pitch, rudder, throttle, elevator trim, two view axes |
| `Input.h` | `ControlMapper`: keys and analog axes to `Controls`; the default keyboard layout |
| `SdlInput.h` | SDL2 events into a `ControlMapper` (header only, for programs that have SDL) |
| `AircraftState.h` | `AircraftState`, `World`, conversions to and from a recording's samples |
| `FlightEngine.h` | the engine interface |
| `EngineRegistry.h` | engines by id |
| `Simulation.h` | runs one aircraft; fixed stepping; switching engines in flight |
| `SimulationThread.h` | the same on a thread of its own |
| `SimpleEngine.h`, `BallisticEngine.h`, `ReplayEngine.h` | the engines there are |
| `Validation.h` | scoring an engine against a recording |
| `src/tools/fu_engine_cli.cpp` | `engines`, `fly`, `validate` |
| `tests/test_engine.cpp` | unit tests, on made-up data |

### Conventions

Everything is in the game's own frame and units, as its recordings store them (see
[`docs/FORMATS.md`](docs/FORMATS.md)):

- metres, seconds; x east, y north, z up;
- the orientation is a matrix whose columns are the aircraft's right, forward and up
  axes;
- turn rates are about those three axes: pitching up, rolling right and yawing left are
  positive.

So an `AircraftState` converts to a `fu::RecordingSample` and back
(`sampleFromState`, `stateFromSample`), and whatever draws a recording can draw a live
flight.

The **controls** use the pilot's signs: positive roll is stick right, positive pitch is
stick back, positive rudder is right pedal; the throttle runs from 0 to 1. The glider has
no engine: as in the game, its throttle lever works the airbrakes (1 closed, 0 fully
out).

The game's own **control values** (elevator, aileron, rudder, as its flight model and
recordings hold them) count rolling and yawing *left* as positive. `AircraftState` carries
them in the game's sense, for the control surfaces; `applyControlSurfaces` and
`controlsFromSample` convert. That conversion is provisional: see Open points.

### Controls and input

```cpp
struct Controls {
  float roll, pitch, rudder; // -1 ... 1
  float throttle;            //  0 ... 1
  float viewYaw, viewPitch;  // -1 ... 1, for the camera; engines ignore them
  float trim;                // -1 ... 1: nose down ... up, added to the pitch
  float brakeLeft, brakeRight; // 0 ... 1; fu1995 takes them as on or off
};
```

A `ControlMapper` produces it. The mapper has no window or device code: the program
tells it what changed, and asks for the controls once a frame.

```cpp
ControlMapper input = ControlMapper::defaultKeyboard();
// in the event loop:
input.setKey(scancode, down);
// once a frame:
const Controls &controls = input.update(frameSeconds);
```

Keys are digital, so the mapper gives them travel. A binding is one of:

- **Deflect**: while held the axis moves towards a value, and springs back when let go
  (the stick, the rudder, the view);
- **Adjust**: while held the axis moves, and stays when let go (the throttle, the trim);
- **Set**: the axis jumps to a value (throttle presets).

The default keyboard, a layout of our own and not the game's:

| keys | |
|---|---|
| arrows | stick: left / right roll, up pushes forward, down pulls back |
| `Z` / `X` | rudder left / right |
| `=` / `-` | throttle up / down |
| `PageUp` / `PageDown` | trim nose down / up (stays where it is left) |
| `1` … `9`, `0` | throttle 10 % … 90 %, 100 % |
| `B`, `,` / `.` | both wheel brakes, the left / right one (while held) |
| `I` / `K` / `J` / `L` | look up / down / left / right |

Key codes are USB HID usage ids, which are SDL2's scancodes, so an SDL program passes
`event.key.keysym.scancode` unchanged; `SdlInput.h` does that for a whole `SDL_Event`.

**Joysticks and gamepads** go through the same mapper, so nothing in the engines changes
when they arrive. An `AxisBinding` maps a device axis onto a control with a scale, an
offset, a dead zone and a response curve; buttons are keys with a code of their own
(`keys::buttonCode(device, button)`). Keys and axes add up; a throttle lever replaces
what the keys set and the keys then adjust from there.

```cpp
input.bind(AxisBinding{.device = 0, .axis = 0, .control = ControlAxis::Roll,
                       .deadzone = 0.05f, .expo = 0.3f});
input.bind(AxisBinding{.device = 0, .axis = 3, .control = ControlAxis::Throttle,
                       .scale = -0.5f, .offset = 0.5f}); // slider: -1 is full
input.setAxis(0, 0, value);                              // -1 ... 1
```

Still to do when a device is at hand: opening and hot-plugging devices, a default layout
per device type, saving the bindings, and a panel to edit them. All of that sits in the
program, on top of `bind()`.

### Engines

An engine is a black box: controls go in, a state comes out.

```cpp
class FlightEngine {
public:
  virtual const EngineInfo &info() const = 0;
  virtual void reset(const AircraftSetup &setup, const AircraftState &start) = 0;
  virtual void step(const Controls &controls, float dt) = 0;
  virtual const AircraftState &state() const = 0;
};
```

- `AircraftSetup` names the aircraft (0–4) and the `World`: a ground-height function, wind,
  gravity and air density. `worldFromArea()` makes one from a `fu::TerrainArea`,
  mirrored copies included.
- `reset()` takes a complete state. That is what makes switching possible, and what lets
  the validation restart an engine anywhere along a recording.
- `EngineInfo::step` is the time step the engine wants; the host then feeds it exactly
  that, whatever the frame rate.
- **The ground is the engine's business.** It asks the world for the ground's height and
  decides what touching it means; the state reports `onGround` and `crashed`. A wreck
  goes on being simulated; flying again is a `reset()` with a fresh state. Buildings and
  other objects are not in `World` yet.
- **An engine owns everything it uses.** No globals, no statics that change: any number
  of aircraft fly side by side, each with its own engine, on any thread. The game kept
  its flight model in globals; the port must not (the tests fly two aircraft at once to
  hold the engines to this).

| id | | |
|---|---|---|
| `simple` | `SimpleEngine` | The textbook model, see below. **Not the game's model**: something to fly, and the baseline to beat |
| `ballistic` | `BallisticEngine` | A point mass under gravity. The null model: an engine that follows a recording no better than this knows nothing about flying |
| `replay` | `ReplayEngine` | Plays a `fu::Recording`; ignores the controls. The reference |
| `fu1995` | `Fu1995Engine` | The game's model, ported from `FLIGHT.EXE` in its 16.16 fixed point and its step of 0.03 s ([docs/FLIGHT_MODEL.md](docs/FLIGHT_MODEL.md)). Its parameters are worked out from the CD's `FLIGHT.EXE` at the start, so it needs the game; `--params FILE` (or `$FU1995_PARAMS`) takes them from a file instead. A file made before the undercarriage was ported has to be made again |

#### The textbook model

A rigid body with six degrees of freedom whose air loads are summed over eleven flat
surfaces: four strips per wing half, the tailplane's two halves and the fin. Each surface
meets the air at its own speed and angle (the aircraft's motion, its rotation at that
spot, the propeller's wake where it reaches) and has a lift curve with a stall and a
flat-plate range beyond, valid all the way round. Nothing else is put in by hand: roll
and pitch damping, adverse yaw, a wing dropping at the stall and autorotation come out
of the sum.

- **Spins.** Stick back and full rudder at the stall: all four powered aircraft settle
  into a spin towards the rudder, stalled at 30–45° and going round in three to five
  seconds. Opposite rudder with the stick forward of neutral stops it in under two
  seconds.
- **Hammerheads.** On a vertical line with the speed gone, the rudder still works
  because the fin sits in the propeller's wake. The Extra pivots to the left in about
  two seconds.
- **The propeller's four effects**, each following its sense of rotation: torque
  reaction (rolls against the propeller), gyroscopic precession, P-factor, and the
  swirling wake on the fin. The Extra, Decathlon and Pitts turn clockwise seen from the
  cockpit and swing left under power; **the Sukhoi's M-14P turns counter-clockwise and
  swings right**. Its hammerhead goes to the right: to the left it takes more than twice
  as long and falls out.
- **Rigging.** Each aircraft is trimmed to fly straight and level, hands off, at its
  cruising speed and power; away from that the propeller's effects show, as they do in
  the real ones. A take-off needs rudder.
- **The ground.** Three sprung wheels (the tail wheel grips sideways, it doesn't
  castor), and hard points on the
  nose, the wing tips, the canopy and the fin. A hard point touching the ground faster
  than 5 m/s, or a wheel coming down faster than 7 m/s, wrecks the aircraft: the engine
  stops and the wreck slides to rest on top of the terrain. The glider coming to rest on
  a wing tip is not a crash.
- **The pilot's head** (`AircraftState::head`) rides two damped springs pushed by what
  the pilot feels, as in the game's model but with numbers of our own
  (`fuengine::Head`): about 1.2 cm down per g and 2.5 cm sideways per g of side force,
  settling in a fraction of a second without overshoot.

The tests fly each of these (`tests/test_engine.cpp`: `testSpin`, `testHammerhead`,
`testPropeller`, `testGround`, `testHead`). The numbers are rough published figures and textbook estimates, tuned
until the manoeuvres work; none are from the game, and nobody has flown it by hand yet.

#### Choosing and switching at run time

```cpp
EngineRegistry engines;
registerBuiltinEngines(engines);                 // simple, ballistic, fu1995
registerReplayEngine(engines, recording);        // replay
engines.add([] { return std::make_unique<MyEngine>(); });

Simulation sim(engines, {aircraft, world});
sim.start("simple", startState);
// every frame:
sim.advance(input.update(dt), dt);
draw(sampleFromState(sim.state()));
// any time, e.g. from a menu listing engines.engines():
sim.switchEngine("replay");
```

`switchEngine` makes the new engine, resets it to the current state and drops the old
one; the aircraft carries on from where it is. If the id is unknown the flight is left as
it was. Switching to `replay` continues the recording at the flight's own time; switching
from it hands the recorded state to a model, which is how a demo can be taken over in
mid-air.

#### On its own thread

`SimulationThread` is a `Simulation` on a worker thread: the physics keeps its fixed step
whatever the renderer does. The main thread hands it the newest controls and reads the
newest state; engines can be started and switched from any thread while it runs.

```cpp
SimulationThread sim(engines, {aircraft, world});
sim.start("simple", startState);
// every frame:
sim.setControls(input.update(dt));
draw(sampleFromState(sim.state()));
```

Two things make this safe: engines share nothing, and the world is only read. The one
thing to watch is `World::groundHeight`, which is called on the simulation's thread; the
terrain it reads must not be rebuilt under it. One mutex guards everything, held for a
step at a time (microseconds), so there is no need for anything cleverer yet.

#### Number types for the port

The game's arithmetic is a library of its own, `fuview_fixed` (`src/fixed`, header only,
no dependencies), so that everything ported from the game computes the same way.
`fufixed/Fixed16.h` has `Fixed16`, which adds, multiplies and divides exactly as the
game's instructions do (`imul` / `shrd 16`; shifted `idiv`, saturated where the game's
divide-error handler saturates it). `fufixed/FixMath.h` has Looking Glass's fix library
as the game has it: square root, sine and cosine, arcsine, atan2. `fufixed/Scalar.h` has
a `Scalar` concept with helpers so that a port can be written once as templates and
built with either the game's arithmetic or floats:

```cpp
template <Scalar S> S fallen(S gravity, S seconds) {
  return scalar<S>(0.5) * gravity * seconds * seconds;
}
fallen(scalarFromRaw<Fixed16>(0x9CCCC), scalar<Fixed16>(2.5)); // the game's bits
fallen(scalarFromRaw<float>(0x9CCCC), 2.5f);                    // the same, smooth
```

The `Fixed16` build is the one checked against the game, to the bit. The float build has
neither the 1/65536 grain nor the overflow at 32768, so it can only be checked to a
tolerance, and in aerobatics it drifts from the fixed build within seconds.

Plain operators are not enough where the game's code leans on the representation: shifts
used as divisions, values that are meant to wrap, tables indexed by an angle's bits, and
formats other than 16.16. Each of those needs a small named operation with a fixed and a
float version.

#### Adding an engine

Derive from `FlightEngine`, give it an id in `info()`, and `add()` a factory. Keep
everything the engine needs between steps inside it and derive it in `reset()` from the
state it is given: the tests switch engines mid-flight and the validation resets them
hundreds of times per recording.

### Validation against the recordings

A recording holds, about four times a second, the aircraft's position, attitude and
velocity, the flight model's control values and the engine RPM: the game's flight model
seen from outside. `validate()` uses each sample as a small experiment: reset the engine
to the recorded state, fly a short horizon under the recorded controls, and compare with
where the recording is by then.

```cpp
ValidationResult r = validate(engine, recording, world, {.horizon = 1.f});
// r.position, r.velocity, r.attitude: RMS error at the horizon; r.runs: each run
```

```sh
build/bin/fu_engine_cli validate DEMO.03 --data FlightU.iso
build/bin/fu_engine_cli validate /path/to/RECORD/REC4.11 --horizon 2
```

Short horizons, restarted often, because aerobatics magnify small differences: a whole
flight flown open-loop says little. The tests show that the measure discriminates: on a
recording made by `simple` itself, `simple` is within 2 cm and 0.1° after one second,
while `ballistic` is 6 m out.

What a recording does not hold limits what this shows: the turn rates are estimated from
neighbouring samples, the engine's hidden state is started from the recorded RPM, and the
pilot's stick has to be inferred from the control values. It measures how closely an
engine follows the game. The exact check for the decoded model is a step-by-step
comparison with the game's own code.

### The command-line tool

```sh
build/bin/fu_engine_cli engines
build/bin/fu_engine_cli fly --aircraft 2 --seconds 30 --pitch 0.2 --out track.csv
build/bin/fu_engine_cli fly --seconds 20 --switch 10:ballistic   # hand over at 10 s
build/bin/fu_engine_cli validate RECORDING [--data DATA] [--engine ID]... [--horizon S]
```

`fly` writes the columns of `fu_res export-track`, so the two can be compared directly.

### Using it from a program

`flight_unlimited` (`src/flight`) shows how: it links `fuview_engine`, feeds SDL events to a
`ControlMapper` (`SdlInput.h`), keeps the flight in a `Simulation` stepped from its frame
loop or in a `SimulationThread`, and draws the state with the viewer's renderer. The viewer
itself doesn't use the engines yet; to fly a recording's aircraft from where it is, it
would keep a `Simulation` next to its replay state and draw `sampleFromState(sim.state())`
with the code that draws a recording's sample.

### Open points

- **The game's control mapping.** How the stick becomes the flight model's elevator,
  aileron and rudder values, and the throttle the RPM, is part of the model that is not
  decoded. `ControlScaling` assumes full deflection is the largest value the shipped
  recordings hold (0.7, 0.26, 0.9) and a throttle linear in RPM between 600 and 2700.
  These numbers come from `FORMATS.md`'s description of the recordings, not from the
  code, and they decide what "the recorded controls" means in the validation.
- **Not run on the game's files.** `validate --data` loads the area's terrain through
  `fuview_core` and skips it for recordings made on older layouts; that path compiles
  and has not been exercised here.
- **`simple` is tuned by test, not by hand.** Its manoeuvres are flown by scripts. How
  it feels on a keyboard, and whether the spin and the hammerhead look right from the
  cockpit, needs someone flying it in `flight_unlimited`. It treats the Pitts as a monoplane;
  inverted and flat spins, tail slides and snap rolls are untried; it has no flaps and
  no damage short of a wreck.
- **Collisions are with the terrain only.** `World` has no buildings, hoops or other
  aircraft yet.
- **`Simulation::state()` is the last step's state.** A renderer that runs faster than
  the engine's step may want to interpolate between steps.

## Layout

The code is in the namespace `fu`, with the viewer program's own (state, panel, catalogue)
in `fu::viewer`; the engine, instructor, human-factors and fixed-point libraries have
their own (`fuengine`, `fuinstructor`, `fuhuman`, `fufixed`).

```
src/core     fuview_core: ISO 9660, LZW, LG resource files and bitmaps, game file lookup,
             model, terrain, recording and hoop-course decoders, mesh/image types,
             PLY/OBJ/PNG I/O
             (no renderer dependency; glm for vectors and matrices)
src/core/FuAudio
             fuview_audio: a small software mixer (voices with loop, pitch, gain and
             pan, mixed to stereo floats); the viewer feeds SDL's audio from it
src/engine   fuview_engine: the pilot's controls and their input mapping, the flight
             engine interface, switching engines in flight (also on a thread of its
             own), the game's flight model (fu1995), the textbook, ballistic and
             playback engines, and scoring an engine against the game's recordings
             (no renderer)
src/instructor
             fuview_instructor: lesson analyzers, the flight instructor's judgement
             of a maneuver behind one interface: the game's own, homegrown ones later
src/human    fuview_human: what the g and the sun do to the pilot's sight, behind one
             interface: nothing, or the game's own effects
src/fixed    fuview_fixed: the game's 16.16 fixed point to the bit (Fixed16, Looking
             Glass's fix library: square root, sine and cosine, arcsine, atan2) and
             templates that build ported code with it or with floats (header only)
src/fixes    fuview_fixes (optional): a catalogue of bugs found in the game, and fixes
             for those that affect what fuview shows; fuview_core itself always
             reads the data as it is
src/areas    fuview_areas (optional): finds and loads areas that aren't the game's
src/tools    fu_res and fu_engine_cli command-line tools; fu_area, a Python tool that makes
             custom areas from open data
src/viewer   fu_viewer: gfx1993 renderer (fuview_render, shared with
             flight_unlimited) + optional SDL2 window
src/flight   flight_unlimited: flies an aircraft over an area with a flight engine: the
             menu, the pause screen and a small overlay panel
tests        unit tests: container fixtures generated with Looking Glass's original code;
             synthetic models and scenery; the flight engines on made-up flights;
             the fixed-point arithmetic;
             FU_DATA=<game> also decodes the real files
cmake        dependency setup (gfx1993, glm, SDL2, Dear ImGui)
packaging    the Linux AppImage: build script, desktop entry, icon; the Windows zip: build script,
             toolchain file
docs         FORMATS.md: what is known about the game's data formats;
             FLIGHT_MODEL.md: what the game's flight model does, and the port;
             INSTRUCTOR.md: the instructor's lessons and grades, and the analyzers;
             HUMAN_FACTORS.md: gray-out, black-out, glare and the lens flare
research     Python prototypes used to work the formats out; oracle/: the game's
             own code run natively on a memory dump, to check the port against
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
Maybe we can use the existing tracks as verification for this game. The interface
it will sit behind and the validation against the tracks are in `src/engine`. The model
in flight and its undercarriage are ported and checked to the bit
([docs/FLIGHT_MODEL.md](docs/FLIGHT_MODEL.md)); the wind and thermals, the keyboard's
filter and the validation against the tracks remain.

- The second biggest item is the virtual flight instructor that monitors how you
fly and gives suggestions. No idea yet how to even approach this.

- Sound during replays: the engine loops pitched by RPM, the wind, creaks under load
  (see FORMATS.md). The sounds and a mixer are there; controller support is not.

- Add the FBOs.

- Create a custom terrains. I rally want Reid-Hillview and Samedan (CH) in it.

## AI Declaration

I used Claude 5.5 extensively to write decode the original data and write the
viewer. My gfx1993 library was mostly written by hand over the last couple of
years but even here Claude helped my recently to write unit tests and improve
render performance.

No AI art is included in this project.

## License

MIT, see [LICENSE](LICENSE).
