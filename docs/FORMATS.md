# Flight Unlimited data formats

Notes from reverse-engineering the CD-ROM release (disc label `F_17_INT`, Looking Glass,
May 1995) and its DOS executable. Offsets are in bytes; all values are little-endian.
`fix` means a signed 16.16 fixed-point number (`int32 / 65536`).

Status labels: **known** means verified against the data and/or the game code, **likely**
means consistent with everything seen so far but not proven, and **unknown** means exactly that.

## Disc and installation

- The disc is plain ISO 9660 with 2048-byte sectors. `fu::IsoImage` reads files from it
  directly.
- The game data that matters lives in `CDROM/GENPILE` (models, textures) and `CDROM/CATS`
  (scenery). The installed `FLIGHT` folder holds the executable, configuration, saved
  flights (`RECORD`) and some hangar scenes (`FBO*.RES`). On the disc the same files are in
  `HD/` (`HD/RECORD`, `HD/GENPILE`).

## LG Res File v2 (`*.RES`) — known

This is the System Shock-era resource container. Implemented in `ResFile.cpp` and
`research/lgres.py`.

```
header  128 bytes: "LG Res File v2\r\n", comment, reserved, u32 dirOffset @124
data    resources back to back, each aligned to 4 bytes
dir     @dirOffset: u16 count, u32 dataOffset, then count x 10 bytes:
          u16 id, u24 size, u8 flags, u24 csize, u8 type
flags   0x01 LZW, 0x02 compound
```

- **Compound resources** start with `u16 n` and `(n+1) x u32` item offsets, measured from the
  resource start. When a compound resource is LZW-compressed, only the data after this table
  is compressed.
- **LZW:** 14-bit codes read MSB-first. Code `0x3FFE` flushes the dictionary and `0x3FFF`
  ends the stream.
- **Type byte:** Flight Unlimited uses `'0' + n` (48 + n) for its application types,
  written `appN` below.

## Bitmaps and palettes — known

The bitmaps are LG 2D-library `grs_bitmap` structures. Implemented in `LgImage.cpp`.

```
u32 bits (0 on disk), u8 type (2 = FLAT8), u8 align, u16 flags,
i16 w, i16 h, u16 row, u8 log2 w, u8 log2 h        -> 16 bytes, then row*h indices
```

- Palettes are 768 bytes: 256 RGB triples with **8 bits** per channel (not 6-bit VGA values).
- Row 0 is the top row of the image.
- **Which palette is a picture's** isn't written anywhere in a file. `FuContents.cpp`
  goes by the order of the ids: as many palettes as pictures right after them belong to
  them one by one; a picture between palettes uses the one before it, except where the
  two after a palette are followed by another (`0x124`–`0x127` in `SCRNRES.RES`), when
  each uses the nearer. The pictures look right with these rules; that is all there is to
  prove them.

## Fonts: `BMFONT.RES`, `FONTRES.RES` — known

The LG 2D library's `grs_font`, as in System Shock. Implemented in `LgFont.cpp`.

| offset | field |
|---|---|
| 0 | u16: 0 = one bit a pixel, `0xcccc` = a byte a pixel (0 = see-through) |
| 36, 38 | i16 first and last character |
| 72, 76 | u32 where the characters' columns and the pixels are |
| 80, 82 | u16 bytes a row, rows |

All characters are side by side in one picture. The columns are a u16 a character and one
more: character c goes from column c up to column c + 1.

`FONTRES.RES` `0x96` is another kind: 75 letters made of lines, a compound resource of its
own. Each is u8 points, u8 lines, u8 77, 8 bytes of 0, then the points as two floats
(0…1, y down) and the lines as two u8, the points they join. What draws them is
**unknown**.

`fu_res check DATA` reads every file of a CD, says what kinds there are, and lists what
can't be read; `fu_res pictures DATA FILE OUT` writes a file's pictures and fonts as PNGs.
The viewer's *Files* tab shows them all.

## Models: `CDROM/GENPILE/MODELRES.RES`

### Resources — known

