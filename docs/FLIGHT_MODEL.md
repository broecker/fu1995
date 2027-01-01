# Flight Unlimited's flight model

What `FLIGHT.EXE` does to fly the aircraft, as found for the port. Addresses are
those of the file image, as in [FORMATS.md](FORMATS.md). In a running game add
0x21D000 to code addresses and 0x201000 to data addresses.

## How it is checked

`research/oracle/` runs the game's own routines on a DOSBox memory dump
(`MEMDUMPBIN ds:0 2000000`). It maps the dump at its linear addresses in a
64-bit Linux process and calls the 32-bit code natively in compatibility mode
(code selector 0x23), so the integer and x87 arithmetic is the CPU's own. It
needs Linux on x86-64 and a dump that starts at linear 0. Single-stepping gives
a trace of what ran. The port is checked against it to the bit, function by
function and step by step, with the parts not yet ported called through hooks.

Dumps A and B in `research/` (Decathlon, in flight) start at linear 0. C, C2, C3,
E and the demo dump start at linear 0x170010, so their low memory is missing.
The world object at 0x4234C is in that low memory, so the terrain code faults
on them.

## The frame

`0x36BB4` runs once per frame with the frame time. It maps the controls,
then integrates in sub-steps:

    while (dt > 0x7AE) { step(0x7AE); dt -= 0x7AE; }   // 0.03 s
    if (dt > 0x28F) step(dt);                          // over 0.01 s; less is dropped

`step` is `0x7CCFC`. All of the model is 16.16 fixed point. The only x87 code
turns small integers into fixed point exactly (`(i + 0.5) * 65536`, truncated).

## The integrator (`0x7CCFC`)

Bodies at 0x189628, 0x90 bytes each, up to 20. The list ends at the first body
whose first word is 0x80000000. Body 0 is the aircraft; the others are debris
after a crash (`0x30AD8`, derivative `0x2FBAC`). A body is 12 slots of
(value, rate, acceleration):

| slot | aircraft |
|---|---|
| 0–2 | position, m (x east, y north, z up) |
| 3–6 | attitude quaternion q0..q3, body axes x aft, y right, z up |
| 7, 8 | the pilot's head: springs driven by the side and vertical acceleration; the eye takes half of each (`0x38144`: slot 7 to the right, slot 8 up, on top of the eye point 0x19D788, 0x19D784) |
| 9, 10 | the view: springs driven by the hat (`0x72FB8`), turning the view by their values in radians (`0x382E8`) |
| 11 | engine: angle and speed (rad/s); the speed is kept ≥ 0 |

One step is Heun's method with a twist:

    E = (x, v)                     // 0x1ACDF0, what the derivative reads
    a1 = f(E);   k1 = dt a1
    E = (x + dt v, v + k1)
    a2 = f(E);   k2 = dt a2
    x += dt (v + drift) + (dt*dt*k1)/2    // dt^3 a/2, as in the game
    v += (k1 + k2)/2

`drift` pulls the quaternion back to unit length: q (1 − |q|²) × 10. After the
step, a body rate (`2(q0 q2' − q2 q0' + q1 q3' − q3 q1')`) over 20 rad/s (10 for
the glider) breaks the aircraft (`0x7D71C`, `[0x1AF108]` = 100). The quaternion
is then corrected in steps of 0.01 s until |1 − |q|²| ≤ 0.05; more than 100
corrections also break it. The flag byte 0x138EF0 turns both checks off. While
|1 − |q|²| < 0.01 the state is copied to 0x1AF10C (last good state).

The constants 1/6, 2 and 3 set up at `0x7CC20` are not used: an RK4 that became
Heun's method.

## The derivative (`0x39274`)

- Atmosphere (`0x174B8`): σ = (1 − 0.0065 z / 288.15)^5 (0x156A90), ρ = 1.2 σ
  (0x18A16C).
