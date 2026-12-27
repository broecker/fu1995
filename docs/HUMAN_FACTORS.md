# What the g and the sun do to the pilot

What `FLIGHT.EXE` does to the picture under g and against the sun, as found for the
`fu1995` human factors (`src/human`), and the sun and lens flare it draws
(`src/viewer/SceneRenderer.cpp`). Addresses are those of the file image, as in
[FORMATS.md](FORMATS.md); numbers are 16.16 fixed point in the game.

## The palette

The game draws in 256 colours, so all of it is done to the palette, for the whole screen
and in every view. `0x69F88`, once per frame, makes the palette shown from the area's:

1. towards white (0x13ABE8 = `0xFFFFFF`) by 0x1ABE84: the glare, set with `0x6A0AC`;
2. every colour towards its mean (r + g + b) / 3 by 0x1ABE80: the gray-out;
3. towards a dark gray (0x13ABE4 = `0x505050`) by 0x1ABE7C: the black-out;
4. the brightness set in the options (0x13ABEC).

The last two come from `0x6A0B4`, which does nothing unless an option (0x13AC00, set at
`0x737D1`) is on. While the third is above 0 the second is 1.

## The g

At the end of the frame's controls (`0x37A79`), and in `0x38644` with the same sums, with
the load a in m/s² (0x1ACA95, 9.8 = 1 g):

    strain += (a − 50) × dt × 0.2        // 0x18A168, kept within −1 … 50
    gray  = strain / 10                  // each kept within 0 … 1
    black = strain / 10 − 1

A new flight sets it to 0. So 50 m/s², 5.1 g, can be held for ever; over that it is a
matter of time (from a rest at strain 0). At 1 g the strain goes down by 8 a second, so
sight comes back from just out (20) in about 2.5 s:

| load | colours gone after | out after |
|---|---|---|
| 6 g | 5.7 s | 11.4 s |
| 8 g | 1.8 s | 3.5 s |
| 10 g | 1.0 s | 2.1 s |

- **There is no red-out.** The load has its sign, so negative g only rests the pilot, and
  nothing changes the colour of the last step. An earlier note here took 0x18A168 for the
  red-out too.
- A flag (0x138EF0, the one that also turns off breaking up) switches both off.

Checked by running `0x38644` from a memory dump in an emulator (Unicorn) over an 8 g pull
and recovery, 6 g and −4 g; `tests/test_human.cpp` has some of its values.

## The sun

It stands at (−8, 6, 6) (0x1AF158; x east, y north, z up), made a unit vector at
`0x7EE80`: north-west (307°), 31° up, in every area. (Checked with a dump whose glare,
0x1AF1E4 = 0.0062, follows from its camera and this direction.)

`0x7E4A4` draws it with the sky, before the ground: a 128 × 128 picture (resource 0x2742)
of a white disc in a halo of three steps, blended into the sky. It is 0.12 of the
picture's width across at a field of view of 90°, and grows with the zoom.

`0x7E648` does the glare and the flare after everything is drawn. An option (0x13AF8C,
set at `0x739F4`) turns both off together. With c the cosine between the line of sight
and the sun:

    c ≤ 0.7: no flare, glare target 0
    x = 3 (c − 0.667)
    flare = x⁴ × visible
    target = 0.8 x⁸ × visible
    glare = (glare + target) / 2         // every frame

`visible` (`0xC052C`) is how much of the sun's picture is still on the screen after the
ground, the airplane and the cockpit were drawn, of the part inside the screen.

The flare is six shapes on the line from the sun (0) through the middle of the screen (1),
each blended towards white by its own alpha or by `flare`, whichever is less:

| place | radius | alpha |
|---|---|---|
| 1/3 | 0.02 | 0.25 |
| 5/3 | 0.015 | 0.25 |
| −1/2 | 0.008 | 0.625 |
| 3/2 | ring, 0.136 … 0.14 | 0.25 |
| 0.8 | ring, 0.04 … 0.07 | 0.25 |

(A fourth disc in the table is empty.) The radii are in the same unit as the sun's
picture, the screen's width at a field of view of 90°: the code scales them to a screen 320
wide, and on a 640 × 480 screenshot they come out in proportion to the sun. All but the
second can be made out there; that one falls on bright ground.

## Ours

- `HumanFactors` is the interface: `feel()` takes the load of every step flown, `see()`
  the sun in every picture drawn, and `vision()` says what to do to the picture: glare,
  gray and a fade to any colour, so another model can have a red-out. `none` does nothing,
  `fu1995` is the above.
- The glare is halved per 1/30 s, not per frame, so it doesn't depend on the frame rate.
  1/30 s is our guess at the game's.
- The flare has its own switch, apart from the human factors.
- The sun is drawn from its measurements, not from the game's picture. The halo's alphas
  (0.15, 0.3, 0.4) are measured on a screenshot.
- The light on the models (`RenderOptions::lightDirection`) doesn't come from this sun.
