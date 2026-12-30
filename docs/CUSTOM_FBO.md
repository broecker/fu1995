# A custom area's own FBO

A [custom area](../README.md#custom-areas) can bring its own room for the main menu, as a
glTF 2.0 file. Without one it has Sedona's. Either way the windows show the area's terrain
as it is around the FBO, not a picture.

The file is called `fbo.glb`, in the area's zip or folder. `fbo.gltf` works too, with its
buffers and pictures beside it.
[`tests/fixtures/fbo.glb`](../tests/fixtures/fbo.glb) is a plain box room with everything in
it, to try things out with; [`make_fbo.py`](../tests/fixtures/make_fbo.py) writes it.

To look at the result:

```sh
fu_viewer --data FlightU.iso --areas my-areas --fbo my-field
flight_unlimited --data FlightU.iso --areas my-areas --area my-field
```

## The room

- Sizes are in metres. The player's eyes are 1.67 m over the floor.
- The front is glTF's north, -z. In Blender that is +Y, the default export turns it right.
  `fbo` in `area.conf` says where the front looks in the area.
- Walls, floor and furniture are ordinary meshes, 100,000 triangles at most. Everything is
  drawn in software, so a few thousand are better.
- Surfaces show the base colour: a texture times its factor, or without a texture the vertex
  colours. With `KHR_materials_unlit` they are shown as they are, for light that is baked into
  the texture; others are lit by the area's sun, without shadows inside. Metal, roughness,
  normal maps and emission are left out.
- A window is a hole in the wall. Panes with alpha mode `MASK` or `BLEND` are holes too,
  where their alpha is under the cutoff (0.5 for `BLEND`): there is no half transparent.
- Textures are PNG or JPEG, up to 4096 pixels wide and high.
- Draco and other extensions that a file *requires* aren't supported: export without
  compression.

## Anchors

Empty nodes say where things are. Their names count, not their order; capitals don't matter,
nor does Blender's `.001`. An anchor's front is its own -z (+Y in Blender).

| Node | | Its place |
|---|---|---|
| `fbo_start` | where the player walks in; **required** | on the floor, its front is where the player looks |
| `fbo_extra`, `fbo_decathlon`, `fbo_pitts`, `fbo_sukhoi`, `fbo_grob` | the airplanes | on the table, its front is the nose |
| `fbo_map` | the globe: the map | on the floor |
| `fbo_drink` | the vending machine | on the floor |
| `fbo_credits` | the arcade cabinet: the credits | on the floor |
| `fbo_lessons` | the whiteboard: the lessons | at the wall |
| `fbo_hoops` | the hoop courses | at the wall |
| `fbo_logbook` | the logbook | at the wall |
| `fbo_options` | the fuse box: the options | at the wall |
| `fbo_exit` | the exit sign: quit | at the wall |
| `fbo_solid` | what stops the player, see below | |

What stands has its bottom at the anchor. What is at the wall has the middle of its back
there, and its front looks into the room.

- An anchor without a mesh gets **the game's own model** from the disc. The node's scale
  makes it larger or smaller.
- An anchor with a mesh, its own or in nodes below it, has that **instead of the game's
  model**. Clicking on it does the same. Such a room also works without the game's data in
  `fu_viewer`.
- What has no anchor isn't in the room. Put in `fbo_exit` and `fbo_map`, or the only way to
  them is the list that replaces the room when it is switched off in the options.

The player can't walk through the room's triangles between 14 cm and the height of the eyes.
For a room with much detail, give a simple mesh below a node called `fbo_solid`: it isn't
shown, and only it stops the player and hides objects from a click.

## Where it stands

Two lines in `area.conf`:

```
fbo = 24650.0 -3010.0 0.00000 -1.00000
fbo.height = 4
```

`fbo` is like `start.taxiway`: metres east of the area's west edge and north of its north edge
(so negative), then the direction its front looks, to the east and to the north. The file's
origin is put there. `fbo.height` lifts the floor over the ground, 0 to 100 m, for an upper
floor or a tower; without it the floor is on the highest ground below the room.

Without `fbo` it stands 40 m beside the taxiway's start, at least 100 m from the runway, and
looks at the runway. An area without an airfield has it in its middle, looking north.

With [`fu_area`](../src/tools/fu_area/README.md) the recipe has the file and the place:

```toml
fbo = "my-fbo.glb"   # beside the recipe
fbo_height = 4
[start]
fbo = [46.5337, 9.8831, 135]   # latitude, longitude, where the front looks
```

## The loading screen

Before the player walks into another area's FBO, a picture shows while the room and the terrain
outside load. (The first time after the program's start it is the game's title.) The game's areas
have theirs on the disc, "Greetings from ...". A custom area brings its own as `loading.jpg` or
`loading.png`, in its zip or folder next to `area.conf`, with or without an `fbo.glb`:

```sh
zip my-field.zip loading.jpg
```

The game's are 640 x 480. Larger ones work, up to 4096 pixels wide and high; the picture is fitted
into the window whole, with black beside it where the shapes differ. The words have to be in the
picture. An area without one gets one of the game's photos of
an airplane, with "Greetings from" and its name written on it.

With `fu_area` the recipe names the file: `loading_picture = "my-greetings.jpg"`.

## When something is wrong

`fu_viewer` stops and says what it is; `flight_unlimited` prints it and shows Sedona's room.
A loading picture that can't be read is reported too, and a photo of an airplane shows.
A node called `fbo_` and a name that isn't in the table is reported and left out.