- Aerodynamics (`0x6F5A0`, below) give the force in world axes (0x1ACA89) and
  the angular accelerations in body axes (0x1AC69D).
- Linear acceleration: force / mass − (0, 0, g); g = 10 and 1/mass are in the
  body's parameters (0x1AD930 + 124 i: +0x54 1/mass, +0x58..+0x60 inverse
  inertias, +0x68 engine 1/inertia, +0x6C engine friction, +0x70 throttle gain,
  +0x74 g), copied from the aircraft at 0x19D750.
- Body rates ω = 2 q* q' (0x1AC691..699).
- Engine: ω̇e = Ie⁻¹ (prop torque − friction ωe + gain (lever + 5)).
- With the realism flag (byte 0x138F98) and an engine: gyroscopic precession
  and torque reaction on the airframe; the Sukhoi's (aircraft 3) turn the other
  way.
- q'' = (q' ω + q ω̇) / 2.

## The aerodynamics (`0x6F5A0`)

The aircraft is five groups of six strips. Per group:

1. the airflow at each strip: the body airflow (`0x72C80` turns world into
   body axes) plus ω × the strip's arm, plus propeller wash on some;
2. flow angles at strips 0 and 5 (fix asin and atan2);
3. control surfaces turn the flow at their strips (in place, the second line
   using the new value, as in the game);
4. circulation = M1 · flow (a 6 × 6 table), limited to ±2000.5 (beyond it,
   ±1000.25); induced flow = M2 · circulation;
5. force per strip from (flow − induced) × circulation and flow × circulation,
   scaled by ρ and sin/cos of the flow angle, turned into body axes;
6. forces and moments summed.

| group | tables | arms | control |
|---|---|---|---|
| 1 | 0x1808B4, 0x1816C4, 0x1824D4 | 0x182BDC | — |
| 2 | 0x184844, 0x185654, 0x186464 | 0x186B6C, 0x186B84 | elevator (strips 3–5) |
| 3 | 0x186B9C, 0x1879AC | 0x1887BC, 0x1887D4 | rudder (strips 3, 5) |
| 4, 5 | 0x182BF4, 0x183A04 | 0x184814, 0x18482C | aileron ±1 (strips 4, 5) |

The tables hold 25 entries each; index 11 is used on every call. The controls
arrive as sin/cos pairs (0x18A178 rudder, 0x18A180 elevator, 0x18A188 aileron),
set by the frame from 0x18A190–0x18A19C. Then the engine and propeller
(`0x742FC`), the undercarriage (`0x662CC`), the head and view springs, and
the force is turned into world axes. The angular accelerations are scaled by
the inverse inertias.

The six-element vector routines at 0xC3530–0xC42D8 accumulate sums of products
in 64 bits and shift once. The fix library (`0x934E5` integer square root by
Newton's method on 16-bit divisions, `0x940F4` asin by table, `0x94194` atan2,
`0x93F70` sin/cos by table) uses tables that follow formulas, so the port
computes them. It is a library of its own (`src/fixed`, `fufixed/FixMath.h`), with the
number type, for any code ported from the game.

## The propeller (`0x742FC`)

Blade elements: five sections along the blade (radius 0x19D72C / 5 each) by five
positions around the disc (2π / 5). At each, the flow across the blade is the
airflow turned by the position less ω r, the angle of attack is
asin(u / √(across² + u²)) less the blade's pitch (0x19D734 − 2 r · 0x19D73C), and
lift and drag are coefficients (0x19D740, −0x19D744) × σ × that angle × the speed.
Thrust is summed, the torque on the engine (0x1ACD38) is what turns it, and the
yawing moment (0x1ACD34) is the P-factor (0x19D748). The x87 instructions only make
(i + 0.5) × 65536 for the loops, exactly. At high engine speed the blade speed squared
overflows 16.16, the square root of the wrapped sum is 0 and the game divides by zero.
It doesn't stop: its divide-error handler (exception 0, installed at `0x8C62B`:
`0xC8370`, `0xC8449`) decodes the `div`/`idiv`, skips it and saturates the quotient. An
`idiv` whose dividend and divisor have the same sign (0 counts as positive) gives
0x7FFFFFFF, remainder 0xFFFFFFFF; otherwise 0x80000001, remainder 0; a `div` gives
0xFFFFFFFF. It counts them at `0x1403BC`: over 117,000 in one session at full throttle.
The oracle does the same (`fixDivide`), and so does `Fixed16`'s division.

