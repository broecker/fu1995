# Flight Unlimited data formats

Notes from reverse-engineering the CD-ROM release (disc label `F_17_INT`, Looking Glass,
May 1995) and its DOS executable. Offsets are in bytes; all values are little-endian.
`fix` means a signed 16.16 fixed-point number (`int32 / 65536`).

Status labels: **known** means verified against the data and/or the game code, **likely**
means consistent with everything seen so far but not proven, and **unknown** means exactly that.

## Disc and installation

- The disc is plain ISO 9660 with 2048-byte sectors. `fu93::fuview::IsoImage` reads files from it
  directly.
- The game data that matters lives in `CDROM/GENPILE` (models, textures) and `CDROM/CATS`
  (scenery). The installed `FLIGHT` folder holds the executable, configuration, saved
  flights (`RECORD`) and some hangar scenes (`FBO*.RES`).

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

## Models: `CDROM/GENPILE/MODELRES.RES`

### Resources — known

| ids | contents |
|---|---|
| `0x1a90`–`0x1a94` | the five aircraft: `EXTRAsi`, `decathl`, `pitts`, `sukhoi`, `grob` |
| `0x1a95`–`0x1ac2` | LOD, body, wire, ghost and propeller variants; furniture. `0x1a9a`–`0x1a9e` use a different (unknown) layout |
| `0x1af4 + (model − 0x1a90)` | compound: a zero-terminated `u32` list of texture ids for that model. A tmap's texture index `t` refers to entry `t` of this list |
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
| 40/41 | sub-object | 52 | u16 parameter @2, fix origin A @4, rows of M: B @16, C @28, D @40. The nested program follows inline; `world = A + M·local` |
| 42 | callback | 16 | call through a function table (animated parts) |
| 43 | polyline | 4+2n | u16 n, n × u16 point |
| 44 | special point | 16 | u16 idx, fix[3]. Stored **outside** the vertex pool: one per powered aircraft, under the nose (the smoke/exhaust point), and two for the glider at the wing tips (smoke). Writing it into the pool corrupts later polygons that use the same index, so it must be a separate table |
| 45 | vertex normal | 28 | u16 vertex, fix normal[3], fix position[3] |
| 46/47 | | 2 | |
| 48/49 | | 3 | u8 parameter |
| 50 | lit normal | 28 | |

- UVs are 16.16 fixed values normalised to 0..1, with v = 0 on the bitmap's top row.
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

There are six scenery areas, one per `LG` file. The game names its files `catxxyy.res`:
`xx` is the area and `yy` is `LG` or `SM`. Each `SM` file is an exact copy of the 3×3 tiles
around the area's airfield, which is the centre tile.

| file | location | airfield | grid (columns × rows) | tiles | airfield tile (centre of the SM copy) | header value 5 |
|---|---|---|---|---|---|---|
| CAT00LG | Denali, Alaska | McKinley National Park Airport | 7 × 11 | 77 | 68 | 2.0 |
| CAT01LG | Sugarloaf, Maine | Sugarloaf Regional Airport | 6 × 8 | 48 | 27 | 1.75 |
| CAT02LG | Sedona, Arizona | Sedona Airport | 6 × 9 | 54 | 26 | 1.25 |
| CAT03LG | Springfield, Vermont | Hartness State Airport | 8 × 6 | 48 | 19 | 1.5 |
| CAT04LG | Sky Bryce, Virginia | Sky Bryce Airport | 5 × 9 | 45 | 22 | 1.0 |
| CAT05LG | Dinan, France | Dinan-Trélivan Airfield | 8 × 7 | 56 | 28 | 1.0 |
| CATnnSM | as its LG file | | 3 × 3 | 9 | 4 | as its LG file |

**Location names — known.** The files themselves don't name the areas, but the screens do:
- `ENGPILE/SCRNRES.RES` holds six "Greetings from…" screens, ids `0x5dd`…`0x5e2`. In order
  they name Denali, Sugarloaf, Sedona, Springfield, Skybryce and Dinan.
- Postcards (`0x1d6a`…`0x1d6e`) name the same places and describe their airfields. For
  example, Sedona's airport "sits astride a mesa", and Denali's is the "McKinley camp
  ranger station and airfield".