| ids | contents |
|---|---|
| `0x1a90`–`0x1a94` | the five aircraft: `EXTRAsi`, `decathl`, `pitts`, `sukhoi`, `grob` |
| `0x1a95`–`0x1a99` | the aircraft seen from the cockpit (`BODY`, `body`, `boob02`), see below |
| `0x1a9a`–`0x1a9e` | per aircraft, the pieces it breaks into in a crash, see [below](#pieces-of-a-wreck--known) |
| `0x1a9f`–`0x1ac2` | wireframe, ghost and detail variants, lower-detail cockpits (`0x1aa9`–`0x1aad`); hangar furniture |
| `0x1af4 + (model − 0x1a90)` | compound: a zero-terminated `u32` list of texture ids for that model. A tmap's texture index `t` refers to entry `t` of this list. For the tables `0x1aae`, `0x1ac0` and `0x1ac1` the list runs on into further items |
| `0x1b58`… | 134 texture bitmaps (`grs_bitmap`) |
| texture id + 200 (`0x1c20`…) | the palette for each texture |
| `0x1ac7` item 0 | the "vcolor" table: `u16` RGB triples terminated by `0xffff`. It has 28 entries: 0 = white, 1 = black, 16 = (12,12,120), 17 = (252,0,0), 19 = (219,0,0), 20 = (239,221,30), … |
| `0x1a2c`–`0x1a37` | 12 tables of 32768 bytes each — unknown (shading or blending tables?) |
| `0x1ac3`–`0x1ac6` | 6320 bytes — unknown |

### Model header — known

| offset | field |
|---|---|
| 0x00 | u16 = 1 |
| 0x02 | u16 = 10 |
| 0x06 | u16 size |
| 0x0a | char name[8] |
| 0x12 | fix bbox max[3] |
| 0x1e | fix bbox min[3] |
| 0x4a | u16 polygon count |
| 0x4c | u16 point count |
| 0x4e | u16 parameter count: how many values the program's joints use (4 for most aircraft, 6 for the Pitts, 10 for the Grob) |
| 0x51 | u8 number of 12-byte vectors following at 0x68 (hard points: gear, wing tips, …) |
| 0x68 + 12·n | start of the 3D interpreter program |

Axes are in metres, with +x toward the tail, +y toward the right wing and +z up — a
right-handed frame. **Verified:** with this mapping, the glider's registration (`N786G`) reads
correctly on both sides of the fin. fuview converts to Y-up with the nose toward −Z
(viewer x = y, y = z, z = x).

### 3D interpreter program — known

This is a byte-code stream for Looking Glass's 3D library interpreter, `interp.asm`. Flight
Unlimited ships revision 1.38 of it, which adds opcodes 40–50 to the System Shock version.

- Every instruction starts with a `u16` opcode.
- In `FLIGHT.EXE` the dispatch table is at file offset `0x13ebf0` (51 entries). The
  interpreter loop is at `0xc2708`: `movzx eax, word [ebp]; jmp [eax*4 + table]`.
- All instruction lengths below were read from the handlers.

| op | name | bytes | operands |
|---|---|---|---|
| 0 | eof | 2 | |
| 1 | jnorm | 28 | s16 skip @2, fix normal[3] @4, fix point[3] @16 — skip the surface when facing away |
| 2 | lnres | 6 | u16 p0, p1 — line |
| 3 | multires | 6+12n | u16 n @2, u16 first @4, n × fix[3] — define points |
| 4 | polyres | 4+2n | u16 n, n × u16 point — flat polygon |
| 5 | setcolor | 4 | u16 colour. The values are small (0–26, as for getvcolor), so fuview looks them up in the vcolor table — **unverified** |
| 6 | sortnorm | 34 | fix normal @2, fix point @14, **i32** offsets @26 and @30 (BSP split: draw the two halves in view order) |
| 7 | debug | 2 | |
| 8 | setshade | 4+4n | |
| 9 | goursurf | 4 | |
| 10–12 | x/y/z_rel | 10 | s16 dst, s16 src, fix d — `dst = src + d` along one axis |
| 13–15 | xy/xz/yz_rel | 14 | s16 dst, s16 src, fix d[2] |
| 16–18 | icall | 20 | |
| 19 | (null) | — | |
| 20 | sfcal | 4 | u16 offset — call a sub-program |
| 21 | defres | 16 | u16 idx, fix[3] — define one point |
| 22 | defres_i | 18 | |
| 23/24 | getparms | 8 | |
| 25/26 | | 4 | |
| 27 | getvcolor | 4 | u16 index into the vcolor table |
| 28 | getvscolor | 6 | |
| 29 | rgbshades | 4+10n | |
| 30 | draw_mode | 4 | |
| 31 | | 4 | |
| 32 | | 6 | |
| 33 | scaleres | | |
| 34/35 | | 6 | |
| 36 | setuv | 12 | u16 point, fix u, fix v |
| 37 | uvlist | 4+10n | u16 n, n × (u16 point, fix u, fix v) |
| 38 | tmap_op | 6+2n | u16 texture index @2, u16 n @4, n × u16 point — textured polygon |
| 39 | dbg | 8 | |
| 40/41 | joint (sub-object) | 52 | u16 parameter @2, fix origin A @4, rows of M: B @16, C @28, D @40. The nested program follows inline; `world = A + M·local`, then the part moves along its local x by parameter @2: 40 turns it about local x by the parameter's low 16 bits (65536 = one turn), 41 slides it along local x by the parameter (16.16). See Moving parts below |
| 42 | callback | 16 | call through a function table (animated parts) |
| 43 | polyline | 4+2n | u16 n, n × u16 point |
| 44 | special point | 16 | u16 idx, fix[3]. Stored **outside** the vertex pool: one per powered aircraft, under the nose (the smoke/exhaust point), and two for the glider at the wing tips (smoke). Writing it into the pool corrupts later polygons that use the same index, so it must be a separate table |
| 45 | vertex normal | 28 | u16 vertex, fix normal[3], fix position[3] |
| 46/47 | | 2 | |
| 48/49 | | 3 | u8 parameter |
| 50 | lit normal | 28 | |

- UVs are 16.16 fixed values normalised to 0..1, with v = 0 on the bitmap's top row.
### Pieces of a wreck — known

`0x1a9a` + aircraft: u16 count, (count + 1) × u32 offsets from the start of the resource
(the last is its end), then the pieces: 19 for the Extra, Decathlon and Sukhoi, 18 for the
Pitts, 13 for the Grob. Each is a model without the first ten bytes of its header, so it
starts with its name (`a0lflap`); add 10 to these offsets for a whole model's:

| offset | content |
|---|---|
| `0x00` | name, 8 characters |
| `0x08` | fix[3], the box around it, upper corner: half its size |
| `0x14` | fix[3], lower corner |
| `0x2c` | fix[3], the middle of the piece in the aircraft (x aft, y right, z up) |
| `0x38` | radius |
| `0x5e` | vectors and program, as in a whole model |

The points are measured from the middle of the piece. The textures are listed at `0x1afe` +
aircraft. The crash (`0x2F4A0`) loads them; how they fall is in
[FLIGHT_MODEL.md](FLIGHT_MODEL.md#the-wreck). `ModelLibrary::parts()` reads them.

### Cockpit models — mostly known

`0x1a95` + aircraft is the aircraft as seen from its cockpit, and `0x1aa9` + aircraft a
lower-detail version. FLIGHT.EXE loads both with the exterior model and `0x1a9a` + aircraft
when an aircraft is chosen (`0x192D0`), and a menu draws one or the other depending on
setting 7 (`0x28F37`).

- **Contents:** the full interior: an instrument panel (one texture, below), seat,
  floor, sides and canopy frame, plus the outside as seen from there: nose, wings,
  struts, tail. The same moving
  parts as the exterior, with the same parameters (`ModelRig`; the tests check their
  directions), the same special point (op 44: exhaust, or the glider's wing tips), and
  one callback (op 42): 0 at the propeller hub, or for the glider 1 (also in its
  exterior) at its **slip string**, below.
- **Instrument panels:** one 256×256 texture each: `0x1b5d` (Extra), `0x1b6a`
  (Decathlon), `0x1b76` (Pitts), `0x1b85` (Sukhoi), `0x1b8c` (Grob), plus small ones
  for the rest of the cockpit. The dials are **empty**: the game paints the needles
  into the texture, so in the game they distort with the texture as it is mapped onto
  the panel (as the panel itself does, with its affine texture mapping). The only
  needle in a texture is a red one on the Sukhoi's airspeed dial, at 450 km/h. No
  vertex or point in the models marks a dial. The dials are the 2D panel's artwork: the
  game's airspeed tables (`0x1AC3C8`) for the Extra, Pitts and Sukhoi fit them.
  - Every panel: vertical speed (×100 ft/min: 0 at 9 o'clock, ±1000 at 12 and 6, ±2000
    at 3), altimeter (two hands), airspeed, g-meter (0 at 12, 20.25° per g, −4 to 12),
    tachometer (×100 RPM: 2000 at 12, 8° per 100) except the Grob's, which has a
    variometer instead (knots: 0 at 9 o'clock, 15° per knot, ±10).
  - Airspeed: Extra and Decathlon in knots, Pitts in **mph** (its dial says MPH), Sukhoi
    in km/h, Grob in knots on a scale that goes round more than once (0 at the top, 100
    near the top again, 120–160 on an inner ring), as on many European gliders.
  - The Decathlon's and Pitts's dials are drawn about three times as tall as wide, the
    Grob's wider than tall; the texture's mapping onto the panel stretches them back.
  - `FuCockpit.h` describes each dial (an ellipse: centre and the vectors to 12 and 3
    o'clock, so any stretch along x or y; a scale of (value, degrees), past 360 if
    need be) and paints needles into a copy of the texture, as the game does. The
    positions and the Decathlon's and Grob's airspeed scales were measured by drawing
    them over the dials. The g-meter gets the game's telltales too (red: lowest, green:
    highest load so far, held within ±10 g; reset to the load at the time, as
    `0x6CDF8` does): in the viewer when a replay (and so its aircraft) is loaded, when
    it starts over, or from the panel.
- **Slip string (Grob):** a red strip of tape on the canopy, about 0.68 m ahead of the
  eye, holds down a string that shows the slip, as on real gliders. The tape is part of
  the cockpit model (a few red triangles); the string is not: callback 1 sits at the
  tape, so the game presumably draws it there, as a straight line (two points). fuview
  draws it as a ribbon (`YawString` in `FuCockpit.h`): anchored at the tape, about
  12 cm long, laid in 1–8 segments (5 by default) along the canopy's curve (the
  exterior's canopy triangles, texture `0x1b8b`, moved by `eyeOffset`), at the tape's
  height above it. It trails along the air passing that point, relative to the
  fuselage: −(v + ω × r), with v the recording's velocity and ω its rotation rate in
  body axes, r the tape's position from the exterior's origin, eased by a spring
  (rate 12/s). With air from the right the string blows to the left. The recordings
  agree: the hoop ghost HOOP000G flies with no slip, HOOP100G slips up to 7°, and
  RECB.11 23°. The ribbon is 3 mm wide, or about a pixel where that is wider, so that
  it stays whole in a small picture. flight_unlimited's cockpit view draws the same string from
  the engine's state.
- **No head point.** No vertex, hard point or special point marks the eye. The model's
  origin sits on the centre line about halfway down the panel, 0.53–0.57 m behind it.
  fuview puts the eye 15 cm above the panel's top: 0.34 (Extra), 0.48 (Decathlon), 0.43
  (Pitts), 0.50 (Sukhoi) and 0.43 m (Grob) above the origin (`cockpitEyeHeight`). Where
  the game puts its camera is still to be found.
- **Against the exterior:** the two were built separately (fewer polygons, different
  proportions), so their origins differ. Lining up the rudder hinges (the first joint on
  parameter 3; `eyeOffset`), the cockpit origin lies 1.35 m behind the exterior's origin
  in the Extra, 0.01 in the Decathlon, 1.02 in the Pitts, 0.91 in the Sukhoi, and 1.77 m
  ahead of it in the Grob (its front seat).

### Moving parts — known

The aircraft's control surfaces are joints (ops 40 and 41). The game passes their values
when it draws a model, and the interpreter copies them to a table that joints index.
Implemented in `ModelRig` / `aircraftParameters()` (`src/core/FuModel.cpp`).

| aircraft | parts |
|---|---|
| Extra 300S | 6: two elevator halves, the rudder in two pieces, both ailerons |
| Decathlon | 8: elevator in four pieces, rudder in two, both ailerons |
| Pitts S-2B | 7: two elevator halves, rudder, four ailerons (upper and lower wings) |
| Sukhoi Su-31 | 8: elevator in four pieces, rudder in two, both ailerons |
| Grob G103 | 11: each wing in two bending sections (inner, outer), each aileron on its outer section, an airbrake sliding out of each inner section, two elevator halves, rudder |

Parameters, as the main aircraft draw routine sets them (FLIGHT.EXE `0x67850`), with
values from the flight model. These are exactly the values a recording stores (elevator,
aileron, rudder at sample offsets 64, 68 and 72; > 0 pitches up, rolls left and yaws left):

| param | value | turns per unit | at the largest recorded input |
|---|---|---|---|
| 0 | left aileron: aileron / 4 | ¼ | 23° (aileron 0.26) |
| 1 | right aileron: −aileron / 4 | ¼ | |
| 2 | elevator / 6 | ⅙ | 42° (elevator 0.7) |
| 3 | rudder / 4 | ¼ | 36° at the 99th percentile (rudder 0.4) |
| 4, 5 | Pitts: upper ailerons, as 0 and 1 | | |
| 4…7 | Grob: wing bend, all four the same: the load along the up axis `[0x1ACA95]` (m/s², 9.8 = 1 g) × 0xA7 / 65536 / 12. About 0.75° per g at each hinge; positive bends the tips up | | 2.6° at 3.5 g |
| 8, 9 | Grob: airbrakes, sliding out by clamp(b, 0, 1) / 8 m, with b = (127 − lever) × 513 / 65536 and the lever as recorded at offset 76 (127 = closed) | | 0.124 m |

- **Signs, checked against the recordings:** positive elevator lifts the elevator's
  trailing edge, positive aileron raises the left aileron and lowers the right, and
  positive rudder swings the rudder's trailing edge left. Pitch, roll and yaw rates agree:
  the correlations are +0.52, −0.88 against rolling right, and −0.70 against yawing right,
  over 8679 samples.
- **In FLIGHT.EXE:**

  | address | what |
  |---|---|
  | `0xC2618` | draw a model with parameters (varargs): copies u16 [header + 0x44] values (the game's view of our 0x4E) to the table at `0x140094` |
  | `0x13EBF0` | the interpreter's opcode table (u32 per opcode); the dispatch loop is at `0xC2708` |
  | `0xC2BD8` | op 40: sets up the part's frame (`call 0x9CFB5`), loads the **low 16 bits** of parameter `[ebp+2]` (`mov bx, [idx·4 + 0x140094]`), rotates about x (`call 0x9C9B8`), runs the nested program |
  | `0xC2C11` | op 41: the same frame, then the full 32-bit parameter, subtracted from the viewer's position in object space (`[0x13B11E]`): the part moves by +parameter along its local x |
  | `0xC2B5A`, `0xC2BAE`, `0xC2B84` | ops 16, 17, 18 (System Shock's `icall_p`, `icall_b`, `icall_h`): call a sub-object turned by an angle parameter in pitch, bank or heading (`0x9C9B8`, `0x9CD02`, `0x9C80F`). Op 40 uses the pitch routine, i.e. it turns about x. Not used by the aircraft |
  | `0x67850` | draw aircraft *n* = id − 0x1A90 (callers `0x19211`, `0x29085`, `0x4B7A6`). If the glider (`[0x14AA14]`, the current aircraft 0–4, is 4): 10 parameters; else 6 |
  | `0x679C8` | another aircraft draw (one caller, `0x369FF`) that divides every control by 6 |
  | `0x116F8` | fills the struct at `0x1AAA18` from the flight model: +0 `[0x18A198]` (aileron), +4 its negative, +8 `[0x18A19C]` (elevator), +0xC `[0x18A190]` (rudder), +0x10 for the glider its airbrake from the throttle lever `[0x18A194]`, else `[0x1896B0]` (where playback stores RPM / 9.49: probably engine speed in rad/s, 60/2π = 9.55), +0x1C the wing-bend value `[0x1ACA95]` × 0xA7 >> 16 (`0x11764`) |
  | `0x76489`–`0x764C9` | the recorder writes `[0x18A19C]`, `[0x18A198]`, `[0x18A190]` to sample offsets 64, 68 and 72, and to 76 the glider's lever `[0x18A194]` or else the engine RPM (`call 0x4FCE4`) |
  | `0x76E2E`–`0x76E8B` | playback writes them back |
  | `0x76DE6`–`0x76E23` | playback recomputes the load: `[0x1ACA95]` = (acceleration + (0, 0, 9.8)) · the sample's up axis (its rotation's third row, at +0x28). The acceleration `[0x1ACD44]`… comes from the samples' velocities over time and is zeroed at the start (`0x76BEF`). 0x9CCCC is 9.8 in 16.16 |
  | `0x4FC44`–`0x4FCE4` | instrument getters, called through a table and not directly. Each stores a global × a 16.16 constant: `0x4FC44` airspeed `[0x1AC615]` × 0x23B64 (2.232, m/s → mph, though the gauges treat the result as knots: see below); `0x4FC60` load `[0x1ACA95]` × 0x1A1F (1/9.8, → g); `0x4FC7C` vertical speed `[0x189644]` × 0x1EAC0 (1.917, about m/s → 100 ft/min); `0x4FC98` altitude `[0x189640]` × 0x347AE (3.28, m → ft) − `[0x19E04C]`; `0x4FCC0` `[0x1AC619]` × 0.2 + 10 (unknown); `0x4FCE4` engine speed `[0x1ACD3C]` × 0x97D70 (9.49, → RPM) |
  | `0x6CDF8`–`0x6CF15` | the g-meter. `0x6CDF8` resets it (`0x6CE48` clears `0x1AC350`, 8 bytes, first). `0x6CE64` reads the load in g (`call 0x4FC60`), clamps it to ±10, raises `[0x1AC370]` to the highest and lowers `[0x1AC374]` to the lowest value so far (the telltale needles; needle 4 shows the highest, 5 the lowest, others the current value), and turns the needle by g × 0xC08 / 65536 × `[0x1B1C74]`: about 16.9° per g, linear and not damped. `[0x1B1C74]` turns angle units into radians throughout the game (results are wrapped to ±π, 0x3243F). The panel code around `0x6CDFE`–`0x6D1CF` calls every instrument getter |
  | `0x60F79`–`0x60FB1` | world set-up sets the altimeter reference: `[0x19E04C]` = the terrain height at a reference point (`call 0x602A4`; probably the airfield) × 3.28 − a whole number of feet at `[[0x1AA17C] + 0x134]`: the field elevation (885 at Sugarloaf, the real airport's). The altimeter (`0x4FC98`) shows z × 3.28 − `[0x19E04C]`, so it reads the field elevation on the reference ground |
  | `0x6CFB0`–`0x6D08D` | the airspeed needle, per aircraft *a* (0–4): the entry at `0x1AC378` + 16*a* holds (minimum, maximum, step, scale). The needle takes the mph from `0x4FC44`, multiplies by the scale (presumably to the dial's unit), clamps, and interpolates the angle linearly in a 14-entry table at `0x1AC3C8` + 56*a*, one entry per step. The angle is in percent of a turn (`0x6D095`: / 100 × 2π). Both tables are filled at run time. The Sukhoi's (*a* = 3): 0 to 449, step 50, scale 1.85, angles 3.11, 9, 15, 26.62, 37.72, 49.52, 61.31, 72.83, 84.5, 96 |
  | `0x76CF0`–`0x76DE1` | playback fills those globals from the sample. `0x189628`–`0x189648` holds (position, velocity, acceleration) for x, then y, then z, so `0x189640` is the altitude, `0x189644` the vertical speed and `0x189648` the vertical acceleration; `[0x1AC615]` = −velocity · column 0 of `0x156BA0`, i.e. the speed along the nose (no wind in playback); `[0x1ACD3C]` and `[0x1896B0]` = RPM / 9.49 (`0x76E3B`) |
  | `0x76459`–`0x76476` | the recorder takes a sample's position from `0x156BC8` (x, y, z; z less `[0x1ACD58]`), its velocity from `0x156BD4` (m/s) and its rotation from the matrix at `0x156BA0`, transposed: the sample's rows are the matrix's columns. The forward row is −(column 0) (`0x763E6`–`0x76423`), so the game's body x axis points aft; the up row is column 2 |
  | `0x77A40`–`0x77A67` | replaying, z gets `[0x1ACD58]` back: 0 for the demos, so they fly where the airplane is, except lesson 3's (the landing, `DEMO.03`): the area's highest ground (`[[0x1AA17C] + 0x13C]`, whole metres) − 627.72 m (`0x273B851`), which puts it on the runway (Sedona: 532 − 627.72 = −95.7 m; its z of 577.1 lands 1.4 m above the runway's 480). `fu::replayHeightOffset` |
  | `0x55210` | airspeed for the instructor ("PERFECT airspeed", `0x5FAD8`): the integer part of the 16.16 value at `[[obj + 0x63] + 0x58C]`, a structure reached through a pointer, not a fixed address |


- To collect all geometry, walk every branch: both sortnorm halves, the jnorm target and
  the fall-through. Faces must be resolved when they are emitted, because sub-objects
  transform the points defined inside them.
- Implemented in `src/core/FuModel.cpp` (prototype: `research/fu_model.py`).
- All 46 models with this header decode: 5 aircraft, their body, LOD and ghost variants,
  6 wireframe models (setcolor and polyline only, no polygons), and the hangar furniture.
- In the real models every polygon is preceded by its own colour instruction, so it makes
  no difference whether a branch's colour carries over to the code after it. fuview keeps
  the colour per path.

## Scenery: `CDROM/CATS/CATxxLG.RES`, `CATxxSM.RES` — mostly known

There are six scenery areas on the DOS edition's CD and eleven on the
[Windows 95 edition's](#the-windows-95-edition), one per `LG` file. The game names its files
`catxxyy.res`: `xx` is the area and `yy` is `LG` or `SM`. Each `SM` file is a copy of the
3×3 tiles around the area's airfield, which is the centre tile. The copies are exact, except
that some pixels of CAT07's photos (tiles 21, 28 and 29) and some heights of CAT09 (tiles 10
and 19) differ.

| file | location | airfield | grid (columns × rows) | tiles | airfield tile (centre of the SM copy) | header value 5 |
|---|---|---|---|---|---|---|
| CAT00LG | Denali, Alaska | McKinley National Park Airport | 7 × 11 | 77 | 68 | 2.0 |
| CAT01LG | Sugarloaf, Maine | Sugarloaf Regional Airport | 6 × 8 | 48 | 27 | 1.75 |
| CAT02LG | Sedona, Arizona | Sedona Airport | 6 × 9 | 54 | 26 | 1.25 |
| CAT03LG | Springfield, Vermont | Hartness State Airport | 8 × 6 | 48 | 19 | 1.5 |
| CAT04LG | Sky Bryce, Virginia | Sky Bryce Airport | 5 × 9 | 45 | 22 | 1.0 |
| CAT05LG | Dinan, France | Dinan-Trélivan Airfield | 8 × 7 | 56 | 28 | 1.0 |
| CAT06LG (Windows 95) | Front Royal, Virginia | not identified (the game's ROY) | 5 × 9 | 45 | 22 | 1.6 |
| CAT07LG (Windows 95) | Glacier, Alaska | not identified (GLC) | 8 × 6 | 48 | 28 | 1.6 |
| CAT08LG (Windows 95) | New Hampshire | not identified (SCR) | 9 × 5 | 45 | 21 | 1.6 |
| CAT09LG (Windows 95) | Bordeaux, France | not identified | 9 × 5 | 45 | 20 | 1.6 |
| CAT10LG (Windows 95) | California | not identified (DKW) | 5 × 9 | 45 | 17 | 1.75 |
| CATnnSM | as its LG file | | 3 × 3 | 9 | 4 | as its LG file |

**Airfield description: resource 2055 = 0x0807 (type 55, 312 bytes) — partly known.**
Every LG and SM file has one, almost identical between the two. Read by
`Scenery::airfield()`.
- Twelve 24-byte records: tile column, tile row, texel x, texel y (i32 each), then two
  16.16 values. In records 0 and 1 these are a unit heading (north/south and east/west):
  the two start positions on the runway. A Pitts stopped on Sugarloaf's runway stood at
  record 1, facing its heading (west). In game metres: x = column × 768 + texel x × 3,
  y = −(row × 768 + texel y × 3). The SM files hold the same positions in their own
  3×3 grid. In every area both start positions lie on flat runway at the same height.
  Records 2–11 are places for a thermal, and their values the radius of its core in metres
  and its strength in m/s (e.g. (63, 4), (90, 7)); see [WEATHER.md](WEATHER.md). The six areas
  of the DOS edition have cores of 15 to 100 m and 3 to 10 m/s. The five of the Windows 95 one
  have narrow, strong ones, 7 to 10 m and 7 to 10 m/s, and fewer than ten: the records left over
  have a tile far outside the area (about −47) and zeros, so they don't count.
- +0x124 (i32) is the airfield's elevation in feet, which world set-up copies into the
  altimeter reference (`0x60F79` reads `[[0x1AA17C] + 0x10] + 0x124`). The reference
  ground is the terrain height under start position 0 (the same under 1; Sugarloaf 362.25 m and
  Springfield 279.0 m, as read from the game's memory), so the altimeter shows
  (z − that height) × 3.28 + elevation feet. fuview reproduces it (`Altimeter`), and the
  tow plane standing at Sugarloaf reads 888 ft there, as the game did. Five areas hold the
  real airfield's elevation: Denali 1720, Sugarloaf 885, Sedona 4827, Sky Bryce 1263,
  Dinan 394. Springfield holds 51 (Hartness State is at 577 ft), and also 51 at +0x120,
  where the others have 0: a data error. A dump at Springfield confirmed 51 in the world
  object, with the reference ground at z = 279.0 m, so altitude = z − 263.5 m and the
  altimeter reads 526 ft too low everywhere in that area (about 51 ft on the runway).
  The five areas of the Windows 95 edition hold 0, so there the altimeter shows the height
  over the runway.
- +0x128 and +0x12C are the lowest and the highest ground in the file, in whole metres
  (Sugarloaf 320 and 1102; its SM file 357 and 813). The lessons use the second
  (`[[0x1AA17C] + 0x13C]`).
- The fixes library (`src/fixes`, optional) lists Springfield's elevation among the
  game's bugs, and both programs use 577 ft unless their fixes are switched off.

**Location names — known.** The files themselves don't name the areas, but the screens do:
- `ENGPILE/SCRNRES.RES` holds a "Greetings from…" screen for each area, ids `0x5dd` +
  area. In order they name Denali, Sugarloaf, Sedona, Springfield, Skybryce and Dinan, and on
  the Windows 95 edition's CD also Front Royal, Glacier, New Hampshire, Bordeaux and
  California.
- That edition's short names of the areas (`STRINGS.RES` `0x22c`, lines 11–15) are ROY (VA),
  GLC (AK), SCR (NH), Bordeaux and DKW (CA) for the five. They look like airfield codes, but
  the real airfields aren't identified.
- Postcards (`0x1d6a`…`0x1d6e`) name the first five places and describe their airfields. For
  example, Sedona's airport "sits astride a mesa", and Denali's is the "McKinley camp
  ranger station and airfield".
- The airfield photos of the first six areas match the real airports:
  - Sedona's runway sits on the mesa top.
  - Springfield has its two crossing runways.
  - Sky Bryce's strip is in a forested river valley.
  - Dinan is surrounded by Breton farmland.
  - Denali has a gravel strip by a braided river.
- The photos are rotated so that each area's (main) runway runs left to right. Texture
  "up" is therefore not north.

The table below describes CAT00LG; the other files differ only in their counts.

| type / id | contents |
|---|---|
| app0 `0x0800` | palette |
| app1 | a 65792-byte table (256×257 — a shading table?) |
| app2 | four 256-byte tables |
| app3 `0x0808` | five i32 values `(columns, rows, n, 0, s)`: the tile grid; `n` = the number of 16×16 grids (248, or 120 in CAT04, 210 in CAT05 and none in CAT06 to CAT10); `s` (16.16, 1.0 to 2.0, table above) is the **height unit: one height step is `s` texels, i.e. 3·`s` m** — **known**, see Scale below |
| app4 | compound bitmaps: 77 tiles × 7 LOD heightmaps (65² … 2²); 248 16×16 grids; three 64×64; one 256×256 (`0x0806`). CAT06 to CAT10 have only the heightmaps and the 256×256 |
| app5 | 693 textures = 77 tiles × 9 mip levels (256² … 1²) — aerial photography |
| app6 | 77 four-byte values, one per tile: 256 on the airfield's row of three tiles in CAT00, CAT02 and CAT03, and on the airfield tile in CAT01; in CAT04 every tile has 128 and in CAT05 218, with 256 more on the airfield tile and on the airfield's row of three; 16 on every tile in CAT06 to CAT10 (what the values under 256 mean is unknown) |
| app7 `0x0807` | 312 bytes = 26 × 12-byte records |

- Each tile has 19 consecutive ids, starting with its app6 value at `0x0908 + 19·t`:
  - LOD heightmaps at `+1`…`+7`;
  - the mip chain at `+8`…`+16`;
  - `+17` and `+18` unused (no resources).
- **Layout — known:** tiles are stored row by row. Tile `t` is at column `t % columns`,
  row `t / columns`.
  - Neighbouring tiles share their edge row of heights exactly. All eleven areas have zero
    difference across every seam, and the photos continue across the seams.
  - (An earlier version of these notes said that no simple arrangement fits. That was a
    misreading of `research/tile_order.py`, whose output shows a zero difference for the
    row-by-row order.)
- **Coarser heightmaps:** the file's coarser heightmaps are filtered tile by tile, so they
  are no longer exact subsamples (off by up to 12 steps) and neighbours no longer meet at
  the edges (off by up to 10 steps). fuview subsamples the 65² heights instead; at every
  level that gives neighbours identical edges.
- **Also known:**
  - A heightmap's rows line up with its photo's rows: snow and bare rock sit on the high
    ground.
  - Heights are 8-bit. CAT00 uses 71…248, and a single tile spans at most 106 steps. The
    widest range is CAT10's, 2…254.
- **Implementation:** `src/core/FuTerrain.cpp`.
  - A tile becomes a grid of 64×64 quads with its 256² photo. An area places the tiles
    with x east and z south; row 0 is north (confirmed by the recordings).
  - Coarser levels halve both the grid and the texture.
- **Scale — known** (from FLIGHT.EXE and the flight recordings):
  - The game works in metres. A texel is **3 m**, so a tile (256 texels) is **768 m** and a
    height sample (every 4 texels) 12 m apart. One height step is **3·`s` m**, with `s` from
    the header: 6 m in Denali, 5.25 m in Sugarloaf, 3.75 m in Sedona, 4.5 m in
    Springfield, 3 m in Sky Bryce and Dinan, 5.25 m in California and 4.8 m in the other
    four areas of the Windows 95 edition.
  - FLIGHT.EXE sets the world scale once: `mov edx, 0x30000` (3.0) stored to the global at
    `0x1AA12E` (code at `0x6021C`, file `0xD2AC0`). The terrain height query at `0x602A4`
    (file `0xD2B48`) divides x and −y by that global, looks up the height, and multiplies
    the result by it again. Between the samples it takes the plane of one of the square's
    two triangles ([FLIGHT_MODEL.md](FLIGHT_MODEL.md#the-undercarriage-0x662cc)). See [FLIGHT.EXE](#flightexe).
  - The recordings confirm it. Every tow plane starts parked on its runway with its
    altitude exactly 3·`s` × the raw height under it, plus 0.9–1.3 m (the height of the
    aircraft's reference point above its wheels). The aircraft models are also in metres
    and true to size: the Decathlon spans 9.8 m and the Grob 17.6 m. And FLIGHT.EXE
    converts metres to feet for the gauges (below).
  - fuview's defaults follow the game: 768 m tiles, height step `s`·tile/256. Both can
    still be overridden.
  - **The game world is about 12% smaller than reality.** Measured against the airports'
    published runway lengths, the photos suggested about 3.4 m per texel (870 m tiles),
    which fuview used before the recordings were decoded:

    | area | runway | real length | texels | m per texel |
    |---|---|---|---|---|
    | Denali | 16/34, gravel | 914 m (3,000 ft) | ~271 | 3.37 |
    | Sugarloaf | 17/35 | 853 m (2,800 ft) | ~247 | 3.45 |
    | Sedona | 3/21 | 1,564 m (5,132 ft) | ~378 | 4.14 |
    | Springfield | 11/29 | 914 m (3,000 ft) | ~273 | 3.35 |
    | Springfield | 5/23 | 1,677 m (5,501 ft) | ~492 | 3.41 |
    | Sky Bryce | 5/23 | 683 m (2,240 ft) | ~232 | 2.94 |
    | Dinan | 07/25 | 835 m | ~236 | 3.54 |

    The median of 3.41 m per texel is 14% more than the game's 3 m: the world, runways
    included, is shrunk compared with the real places. Sedona's mesa top stands 53 steps
    (199 m at 3.75 m) above the town, against roughly 130–170 m in reality, so heights are
    somewhat exaggerated there.
- **World coordinates — known** (from the recordings): x east and y north in metres, with
  0 at the area's north-west corner, so y is negative inside the area; z is altitude. Tile
  `(column, row)` covers x from 768·column to 768·(column + 1) and y from −768·row down to
  −768·(row + 1). This confirms row 0 as north.
- **Mirrored surroundings — known:**
  - Beyond its edges the game continues each area reflected, so the world repeats the
    area and its mirror image. Positions wrap at **twice the area's size**: x stays in
    [0, 2W) and y in (−2H, 0]. A flight that crosses the wrap jumps by 2W or 2H between
    two samples (DEMO.14 at 6.5 s: x 12279 → 5 in Dinan's 12288 m period).
  - The reflections are about the area's edges: column `c` of the endless grid shows
    column `c mod 2C` when that is below C, else column `2C − 1 − (c mod 2C)` flipped. Rows
    work the same way. That is how fuview draws it, and the recordings agree. REC4.11
    lands its Sukhoi on the *mirrored* copy of Springfield's runway south of the area: it
    rolls for 70 s at 0.7–1 m above the mirrored ground, over 254 samples.
- **Open:** what the 16×16, 64×64 and 256×256 grids, app1, app2 and app7 hold.

## Flight recordings: `RECORD/*`, `GENPILE/HOOP*.REC` — known

The game records flights for its demos, the glider tow plane, the pilot's saved flights
and the hoop-course ghosts. They are written and read by the `Recording` class
(`src\flite\recorder.cc`) through `RecordFile` (`src\flite\recfile.cc`). Implemented
in `src/core/FuRecording.cpp`. `fu_res recordings DATA` lists them, `fu_res export-track
DATA FILE OUT.csv` dumps one, and the viewer's panel flies it over
its area.

| files | count | what | name in FLIGHT.EXE |
|---|---|---|---|
| `RECORD/DEMO.00`…`DEMO.36` | 37 | the lessons' demonstrations: `DEMO.nn` is lesson nn's (`0x75d54`, "YO! Lesson number"), e.g. the landing (03, 176 s) and flight fundamentals (34, 121 s); 02, 32, 35 and 36 are one 20 s placeholder (02 and 32 are the games). They fly where the airplane is, except the landing, which starts on the runway (see below) | `demo.0%d` / `demo.%d` |
| `RECORD/TOWPLANE.0`…`.5` (`.10` in the Windows 95 edition) | 6 (11) | one tow-plane flight per area (number = area), 3.5–5.5 min; the five more 1.5–2.5 min, Front Royal's in the Sukhoi | `towplane.%d` |
| `RECORD/PLANE.TOW` | 1 | an older tow path (Extra, Sedona airfield tiles) | — |
| `RECORD/REC3.11`…`RECD.11` | 11 | saved flights: `rec<flight>.<log>` in hex (flights 3…13 of pilot log 0x11) | `rec%x.%x`, listed with `rec*.%x` |
| `GENPILE/HOOPnnnG.REC` | 48 | hoop-course ghosts, 20 s – 2.5 min | ("hoop ghost") |
| `GENPILE/SUPER.0`…`SUPER.4` | 5 | long, low flights (75 s – 5 min, below 1,600 m) over five of the six areas, in all aircraft but the Grob; their use is **unknown** | `superman.cc`? |
| `RECORD/SUPER.DMO` | 1 | 27 s over Denali, in an older layout, see below; its use is **unknown** | `superman.cc`? |

**Layout.** An 18-byte header, then blocks of 4008 bytes:

| offset | type | meaning |
|---|---|---|
| 0 | u8 | version: 1 |
| 1 | u32 | area 0…5, or to 10 in the Windows 95 edition (CAT*nn*) |
| 5 | u32 | aircraft 0…4: Extra 300S, Decathlon, Pitts S-2B, Sukhoi Su-31, Grob G103 Twin II (models `0x1A90` + n; the Grob's recordings have no engine RPM) |
| 9 | u8 | 0 |
| 10 | u32 | width of the terrain it was recorded on, in 128 m units (6 per tile) |
| 14 | u32 | depth, likewise |

Each block holds 50 slots of 80 bytes (4000 bytes), followed by two i32:

| block offset | meaning |
|---|---|
| `+4000` (`0xFA0`) | first status slot: starts at 50 and counts down |
| `+4004` (`0xFA4`) | last sample slot: starts at −1 and counts up |

Samples fill a block from the front and status records from the back. Slots between the
two hold stale data from earlier flights. Most blocks have one status record, in slot 49.

**Sample** (20 × `fix`):

| slot offset | meaning |
|---|---|
| 0 | time in seconds since the start, about 4 samples per second |
| 4, 8, 12 | position in metres: x east, y north, z up (see World coordinates) |
| 16…48 | 3×3 rotation, row by row: the aircraft's **right**, **forward** and **up** axes in world coordinates (forward agrees with the velocity to cos 0.996). The rows are stored about 1.6% short of unit length |
| 52, 56, 60 | velocity in m/s (agrees with the change in position) |
| 64, 68, 72 | elevator, aileron and rudder, as the flight model has them (`[0x18A19C]`, `[0x18A198]`, `[0x18A190]`): > 0 pitches up, rolls left, yaws left. In steps of 1/500; recorded up to about 0.7, 0.26 and 0.9. They drive the control surfaces (Moving parts) |
| 76 | engine RPM: 0 → about 2400 on the take-off roll, 2600–2900 in aerobatics, back to idle after landing. For the glider, the airbrake lever `[0x18A194]` instead: 127 = closed, 0 = fully out. It is the throttle lever (0…127): 0 at engine setting 1 (idle), 60.0 at a middle setting in the Decathlon, 127 at full throttle in the Extra. The glider uses it for its airbrakes, so its "throttle" up closes them |

**Status record:** 20 × i32 starting with the time (`fix`), as a "status change". The
rest is a raw snapshot that holds values which look like heap addresses — **unknown**.

**`SUPER.DMO`** is alike but shorter: the header is u32 version (2) and u32 0, likely the
area; a slot is 64 bytes, the sample's first 16 values, without the controls and the RPM; so
a block is 3208 bytes, its two i32 at `+3200`. It has two blocks. The aircraft isn't
named, nor the terrain's size. The velocities agree with the positions.

**Our own.** `flight_unlimited` writes the same format (`Recording::write`), with a sample
every 0.05 s, no status records, and the rotation at unit length. A flight over an area that
isn't the game's has area −1; its file's name starts with the area's id
(`boulder-20261230-101146.rec`), and it is only replayed over that area and if the terrain's size is
the same.

**Terrain size and older layouts.** The header's size names the terrain the flight was
recorded on.
- Ours: a custom area's tow plane is `towplane.rec` in its zip, in this format, with area −1
  and the area's size.
- All REC*, all TOWPLANE.* and most demos match today's areas: their ground contacts sit
  at 3·`s` × the raw height, to within a metre.
- 12 do not:
  - DEMO.03, 08, 10, 17 and 18 have width and depth swapped (an earlier, rotated layout).
  - DEMO.16 and 34 have other sizes.
  - DEMO.02, 32, 35, 36 and PLANE.TOW have 18 × 18: the 3×3 tiles of an `SM` file, with
    their origin at the north-west corner of the tile left of and above the airfield tile.
- DEMO.03 and PLANE.TOW start parked on Sedona's runway, but at 4.5 × the raw height
  rather than 3.75 ×, about 96 m too high. They seem to come from a time when Sedona's
  `s` was 1.5.
- The 48 hoop ghosts are all 18 × 18 and wrap at 4608 m (2 × 3 tiles), so they fly an
  SM-sized world. Against today's SM terrain several dip up to 120 m below the ground, so
  the hoop courses' terrain is still **unknown**. Their courses (`HOOPnnn.DAT`, below)
  lie along them.
- fuview flags all of these.

**In FLIGHT.EXE** (addresses as mapped by `research/le_load.py`; file offsets in
brackets):

| address | file | what |
|---|---|---|
| `0x7492A` | `0xE71CE` | `RecordFile`: reads the 0x12-byte header |
| `0x74A04` | `0xE72A8` | `RecordFile` debug dump ("Header:", recfile.cc): loops over `(size − 0x12) / 0xFA8` blocks |
| `0x74FE0`, `0x75010` | `0xE7884`, `0xE78B4` | seek to `block × 0xFA8 + 0x12` and transfer 0xFA8 bytes (calls `0xBE32B` and `0xBE4FF`; presumably read and write) |
| `0x758AA` | `0xE814E` | builds `rec%x.%x` (string `0x132344`); `rec*.%x` and `record\%s` follow |
| `0x75DA3` | `0xE8647` | builds the demo file name: `demo.0%d` below 10 (`0x1323B6`), `demo.%d` below 100 (`0x1323BF`) |
| `0x436ED` | `0xB5F91` | uses `towplane.%d` (`0x13126C`) |
| `0x78267` | `0xEAB0B` | starts a block: `[block + 0xFA4] = −1`, `[block + 0xFA0] = 0x32`. The recorder keeps its block index at `[this + 0x57]` and its buffer at `[this + 0x77]` |
| `0x7831C` | `0xEABC0` | gets the current block, if it has room |
| `0x783F0` | `0xEAC94` | `Recording::next_recording_sample()`: `++[block + 0xFA4]`, returns `block + 80·index` |
| `0x78454` | `0xEACF8` | `Recording::next_recording_status_sample()`: `--[block + 0xFA0]`, returns `block + 80·index` |
| `0x779D3`, `0x77CCE` | `0xEA277`, `0xEA572` | `record.tst`; "RECORDING::load Could not open lesson" |
| `0x78E3C`, `0x78E54` | `0xEB6E0`, `0xEB6F8` | debug prints "HEader! Where =" and "REntry!" |

## Hoop courses: `HD/GENPILE/HOOPnnn.DAT` — mostly known

48 courses of hoops to fly through, each with its ghost `HOOPnnnG.REC` (a recording, see
above). `research/hoops.py` lists them and checks them against their ghosts.

- **Names:** `nnn` is the course number in **octal**: the loader (`0x49143`) writes the
  number's bits 6–8, 3–5 and 0–2 as three digits into `hoopxxx.dat` (`0x1314D8`, in
  `genpile\`). The files are courses 0–11, 64–75, 128–139 and 192–203 (HOOP000–013,
  100–113, 200–213, 300–313): four groups of twelve, generally growing longer (5 to 44 hoops)
  within a group. The ghost is `x.rec` appended to the same name (`0x1314F4`);
  `hoopcur.rec` (`0x1314FC`) is presumably the run being flown.
- **Ground:** like their ghosts, the courses are laid out on an SM-sized world (the 3×3
  tiles around the airfield, repeating every 2 × 2304 m); the ghosts' areas are
  Springfield (28), Sugarloaf (11) and Sky Bryce (9).
- **Layout,** as the loader reads it (`0x491DE`–`0x492B1`; `0xBE32B` reads):

  | offset | size | what |
  |---|---|---|
  | 0x00 | 5 × 20 | high scores, best first: four split times (16.16 s, at each quarter of the course; the last is the total) and the number of hoops missed (i32) |
  | 0x64 | 5 × 20 | the pilots' names (e.g. "Dfan", "Moose", "Steve II", "R'Q'L", "Xemu") |
  | 0xC8 | 5 × 4 | their aircraft: 6 + 16 × aircraft (0 Extra … 4 Grob) |
  | 0xDC | 0x24 | course header: +0 hoop count (i16); the rest are pointers, replaced when loaded |
  | 0x100 | 0x34 | not yet known (small 16.16 values, then e.g. 351.8, −646.9, 785.6, 90, 1) |
  | 0x134 | count × 0x44 | the hoops |

  The first high score is the ghost's: its aircraft, and split times that match the
  ghost passing those hoops (e.g. HOOP003's 8.80, 17.36, 25.82, 34.12 s after hoops 4, 7,
  10 and 13).
- **A hoop** (0x44 bytes, read as 0x10 + 0xC + 0x24 + 2 + 2):

  | offset | what |
  |---|---|
  | +0 | byte: bits 0–5 the kind (1 in most hoops; 1 sets ±45° and a 1/8 larger ring, anything else ±54°; it also sets the colour, below), bit 6 a pulsing hoop |
  | +1 | byte: size r, in texels: usually 8, up to 32 in the first courses. The pyramids sit about 2r out (below) |
  | +2 | byte: colour, as the game last set it (`0x4A21F`, below): not data |
  | +3 | byte: status during a run (0x20 and 0x40 select colours 0x33 and 0x37, other values 0x98: presumably flown and missed); the rest up to +0xF is in-memory state (+4 i16 is used as an index) |
  | +0x10 | position: x east, y **south**, z up (16.16 texels, so × 3 for metres) |
  | +0x1C | 3×3 matrix (16.16): row 0 points back against the direction of flight (the ring's axis); rows 1 and 2 are roughly the aircraft's right and up when the hoop was placed, negated and as is. Some matrices have determinant −1, and many a uniform scale of 0.8–1.0 |
  | +0x40 | i16, i16: how many times x and y wrapped around the 1536-texel world. Position + wraps × 1536 continues the course without jumps |

  In game metres, as the recordings use them: (x + wraps_x × 1536) × 3,
  −(y + wraps_y × 1536) × 3, z × 3.
- **Against the ghosts:** all 922 hoops lie on their ghost's path, median 7 m to the side
  and 4 m in height (9 m in 3D after `HoopCourse::alignTo`); 94% within r × 3 m of the
  centre, well inside the pyramids. The files keep wrap counts from wherever a course was
  laid out (HOOP012's hoops all carry (3, −2)), so fuview shifts each course by whole
  4608 m repeats to its ghost's start.
- **Drawing** (`0x47A84`): six triangular pyramids around the ring, pointing inwards.
  - `0x47864` builds one (with the System Shock 3D library's point routines: `0xA22EA`
    transforms, `0xA29DD`, `0xA2B81` and `0xA2CB4` add deltas along x, xy and yz): apex
    (0, 0, 2s − 2r), base corners (0, 2s), (−1.714s, −s) and (1.714s, −s) at z = −s − 2r,
    in texels in the ring's frame (x along its axis). So the apexes point at the centre
    from 2r − 2s and the bases lie 2r + s out: 13 and 17 texels (39 and 51 m) for r = 8.
  - s is 1.5 for a pulsing hoop, else r / 8 + 0.5 (`0x47AE7`); kind 1 scales r by 9/8
    after that (`0x47B19`). `0x49730` gives r: byte +1, and for a pulsing hoop times a
    triangle wave from 0 to 2 and back over 4 s (phased by index / 64 s), at least 1.
  - The first loop turns the pyramid by the kind's three angles about the ring's axis
    (−54°, 0°, +54°, the table at `0x4781C`), the second by the same plus 180° (`0x47CCF`):
    two groups of three, above and below.
  - The four faces take four consecutive palette colours from the hoop's (`0x47964`). The
    palette's first 61 entries are ten-shade ramps, the same in every scenery: red 1–10,
    green 11–20, blue 21–30, yellow 31–40, pink 41–50, grey to white 51–60.
  - `0x497AC` marks the next hoop: one of its pyramids, `5 − (time >> 14) mod 6`, moving on
    every quarter second, is drawn in colour 0x33 (white).
  - Below about 4 pixels a hoop is drawn as a point (`0x47B55`). The red/green/blue
    wireframe arrow seen in the game points to the next hoop.
- **Colours** (`0x4A21F`, for every hoop): kind 3 and up green (14); kind 1 blue (21) and
  others red (1), during a run a shade darker for every three hoops away from the next
  one (at most four). A status at +3 overrides this (above).
- **fuview** (`FuHoops.h`) reads the courses, and the viewer draws a ghost's course while
  replaying it (HOOP000G.REC), coloured as the game does, with the next hoop
  marked; the status colours are left out.

## Sound effects: `HD/GENPILE/SOUNDFX.RES` — known

55 resources, `0x4b0`–`0x4e6`, uncompressed, each a **Creative Voice file** (VOC 1.10:
`Creative Voice File\x1a`, header size 26, then blocks of a type byte and a 24-bit length).
`fu::decodeVoc` and `SoundLibrary` (`FuSound.h`) read them.

- 8-bit unsigned PCM (128 = silence) in block 1: time constant, codec 0, samples. The
  time constant 211 gives 1,000,000 / (256 − 211) = 22,222 Hz; `0x4e6` is at 11,111 Hz.
- Four sounds are stereo (`0x4c0`, `0x4d2`, `0x4d4`, `0x4dc`): an extended block 8
  (16-bit time constant, pack 0, mode 1) before block 1 gives 22,053 Hz per channel,
  samples interleaved.
- About 140 s in all. `0x4c3` and `0x4c7` are the same click.

FLIGHT.EXE plays them through Miles (AIL) from `0x1c900`–`0x1de80`; `soundfx.res` is
opened at `0x1c989`. It names its voices by channel. The ones found so far:

| ids | what | how it is used |
|---|---|---|
| `0x4b0 + 4a + 0` | engine start (aircraft a = 0..3: Extra, Decathlon, Pitts, Sukhoi) | once, channel 1 |
| `0x4b0 + 4a + 3` | engine catching | once, after 4.5, 6, 4.5 or 4 s (table `0x138dbc`) |
| `0x4b0 + 4a + 1` | engine, low loop | channel 2, looped; rate = RPM / 400 |
| `0x4b0 + 4a + 2` | engine, high loop | channel 3, looped; rate = RPM / 2200, at least 0.75 |
| `0x4c0` | wind rush | channel 5, looped, for every aircraft (`0x1da5a`, `fu::windMix`); volume = mph × 127 / 300, out of 127, with mph the airspeed getter's whole miles per hour (`0x4fc44`, passed in at `0x1ddca`); for the glider (which has no engine sounds) rate = 0.8 + mph / 500, for the others 0, which leaves the sample at its own rate (`0xa8784` skips a zero rate) |
| `0x4c1`, `0x4c2` | a dog barking | replace the two engine loops when the config file sets `woof` |
| `0x4c6`, `0x4c9`–`0x4d1` | ten short sounds (creaks?) | table `0x138efc`: one at random (`0x2f73c`) on channel 7, rate 1 + random 0..0.45, at most three at once, at least 1 s apart; triggered at `0x30279` when some value jumps by more than 9× |
| `0x4d9` | tire squeal | once, at its own rate, when the tail wheel starts to move over the ground at more than 1 m/s (`0x62478`–`0x624d9`, once a frame); not while `0x138ef0` is set. See below |
| `0x4da` | tires rolling | not at all, it seems: nothing found that names it, in either DOS `FLIGHT.EXE` or the Windows 95 one |

- **Engine mix** (`0x1d810`, `fu::engineMix`): both loops play together, the RPM
  clamped to at least 100.
  - Rates: low = RPM / 400, high = RPM / 2200 but at least 0.75. The recording RPMs are
    at `0x138cf0` (8 bytes per aircraft), the same for all. Both rates are also scaled
    by a factor of 0.5..2 (/1000), probably the time compression.
  - Volumes cross-fade over a band around the middle of the two, 1300 RPM: ±45 % for the
    Extra (715..1885 RPM), ±25 % for the others (975..1625). The widths are set up at
    `0x1c858` (`0x156d00`), the band's ends kept at `0x156d18` and `0x156d30`.
  - With u = 0 → 1 across the band: low = L · (1 − u²) (`0x8696c`), high = H · (1 − (1 −
    u)²) (`0x86920`). Both curves are flat where their loop is alone and steep where it
    fades, so the sum dips a little in the middle (to ¾ of each level at u = ½).
  - L and H, out of 127, are the first two of four words per aircraft at `0x138c90`:
    Extra 50/90, Decathlon 100/90, Pitts 110/75, Sukhoi 65/100. The third, 55 for all,
    is not used here. The result is then scaled by the master volume (0..100 %).
  - `0x86920(x0, x1, y0, y1, x)` is a general ease: y0 below x0, y1 above x1, and
    y1 + (y0 − y1) · ((x1 − x) / (x1 − x0))² between. `0x8696c` calls it with x mirrored
    (x0 + x1 − x).
- **The airframe** (`0x1D704`): `0x4e5` when the load passes 70 % of what breaks it, once each
  time, at a volume of (share − 0.7) · 2 + 0.6; `0x4e6`, looped, when the airspeed passes
  85 %, at (share − 0.85) · 4 + 0.4. Gains 1.13 and 1, the glider's 0.9 and 0.7. Afterwards
  they fade, by 70 % and 95 % a second. See `StressMix`.
- **The tires.** The undercarriage marks each of its eight points that moves over the ground at
  more than 1 m/s (`0x1AA288` + 16 × point, see
  [the flight model](FLIGHT_MODEL.md#the-undercarriage-0x662cc)). The frame goes through the
  points; a mark that wasn't there in the last frame (`0x1AA1C0`) plays the point's sound from
  the table at `0x13a788`: `0x4d9` for the first three, the tail wheel and the two main
  wheels, and nothing for the rest. But `0x62494` lets only point 0 through, so the main wheels
  are silent, and the tail wheel squeals at a touchdown and also as a take-off run begins. The
  1996 DOS build (`0x62724`, table `0x13b170`) and the Windows 95 one do the same. `fu::TireMix` keeps that and
  adds, for flight_unlimited, the main wheels' squeal at touchdown and the rolling sound.
- **A crash** plays `0x4c8` (`0x2F4A0`). A piece that hits the ground hard plays one of ten
  (`0x2F73C`, table at `0x138EFC`), up to 45 % faster at random, three at once at most.
- `0x4dc` is the jingle for a lesson's new star in the logbook (`0x4ec20` in the 1996 DOS
  pressing), also the first time that lesson 3 was watched.
- Identified by ear (and not yet found in the code): `0x4c7` a click (UI?), `0x4d2` an aircraft flying by, `0x4d3` the instructor saying "good", `0x4d4` the
  game's startup sound, `0x4d5` the Looking Glass logo, `0x4d6` a hoop passed, `0x4d7`
  and `0x4d8` high RPM?, `0x4db` the stall horn, `0x4dd` a beer can opening, `0x4de`–`0x4e4` the FBO's
  arcade cabinet. Unknown:
  `0x4c4`, `0x4c5`.
- `FBOSOUND.RES`: 18 sounds (`0x578`–`0x589`) in the same `MOVI` format, heard from
  outside in [the FBO](#the-fbo).

## Instructor's voice: `CDROM/xxxPILE/AUDINSTR.RES` — format known

One file per language, `ENGPILE`, `FRNPILE` and `GERPILE` (51, 64 and 60 MB), each with
the same 1,571 resources `0x1db0`–`0x23d2`: 73, 95 and 85 minutes of speech. FLIGHT.EXE
opens the file in `instruct.cc` (`0x4d217`). `fu::decodeMovi` reads them; the
viewer's *Instructor* tab plays them.

Every resource is a **Looking Glass movie** (`MOVI`, the container System Shock used)
holding only sound:

| offset | size | |
|---|---|---|
| 0x00 | 4 | `MOVI` |
| 0x04 | u32 | index entries, the last one marking the end |
| 0x08 | u32 | index size in bytes (8 per entry) |
| 0x0C | u32 | data size (the file minus 0x400 minus the index) |
| 0x10 | fix 16.16 | length in seconds |
| 0x18 | u16 × 2 | frame width and height: 0, no picture |
| 0x20 | u16 | sound channels: 1 |
| 0x22 | u16 | 1 (8-bit samples, presumably) |
| 0x24 | fix 16.16 | sample rate: 11,127 Hz (two clips at 22,254) |
| 0x400 | 8 × n | index: u24 time (16.16, so whole seconds in the high byte), u8 chunk type (bits 0–2) and flags (bits 3–6), u32 offset |

The chunks follow the index; each runs to the next entry's offset. All are type 2, sound:
4,096 bytes (0.37 s) of 8-bit unsigned PCM, but the last; type 0 is the end.

`0x1db0` is played for a line that has no recording (identified by ear).

**Transcripts** are in `HD/ENGPILE/STRINGS.RES` (and `FRNPILE`, `GERPILE`), read by
`fu::StringLibrary` (`FuStrings.h`): 58 string tables, each a compound resource
(type 1) with one null-terminated string per item, in code page 437 (French `0x82` é,
German `0x81` ü). Among them: `0x22a` the 35 lesson names (level, rudder turn, level game, landing demo,
inverted, two point roll, loop, immelman, split s, slow roll, …), `0x236`–`0x255` each
lesson's lines (25–53 each), `0x256` the flight fundamentals demo, `0x226` short calls
("good!", "establish knife edge"), `0x258` the debriefs ("The first quarter of the turn
was rough."), `0x25c` coaching with numbers ("rise %d feet", "PERFECT heading!").

**Which clip speaks which line** (`fu::InstructorScript`, read from FLIGHT.EXE). There
is no table of all of them: the lesson code plays a group of lines as a run, clip + n
with line + n, from pairs of per-lesson tables (35 entries each, 0 where a lesson has
none): string references (u32, table << 16 | line) and the clip of the run's first line
(u16). The data object is stored in the file at the address + 0x578A4, the code at the
address + 0x728A4.

| references | clips | the run |
|---|---|---|
| `0x1384b0` | `0x13876c` | the demo's narration (line 0) |
| `0x138aec` | `0x138aa4` | "now it's your turn" (line 1) |
| `0x138654` | `0x13899c` | the introduction and its "welcome back"s |
| `0x13830c`, `0x138398`, `0x138424` | `0x138884`, `0x1388ca`, `0x138910` | tips |
| `0x138168`, `0x1381f4`, `0x138280` | `0x1387b2`, `0x1387f8`, `0x13883e` | the lines the lesson scripts say (runs a, b and d, see LESSRES.RES below) |
| `0x1385c8` | `0x138956` | "review the demo" |
| `0x1386e0` | `0x138a28` | comments on the score (`0x184ce`: clip + n, reference + n) |
| `0x138a80` (9) | `0x138a6e` (9) | comments on any maneuver, nine groups of five in `0x25d` |

- No run length is stored. A run goes on until the next run starts, in its table's lines
  or in the clips, which the game allocated in blocks.
- **Lesson endings** (`0x18700`–`0x187e0`): by the recent average score, one of three
  lines from the reference at `0x13853c`. The best two are clips 0x2310 + 2 · lesson + 0
  and + 1 (0x2310 is an operand at `0x1878a`), so two a lesson whether it has text or
  not; the third is `0x22ee` + … from the table at `0x1389e2`.
- **Two runs start from constants in the code** (`mov ecx, clip; mov edx, reference`):
  the flight fundamentals demo (`0x256` from `0x1e66`, at `0x175be`) and the landing demo
  (`0x238` from `0x1e30`, at `0x175cd`).
- **The greetings** (`0x17c48`, the manager's mode 26, the first in a lesson): before the
  introduction, once a run, clip `0x2397` + n with `0x25d` #0x13 + n if today is a day in
  the table at `0x138b9b`: month, day, n, a byte not looked into, done; 25 December is
  n = 1, 1 January n = 2. n = 0, "Happy Birthday!", is for the day of birth in the pilot's
  logbook, read from what was typed there. Lessons without an introduction (2, 32) don't
  greet. `fuinstructor::greeting()`.
- **How a lesson opens** (the manager's modes 0, 26, 8, 22, 23): after the greeting the
  introduction (`0x17b2c`), its first line ("Welcome to the Hammerhead...") while the
  run byte (`+0x1b5f`) is 0xff, else one of the three after it at random ("Welcome back
  to..."); 2 s of silence; "review the demo" if another lesson should come first
  (`0x17f30`); then the demo's line 0 ("I'm going to demonstrate...") and the demo, or
  a tip (mode 21), and the script starts. After the demo "now it's your turn"
  (`0x180b4`, mode 15), one of as many as a byte a lesson at `0x138b78` says (0: the
  first), and 1 s. The script waits, the student flies on. Lessons 2 and 32 have none of
  it, 3 and 34 only the demo. `InstructorScript::welcome()`, `demoLine()`, `turnLine()`.
- **The notepad** at the right of the screen (`[0x19e018]`; `0x69888` takes a line's
  reference, `0x698b0` a text, up to 511 characters) gets the text of every line as its
  clip starts, and the level game's targets. It keeps it until the next, or a crash
  (`0x2f56e` → `0x69b50`). Its pictures are in `SCRNRES.RES`, four sizes each from `0x1d83`,
  `0x1d7f`, `0x1d8b`, `0x1d8f`, `0x1d87` for aircraft 0–4 (`0x13abb8`; the third is 141 × 226, at
  640 × 480): a compound resource of one bitmap, header and palette as in the stick's
  pictures (`0x48f`, below). Yellow paper in the Decathlon, white in the Pitts, the others
  not seen in a dump. `fu::notepadPicture()`.
- **Three prompts** the lesson code repeats while the student isn't there yet call
  `0x18aa8` (`mov edx, clip; mov ebx, reference; mov ecx, 3`), which says one of the first
  three of a group at random: "Now level out." (`0x25d` #0x1a from `0x239a`, at
  `0x57e07` and `0x58bb6`), "You need more altitude." (#0x1e from `0x239e`, at
  `0x550f1`) and "Okay, dive for your airspeed." (#0x16 from `0x23a2`, at `0x56a58`).
  Each group has four lines and four clips; the fourth is never picked.
- **By ear:** `0x1fa5`–`0x1fa8` are `0x257` #0–3 ("Okay, begin the maneuver.", …), and
  `0x2397`–`0x2399` are `0x25d` #0x13–0x15 ("Happy Birthday!", "Merry Christmas!", "Have
  a Happy New Year!").
- **Coverage:** 1,551 clips have a line. Over those with text, line length and clip
  length correlate at 0.92, at about 19 characters a second.
- **Without a line:** `0x1db0`, played for lines with no recording; `0x1e2f`, an easter
  egg from System Shock; the endings of lessons without text (level game, the landing
  demo, 32, 34): `0x2314`–`0x2317`, `0x2350`–`0x2351`, `0x2354`–`0x2355`. `0x2315` says
  "this one's looking good, let's do some turns now"; `0x2351` by ear the words of
  `0x2353`. Also `0x1fa9`–`0x1fab`, `0x22fb`, `0x2301`, `0x2303` and the empty `0x2380`.
- **Three more by ear, without text:**
  - `0x2356`: "Maneuver aborted." Said when a maneuver fails (`0x4d8e4`).
  - `0x2357`: a scream, "aaaaaah". Played at a crash (`0x4fb68`, called at `0x2f550` by
    the code that breaks the airplane into pieces and plays the crash sound, `0x4c8`),
    if the flag at `0x1aa146` is set, probably that a lesson is on. It cuts off what the
    instructor was saying and sets the manager's mode 24, which waits. Once the wreck is
    cleared (`0x2f61f`), mode 1 starts the lesson over.
  - `0x2358`: "Jeez, you kill us flying like that." No code that plays it was found: the
    number is neither a constant in the code nor in a table, unlike the other two. It was
    probably a warning before a crash. The manager still looks for one every frame
    (`0x4f9bc`, called at `0x4db1d`) and drops the answer: 2 if the airplane is under 50 m
    above the ground below it and sinks faster than 5 m/s; else 1 if it is under 20 m above
    the area's highest ground and sinks faster than 1 m/s; else 0. No load is checked.
    `flight_unlimited` says it when the answer would be 2.
- **Their own tables, not decoded yet:** the short calls (`0x226`), the debriefs
  (`0x258`) and the coaching (`0x25c`).

## Lesson scripts: `HD/GENPILE/LESSRES.RES` — mostly known

"Lesson segment data for flite": each of the 35 lessons is a script of up to 64
segments, which the lesson code steps through one at a time. Read by
`fu::LessonLibrary` (`FuLessons.h`); `fu_res lessons DATA [LESSON]` prints them with
the lines they say.

**Layout.** Eight plain resources (type "image", uncompressed), one field each, an i32 per
lesson and segment at (lesson · 64 + segment) · 4, or per lesson:

| id | per | field |
|---|---|---|
| `0x28a` | segment | type (only the low byte is read) |
| `0x28b` | segment | parameter: a line, a speed, an angle, a checkpoint 0–7 |
| `0x28c` | segment | value, 16.16: seconds or degrees |
| `0x28d` | segment | an option some checks read (only the low byte) |
| `0x291` | segment | weight, 16.16, in the score item |
| `0x292` | segment | score item it counts towards, −1 if none |
| `0x28e` | lesson | the altitude to climb to, in metres above the area's highest ground: 500, 100 (level game), 700, 1,000, 1,500 (spins) |
| `0x28f` | lesson | the last segment's index: the lesson ends when it steps past it |

The loader at FLIGHT.EXE `0x55a40` copies them into the lesson object: types at +0x9f
and options at +0x95f, 64 bytes a lesson; values at +0x121f, parameters at +0x351f,
weights at +0x59c3 and score items at +0x7cc3, 256 bytes a lesson; the last index at
+0x58ab, 4 bytes a lesson. The 35 scripts have 947 segments.

**The interpreter** (`0x545e0`): until a time it keeps (`+0x5f`) it waits; otherwise it switches on the type (`jmp [0x54508 + type · 4]`, 54
entries) and the handler moves on by incrementing the segment index when its condition
is met. Known types:

| type | does | uses |
|---|---|---|
| 0, 3 | go on | |
| 1 | go back one | |
| 2 | begin: reset the maneuver's tracking (`0x564f0`); the scored part starts | |
| 4 | climb: go on once 100 m and the lesson's altitude above the area's highest ground (`[0x1aa17c] + 0x13c`, whole metres: 606 in CAT04, 276 in CAT05, as the heightmaps' maxima); until then `0x59b94`, and every 10 s "You need more altitude" | `0x28e` |
| 5, 6 | the level game (lesson 2): play, and its end for 5 s | |
| 8 | fly level for `value` seconds under −`param` mph (lesson 8) | param, value |
| 51 | "Under construction!", for good (lesson 32, which the game never finished) | |
| 7 | fly level for `value` seconds; if not level for 4 s, "Now level out" every 12 s | value |
| 41 | dive to `param` mph ("Okay, dive for your airspeed") | param, option |
| 42–45 | debrief: for 5 s, then the lesson ends | |
| 46 | wait `value` seconds | value |
| 47 | say line `param & 0xff` of the lesson's run (`0x17530`) | param |
| 52, 53 | start and end a demo (lessons 3 and 34, which alternate 46 and 47) | |

The other types check the parts of a maneuver, each with a handler of its own, and are
named here after the lessons that use them: 9–10 loops, 11 and 13–15 rolls, 12 point
rolls (`param` the bank, 90/180/270), 16–17 vertical lines, 20 tail slide, 21–23
hammerheads, 24–26 45° lines (`param` ±45), 27–29 turns, 30–31 snaps, 32–36 spins,
37–38 the vertical roll, 39–40 the rolling turn. Most come as a start and then
checkpoints `param` 0–7, each with its score item and weight. "What the checks measure"
has the tests of all of them, and of 8 (level under a speed). Types 18, 19, 33 and 48–50
have no user in the 35 lessons.

**What the checks watch.** The airplane's state, not the controls, with one exception:
- The roll checkpoints (type 13, `0x593d8`) take the bank angle from the aircraft's
  rotation matrix (`0x5561c`) and a rate (`0x551a0`, probably the roll rate).
- Many maneuver steps call `0x59910`, which compares an angle with a reference kept in
  the lesson object (`+0x0e`); off by more than 60°, the maneuver is aborted (reason 7,
  `0x54dc0`). Not the loop's: there reason 7 is a skipped checkpoint (see "What the
  checks measure").
- When the manager's mode (`+0x1b3f`) is 13, the demo, `0x551a0` reads the recording's
  samples (`0x55180`) instead of the flight model: the same checks run on a recorded
  flight (see "The demonstration" below).
- Only the snap checkpoints (types 30–31, `0x53260`) read a control: the elevator
  `[0x18a19c]`, to flag pushing in an inside snap and pulling in an outside one (by the
  option). Nothing in the lesson code reads the aileron or the rudder.

**The instructor object.** The lesson object (`esi`) points to a manager at `+0x63`: the
lesson number at `+0x190`, the mode at `+0x1b3f`, the run byte at `+0x1b5f`, a pointer
back to the lesson object at `+0xc1b`, and at `+0x1b7a` a method table (`0x4fbd0`).
The checks report through it: `0x54da0` (method +4, `0x4d978`) and `0x54d70` (method
+8, `0x4d928`) take a slot 0–5 and an item, set that slot of a six-slot panel at
`+0x5a5` (`0x2d480`: the item at +0x5d0, whether it is shown at +0x600, when it was set
and how long it has been shown in all at +0x606 and +0x61e), and write the item to a
table at `+0x1223` + slot · 0x100 + step · 4. That table is probably what the debrief
(`0x258`) and the score read. `research/dosbox_map.py --lesson` reads all of this from a
memory dump.

The items are text objects, 41 a slot (`0x2dc28` draws them; pointers at the panel +
0x100 + slot · 0xa4 + item · 4), each starting with its string (u16 line, u16 table)
and holding a pointer to the text at +0x18. The game builds them in code
(`0x2d1xx`–`0x2d3xx`), all from `0x226`, so an item is not a line number. From two
dumps of the loop lesson (in DOSBox, Decathlon):
- slot 0, the phase: 4 → #5 "level", 12 → #0xe "looping...", 17 → #0x12 "need more
  altitude", 26 → #0x1d "dive for airspeed", 36 → #0x31 "begin pull", … (36 items);
- slot 2 the stick (8 → #0x35 "push forward more", 9 → #0x36 "pull back more"), slot 3
  turning and rudder, slot 4 airspeed (#0x26–0x2d), slot 5 throttle and turning; slot 1
  had nothing.
- The whole table of items and their lines, the same in three dumps (snap roll, spin,
  rudder turn), is `fuinstructor::panelLine()`; items 38 (and 20 in slot 0) hold text the
  game makes itself.
- What the loop's steps reported, with the error at the top of the loop: climb 17, dive
  26, fly level 4, the pull (type 9) 36, the checkpoints (type 10) 12, the debrief 8
  ("maneuver done"). Slots 1–5 had no items: the errors go into the slots' values,
  which the penalties are made of (below).

**The arrow and the stick symbols** (`fu/FuLessonArrow.h`;
`research/oracle/arrowtest` compares the arrow with the game's drawing). Both show the
errors of slots 1–3, in whole degrees, as the check left them; preference `0x19` has a
part in both, and lessons 3 and 34 don't have them.
- Every frame the main loop (`0x6037c`) copies the errors to the panel's `+0x65a` (slot
  1), `+0x65e` (slot 2) and `+0x662` (slot 3, negated) (`0x2dbf0`) and turns the arrow by
  them (`0x1be20`), if the panel's `+0x666` is 3 or 4. It is 4, but 0 in the level game
  (`0x553c4`), which has other errors in the slots.
- The arrow is an object (`[0x138c78]`, its state at `0x156bf4`). `0x1bbe0` puts it 6 m
  before the aircraft's reference point and `[0x19d784]` texels above it, set with the
  aircraft (`0x42cc0`): 0.35, 0.65, 0.43, 0.5 and 0.5 for aircraft 0–4, so 1.05 to
  1.95 m. In the dumps the eye is 1 m above that point. The arrow has the aircraft's
  attitude, turned (`0x9c744`, order 3) by slot 1 about the aft axis, then slot 3 about
  the up axis, then minus slot 2 about the right one: it points where the nose should
  go and rolls the way to roll.
- Its shape (`0x1b8f8` → `0x1b0c4`, the points from `0x1afb4`), in metres: 1.56 long; a
  head 1.5 wide and 0.5 thick, 0.625 long; a shaft that is a prism with the ridge on top,
  0.5 wide. It turns about the middle of the shaft's back end but is drawn 0.25 to the
  right of it, as one coordinate starts at 0.25 where 0 would be the middle.
- Its colours are shades of the palette's ramps: red on the right and green on the left
  (the head's back +3, its slanted edges +4, the shaft's sides +5), blue for the shaft's
  end (+3), the head's top and bottom and the shaft's underside (+5). So straight from
  behind it is a blue triangle between green and red. With `oldarrow` in the config file
  it is drawn in lines (`[0x138c68]`), the wireframe arrow of the hoop courses.
- The symbols (`0x2d550`) show for errors over 7: slot 2 over is a push (at the top, in the
  middle), under a pull (at the bottom); slot 1 over the stick to the left, under to
  the right (a third down, at the sides); slot 3 over the left pedal, under the right
  one (two thirds down). At the top and bottom a symbol starts at the middle and isn't
  centred on it.
- Their pictures are resource `0x48f`, 24 bitmaps: pull, left, right, left pedal, right
  pedal, push, in four sizes for the screen's (`[0x13a7fc]`; 2 at 640 × 480). A picture is a
  bitmap header (16 bytes), a rectangle (8) and the offset of its palette in the resource
  (u32), then the pixels, 0 transparent. The first picture's palette (u16 first index,
  u16 count, RGB) is used for all. The file is `SCRNRES.RES`, by its size: in the dumps
  the resource comes from more than 25 MB into its file.

**The flight path's view** (`fu/FuFlightTrail.h`), the black box at the left of the
screen. An object at `[0x1aa178]` (made at `0x61b8a` by `0x849a4`); the main loop
(`0x63861`) calls `0x85d24` with it every frame, which adds to the trail and draws it, if
the screen shown has the box (its virtual function, `0x26238`).
- The trail is a ring of 150 crumbs (`0x84428`): every fourth frame, how far the airplane
  moved since the last one, and a flag. The flag is set if all six errors of the panel
  (`+0x642`) are within ±8 (`0x2e114`). `0x8447c` adds the moves up from the airplane
  backwards. The lesson interpreter clears it (`0x85d04`) when a try starts (`0x54762`).
- A crumb is green (ramp `0xd`) with the flag, else red (ramp 3), and so is one at the
  airplane, with the flag of now (`0x84650`). Each is shared out over 2 × 2 pixels, at full
  brightness from half a share up (`0x84168`; the shades at `0x1afdaa`).
- The airplane (`0x846e4`) is five green lines (`0x1afe5a`): the body, two wings, the fin
  and the tailplane on top of it; three times the size (`0x1afe4a`), 1.5 m aft, with the
  airplane's attitude.
- White lines are the floor and the ceiling of a cube along the world's axes (`0x85ab4`).
  Its edge is 100 m, 300 in a lesson. Its middle is half an edge from the airplane,
  towards the newest crumb further away than an edge, else the oldest one.
- The camera (`0x85178`) circles the cube's middle, level with it, by 1 radian a second
  (6.3 s a turn), anticlockwise from above. The picture is 118 × 200 pixels, 90° high, and
  the camera 1.8 times as far away as where an edge would fill its width: 458 m.

**What the checks measure** (decoded from the loop, two-point roll,
hammerhead, spin, 45° climbing roll, snap and rudder turn lessons, and
the rest from the code alone;
`fuinstructor/Fu1995Checks.h` is the port, which `research/oracle/checktest` compares with
the game frame by frame, through every lesson that uses these steps).
- The samples: the manager keeps the aircraft's recent states in a history at `+0x1d4`,
  0x68-byte records filled by `0x11d80`: the length of the frame, the position (`+0x10`), the velocity
  (`+0x1c`) and the acceleration (`+0x58`) from the flight model's body, and the attitude
  matrix transposed (`+0x28`: the aft, right and up axes). The main loop (`0x6037c`)
  feeds them each frame through `0x51ce8` (the position, the matrix and the frame's
  length), which also copies the airspeed in mph (`+0x58c`, the flight
  model's m/s at `[0x1ac615]` × 2.232), the height in feet (`+0x590`) and the load in g
  (`+0x594`). Besides these, the lesson code reads only the flight model's roll rate
  (`0x551a0` → `0x387c4`: −2 (q₀q₁′ + q₃q₂′ − q₂q₃′ − q₁q₀′) from the body's
  quaternion).
- Tracking (`0x56344`, every frame before the step's handler), in whole degrees rounded
  down: the bank `+0x0a` (atan2 of the up and right axes' heights, less 90°), the flight
  path's climb `+0x0e` (atan2 of the vertical speed and the horizontal, from the fix
  library's vector length `0x93788`), the angle round a loop `+0x12` (atan2 of the
  nose's and the top's heights) and the track off the reference `+0x16`. The begin step
  (`0x564f0`) sets the reference track `+0x1a` and altitude `+0x1e`.
- Errors: a check writes signed errors into the panel's slots 1–3 (the panel's `+0x642` +
  slot · 4, the manager's `+0xbeb`, `+0xbef`, `+0xbf3`; `0x544dc`).
- Reports: a check also shows an item in a slot (`0x54d70`, `0x54da0` → `0x4d928`,
  `0x4d978` → `0x2d480`: the panel's `+0x5d0` + slot · 4) and the step's record keeps
  it (the manager's `+0x1223` + slot · 0x100 + step · 4, −1 from the lesson's start,
  `0x4d607`). Slot 0 says what is checked: 4 level (3 when not), 17 the climb, 26 the
  dive, 36 the pull (37 pushing), 12 the loop, 9 starting a roll, 11 rolling, 14
  inverted (13 when not), 5 on a knife edge (6 when not). Slot 5 shows 13 when a roll
  goes the wrong way.
- The interpreter (`0x545e0`) clears the panel at the start of every frame (`0x2deac`:
  no items, slots 1–5 zero), sets the references while on step 0 (`0x564f0`, below),
  tracks, then runs the step. (The manager's frame, `0x4da98`, has tracked and run the
  level test before it, `0x4db00` and `0x4db0b`. The panel is cleared after that, but the
  step's record keeps the level test's item, 3 or 4, for good if the step ends before it
  reports anything itself.) When the step changed, it enters the new one (`0x54de8`:
  the entry angles, the clock, the panel cleared, the penalties' count; also after an
  abort, step `0x40`) and calls itself for it, so a frame runs steps until one waits.
  (It skips the frame while the clock is before `+0x5f`, set to the clock when the
  lesson starts, `0x543f4`.) Its flag argument is set only by the demo's mode
  (`0x544ec`, from `0x4ee28`): then the debriefs are skipped.
- The steps that go on by themselves: 0 and 3 at once, 1 back one step, 2 (begin) after
  setting the references (`0x564f0`: the reference track `+0x1a` from the velocity's
  bearing, the altitude `+0x1e` in whole metres, the loop's curvature `+0x53` and the
  roll's rate `+0x5b` cleared), 46 (wait) after `value` seconds (`0x5432c`), 47 (say,
  `0x17530`) once it has spoken, without waiting for the speech, at most once per step
  (`+0x4` keeps the step that last spoke), skipping a demo-only line outside the demo,
  52 (start a demo) at once.
- The debriefs (42–44 `0x54947`, 45 `0x5497d`): for 5 s the exit check (`0x58368`; 45:
  `0x530e0`), then on. The check is the level test with slot 0 showing 8, and the grade
  (`0x4f2a8`; 45: `0x4f09c`, the heading alone) run every frame: it takes the altitude
  off the entry (z less `+0x1e`, whole metres) and the track off the reference less
  `param` (wrapped to ±180) into the manager's `+0x1b5b` and `+0x1b4b` on the first
  frame only (they are −9999 until then, from `0x4d679`), and puts its lines of text in
  slots 2, 3 and 1 (45: 3 and 1), item 38 (the manager's method +0xC, `0x4d9f4`).
- Remarks: a few checks have the instructor speak up (`0x18aa8`: one of three clips at
  random), at most every so often since the last (`+0x3f`, cleared on entering a step),
  unless the voice is busy (`0x1c254`, `[0x156d4c]`) or a demo is playing (the
  recorder's state, `[[0x1aa180] + 0x23]`, is 1).
- Penalties (`0x4d6a4`, every frame after the script): each of the current step's three
  tables keeps the mean of |error| over the step's frames (the count at `+0x1b23`, reset
  on entering a step): `+0x1823` from slot 2, `+0x1923` from slot 1, `+0x1a23` from slot
  3. Errors of 3 or less count as 0. So the penalties depend on the frame rate only
  through the mean.
- The level test (`0x56294`; fly level waits for it): the climb off level (`0x59b94`),
  within ±45, split by the bank with the game's sine table, cos into slot 2 and −sin into
  slot 3, both doubled; the bank into slot 1 (`0x58940`). Level while both are within
  the tolerance (the manager's `+0x1b33`, 8). Shows 4 when level, else 3.
- Fly level (type 7, `0x58b20`): the level test; level for longer than `value` seconds
  (timed from when it became level), the step goes on. Not level for 4 s, a remark
  (clips `0x239a`, every 12 s), and with `value` under 0.5 the step goes on anyway.
- The climb (type 4, `0x55018`): the level test, then a 20° climb (slots 2 and 3) while
  the height is below both 100 m and the lesson's altitude (`+0x581f` + lesson · 4; 500
  in every lesson) above the area's highest ground (`[[0x1aa17c] + 0x13c]`); above both
  the step goes on. From 2 s in, a remark (clips `0x239e`, every 10 s).
- The dive for speed (type 41, `0x569b0`): the bank off 0 (option 1: 180) into slot 1, a
  30° dive into slots 2 and 3, until the airspeed is past `param` mph. With the flight
  path still up 2 s in, a remark (clips `0x23a2`, every 5 s).
- Staying in the plane (`0x58420`; loops): near level the bank, near vertical the up
  axis's bearing against the reference track + `value` (180 in the loop), blended by
  ||pitch| − 90| / 90; into slot 1. Over 90 the maneuver aborts (reason 3).
- The start of the pull (type 9, `0x57e60`): the plane check, until the pitch has moved
  twice the tolerance from where the step began; that pitch is the loop's start
  (`+0x9b`), and the reference curvature (`+0x53`) is cleared.
- A loop checkpoint (type 10, `0x57f60`): the plane check, and the roundness into slot 2.
  With v the speed along the nose and a the acceleration along the up axis, ⌈3 (a −
  v² κ)⌉ within ±45, where κ is the reference curvature: the a / v² flown once the loop
  is a radian past its start, and at least 1/200 m in lessons below 16. Checkpoint k
  passes when the loop's angle is past (k + 1) · 45° less twice the tolerance (1.5 times
  that at checkpoint 3; on the x87, with π as 3.14159, truncated). Past the next one as
  well, the maneuver aborts (reason 7: a checkpoint was skipped).
- In a roll the climb is checked within 60° (`0x59910`: beyond, reason 7).
- The start of a roll (type 11, `0x58c1c` → `0x58ee8`): the bank it started from
  (`+0x8f`); the reference rate (`+0x5b`) is the current one until the bank is three
  tolerances round at over 0.2 rad/s. Then the step goes on, keeping the rate × 512
  (`+0x27`, `+0x47`) and the start bank (`+0x97`).
- A roll's checkpoint (type 13, `0x59120` → `0x593d8`): from 65° past the start, the
  rate then is the reference, and slot 1 gets (1 − rate / reference) × 16 within ±45.
  Checkpoint k passes at (k + 1) · 45° of bank less the tolerance (x87, π 3.14159);
  skipping one or two is allowed. Rolling the wrong way faster than 0.05 rad/s shows the
  warning.
- The point of a point roll (type 12, `0x5903c`): as the start, from the bank the step
  began with. Rolling back past the tolerance shows the warning; past 90°, reason 7.
- Holding inverted (type 15, `0x525dc`) or on a knife edge (type 14, `0x52718`, top
  rudder: the side nearer the bank, the climb within 1.5 tolerances): held for longer
  than `value` seconds, the step goes on. With `value` under 0.6, off by more than 3
  tolerances gives points (15 inverted, 10 knife edge, into all three tables at the
  step, `0x55f2c`) and goes on; else inverted, the wings past 90° abort (reason 3), and
  on a knife edge off by more than 9 tolerances (reason 7). An inverted hold of under a
  second that aborts adds 40 points and goes on to the next step.
- A line at an angle (type 24, `0x52880`): the nose's angle round the loop off `param`
  (option 1, inverted: 180 − `param`) into slot 2, and the bank off 0 (180) into slot 1,
  each within 1.5 tolerances, so 12°. It is the nose that counts, not the flight path,
  except with the bank between 45 and 135°, where it is the path (`0x59b20`). On once
  held for longer than `value` seconds; with `value` 0.5 or less, being more than 3 of
  those off goes on too. Off by over 60° aborts (reason 0), a bank off by over 90 too
  (reason 3). Shows 30 on the line, 29 off it.
- Rolls on a line: the start (25, `0x59174`) and the checkpoints (26, `0x591b0`) are types
  11 and 13 with the climb held at an angle other than 0 (`param` for 25, `value` for
  26, whose `param` is the checkpoint).
- Vertical lines: the nose off straight up or down into slot 2, the wings (the right
  axis's angle to the horizon) into slot 3, and the bearing of the aircraft's top
  against the reference track + `param` into slot 1 (721: not judged). Up (16,
  `0x56674`) and down (17, `0x56818`) last `value` seconds from the start of the step,
  vertical or not. Sinking on the way up aborts, and so does climbing on the way down
  (reason 7), or being more than 60° off straight down (reason 0). Up shows 18 when
  vertical and 28 when not, down 19.
- The hammerhead. Up the line (22, `0x52da4`) is type 16 until the **climb rate** is under
  `param` m/s (20), with `value` the facing. The pivot (21, `0x52df4`) judges, by the
  nose's angle from straight down: over 135° the nose off straight up and the facing,
  between 135 and 45° the bank off the nearer knife edge (off by over 90: reason 3),
  under 45° the nose off straight down and the facing. On once it is under 60° at more
  than `param` mph. Down the line (23, `0x529c8`), the wings and the facing only, until
  faster than `param` mph (150). They show 28 or 18, 32 and 19 in slot 0.
- Spins take two measures: the angle between the nose and the flight path (`0x82e8c`),
  over 22° (inverted 20) being stalled, and the roll rate, over 0.14 rad/s being
  spinning.
  - Slowing to the stall (32, `0x536dc`): the level test (option 1: the bank off 180 and
    the climb), until stalled at under 80 mph (90).
  - The entry (34, `0x53798`): until stalled and spinning; the roll rate then gives the
    spin's direction. It also means to ask that the track has turned two tolerances
    since the step began, but reads the present bearing from a vector on the stack
    that it never sets (`0x5383e`). What lies there are the interpreter's registers: the
    lesson's start time (`+0x5f`) and the step's index. As a bearing that is due east
    (due north if the time is 0 or its square overflows). **So a spin entered on a
    track within 16° of due east never counts as started**, and the lesson stays on
    that step. The port does the same.
  - The checkpoints (35, `0x53990`): checkpoint k at (k + 1) · 45° of turn less the
    tolerance, by the bearing of the nose and the top together, from the reference
    track; skipping one or two is allowed. They write no errors, so **a spin's
    checkpoints cost no points**. Out of the spin for over 1 s aborts (reason 7),
    except at the last, which then just goes on.
  - The stop (36, `0x54108`): the facing into slot 1, until the nose turns at under
    0.14 rad/s (or it is within 20° of the path) and is within 60° of straight down.
    Sinking at under 10 m/s aborts (reason 7). The turn rate is the mean over the
    history's samples without the largest and smallest step (`0x65ec8`). Another slip:
    the 22 or 20° is picked by the option table's address, not the option, so it is
    always 20.
- Snap rolls:
  - The start (30, `0x53138`) judges nothing. It asks for stick and rudder in slots 2 and 3
    (9, or 8 for an outside snap, and 19), and goes on once the bank is three tolerances
    from where the step began at over 0.5 rad/s.
  - The checkpoints (31, `0x53260`) judge **only whether the wing is stalled**: the angle
    between the nose and the flight path over 22° (outside, 20°). Short of that, twice
    the shortfall goes into slots 2 and 3, and item 19 (rudder) shows in slot 3. Inside,
    another slip in the game: it takes −22 − angle where angle − 22 is meant, so the error
    is −44 with no angle at all and −86 just before the stall. Outside it is right.
    Stalled, the elevator (`[0x18a19c]`) pushed in an inside snap or pulled in an outside
    one shows 11 or 10 in slot 2, which has no text for them. The climb is checked
    against `value` for the abort alone (off by over 60°, reason 7). Rolling the wrong
    way shows 13 in slot 5.
  - Checkpoint k passes as a roll's does, by the whole-degree bank, an outside snap's
    counted from inverted. Skipping one or two is allowed, and from checkpoint 5 on, being
    round past 360° ends the snap.
- Turns. The turn rate is the one the stop of a spin uses (`0x65ec8`), and a bank of 721
  isn't judged:
  - Rolling into the turn (27, `0x589c0`): the climb, and the bank off `param` in the
    direction of the roll into slot 1. It is meant to wait until that bank is held for
    two frames, but keeps the check's result, 0 when within the tolerance, as "level". So
    it goes on after two frames **off** the bank.
  - The start (28, `0x521b0`): the climb and the bank off `param` to the side it is on (0,
    a flat turn by the rudder, in the rudder turn lesson). On once the track is two
    tolerances off the reference and still turning away at over 0.05 rad/s. If the
    turn goes against the roll that led into it, 40 shows in slot 3 instead.
  - The checkpoints (29, `0x523a8`): the same checks, with the bank in `value`. Checkpoint k
    passes at (k + 1) · 45° of turn less the tolerance, and none can be skipped. Turning
    back shows 40.
- The tail slide (type 20, `0x52ac8`), by the nose's angle from straight down: over 135°
  and under 45° the wings and the facing (`value`) as on a vertical line, between them the
  bank off level or off inverted, the nearer. On once under 45° and sinking faster than
  `param` m/s (50). It shows 35. The nose's angle on the line costs nothing, and neither
  does which way the airplane falls.
- A roll on a vertical line, by the bearing of the aircraft's top: the start (37,
  `0x591d8`) is type 16's checks and type 11's start; the checkpoints (38, `0x59300`) are a
  roll's on a line at 90° (type 26), counted from the bearing at the start.
- The rolling turn: the start (39, `0x58c5c`) and the checkpoints (40, `0x58d5c`) are a turn's
  (28, 29) at any bank, then slot 1 gets the bank off **four times the turn so far**: a
  whole roll in 90° of turn, rolling the way it turns. The start takes whole
  degrees of turn, the checkpoints fractions.
- Level under a speed (type 8, `0x57d64`): fly level, held only while the airspeed is no more
  than 1.5 tolerances over −`param` mph (130 in lesson 8). Too fast shows 6, 5 or 4 in
  slot 4 by how much. A positive `param` would be a least speed (`0x56218`: 3, 2, 1).
- The level game:
  - Type 5 (`0x5f930`) draws three targets with the C library's `rand()` (its state at
    `0x13b860`): the heading, 1–359° left of the reference track (`+0x22`), the airspeed, 100–149 mph
    (`+0x33`), and the altitude, 1,001–1,999 ft over the area's highest ground (`+0x2f`).
    Slots 3, 4 and 2 get the errors and lines of text (item 38). With all three held,
    within 10°, 19 mph and 99 ft, it counts down in slot 0, and after 9 s goes on.
    A pick below 100 mph or at exactly 1,000 ft is picked again on the next frame.
  - The texts are from `0x25c`: #4/#5 how far to turn right/left, #6/#7 to rise/descend,
    #8/#9 to speed up/slow down, #1 and #2 for a heading and an altitude met to the
    unit ("PERFECT airspeed" is in the code, `0x131a8c`). Within its range a line goes
    through #14 ("%s-Good!") and `0x54d88`, else through `0x54db0`: the slot's flag at
    the panel's `+0x600`, by which `0x2dc28` draws it in colour 23 (blue) or 3 (red).
    Slot 0 is red always: "establish level", or the countdown (#0).
  - The first frame also writes #10, #11 and #12 ("Targets:", mph, feet) to the notepad
    (`0x698b0`, object `[0x19e018]`), once: it has the airspeed and the altitude, not the
    heading, and stays until something else is written there. As it is written before a
    second pick, the game's note is wrong when the first airspeed was under 100;
    `flight_unlimited` waits for the final one, and adds the heading as the compass
    shows it unless its fixes are switched off (`level-game-heading` in `src/fixes`).
  - Its end (6, `0x60180`) sets the score to 100, whatever it took, and shows #15.
- After an abort (step `0x40`) those points and the penalties' mean go past the tables:
  each table's step 64 is the next table's step 0, the last one's is the count.
- After an abort the lesson starts over at its first step ("Between two tries", below).
- With the nose within about a degree of vertical, the bank's atan2 hands its arcsine an
  argument beyond its tables (below −1 or past 2.25), and the game reads the code that
  follows the tables. Those frames can't be reproduced without the game's code.

**Between two tries.** The airplane is never moved, and the lesson never stops: once a try
is over the manager (`0x4da98`; its modes are explained under "The demonstration") goes
through a few modes and starts the script again from step 0, wherever the airplane is.
- **Failed.** A check aborts through `0x54dc0`, which sets step `0x40`, keeps the reason
  and calls the manager's method + 0x14 (`0x4d8dc`): the speech is cut off, clip `0x2356`
  ("Maneuver aborted.") is played and mode 7 begins. Mode 7 (`0x4dd3c`) shows line 0 of
  `0x22b` for 2 s, then sets the errors to 999 and the score to 0.
- **Finished.** Mode 6, then 5 (`0x4ef0c`): the debrief's comment for 2 s; then 2, and 17
  (`0x183f8`: "go on to the next lesson", clip `0x2353`) if the scores are good enough.
- **Both** go on to 16 (`0x4eb60`): with three or more graded tries since the last time
  and the last score under 60, the instructor offers the demo again (clip `0x2352`), or
  not, partly at random. Failed tries don't count as graded.
- **21** (`0x1822c`): a tip, one of the run tables `0x13830c`/`0x138884` … (above). How many
  there are is a byte at `0x1380fc` + 3 · lesson + run (0–5). With fewer than 4 it is
  silent at times: when `rand() % 4` is not below their number. It waits for the speech and
  1 s more (`0x18878`).
- **1** (`0x17b0c`) resets the script and the penalties, and **3** flies.
- **Too low.** In every mode but the demo's (10–15) and 24, and in every lesson but 3,
  sinking under 100 m above the area's highest ground (whole metres) goes to mode 25
  (`0x4e34f`). It shows item 0x11 in slot 0 until the airplane is 110 m above it; then
  mode 1, so the lesson starts over.

**The demonstration.** The manager runs a state machine on its mode (`+0x1b3f`, 27
states, `jmp [0x4da2c + mode · 4]` at `0x4e3b5`; set by `0x4f728`). Mode 3 is the
student flying. The demo goes 11 → 12 → 13:
- 11 (`0x4e0fe`) goes on to 12.
- 12 (`0x4e121`) lifts the airplane to the lesson's altitude (`0x28e`) + 100 m above the
  area's highest ground if it is lower.
- 13 (`0x4e1c1` → `0x4edc0`) loads `DEMO.<lesson>` into the recorder (`[0x1aa180]`,
  `0x77cb0`; lesson 3 also `0x77e1c`) and restarts the script at step 0. The same steps
  and checks run against the recording (`0x551a0` reads its samples in mode 13), the
  recorder's state is 1, so the "say" steps speak the demo's run d, and the lines with
  bit 16 are spoken.

What enters mode 11:
- **The first time in a lesson** (`0x18138`): when the run byte (`+0x1b5f`) is still
  0xff (no score in the logbook for it), the lesson has a demo line (`0x13876c`, the
  narration's line 0 from `0x1384b0`) and the flag at `0x138ef0` is clear, the
  instructor says that line and, once it is over, takes the controls; the run byte
  becomes 0, so the student then hears run a.
- **On request** (`0x4fadf`; from mode 12 the same handler goes back to mode 1).
- **Script type 52** (`0x54699`), in lessons 3 and 34, which are only a demo.

LESSRES.RES has no other marker: a lesson has a demo if it has that line and a
`DEMO.nn`.

**Following a demo** (`fuinstructor::Fu1995Analyzer`, see [INSTRUCTOR.md](INSTRUCTOR.md);
the viewer does it while replaying `DEMO.nn`). The script runs every frame on the replay,
with the checks above. The climb passes at once (the game lifts the airplane first) and
the "say" steps don't wait for the speech. Dumps at the step changes (breakpoint
`0x546a8`) of five demos, their times found by matching the replay's speed and climb to
the recording, are what `tests/test_formats.cpp` checks this against. Before the checks
were decoded, rules fitted to those dumps followed the loop's and slow roll's demos within
0.07 s of the game, and the hammerhead's and half Cuban's within 0.3 s. The last two now
run on the ported checks as well, and keep the game's times.

The demo is not graded. A dump after the slow roll's demo (lesson 9) had the script run
to its end, every step's panel report in place (start roll, rolling..., level), but the
three penalty tables empty and the grade unset (−1, −9999): in mode 13 the script only
drives the narration and the panel.

**The grade** (`0x4f2a8`, with `0x4f750`; `fu::gradeLesson`). The checks record up to
three penalties a step, 16.16, in the manager's tables at `+0x1823`, `+0x1923` and
`+0x1a23` (step · 4). At the debrief:
1. Each step before the debrief (0 … `0x28f` − 1) counts with its weight (`0x291`,
   which the steps without a score item have too: 1.0 in the loop, mostly 0 in the
   split-S): its penalty is the three summed × the weight. D is their sum over the sum of the weights; each score item (`0x292`) gets its
   steps' share the same way.
2. The maneuver: max(0, 100 − 3 D − `[+0xc1f]`).
3. The exit, against the entry (`0x58368` compares the altitude with the lesson
   object's `+0x1e` and takes the heading from `+0x16`; the differences land at
   `+0x1b4b`, degrees, positive left, and `+0x1b5b`, metres):
   100 − 2 · min(|heading|, 25) − min(|altitude|, 250) / 5, the altitude in whole metres
   divided as an integer (46 m costs 9 points, not 9.2). Debrief type 45 (`0x530e0`
   → `0x4f09c`; the split-S, for one) judges the heading alone, 100 − 4 · min(|heading|,
   25), and leaves the altitude unset (−9999); there the exit's debrief can only be the
   heading's.
4. The score (`+0x1b4f`): ¾ of the maneuver + ¼ of the exit, rounded down; shown divided
   by 10 ("Score 4.0", `0x25d` #2).

   All of it in 16.16 (`imul`/`shrd` products, `idiv` quotients truncated toward zero),
   which `gradeLesson` follows: on 62,000 random grades the game's routines
   (`research/oracle/gradetest`) and the port agree on every score, debrief and penalty.
   With exact arithmetic instead, 9% of the scores came out one lower.
5. The debrief (`+0x1b53`): the score item that lost the most (the later of equals; its
   share at `+0x1b57`), whose line is `0x258` from the lesson's first (the table at
   `0x139734`) + the item. If the exit lost more than the maneuver (25 − ¼ exit >
   75 − ¾ maneuver), it is 101, "Your altitude change caused you to lose points." (#1), if
   the altitude cost more than the heading, else 100, "Your final heading was off…" (#0).
6. The exit lines, from `0x25c`: "PERFECT heading!"/"PERFECT altitude!" (#1, #2),
   "Altitude high/low by %d ft" (#0x10, #0x11; metres × 3.28), "Heading left/right by %d"
   (#0x12, #0x13).

Checked with a loop flown in DOSBox: penalties at nine steps (the checkpoints near the
45 cap), 515 m low and 1° left gave 100 − 3 · 20.47 = 38.6 for the maneuver, 48 for the
exit, score 40 ("4.0"), and item 5, the last two checkpoints: "The final quarter of the
loop had some problems." (0x258 #0x16 + 5). A second loop, 39 m low and 2° right, gave
63 ("6.3"; "Altitude low by 127 ft", "Heading right by 2") and item 4, the third
quarter; there the climb and the dive steps, which have no score item, had penalties
too and counted with weight 1. A split-S (type 45), 9° left: weights 22, D 11.58, the
maneuver 65.25, the exit 100 − 36 = 64, score 64 ("6.4"), and item 0: "You lost a lot
of points rolling to inverted." (#0x22 + 0).

**What type 47 says.** The low byte of `param` is n, the line in one of three runs of the
lesson, from the tables at `0x138168`/`0x1387b2` (a), `0x1381f4`/`0x1387f8` (b) and
`0x138280`/`0x13883e` (d): clip + n speaks line + n. The game picks d when the object at
`[0x1aa180]` is in state 1 (`[+0x23]`), which is when the instructor flies the demo;
otherwise a or b by a byte it derives from the logbook's scores for the lesson (65 and
80 are the thresholds). Lessons 3 and 34 only have d, from the code (see above). With
bit 16 set the line is only said in d; bit 18 calls `0x1c1f8` first. In the level
lesson, for example, the demo says "Level flight is the most basic maneuver…" and "Now
use your fingertips…", the student hears "OK, now just keep the plane level for a
while." (a) or "Begin level flight." (b).

## Lesson briefings: `CDROM/xxxPILE/GRSCHOOL.RES` — known

"Ground school" (FLIGHT.EXE: "Not enough memory for ground school movie."): the
whiteboard the game shows before a lesson loads. One file a language (`ENGPILE`,
`FRNPILE`, `GERPILE`), read by `fu::BriefingLibrary` (`FuBriefing.h`), which
decodes the movies with `decodeMovie` (`FuMovie.h`); the viewer's *Briefings* tab shows them, `fu_res briefing` writes them
as PNGs.

| id | type | |
|---|---|---|
| `0x640` + lesson | movie | the briefing: a `MOVI` (see the instructor's voice above) with a picture, 640 × 480, 8 bits, no sound |
| `0x663` + lesson | — | u16s: the frames that start a second board, then `0x20`. Only the two-point roll (5), the spin (14) and the square loop (25) have one, reached by a "Click here to go on" on the first |
| `0x686` | compound, 35 rects | a lesson: where that link is on the board (x0, y0, x1, y1; lesson 5: 173, 372, 302, 396); (7, 2, 8, 3) for the lessons without |

The whiteboard isn't a resource of its own: each movie's first frame is the whole
picture (the wooden wall, the board with the lesson's title and introduction, the FBO
and FLY signs), and every further frame draws one step on top: a sketch of the
airplane at that point of the maneuver and its numbered text. The FLY sign is at
x 343–402, y 434–456 (FBO: x 238–297), measured on lesson 1's board. The English movies have
1 to 12 frames (234 in all), 1.714 s apart (the header's frame rate, `0x14`, is
0.583/s); the French and German ones mostly have a single frame with the whole
translated board (48 and 47 frames).

**The movie.** As above, with a picture: the header has the frame rate at `0x14`
(16.16), the size at `0x18` (640, 480), the depth at `0x1c` (8) and a palette flag at
`0x1e`; the palette, 256 × RGB, is at `0x100`. Chunk types: 1 video (flags `0xf`: the
"4x4" codec), 2 sound, 4 palette, 5 table (flags 0: the colour set; 1: the token
table), 0 the end. A briefing is a colour set, a token table and then its frames.

**The 4x4 codec** (FLIGHT.EXE `0xd517c`; System Shock's cutscenes use it too). The
picture is drawn in 4 × 4 tiles, left to right, top to bottom, on top of the frame
before.
- *Token table* (`0xd49f4` reads from it): 24-bit tokens, stored as runs (a u32 size
  in bytes, then dwords of a token and, in the top byte, how often it comes). A token
  has a parameter (bits 0–16), a type (17–19) and the length of its code in bits
  (20–23). The first 4,096 are looked up by the stream's next 12 bits; a length of 0
  means: take those 12 bits and look on in the 16 tokens at the parameter by the next
  4 (`0xd495c`).
- *A frame:* a u16 offset to its masks, then the token stream, read from each byte's
  top bit down. A row's 160 tokens are read first, then drawn (`0xd4c6c`), taking
  each tile's mask from the mask stream.

| type | tile | mask |
|---|---|---|
| 0 | solid: the parameter's two bytes alternate across it (they are equal) | none |
| 1 | two colours, the parameter's bytes | u16, 1 bit a pixel |
| 2 | four colours, at the parameter in the colour set | u32, 2 bits |
| 3 | eight colours, likewise | 6 bytes, 3 bits |
| 4 | sixteen colours, likewise | 8 bytes, 4 bits |
| 5 | skip: this tile and as many more as the stream's next 5 bits say stay as they were; 31 means the rest of the row | none |
| 6 | repeat: the token before again, with a mask of its own | as that one |

  A mask holds the 16 pixels' colour indices, the first pixel in the lowest bits, row
  by row. When a tile's first colour is 0, index 0 is see-through: those pixels stay
  as they were, which is how a step's sketch is laid over the board.

## Selection screens: `PANEL4.RES` — mostly known

The screens to pick a lesson, an aircraft or an area from (not in `LAYRES.RES`, despite its
name). The file is the third that the game opens (`0x1015c`), which is the number these
resources have in the memory dumps. FLIGHT.EXE calls one a layout
(loaded at `0x574a0`). It is six or seven resources in a row, counted from its id:

| Resource | Holds |
|---|---|
| +0 | the picture, 640 × 480 with its palette, as in `SCRNRES.RES`; on the maps in runs |
| +1 | compound: a picture a button, as it looks normally |
| +2 | compound: the same, pressed (`0x816d4`) |
| +3 | compound: a rectangle a button, i16 left, top, right, bottom first; the picture goes to its top left |
| +4 | the screen's rectangle |
| +5 | four bytes a button: what it does |
| +6 | maps only, compound: the button of the area that is picked already, a bullseye (`0x57124`) |

What a button does (`0x56d08`):

| Bytes | Meaning |
|---|---|
| 0, … | leave: back to the FBO |
| 1, id (u16) | go to that layout |
| 2, 0, area, flags | pick an area |
| 2, 1, lesson, flags | pick a lesson; its briefing comes first unless flag 2 is set |
| 2, 2, –, flags | fly the aircraft that shows: flag 2 at once, 4 from the runway, 8 from the taxiway |
| 3, … | nothing: what is picked already |
| `0xff`, 1, n | another aircraft (`0x73230`): the next, or the previous if n is 0 |

| Id | Layout |
|---|---|
| `0x438` + 6 × group | the boards with the lessons, 8 of them (`0x57744`); how the last, `0x462`, is reached is not known yet. `0x468` has the marks for the lessons, see below |
| `0x469`, `0x470` | the maps: America, and Europe with area 5, and 9 in the Windows 95 edition (by area at `0x139902`, `0x577a0`) |
| `0x47e` + aircraft | the magazine's pages; only pictures. Their buttons are `0x484`–`0x488`, that is +1 to +5 of `0x483` |
| `0x477`, `0x489`, `0x490`, `0x499`, `0x4a2` | others, not looked at |

The marks (compound `0x468`: 0 nothing, 1 a black tick, 2 a gold star) are drawn from a
button's top right corner outwards (`0x5727d`). The addresses here are of the 1996 DOS pressing.
Which one comes from the lesson's score in the logbook (`0x17948`, the table at `0x13a211`):
nothing without one, the star from 80, and the tick below that. 65 has a state of its own, but
the same tick.

What is written down as the score (`0x177a8`, at the end of the flight, if it is higher than what
is there):

- The average of the last three tries, or of fewer if there weren't more (`0x18624`).
- Three tries and an average of 80, with 80 or more in the last one, are the second level; two
  and 65 the first. Without the level, 80 and more is written down as 79, and 65 and more as 64.
  The instructor says something about a new level (clips `0x2310` + 2 · lesson + 0 and + 1).
- 99 for lessons 3 and 34, which are only watched, and 1 if no try was graded.

`flight_unlimited` does the same with its own logbook, except that the best that the average got
to counts, not where it ended, and that a lesson without a graded try has no mark.

Pictures of type 4 are in runs, as in System Shock. A code n with its operands:

| Code | Meaning |
|---|---|
| 0, n, c | n pixels of colour c |
| 1–`0x7f` | that many pixels follow |
| `0x81`–`0xff` | n − `0x80` pixels are see-through |
| `0x80`, u16 m | m = 0: the end; m < `0x8000`: m see-through; m < `0xc000`: m − `0x8000` pixels follow; else m − `0xc000` pixels of the colour that follows |

This is read from the code (the runs at `0xfd587`), and the layouts' ids and sizes from
memory dumps. With the real file the screens look right.

An aircraft on the ground starts at the airfield's record 0 (taxiway) or 1 (runway) of
scenery resource `0x0807`, facing as the record says (`0x60908`).

## The FBO

The room the player walks around in, the game's main menu. Mostly **known**: the scene
files parse to the last byte but two, and rooms drawn from them look right. The code was
read in the Windows 95 edition's `FLIGHT.EXE`; its addresses here are marked W. The code is
in `fbomain.c`, `fbophys.c` and `fbopipe.c`, C rather than the C++ of the rest.
`research/fbo.py` lists a scene, `src/core/FuFbo.cpp` reads the rooms, and
`src/viewer/FboView.cpp` draws them, with a depth buffer and the view outside all around.
Walking in them (`src/core/FboWalk.cpp`) is our own.

### Files

- `CDROM/GENPILE/FBOnnRES.RES`: one per area, `nn` the area in **octal** (W`0x454761`), so
  `FBO10RES` to `FBO12RES` are areas 8 to 10. Areas 0 to 5 each have a room of their own.
  Areas 6 to 10 (Windows 95) reuse Dinan's; only one wall texture (`0x23`, and its small
  copy `0x54`) differs.

  | Id | Holds |
  |---|---|
  | `0x14` | the scene, below |
  | `0x15`… | 256 × 256 bitmaps for the walls, floors and ceilings, light and shadows painted in |
  | `0x46`… | the same at 128 × 128 |
  | `0x9b` | the palette |
  | `0xa0` | 32768 bytes, likely the palette index for each 15-bit colour |

- The furniture and props are models in `MODELRES.RES`. `0x1a2c + 2 × area` there is loaded
  with the room (W`0x45485a`), likely a colour table for the room's palette.
- `TERR4.RES`: the view outside, bitmap `0x283c + 2 × area`, palette at + 1.
- `HD/GENPILE/FBORECnn.RAW` (`nn` the area in decimal here): a recorded walk, 23 bytes a step: u8, i32 time, fix position[3],
  u16 angles[3]. Springfield's (`03`) is the guided tour, whose captions are strings `0x25a`;
  the others are stubs of one to seven steps. The time's unit is unknown.

### Scene (W`0x452d7c`)

```
fix start[3], u16 angles[3]      where the player stands at first; the last angle is the heading
u16 cubes, then for each:
    i32 x, y, z                  its corner, in cubes (z is always 0)
    u16 walls, then for each:    a side without a wall is open
        u16 side                 0 north (y + 1), 1 south, 2 east (x + 1), 3 west, 4 ceiling, 5 floor
        u16 see-through          1: colour 0 shows what is outside
        u16 texture              resource id
    u16 objects                  always 0
fix size[2]                      for objects of kind 1, which no room has
objects of 31 bytes, up to 20, until a kind of 3:
    u16 kind                     0 = a model
    u8  group                    4 the airplanes, 0x28 the table (drawn first in its cube), ...
    u32 model                    resource id in MODELRES.RES
    u8  action                   as its place in the list, 255 for none
    fix position[3]              of the model's origin, which is its middle
    u16 heading
    u8  flags[5]                 see below
    fix scale                    0.025 for the airplanes
```

- One cube is one unit, z is up, the eye is at 0.6177. A heading of h turns counterclockwise
  seen from above; 0 looks along +y: ahead is (−sin h, cos h) (W`0x4543c8`). Models are
  turned by their heading the same way, in their own axes, and not mirrored.
- Texture u runs left to right and v top to bottom on a wall seen from inside. On the floor
  u is x and v is 1 − y; on the ceiling u is 1 − x and v is 1 − y.
- Flags, in the file's order: 0 and 1 choose how it is lit and drawn (`flight_unlimited`
  lights those with 0, the globe and the airplanes, and leaves the others as painted); 2 an extra turn, only
  the airplanes; 3 can be clicked; 4 turns while looked at, only the airplanes.

### Drawing

- The cubes of a 5 × 5 grid are drawn from the farthest to the one the player is in, each
  one's walls and then its objects by distance (W`0x456de8`, `0x455a20`); no depth buffer.
  The field of view is 70° (W`0x457043`).
- First comes the view outside, as a flat strip of the panorama, 70° of its 360°, stretched
  over the picture (W`0x456e24`). The windows' panes are colour 0, so it shows there.
- What the player looks at is brighter, an airplane turns, and its label shows below the
  picture.

### Objects

The code goes by an object's **place in the list** (W`0x4552b4`), so every room has the same
first 13. An object can be picked if the line of sight goes through its box; of several, the
nearest; of none, one that is within about 4° (W`0x4534d0`). The labels are strings `0x259`.

| Place | Model | What | Label: "Click to…" | Click (W) | Double click (W) |
|---|---|---|---|---|---|
| 0 | `0x1abc` | globe | Travel Elsewhere | the map (`0x4762d0`) | the same |
| 1 | `0x1abd` | metal panel | Fly a Hoop Course | the courses (`0x4637cc`) | straight to the last one, likely |
| 2 | `0x1abf` | whiteboard | Take a Lesson | the boards, layout `0x438` + 6 × group | straight to the last lesson, likely |
| 3 | `0x1ab9` | shelf of books | Use your Logbook | layout `0x477` (`0x480280`), see [The logbook](#the-logbook) | `0x44673c`, not looked at |
| 4–8 | `0x1aa4`–`0x1aa8` | model airplanes | Fly the Extra, … | the magazine's page (`0x4ac7ec`) | fly it at once |
| 9 | `0x1abe` | exit sign | Quit | leave the game | the same |
| 10 | `0x1aba` | fuse box | Change Options | the options (`0x460530`) | the same |
| 11 | `0x1ab8` | "Choke" vending machine | (none) | opens a can, sound `0x4dd` | the same |
| 12 | `0x1abb` | arcade cabinet | View Credits | the credits (`0x485274`) | the same |
| 13 | `0x1abe` | Dinan's second exit sign | Quit | leave, in area 5 only | the same |

The rest is furniture. Some of it is out of place, which `tidyFboScene()` puts right:

- The vending machine can be clicked in areas 0, 1, 4 and up. In Springfield it is sunk into
  the wall up to its front, in Sedona it stands half outside the room, behind a table, and in
  neither can it be clicked. `flight_unlimited` pulls the one out and moves the other to the
  south-east corner.
- Sugarloaf's airplanes are 0.03 lower than their table's top.
- Sedona's table, `0x1ac0`, has each of its faces twice, once for each side. Only the ones the
  game shows have proper texture coordinates (`removeDoubles()`).

The globe is a joint of its model (parameter 0), so it turns in its stand; that it does while
looked at, and the airplanes' shadows, are ours.

### Sounds

- From outside (W`0x423350`): when the last has ended, 2 to 10 whole seconds and a fraction
  pass, then one of `FBOSOUND.RES`'s first 16 (`0x578`–`0x587`) plays, at random but none of
  the last two, at 30 to 100 % of the volume. In some case that hasn't been found out (setting
  `0x13` is 1), `0x588` or `0x589` comes instead, about every fifth time. By their lengths and
  a player's memory the first ones are barking dogs (`0x579` is `SOUNDFX`'s `0x4c2`
  again) and `0x57b`–`0x581`, in stereo, airplanes flying by.
- The arcade cabinet, when the player is within one cube (W`0x4550b0`): whenever it is silent,
  each frame has a chance of 3 in 16 to start one of `0x4de`–`0x4e4`, louder the nearer.
- The vending machine's `0x4dd` is both the can coming out and its opening.

### The arcade cabinet

Two fighters on its screen, texture `0x1bcb` of model `0x1abb`, 64 × 64, painted anew each
frame (W`0x49d1b0`). `src/core/FuArcade.cpp` plays it.

- Pictures: `MODELRES.RES` `0x2711`, six of 27 × 27 in runs, with the header of the screens'
  bitmaps; 0 to 2 are the left fighter's, 3 to 5 the right one's.
- Moves: 13 lists in `FLIGHT.EXE`, pointers at W`0x56af8c`, the lists from W`0x56abd0`: 0 to 8,
  11, 12, 9, 10. A step is 6 bytes: i8 dx (towards the other), i8 dy, u8 picture of the left
  fighter, u8 of the right one, u8 strike, u8 how open to one; picture 255 ends the list.
- The rules (W`0x49d318`), every second frame: x is kept within 4 to 33 and y within 8 to 25.
  After a move, half of the time and always against one in move 8 or higher any move comes
  next, else one of the first five. If they are closer than 13, each loses the other's strike
  × its own openness / 4 of its 100 health, and flies back for a quarter of that + 3 steps.
  Whoever has none left is gone for 50 frames, then starts again; the other goes on.
- Health is red on white in row 3, columns 3 to 26 and 37 to 60.
- The left one can be played with keys (W`0x49d750`), which `flight_unlimited` can't yet. The
  game's frame rate isn't known; ours is 30 a second.

### Walking (W`0x454e2c`)

- The mouse's distance from the middle of the picture steers: sideways turns, up and down
  walks. With a button held, sideways steps sideways instead, likely.
- Walls stop the player, and of the objects only the airplanes do, by their boxes with a
  margin of 1/16, which keeps one off the table (W`0x45613c`, list at W`0x5690e1`).

## The logbook

Addresses in this section are those of the 1996 DOS pressing (FLIGHT.EXE of 1,699,645 bytes),
not of the first one as elsewhere.

### The page

In SCRNRES.RES, with the same ids on the Windows 95 disc:

| Id | |
|---|---|
| `0x1838` | the page, 640 × 480 with its palette; the corner that turns back is painted in |
| `0x1839` | places, each a resource item of four i16 (left, top, right, bottom): 0–5 the columns (date, type, identifier, airport, remarks, duration), 6 the year under "DATE", 7–16 the ten rows, 17–19 the totals' rows, 20 and 21 the page numbers |
| `0x183a`, `0x183c`, `0x183b` | seven buttons, pressed, and their places: delete entry, view recording, exit logbook, edit entry, delete recording, fly again, and the corner that turns back |
| `0x183d`, `0x183f`, `0x183e` | the corner that turns on, pressed, and its place |
| `0x1840`, `0x1841` | the marks for a recording and a certificate, and their places |
| `0x1842`, `0x1843` | the owner's page (name, sex, height, date of birth) and its places |
| `0x1844`, `0x1846`, `0x1845` | the corner that turns on from there, pressed, and its place |
| `0x1847` | the page once more |
| `0x1848`–`0x184c` | save, delete and view certificate, with a place |

The places are loaded at `0x33078`. The text is in font `0x39a` of BMFONT.RES, a handwriting in
the page's palette. A row is drawn at `0x3444c`: the date as day/month, with the year only on top
of the page (`0x342d0`), the duration as h:mm or h:mm:ss (`0x34378`). STRINGS.RES `0x22c` has the
short texts: 0–4 the aircraft ("Extra", "Decath.", ...), 5 + area the airports ("SEZ (AZ)"),
17–19 "Flight lesson. ", "Solo flight. ", "Hoop course. "; `0x22d` the remarks about a lesson
("Worked on %s, finished with average score = %d.%d.").

`flight_unlimited` shows the same page with its own entries (`LogbookPage.h`), without the
buttons to edit, delete and replay, writes the full year, and the types as they are in real
logbooks (8KCAB).

### Identifiers

The game makes them up (`0x6df18`): 3 + random % 3 digits, then letters, five characters in all.
`LOGS/HANGAR.DAT` keeps one for each aircraft in each area, in slots of 10 bytes, ten to an area.
The numbers painted on the models are others, and the Decathlon and the Pitts have none.

### `HD/LOGS/PILOTnnn.LOG` — mostly known

The disc has one, `PILOT017.LOG`, of a pilot called "Cool Demos". A header of `0xa34` bytes: the
pilot's name at 0, then for each kind of entry the first one (u32 at `0x28`), how many there are
(u16 at `0x428`), their time (u32 at `0x628`) and the last one (u32 at `0xa28`). Then entries of
`0x100` bytes:

| Offset | | |
|---|---|---|
| 0 | u8 | kind: 1 lesson, 2 solo, 3 hoop course, 4 certificate; `0x80` and up: about the owner |
| 1, 5 | i32 | the next and the previous one of the kind, −1: none |
| 9, 0xd | i32 | the next and the previous one |
| 0x11 | u32 | when, in seconds since 1970 |
| 0x15 | u32 | how long, in seconds |
| 0x19 | u16 | aircraft |
| 0x1b | char[6] | identifier |
| 0x21 | char[132] | remarks |
| 0xa5 | u16 | airport: the area |

Kind `0x80` is the lessons' scores: an i16 a lesson at 9, 0 ... 100, 0 for none. The rest, such as
the certificates, has not been looked at.

## Other files

- `TERR4.RES` — **known.** Six 800×200 horizon panoramas covering 360°, each with its
  palette at id + 1.
- `FBO*.RES`, `FBOREC*.RAW` — the FBO's rooms, see [The FBO](#the-fbo).
- `CDROM/xxxPILE/SCRNRES.RES` — 30 MB a language: the game's still screens, mostly
  640 × 480 with a palette each, in the format of the notepad's picture. The ids below are
  read from FLIGHT.EXE's code; `0x123`, `0x612`–`0x62a` and `0x1ce9` have not been
  compared with the running game yet.

  | Id | Screen |
  |---|---|
  | `0x5e5` + lesson | shown while the lesson loads: notes on a yellow pad, for each of the 35 (`fu::lessonNotes`). `flight_unlimited` shows them until a key is pressed |
  | `0x5dd` + area | the area's postcard, "Greetings from ...". `flight_unlimited` shows it while that area's FBO loads |
  | `0x609`–`0x610` | general pages shown while something loads |
  | `0x612`–`0x614`, `0x616`–`0x618`, `0x61a`–`0x61e`, `0x620`–`0x624`, `0x626`–`0x62a` | the pages about aircraft 0–4; the game shows one at random while a flight loads (`0x5b91c`; first ids at `0x139920`, last at `0x13992a`) |
  | `0x125`, `0x126` | the welcome to the FBO, for a first start |
  | `0x186a`–`0x186f` | pictures with the help's callouts |
  | `0x1da7`… | the credits |
  | `0x1ce9` | the first screen (`0x102ec`), taken to be the company's logo: a plain bitmap, its palette is `0x1ce8`. Sound effect `0x4d4` starts with it (`0x101be`) |
  | `0x123` | the second, taken to be the title: likewise, its palette is `0x122`. It shows while the FBO loads, with sound effect `0x4d2` (`0x3c3d8`) |
  | `0x1838`–`0x184c` | [the logbook](#the-logbook) |
  | `0x1d7f`–`0x1d92` | the notepads, see above |
- `GENPILE/COKRES.RES` — flat pictures of the cockpits, which the game's 3D cockpits seem to
  have replaced: 20 pictures (`0x2743`–`0x2756`) with their palettes, 20 more (`0x276b`–
  `0x277e`) likewise, and the gauges with their rectangles (`0x2793`–`0x27a6`).
- `GENPILE/JELLO.RES` — the developers' hidden credits: rooms, faces and names.
- `LAYRES.RES` — captions: a u16, then for each two `fix` (x, y) and a text that ends
  with 0, until an x of −1.
- `RECORD/*`, `GENPILE/HOOP*.REC` — flight recordings, see above.
- `GENPILE/HOOP*.DAT` — hoop courses, see above.

## The Windows 95 edition

Its CD (volume `FLIGHT95`, 1996) has the files of the DOS edition's, in the same formats
and under the same names, with these differences:

- Five more sceneries, `CAT06` to `CAT10`: Front Royal, Glacier, New Hampshire, Bordeaux and
  California. They are in the tables under
  [Scenery](#scenery-cdromcatscatxxlgres-catxxsmres--mostly-known), and each has its tow
  plane's path (`TOWPLANE.6` to `.10`).
- The maps in `PANEL4.RES` have buttons for them, Bordeaux on the map of Europe.
- The screens shown while a lesson loads start at `0x5ea` in `SCRNRES.RES`, not `0x5e5`, and the photos of the airplanes
  are 5 further on too (`0x617`, not `0x612`). This is so in the English file only, which also has
  other greetings pictures, airplanes instead of the developers in the FBOs. The French and German
  files are numbered as on the DOS CD and have its pictures, with the English words;
  `flight_unlimited` takes the first six areas' from there unless its fixes are switched off
  (`windows95-greetings` in `src/fixes`).
- No `GENPILE/SUPER.0` to `.4`; the DOS CD of November 1996 lacks them too.
- `GERPILE/AUDINSTR.RES` is cut short, at 19 of 60 MB or more, before the list of its
  resources: no German speech. (Seen in one image of the CD, whose checksum was right.)
- `FLIGHT.ICO`, the program's icon, and an installer.
- `FLIGHT.EXE` (2,107,270 bytes) is a Windows program (PE), built with Watcom C too, from
  much the same source at other addresses. The lesson tables are the same byte for byte, all at one
  distance from the DOS edition's (`FuInstructor.cpp`), and so is what the flight
  model is set up with ([FLIGHT_MODEL.md](FLIGHT_MODEL.md)).

## FLIGHT.EXE

Addresses here and in the code are the first DOS edition's, unless they say otherwise.

- **Builds known:** 2,358,231 bytes (DOS); 1,699,645 bytes (DOS, dated 1996-01-30, on a CD
  mastered in November 1996, volume `dosflt`); 2,107,270 bytes
  ([Windows 95](#the-windows-95-edition)). The newer DOS one has the lesson tables byte for byte,
  `0x9c4` further on (the debriefs `0x9d0`), and its flight model's code is the same. The
  programs tell the builds apart by their size.

- Built with Watcom C and bound to the DOS/4GW extender.
- The LE header is at file offset `0x37b5c`. The LE data-pages offset is relative to the
  inner MZ stub at `0x352a4`, not to the start of the file.
- `research/le_load.py` maps the objects at their base addresses and applies the fixups, so
  tables such as the opcode dispatch table hold real addresses.
- The opcode table was located through the embedded `$RCSfile: interp.asm` string.
- **Running game:** in the DOSBox or DOSBox-X debugger, dump memory from the flat data
  selector (`MEMDUMPBIN ds:0 2000000`), then run `research/dosbox_map.py MEMDUMP.BIN`. It
  finds where DOS/4GW loaded the code and data (by the world-scale setup at `0x6021C`),
  prints the known globals, and with `--breakpoints` the runtime addresses of useful code.
  - **In a lesson:** `--lesson` finds the lesson's manager by its method table, and prints
    the lesson, the instructor's panel, what each step reported and the step the script
    is on. `--breakpoints` lists the lesson code too (the dispatch at `0x54d5a`, the
    reports at `0x54da0`/`0x54d70`, the abort at `0x54dc0`, …).
  - In one DOSBox session (Decathlon, in flight) DOS/4GW put the code at `0x22D000` and
    the data at `0x331000`: shifts of `0x21D000` and `0x201000`, different for the two
    objects. The scale read 3.0 and `[0x14AA14]` 1 (the Decathlon); a session with the Pitts
    read 2. The parameter table
    held elevator / 6 (`0x300` for `0x1200`).
  - The Grob's wing-bend value matched the formula. In a hard pull it read 0x1657, i.e. a load
    of 34.3 m/s² (3.5 g), and the parameters were 0x1DC (2.61°) = 0x1657 / 12. In roughly
    level flight it read 0x7EB, i.e. 1.24 g, and the parameters 0xA8 (0.92°). In a 60° bank
    with the stick near neutral (elevator 0.03) it read 0x59F, i.e. 0.88 g: the turn was
    not held level, which would take about 2 g.
  - The velocity at `0x156BD4` gives the speed. In the Extra the user read about 105 kt on
    the gauge while climbing hard (about 2 g on the meter). The dump gave 51.8 m/s (101 kn)
    climbing at 27.9 m/s, and a load of 2.62 g. The needle is probably damped or lagging;
    the dump is one instant in a pull. `dosbox_map.py` now also prints the instrument
    inputs `[0x1AC615]` and the rest (the `0x4FC44` getters), so that the next reading
    settles whether the gauge is in mph (as the ×2.232 suggests) or knots.
  - The g-meter reads low against its dial. The dump gave 2.62 g with the needle near 2,
    and −3.58 g with the needle near −3. The telltales read 5.55 and −3.61 g, and in a
    screenshot they pointed at about +91° and −60° from the top: that is 16.9° per g, as
    the code turns them (`0x6CE64`, not damped). The dial's numbers, however, run from
    −4 g at about −82° to 12 g at about 242°, roughly 20° per g. So the values in memory
    are right, and readings taken off the dial are about 0.83 × the actual load. The
    difference is invisible near 0 g.
  - In the Sukhoi (km/h dial) the dump gave a velocity along the nose of 67.0 m/s from
    the matrix and `[0x1AC615]` = 66.945 m/s: the airspeed global is the speed along the
    nose in m/s in flight too (241 km/h, 150 mph). The needle in the screenshot pointed
    near 27–28 (tens of km/h) on the dial, and the table put it at 276.4 (55.75% of a
    turn, 200.7°, as measured). The Sukhoi's scale is 1.85, about the knots-to-km/h factor
    (1.852).
  - The Extra's entry (*a* = 0): 0 to 259, step 20, scale 1.0, angles 0, 2.7, 5.5, 11.6,
    21, 30.9, 40.3, 50.6, 60.6, 70.1, 79.06, 87.04, 94.4, 100; its dial says "KNOTS". At
    70.1 m/s along the nose (136 kn) the needle stood at 156 (58.8% of a turn), as the
    table predicts.
  - So the gauges take the getter's value as knots (scale 1 on the Extra's knots dial,
    1.852 = knots to km/h on the Sukhoi's), but `0x4FC44` multiplies m/s by 2.232, which
    converts to mph; knots would be 1.944. The knots and km/h airspeed indicators
    therefore read 2.232 / 1.944 = 1.148 times the true airspeed, about 15% high. The
    Pitts's reads right: its dial (scale 1) is in mph. The value in memory,
    `[0x1AC615]`, is right: the speed along the nose in m/s.
  - A further Extra dump matched every gauge in its screenshot: airspeed 148 (54.6% of a
    turn), altimeter 3108 ft, tachometer 1770 RPM, g 0.58, and the vertical-speed needle
    pegged at 20 for −37.6 (×100 ft/min). The altimeter's `[0x19E04C]` read −652.9 ft in
    this and the Sukhoi dump, so the altimeter shows z + 199 m. That is the field
    elevation `[[0x1AA17C] + 0x134]` less the reference ground's height (`0x60F79`).
  - On the runway at Sugarloaf (Pitts, stopped) `[0x19E04C]` read +303.2 ft and the
    altimeter 888 ft. Sugarloaf Regional (B21) is at 885 ft, and the world held 885. So the
    reference ground is at z = (885 + 303.2) / 3.28 = 362.25 m, and the aircraft at
    z = 363.2 m stands 0.95 m above it (3.1 ft: 885 + 3.1 = 888). So the altimeter shows
    true altitude above sea level, referenced to the real field elevation. The vertical-speed factor 1.917 is 2.6% short of m/s → 100
    ft/min (1.9685).
  - 99.91% of the code matched the exe. The ~1000 differing bytes are not the selector
    fixups (only 13 in the code object), so the game changes some of its code at run time;
    `--diff` lists where.
- `research/flight_exe.py` lists strings, cross-references (code that mentions an address)
  and disassembly (via `ndisasm`) by linear address, with file offsets.
- Object 1 (code) is based at `0x10000` and object 3 (data) at `0x130000`. Their pages
  are contiguous in the file: file offset = address + `0x728A4` for code and address +
  `0x578A4` for data. Data beyond the file's pages, such as `0x1AA12E`, is
  zero-initialised at load.
- **Source files** named in the binary (assertion paths), which give a map of the
  engine: `src\flite\`: recorder.cc, recfile.cc, pilotlog.cc/.h, superman.cc,
  mainloop.cc, instruct.cc, cokpit.cc, cokpit2d.cc, comment.cc, brain.cc, wrldload.cc,
  dpypilog.cc. `src\zoar\` (the terrain and rendering library): wview.cc, world.cc,
  tile.cc, image.cc, land.cc, palette.cc, mesh.cc, qimage.cc, window.cc, resimage.cc,
  hazetab.cc, args.cc, texture.cc.
- **Terrain:**

  | address | file | what |
  |---|---|---|
  | `0x60210` | `0xD2AB4` | world set-up: `mov edx, 0x30000` / `mov [0x1AA12E], edx` at `0x6021C`: 3.0 m per texel |
  | `0x602A4` | `0xD2B48` | height at (x, y): `x / [0x1AA12E]` and `−y / [0x1AA12E]` (16.16 divides at `0x60303` and `0x60316`), the world's height there (`call 0x9EF60`), times `[0x1AA12E]` (`0x60343`). "Queried terrain on NULL world" if there is no world |
  | `0x8667C` | `0xF8F20` | builds the scenery file name `cat%c%c%s.res` (string `0x13295D`): two digits and `lg`/`sm` |
  | strings | | `src\zoar\tile.cc` (`0x134C54`…); "FliteCasher::free_a_tile()"; "TileSpoofer", "DataTile::texture_at()" |

- **Units for the gauges:** `0x347AE` (3.28 in 16.16, metres to feet) is loaded as an
  immediate and multiplied with `imul` + `shrd 16` at `0x46140`, `0x461BF`, `0x4F300`,
  `0x4F345`, `0x4F63C`, `0x4F659`, `0x4FC9E`, `0x5FB98`, `0x5FBDE`, `0x5FF60`, `0x5FF8D`
  and `0x60F81`.