## The undercarriage (`0x662CC`)

Called from the aerodynamics, it adds a force and moments. It does nothing while the
aircraft's centre is higher than twice 0x19D67C (its longest arm) over the ground; more
than 0.5 m under the ground, the centre is put back on it and the sinking speed × −0.1.

Eight points (0x19D6AC, 16 bytes each: x aft, y right, z up, kind), which `0x42CC0` works
out from what each aircraft's routine sets: 0 the tail wheel (kind 2), 1 and 2 the right and
left main wheels (kind 1), 3 the nose, 4 the fin, 5 the canopy, 6 and 7 the wing tips (kind
0). The Grob's two wheels are on its centreline. A point touches once it is less than *h* =
0.15 m (body + 0x64) above the ground, *d* being how much less:

- the depth counts up to 10 *h*; deeper than 20 *h* (10 *h* at the lower "Plane Strength": 0x73A35)
  sets the flag "too deep" (0x1AA2FC);
- the point's velocity is ω × r + v, each part limited to ±20 m/s;
- up: 800 d − 80 v<sub>z</sub>; drag: −15 v, turned into body axes;
- the tail wheel's drag is × 2 sin along and × 2 cos across, of 0x19D780 × the rudder;
- a main wheel's is × 0.2 along and × 4 across; with its brake on (0x1396B8 right,
  0x1396B4 left) × 5 both, if the drag along is under 10;
- the moments r × F are × 0.9; on tow (0x19D504) each main wheel that
  touches makes the sum so far × 0.1, so the glider keeps straight;