- Each area's airfield photo matches the real airport:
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
| app3 `0x0808` | five i32 values `(columns, rows, n, 0, s)`: the tile grid; `n` = the number of 16×16 grids (248, or 120 in CAT04 and 210 in CAT05); `s` a 16.16 value from 1.0 to 2.0 (see the table above), largest in the most mountainous area — perhaps a height scale, **unverified** |
| app4 | compound bitmaps: 77 tiles × 7 LOD heightmaps (65² … 2²); 248 16×16 grids; three 64×64; one 256×256 (`0x0806`) |
| app5 | 693 textures = 77 tiles × 9 mip levels (256² … 1²) — aerial photography |
| app6 | 77 four-byte values, one per tile: 256 on the airfield's row of three tiles in CAT00, CAT02 and CAT03, and on the airfield tile in CAT01; other values on every tile in CAT04 and CAT05 (meaning unknown there) |
| app7 `0x0807` | 312 bytes = 26 × 12-byte records |

- Each tile has 19 consecutive ids, starting with its app6 value at `0x0908 + 19·t`:
  - LOD heightmaps at `+1`…`+7`;
  - the mip chain at `+8`…`+16`;
  - `+17` and `+18` unused (no resources).
- **Layout — known:** tiles are stored row by row. Tile `t` is at column `t % columns`,
  row `t / columns`.
  - Neighbouring tiles share their edge row of heights exactly. All six areas have zero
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
  - Heights are 8-bit. CAT00 uses 71…248, and a single tile spans at most 106 steps.
- **Implementation:** `src/core/FuTerrain.cpp`.
  - A tile becomes a grid of 64×64 quads with its 256² photo. An area places the tiles
    with x east and z south, assuming row 0 is north.
  - Coarser levels halve both the grid and the texture.
- **Horizontal scale — measured:** about 3.4 m per texel, so a tile (256 texels) is about
  870 m across. Each runway was measured in its area's texture and compared with the
  airport's published length:

  | area | runway | real length | texels | m per texel |
  |---|---|---|---|---|
  | Denali | 16/34, gravel | 914 m (3,000 ft) | ~271 | 3.37 |
  | Sugarloaf | 17/35 | 853 m (2,800 ft) | ~247 | 3.45 |
  | Sedona | 3/21 | 1,564 m (5,132 ft) | ~378 | 4.14 |
  | Springfield | 11/29 | 914 m (3,000 ft) | ~273 | 3.35 |
  | Springfield | 5/23 | 1,677 m (5,501 ft) | ~492 | 3.41 |
  | Sky Bryce | 5/23 | 683 m (2,240 ft) | ~232 | 2.94 |
  | Dinan | 07/25 | 835 m | ~236 | 3.54 |

  - The median is 3.41 m per texel.
  - Both Springfield runways agree with each other.
  - Sedona and Sky Bryce are the outliers. The painted runways are only approximate, and
    the lengths above are today's, which may differ from 1995.
  - fuview's default tile size is 870 m.
- **Open:**
  - Height step: fuview defaults to 4 m per step, which is a guess.
    - Sedona's mesa top stands 53 steps above the town below it, against roughly
      130–170 m in reality, which suggests about 2.5–3 m per step there.
    - The header's fifth value (1.0–2.0 per area) may scale heights per area.
  - What the 16×16, 64×64 and 256×256 grids, app1, app2 and app7 hold.

## Other files

- `TERR4.RES` — **known.** Six 800×200 horizon panoramas covering 360°, each with its
  palette at id + 1.
- `FBO*.RES` — hangar scenes.
- `RECORD/*` — flight recordings: an 18-byte header followed by 4008-byte blocks. Not
  decoded.

## FLIGHT.EXE

- Built with Watcom C and bound to the DOS/4GW extender.
- The LE header is at file offset `0x37b5c`. The LE data-pages offset is relative to the
  inner MZ stub at `0x352a4`, not to the start of the file.
- `research/le_load.py` maps the objects at their base addresses and applies the fixups, so
  tables such as the opcode dispatch table hold real addresses.
- The opcode table was located through the embedded `$RCSfile: interp.asm` string.
