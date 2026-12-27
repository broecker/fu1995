# Flight Unlimited 1995

A De/Recompilation / Reverse Engineering of Looking Glass' **[Flight
Unlimited](https://en.wikipedia.org/wiki/Flight_Unlimited)**.

![Playing back demo 26 with a the Pitts over Sedona](docs/playback.png)

This has been historically difficult, due to the built-in physics engine. Legend has it
that during the development of Flight Unlimited 2, the team started again from scratch.

> Required: You need the Flight Unlimited CD or an image of it (.iso, or .bin with or without
> its .cue), for DOS or for Windows 95, to look at these assets.
> Nothing is included.

## Status
- Loads and displays assets from the game
- We can play back all lessons and they are graded
- All terrains and all aircraft work
- Rendering is done through multi-threaded software rasterization by gfx1993

## Usage / Installation
* Get the latest Prebuilt Binaries on GitHub's /Release/ page for your system.
* Place them in the same folder as the Win95 or DOS ISO file
* Start the binary

> Note: Windows is currently built but not really tested :-/ 

### Configuration

Under Linux, the configuration file is stored under

```
~/.config/fu1995/settings.conf
```

The location you picked last on the map is where `flight_unlimited` starts the next time. It is
kept apart from the settings, in `location.conf` in the same folder; `--area` goes before it. If it is no longer there,
it starts in Sedona.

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

`fu_viewer --data GAME.ISO` looks at what is on the CD: aircraft and other models, terrain,
flight recordings, sounds, lessons and their briefings; its *Files* tab opens every file, down
to single pictures, fonts, texts and tables. `fu_res check GAME.ISO` reads them all and lists
what it can't.

The first configure downloads gfx1993 (pinned to a commit) and the libraries it needs
(glm, abseil, tinygltf, and SDL2 if it isn't installed), plus Dear ImGui for the viewer's
panel.
glm (header-only) does the vector maths everywhere, the decoders included; a system copy
is used if CMake finds one.

| CMake option | Default | |
|---|---|---|
| `FUVIEW_WITH_SDL` | `ON` | build the interactive window (headless rendering always works) |
| `FUVIEW_BUILD_TESTS` | `ON` | unit tests |
| `FUVIEW_WITH_FIXES` | `ON` | fixes for bugs found in the game's data (`src/fixes`); both programs apply them unless switched off, in the viewer's panel or the simulator's options (`--no-fixes`) |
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

## The FBO

With the game's data the main menu is the game's own: a room to walk around in, another one
for each area. Clicking on what is in it opens the rest.

| | |
|---|---|
| mouse, or `←` / `→` | look around |
| `W` `A` `S` `D`, `↑` / `↓` | walk |
| click, Enter or Space | open what the dot in the middle is on; its label shows below |
| Esc | from any screen back to the room; in the room, frees the pointer, which then picks what it is on |

On a gamepad the left stick walks, the right one looks around, and A opens.

The airplanes on the table are for free flight (a double click takes off at once), the whiteboard
for the lessons, the globe for the map, the fuse box for the options, the arcade cabinet for the
credits, the vending machine for a drink, and the exit sign quits. The shelf
of books opens [the logbook](#the-logbook). The hoop courses say that they aren't there yet. Going into another area's room shows its "Greetings from
..." picture while it loads, and the first one after the start the title; any key goes on. An area
that isn't the game's has [a room of its own](docs/CUSTOM_FBO.md) or Sedona's, with its terrain
outside the windows. With "walk around in the FBO" switched off in the options, the menu is a list
instead.

## Flying

| keys | |
|---|---|
| arrows | stick: left / right roll, up pushes forward, down pulls back |
| `Z` / `X` | rudder left / right |
| `=` / `-` | throttle up / down |
| `PageUp` / `PageDown` | trim nose down / up (stays where it is left) |
| `1` … `9`, `0` | throttle 10 % … 90 %, 100 % |
| `B`, `,` / `.` | both wheel brakes, the left / right one (while held) |
| `I` / `K` / `J` / `L` | look up / down / left / right |

Esc (or Start on the gamepad) stops the flight and shows the pause screen: resume, start
over, the FBO sign, quit, the same settings and graphics, and the controls. Those are drawn from the
bindings in use, and light up while you press them.

A gamepad works as the controls page draws it. Flight sticks, throttles and pedals work too: the
stick rolls and pitches, its twist grip is the rudder, the hat looks around and the trigger
brakes. SDL doesn't tell which axis is which on these, so the program goes by the device's name;
where that is wrong, the controls page (in the options and on the pause screen) shows every axis
as it moves, and lets you pick what it does and turn it round. For a lever with detents, hold it at
one and click "min" or "max": its travel ends there. The buttons and the hat are picked there as
well (pause, change view, let go of the tow rope, smoke, trim and more) and light up while pressed.
That is kept for the device in `settings.conf`.

The keys are fuengine's default layout, not the game's: the arrows and WASD are
the stick (up/W pushes it forward), Z / X the rudder, = / - the throttle (the glider's
airbrakes), 1 … 9, 0 set it to 10 … 100 %, PgUp / PgDn trim the nose up and down (the
trim stays where it is left), B holds both wheel brakes, `,` and `.` the
left and right one, and I J K L look around while held. C, or pressing
a gamepad's right stick, changes the view (chase, orbit, cockpit, forward), R starts again, P pauses, M turns the sound on and off,
PrtSc takes a screenshot, T starts the chosen lesson, F1 shows the panel, F2 the lesson
window, F3 the view of the flight path, F4 the notepad (those two show by themselves in
lessons), F5 records the flight, F6 shows the mini-HUD. Drag to look or turn the camera, the wheel zooms.

With the game's data and a sound device it sounds as the game does (and as the viewer
replays): the engine's two loops, each pitched by the RPM it was recorded at and
cross-faded around 1300 RPM, and the wind, louder with the airspeed (the glider has only
the wind, which also rises in pitch). The time scale pitches the engine; a wreck's engine
is silent, but its pieces are heard hitting the ground. The tires squeal at touchdown and
rumble as they roll. The game squeals for the tail wheel alone (also as a take-off run
begins) and never plays the rolling sound that is on its disc; the main wheels' squeal and
the rolling are additions.

The mini-HUD (F6) is a bar at the bottom of every view but the cockpit's, which has a switch
of its own. From left to right: the heading, the altitude in feet, the airspeed in knots along
the nose, the throttle, the engine's RPM and the load in g. The yellow diamond on the compass
is the direction to the airfield: the area's own, not one on the mirrored ground. The glider has its airbrakes
instead of the throttle and no RPM. The rings are marked:
- **Airspeed:** yellow below the stall at 1 g, red above the airplane's limit in the game.
- **RPM:** green up to 2,700 (what the real Lycoming engines are rated for), yellow to 3,150, about what the game's
  reach in level flight at full throttle, and red above, where a dive drives the propeller.
- **Load:** red outside the airplane's limits in the game. The two marks outside the ring are the
  lowest and the highest load since the start.

It breaks at 1.3 (airspeed) and 1.5 (load) times those limits with the strict *plane strength*, where
the scales end; the Sukhoi a little earlier.

The panel (F1; Dear ImGui, smaller than the viewer's):
- **Flight:** the engine (switching takes over in mid-air), restart, pause, the time
  scale, whether the physics runs on its own thread or is stepped from the frame loop,
  and the sound: on or off, the volume, and what the loops are playing at. The glider's
  variometer has a tone, which the game doesn't have: beeps while its needle is
  up, higher and quicker the further, and a low steady tone while it is well down. Its volume is here and in
  the options; at 0 it is off. Also the controls, as an indicator and in numbers, and the
  control surfaces.
- **Physics:** height above the ground and the altimeter, airspeed, climb, heading, pitch
  and bank, angle of attack and sideslip, turn rates, the load (with a graph, the lowest
  and the highest), and engine RPM.
- **Camera:** chase, orbit, cockpit (with the instruments' needles and the
  glider's yaw string, which trails to the side in a slip) or forward (straight ahead from
  the pilot's eye, without the cockpit), and their distance, angles or field of view.
- **Pilot:** the human factors, what flying does to your sight. `fu1995` is the game's own:
  over 5.1 g the colours go, then the picture turns dark gray, sooner the harder you pull,
  and looking at the sun dazzles. The game has no red-out. `none` keeps the sight clear.
  The lens flare has a switch of its own, and so has the head, which sways with the g in
  the cockpit: with the `fu1995` flight engine on the game's own springs, with `simple` on
  springs like them. See [HUMAN_FACTORS.md](docs/HUMAN_FACTORS.md).
  The switch for [head tracking](#head-tracking) is here too.
  *Plane strength* and *breaks when it hits the ground* set what wrecks the airplane, see below.
- **Weather:** how the air moves. `fu1995` is the game's own: thermals, which only the glider
  has, and a wind with a direction and a strength, which blows up and down the
  slopes near the ground. `custom` is our own: the same wind, and new thermals for every
  flight, one in every 5 x 5 tiles, more often on slopes that face the sun and none on a lake.
  `none` is still air. Unless you choose, the game's areas have `fu1995` and others `custom`
  (*automatic*); `fu1995` has no thermals in an area that isn't the game's. Below it says how the air moves where you
  are and how far and in which direction the nearest thermals are. It can be changed in flight, and is
  in the options too; also `--weather` and `--wind strong,east` (where it blows
  to). Faint discs rising from the ground show the glider where the thermals are, as in the game, and the smoke drifts
  with the air. See [WEATHER.md](docs/WEATHER.md).
- **Performance:** render time, triangles and tiles, as in the viewer; where the rest of the
  frame goes, by stage, Dear ImGui's windows among them (what is left at the end is the wait
  for the display); on Linux what the processor's cores and the program's threads are busy with; and the memory: a graph of the
  last four minutes and a table of what takes it (the terrain's heights and photos, the
  renderer's meshes, the airplane, the sounds, the picture), with how much each has
  grown since the flight began.
- **Graphics**, as in the viewer: lighting, textures, wireframe, sky,
  the airplane's shadows, smooth terrain, detail distance and mirrored terrain, which is on
  (the ground goes on, as in the game, up to 32 cells to each side) and the setting that
  costs the most.

A crash is announced over the picture; R starts again. With the game's data the airplane
breaks into the game's own pieces, which fall and bounce as they do there. It also breaks
in the air, from too much load or speed, at the game's limits (`fu1995` engine). *Plane
strength*, in the options, is the game's setting for that. Here it starts as *strict*, 1.5
times what each airplane is built for: 15 g or 133 m/s for the Extra, 9.75 g or 78 m/s for
the glider. *Normal* is what the game starts with, 1.8 times: 18 g or 160 m/s, and 11.7 g or
94 m/s. From 70 % of the load it creaks and from 85 % of the speed it rattles; the panel
shows both shares. Break-ups in the air and those on the ground can each be turned off
(`--breaks never`, `--no-ground-crash`).

### Head tracking

The cockpit view can follow your head with [opentrack](https://github.com/opentrack/opentrack),
a free program for Windows and Linux that works with a webcam or a tracker. It is off until you
switch it on in the options, on the pause screen or under "Pilot" in the panel (F1), or for one
run with `--head-tracking`.

In opentrack, pick the output "UDP over network", set its address to 127.0.0.1 and its port to
4242 in the output's own settings, and press Start. The switch in the simulator shows what
arrives. Turning, tilting and leaning move the view, on top of the mouse and the look keys; how
far the view turns, how smooth it is, the key that centers it and an axis that goes the wrong
way are set in opentrack. When opentrack stops, the view goes back to straight ahead. The
forward view stays straight ahead whatever your head does.

The simulator only hears programs on the same computer. If another program has the port
(opentrack's own *input* "UDP over network" uses 4242 too), pick another one in both.

### Recordings

F5 (or "record" in the panel's Recordings section, or `--record`) records the flight in the
game's own format, until F5 again, a crash, a restart or the flight's end. The files go to
`~/.local/share/fu1995/flights` (`$XDG_DATA_HOME/fu1995/flights`; `%LOCALAPPDATA%\fu1995\flights`
on Windows), named after the area and the time. The section lists those made over the area you
are in: click one to replay it, in the aircraft it was flown in, while your own flight waits.
`--replay FILE` starts with one.

`fu_viewer` plays them too: they come first in its *Flight recordings* tab, next to the game's,
each over the area it was flown over. `--replay` takes a file, the name of one in that folder, or
one of the game's (`DEMO.03`).

"start as the tow plane" (`--start towplane`) puts the airplane on the runway a rope's length
(50 m) ahead of where the glider stands, to record a tow for the area, see below.

### The logbook

Every flight is a line in the pilot's logbook, which the books in the FBO open (or "Logbook" in
the list), on the game's own pages. The red corners, the arrow keys and the mouse wheel turn them.

- A lesson is one line, however many tries it took: the maneuver, with the average and the best
  score. The instructor's demonstrations don't count.
- A free flight says where it was, from one start to the next.
- The glider's says at what height it was released and how high it got, above sea level. One that
  starts in the air is released there.

A flight that ends with the airplane crashed has "Crashed." in its remarks. After a flight the
logbook opens at its new line; leaving it goes on to the FBO.

Only whole minutes count, and a flight of less than one isn't entered unless a maneuver was
scored or it ended in a crash. As in the game, each airplane has an identifier of its own at each airfield, made up the
first time.

It is a table in a text file, `~/.local/share/fu1995/logbook.csv`
(`$XDG_DATA_HOME/fu1995/logbook.csv`; `%LOCALAPPDATA%\fu1995\logbook.csv` on Windows), or the
file that `$FU1995_LOGBOOK` names. Edit it as you like, remarks above all:

```
date,type,ident,airport,remarks,minutes,lesson,score
2027-01-02,8KCAB,8944F,SEZ (AZ),"Flight lesson. Loop: average 7.8, best 9.1 in 2 maneuvers.",12,6,7.8
```

The first line names the columns, in any order, and columns of your own stay as they are.
The last two columns mark the lessons on the whiteboard as the game does: a tick for one that was
flown and graded, a gold star for one that is mastered. That takes an average of 8.0 over the last
three tries, with at least 8.0 in the last one; with fewer tries, 7.9 is the most that is written
down. The best line of a lesson counts, and the lessons that are only watched get a star for that.
A new star comes with the game's jingle when the logbook opens.

`--headless` writes no logbook unless `$FU1995_LOGBOOK` is set.

`fu_viewer` shows it in its *Logbook* tab, and so the pilots' logs on the game's disc.
`--logbook FILE` opens another file, the original game's `PILOTnnn.LOG` too; with `--headless` its
last page is the picture.

### The glider's tow

"Start on runway" with the glider (`--aircraft grob --start runway`) stands it behind a tow
plane, on its rope. The tow plane flies a recording, so it doesn't wait for you: stay behind it
and a little above, and in turns bank as it does. Space lets go of the rope; pulled too hard to
the side, up or down, it breaks, and at the recording's end the tow plane disappears, all as in
the game. The game's areas have theirs on the disc. A custom area has one if there is a
`towplane.rec` in its zip or folder:

1. Start as the tow plane over that area, in the Decathlon for example, and record with F5.
   Give the glider some seconds before you open the throttle (the game's wait 11 to 14 s).
2. Climb gently, about 40 m/s and 15 degrees of bank at most, to where the glider should let
   go, and on for a while; then F5 again.
3. `python src/tools/fu_area/fu_area.py towplane ~/.local/share/fu1995/areas/boulder.zip
   ~/.local/share/fu1995/flights/boulder-....rec` puts it into the area.

It has to be flown over that area, start on the ground within 100 m of `start.runway`, and not
be the glider's. `fu_viewer` lists the areas' tow planes in its *Flight recordings* tab
(`--replay boulder-towplane.rec`).

### Lessons

A second window (F2) flies one of the game's lessons with a lesson analyzer judging it:
pick the grading engine (`fu1995`, the game's own; see
[INSTRUCTOR.md](docs/INSTRUCTOR.md)) and the maneuver, and press start (T; again to start
over). The aircraft flies on from where it is, and climbs to the altitude the lesson wants
first if it is lower. "start at altitude" puts it back over the runway at that altitude instead,
as a lesson started from the menu, R and a start after a crash always do. While it is
flown the window shows the step and what to do in it, how far along the maneuver is, what
to correct ("roll left", with a bar for how much), the instructor's lines as text and, at
the end, the score. The instructor speaks the lines too (the game's English recordings;
"voice" turns it off, M all sound), and what was said last stays on the notepad at the lower
right, as in the game: yellow or white paper, by the aircraft. Drag it where you like, pull
its corner to resize it, F4 hides it. What to do and the score also go over the picture as
captions, with the instructor's words while the notepad is hidden, so the window can be hidden. 
If you crash in a lesson, the instructor screams, as in the game. Under 50 m and sinking fast, 
you are warned first; the game has that line and looks for the
danger, but never says it.

The first time you start a lesson its whiteboard comes first, as in the game: a stage of its
own over the whole window, with the flight stopped behind it. The sketches and the text come
at the game's pace and stay; Space, the right arrow or a click brings the next at once (and
the second board, where there is one), the left arrow goes back. T, Enter or a click on the
board's FLY sign starts the lesson (if you only looked the board up again while flying that
lesson, the sign takes you back to it), Esc goes back to the flight and the FBO sign to the menu.
"whiteboard" shows it again, and "whiteboard first" (or `--no-briefing`) turns it off. 
`--headless` never shows it.

Then the game's notes on the lesson show, as in the game while it loads: a page of a yellow
pad with the speeds, what to remember and the common errors. The flight waits behind it until
you press any key or click. T later on doesn't show it again.

Every lesson but the level game (2) opens with the instructor's words, as in the game: a
welcome, then a tip, or the announcement of the demo; after the demo, that it is your turn.
When you come back to a lesson you have tried it is one of three "welcome back"s. You fly on
meanwhile, and the first step waits until they are said; T goes on at once, and starts a try
over without them.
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
seconds of it, from a camera that circles it: green where all the errors were small (or nothing
is judged), red where not, in a cube of 300 m (its floor and ceiling are the white squares) with the
airplane in green lines. It starts afresh with every try.

The level game (2) sets three targets, picked anew each time you start it: an airspeed and
an altitude, on the notepad, and a heading, which the game only gives as how far to
turn. Over the picture is what is left to correct, red until it is near enough (10°,
19 mph, 99 feet), then blue. Hold all three for 9 seconds. The altitude is the
altimeter's, not the height above the ground. The corrections go with "captions".

After a failed maneuver the lesson starts again from its first step after a moment, with a
tip from the instructor, wherever you are; so it does once you have climbed back when you
got lower than 100 m above the area's highest ground. "try again" turns that off.

The lessons' altitudes are above the area's highest ground too, as in the game. A custom area
can have mountains no airplane here climbs over, so there it is the highest ground in the 5 x 5
tiles (3.8 km) around where you are each time a try starts.

`--lesson N` starts with lesson N (0–34), also `--headless`, which prints how it
went. The lessons and their text come from the game's data; without it there are three
placeholders, straight and level (0), the level game (2) and a loop (6).

The judgement is closest to the game's with `--engine fu1995`, but any flight
engine will do; without the game's data `fu1995` can't fly, and a lesson doesn't start. 
The corrections are fu1995's own wording of the errors the game's checks measure, not
the game's hints.

### Custom areas

`flight_unlimited` can fly over areas that aren't the game's, with or without its data.
Each is one zip file (or a folder with the same files). They are looked for in

1. the folder you start the program from,
2. the folder the program (or its AppImage) is in, where the game's ISO goes too,
3. `~/.local/share/fu1995/areas` (`$XDG_DATA_HOME/fu1995/areas`; on Windows
   `%LOCALAPPDATA%\fu1995\areas`).

Symbolic links to a zip file or a folder work as well. If two areas have the same file name,
the first place's is used. The menu shows them only with **custom content** switched on in the
options (off by default).

The terminal shows the file of every area found, and warns if two areas have
the same name or one can't be read: `flight_unlimited` with custom content on, `fu_viewer` always.

Whose photos and heights they are stands on the map and on the **Credits** page of the main
menu.

An area can have its own FBO, a glTF file, and its own loading screen, a picture:
[docs/CUSTOM_FBO.md](docs/CUSTOM_FBO.md) says how to make them.

`fu_viewer` shows the areas in those folders too, under Terrain areas, and their rooms under FBOs
next to the game's. `--areas DIR` looks in another folder only, `--area ID` and `--fbo ID` open one
straight away.

## AI Declaration

I used Claude 5.5 extensively to write decode the original data and write the
viewer. My gfx1993 library was mostly written by hand over the last couple of
years but even here Claude helped my recently to write unit tests and improve
render performance.

No AI art is included in this project.

## License

MIT, see [LICENSE](LICENSE).