- the nose touching stops the engine: lever and engine speed 0;
- a point that moves at over 1 m/s is marked (0x1AA288 + 16 × point), which the frame turns
  into the [tires' squeal](FORMATS.md#sound-effects-hdgenpilesoundfxres--known).

The drag goes with the speed, so nothing holds an aircraft quite still: with both brakes on
and the lever closed, the game's creep at 0.1 to 0.2 m/s, the Sukhoi at 0.6 m/s once its
propeller has turned.

**Runways in other directions** (ours, not the game's). The ±20 m/s limit counts east-west
and north-south apart. The game's runways run east-west, so it only ever cuts the speed
along them; on a runway at an angle it cuts the two parts unevenly, and the drag pulls the
wheels aside. In custom areas (`World::anyRunwayDirection`) the limit counts along and
across the nose instead, which on an east-west runway comes to the same. The game's own
areas keep its arithmetic.

**Far from the corner.** 16.16 metres end at 32,768, and a custom area can be larger. The
engine counts x and y from a point it moves along with the aircraft, by whole metres. Only
sums and the ground's height use x and y, so this changes no bit of the results.

**Ground.** The terrain query (`0x602A4`, `0x9EF60`) takes the plane of one of the two
triangles of each 12 m square; they meet along the diagonal from its north-east to its
south-west corner. `fu::TerrainArea::heightAt` does the same (interpolating the
four corners would be up to 2.7 m off in Springfield). The drawn terrain is split along the
other diagonal, so off the flat airfields a wheel can stand a little above or in it.

**The drawn wheels.** The springs give a lot: standing, the contact points are up to 0.3 m
in the ground. The game draws the model at the body's own position (`0x1950C`), so with
the dumps' models the Decathlon's main wheels stand 0.35 m in the runway and its tail wheel
0.15 m; the Pitts's just touch it, its tail 0.24 m above. The game presumably paints the
airplane over the ground, which hides it. fuview's renderer has a depth buffer, so
flight_unlimited lifts and tilts the drawn airplane, not the flight model's, until no wheel
is under the ground (`fu::DrawnWheels`).

**Wrecks.** The frame crashes the aircraft (`0x30E14`) if a point that isn't a wheel touches
while one is too deep (`0x3773C`), or from the load, see the next section.

**Starting on the ground.** The world's set-up (`0x616F5`) puts the aircraft just above the
ground and runs one frame of 10 s, in which it settles on its wheels. While the engine is
off (0x1396A4) both brakes are on. The port keeps them on until the throttle opens.

## The tow

Only the glider on the runway has one (0x61612): the game plays `RECORD/TOWPLANE.n` from the
start of the flight (0x436D8) and hangs the glider on it (0x19D504 = 100). The tow plane flies
as it was recorded, whatever the glider does. With r the way from the tow plane to the glider,
d its length and r&#775; the glider's speed less the tow plane's (0x11A10):

- force = r × min(0, −2 (50 / d − 1) − √160 (r · r&#775;) / d). The first part pulls while the
  rope is *shorter* than its 50 m and works against the pull beyond them; the second, which does
  the towing, pulls while the two move apart: 632 for each m/s at 50 m, for a glider of 80;
- it acts on the nose (0x7280E): the pitch gets +7 and the yaw −7 times the body's vertical and
  side part, before the inertia;
- if the side or the vertical part is over 300, the rope breaks (0x72865);
- the space bar lets go (0x7B1E0, with sound 0x4C5), and so do a crash and the recording's end,
  when the tow plane disappears.

The game's tow planes start 24 to 41 m ahead of the glider. The `simple` engine has the same
rope, scaled to its glider's weight.

## What breaks the aircraft

Each frame checks, on the ground and in the air (`0x377F7` to `0x3795C`):

- the load over a limit × margin, for pulling and for pushing;
- if that does not break it, the gauge's airspeed (2.2306 × m/s along the nose) over the airspeed limit ×
  0.86 × margin.

The limits are at 0x19D600 + 12 i, the margin is 1.8, the Sukhoi's 1.6:

| | limits: g, g, airspeed | breaks at |
|---|---|---|
| Extra | 10, −10, 230 | 18 g, −18 g, 160 m/s |
| Decathlon | 6, −5, 180 | 10.8 g, −9 g, 125 m/s |
| Pitts | 6, −4, 210 | 10.8 g, −7.2 g, 146 m/s |
| Sukhoi | 12, −12, 237.84 | 19.2 g, −19.2 g, 147 m/s |
| Grob | 6.5, −5.3, 135 | 11.7 g, −9.5 g, 94 m/s |

That is with "Plane Strength" (Options menu, 0x1895F0, set by `0x73A24`) at 1, as the game
starts and as all our dumps have it. At 0 the margins are 1.5 and 1.3, and a contact point
may go down half as deep. The port has both. `flight_unlimited` starts with the stricter one,
which was asked for, and can also turn off break-ups in the air and on the ground
(`Breakups`), which the game can't: an aircraft that spins too fast then flies on from its last
sound attitude.

An aircraft that breaks this way turns by at least 0.5 rad/s in pitch and 0.1 in yaw
(`0x7DA34`). One that rolls faster than 20 rad/s (the glider 10) breaks too, back in its last
sound attitude and turning by 5 rad/s at most (`0x7D71C`). The game has no damage short of
this: no bent wing, no flap or gear torn off, no engine that fails from overspeed.

`Fu1995Engine` reports the cause (`CrashCause`) and how close it is (`loadShare`,
`speedShare`). `SimpleEngine` crashes only on the ground.

## The wreck

The aircraft becomes the pieces of its resource `0x1a9a` + index
([FORMATS.md](FORMATS.md#pieces-of-a-wreck--known)), each where it was and moving as it did
there (`0x30AD8`). Each is a box of at least 0.3 m half size, a mass of 80 and an inverse
inertia of 0.02 whatever its size (`0x2FBAC`), integrated as the aircraft (`0x7CCFC`):

- it falls at 7 m/s², with drags of 0.1 v and 0.05 ω;
- each corner under the ground (from 0.15 m over it) is pushed up by 800 × depth − 80 × speed,
  and rubs with 15 × speed, 75 along the ground. The depth counts up to 1.35 m, and deeper
  than that is the knock that is heard.

From the cockpit the pilot rides on the first piece for half a second (0x138EF4, 0x138EF8),
then the view goes outside, to all of the wreck. Nothing starts by itself afterwards.

`Fu1995Wreck.h` is the port, to the bit; `Wreckage` runs it for a flight, whichever engine
flew. Ours: the camera's distance and angle, and that the smoke stops. Not ported: collisions
with objects (`0x78F58`), as there are none yet.

## The frame's controls (`0x36BB4`)

The joystick: roll, pitch and rudder positions −127..127 (0x13969C, 0x139698,
0x1396A0), the throttle a signed byte (0x19DFD3, lever = −byte, at least 0).

    aileron  = 0x19D778 × sign(r) (0x9FB |r|)³
    elevator = 0x19D774 × p
    rudder   = 0x19D77C × sign(y) (0x9FB |y|)³

each limited to ±|127 × its gain|. The keyboard instead drives second-order filters
(0x189610–0x189624) whose values are added; the port leaves that to the host. The
aerodynamics get sin and cos of −rudder (0x18A178), −elevator (0x18A180) and
aileron (0x18A188). The frame also checks the structural limits (above), drives the gray-out and black-out
(0x18A168, see [HUMAN_FACTORS.md](HUMAN_FACTORS.md)) and starts the crash (`0x30E14`).

## The parameters

They are set in code, not read from a file: `0x42CC0` (aircraft) writes defaults,
calls `0x39ED0` and then one routine per aircraft (`0x2F7B0` Decathlon, `0x6EC50`
Pitts, `0x7E190` Sukhoi, `0x44270` Grob), all `mov [global], constant`, then
`0x399E4` copies them to the body (0x1AD930) and `0x2E404` builds the 25 entries of
the circulation and induction tables from the strips' geometry with the x87
(`0x4099C`, `0x40B90`, `0x40D38`, `0x411AC`: a vortex lattice, by the look of it).
The aircraft index is 0 Extra, 1 Decathlon, 2 Pitts, 3 Sukhoi, 4 Grob, as in
`fu::Aircraft`.

Running `0x42CC0` again on a dump reproduces every parameter and table the dump holds,
so `research/oracle/fu1995_params` runs it for each aircraft and writes the results to
a parameters file, which the engine can read.

`fuengine/Fu1995SetUp.h` works out the same from `FLIGHT.EXE` alone, in memory when a
program starts with the game's data (`Fu1995Engine::setGame`), on any machine. It
loads the program as DOS/4GW would (`fu::LeImage`), follows the set-up code, which is
straight lines of moves, sums and 16.16 multiplications and divisions, to get the
numbers, and computes the tables in C++. It throws at any instruction it doesn't know.
Besides `0x42CC0` it follows what the game runs once at its start: `0x39231` (idle throttle),
`0x36B34` (sea-level density, limit of the circulation), `0x42BE6` (limits of the load,
glider angle, airbrakes), `0x6EF20` (the view's springs) and `0x742D3` (pi). For all five
aircraft the parameters are the oracle's to the bit (`research/oracle/setuptest`).

The Windows 95 edition's `FLIGHT.EXE` (`fu::PeImage`) has the same set-up, compiled with
other settings: values also go by way of the stack, and divisions check for what doesn't fit.
`0x45C704` is its `0x42CC0`; the other places are in `Fu1995SetUp.cpp`, with a list of where
its globals lie in the DOS edition. The parameters it gives are the same to the bit for all
five aircraft, so that edition flies alike as far as they go; its flight model's code has
not been compared.

A later pressing of the DOS CD has a newer build (see [FORMATS.md](FORMATS.md#flightexe)).
There the set-up and the whole flight model, as listed in the status table, are the same
instruction for instruction, only moved: `0x42D70` is its `0x42CC0`.

The tables, for each surface (six strips, each a horseshoe vortex):

- `0x40B90` (group 1), `0x4099C` (groups 2, 4 and 5) and `0x40D38` (group 3) lay out
  the strips: a vortex, a control point and a point where the induced flow is wanted.
  `0x40D38` ignores the size it is given.
- `0x40834` is the downwash of a strip's vortex at a point; the 6 × 6 table of it at the
  control points, inverted (`0x500C0`, Gauss-Jordan in single precision), is M1, the
  one at the other points M2.
- `0x2EEA0` is the same at three points off the surface, a 3 × 6 table.
- `0x411AC` makes 25 of each, for angles 2° apart. Index 11 is 0° for M1 and M2. The third
  is stored one place earlier, so its index 11 is 2°; and for group 1 two of its three
  points have x and y swapped. Both look like slips; the port keeps them.

## Status of the port

| part | address | ported | checked |
|---|---|---|---|
| integrator | 0x7CCFC | yes | bit-exact, 300 steps |
| derivative | 0x39274 | yes | bit-exact, 300 steps |
| atmosphere | 0x174B8 | yes | bit-exact |
| aerodynamics | 0x6F5A0 | yes | bit-exact, 300 steps |
| fix maths, vectors | | yes | bit-exact (atan2 differs for vectors under about 1/50) |
| view springs | 0x72FB8 | yes | bit-exact |
| propeller | 0x742FC | yes | bit-exact, 300 steps |
| frame: joystick, sub-steps | 0x36BB4 | yes | bit-exact, 300 frames, several stick positions |
| parameters | 0x42CC0, 0x2E404 | yes, from `FLIGHT.EXE` | bit-exact, all five aircraft |
| undercarriage | 0x662CC | yes | bit-exact, 361,000 random calls, 292,000 of them on the ground |
| the tow rope | 0x11A10, 0x7280E | yes, see [the tow](#the-tow) | bit-exact, 10,000 random ropes, 2,151 of them broke |
| ground height | 0x602A4 | yes | within 0.3 mm at 100,000 points |
| crash on the ground | 0x3773C | yes, both strengths | read, not compared |
| load and airspeed limits | 0x377F7 | yes, both strengths | same verdict in 2,000 random checks |
| the turn as it breaks | 0x7DA34, 0x7D71C | yes | bit-exact, 200 random ones |
| the wreck | 0x30AD8, 0x2FBAC | yes | bit-exact, 100 wrecks, 24,100 steps |
| wind, thermals | 0x17038, 0x171A4 | yes, see [WEATHER.md](WEATHER.md) | bit-exact, 150,000 and 50,000 points |
| keyboard filter | 0x36BB4 | not yet | |

Still to do: run `validate()` (`fuengine/Validation.h`, `fu_engine_cli validate`) over all
the game's recordings for `fu1995`, `simple` and `ballistic`. `fu1995` should follow them
far more closely than `simple`; what is left over is what the recordings do not hold.

`Fu1995Engine` (id `fu1995`) wraps the model for `FlightEngine`: a step of 0x7AE
(0.03 s), the stick at −127..127 from `Controls`, the attitude from the quaternion
(normalised: the game's drifts to about 0.99), body rates and the gauges' values. It
starts from any `AircraftState`; one standing on the ground settles first, as the game's
does. The contact points are among the parameters, so a parameters file made before the
undercarriage was ported has to be made again. `AircraftState::head` carries the head (slots 7 and 8, halved
as the game's eye takes them); flight_unlimited's cockpit view adds it to the eye. At 4.4 g
the eye sits about 5 cm low.
