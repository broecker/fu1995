# The oracle

`FLIGHT.EXE`'s own code, run natively on a DOSBox memory dump, as the reference the
port of the flight model ([`docs/FLIGHT_MODEL.md`](../../docs/FLIGHT_MODEL.md)) is checked
against. Linux on x86-64 only; a development tool, not part of the build.

The dump is mapped at its linear addresses (0x10000–0x4000000: Linux refuses the
first 64 KB, which the game never reads) in a 64-bit process,
and the game's 32-bit routines are called in compatibility mode (code selector
0x23), so their integer and x87 arithmetic is the CPU's own: no emulator, nothing of
the game built in. Faults are reported with the file address of the instruction.
Single-stepping (the trap flag) gives a trace of what ran.

## Dumps

In the DOSBox debugger, in flight: `MEMDUMPBIN ds:0 2000000`. Make it flat, so that
the file offset is the linear address:

    python3 -I research/flat.py MEMDUMP.BIN A.flat 0

A dump whose objects are not page-aligned did not start at linear 0; give its base
(as `dosbox_map.py --base` finds it) instead of 0. Low memory is then missing, and
the game's world object lives there, so the terrain code faults on such dumps.
Dumps A and B in `research/` start at 0.

## Programs

    cmake -S research/oracle -B build-oracle -DFUVIEW_BUILD=build
    cmake --build build-oracle

| program | checks |
|---|---|
| `mathtest DUMP [N]` | the fix maths (square root, asin, atan2, sin/cos) on random arguments |
| `aerotest DUMP` | one call of the aerodynamics (`0x6F5A0`): every global the port keeps |
| `steptest DUMP [STEPS]` | the integrator step (`0x7CCFC`) with everything below it, step by step |
| `gradetest DUMP [TRIALS]` | the debrief's grade (`0x4F2A8`, `0x4F09C`, `0x4F750`) against `fu::gradeLesson`, on random penalties, exits and extra points off, for every lesson |
| `lessontest DUMP FRAMES [PITCH ROLL YAW LEVER]` | the lesson code flown by the game: each frame the aircraft step (`0x60724`), the lesson's feed (`0x51CE8`: the sample it reads, the airspeed, height and load; with the frame's length) and the manager's frame (`0x4DA98`); prints the step, the panel and the penalties as they change, then each step's penalties and the grade. `--pilot` flies by the steps' types, `--from-step N` rewinds the lesson first, `--engine` flies the port of the flight model instead of the game's (the same frames, to the bit). From a dump taken while the student flies a lesson |
| `checktest DUMP [RUNS] [FRAMES]` | the port of the lesson code (`src/instructor/Fu1995Checks`: the interpreter's frame and its checks) against the game's, frame by frame from the game's state before each: the tracked angles, then everything the port keeps after the frame (the steps run, the errors, aborts, the penalties, what the panel shows and each step's record of it, the instructor's remarks, the references and the exit the grade takes), and the roll rate and airspeed the lesson reads; the port of the flight model flies, with the probe pilot set differently each run. `--from-step N` rewinds first, `--lesson N` flies another lesson's script, `--lower M` starts M metres lower (for the climb), `--busy P` makes the instructor's voice busy in a share P of the frames, `--turned D` turns the aircraft D degrees left first (the spin's entry depends on the heading). A run ends at a crash, an abort, or when the manager restarts the lesson or retries the maneuver |
| `analyzertest DUMP [RUNS] [FRAMES]` | the lesson analyzer (`src/instructor/Fu1995Analyzer`) fed the `fu1995` engine's `AircraftState` each frame, as a host feeds it, against the game's lesson code on the same flight from the lesson's first step: the steps (and when), the panel, the aborts, the penalties and the grade. `--lesson N`, `--lower M`, `--seed S`, `--run K` (only run K). The level game's targets come from the same random numbers as the game's. Needs fuview's build of the instructor, engine and core libraries |
| `arrowtest DUMP [RUNS]` | the lesson's arrow (`src/core/FuLessonArrow`) against the game's drawing of it (`0x1B8F8`): the corners and colours of its faces, for random errors; prints its height for each aircraft |
| `frametest DUMP PARAMS FRAMES PITCH ROLL YAW LEVER` | the frame (`0x36BB4`) with the stick held, against the engine's controls and step, with the parameters from a parameters file; counts the game's divide errors |
| `towtest DUMP [RUNS]` | the tow rope (`0x11A10`, `0x7280E`) between random places and speeds: the body's accelerations, and whether it breaks |
| `groundtest DUMP [RUNS] [STEPS]` | the undercarriage (`0x662CC`) from random attitudes, speeds and brakes near the ground, for each aircraft: forces, moments, what touches, the body. Then the whole step (`0x7CCFC`), only counted: some differ, where a propeller in nearly still air looks past the end of the arcsine's table, or in a crash. `--parked` leaves each aircraft standing with its brakes on for 60 s and compares the speeds; `--terrain` checks the rule for the ground's height between the terrain's points |
| `wrecktest DUMP [RUNS] [STEPS]` | what breaks the aircraft and what becomes of it: the load and airspeed checks (`0x377F7`), the turn as it breaks (`0x7DA34`, `0x7D71C`), and wrecks of random pieces falling onto the ground (`0x30AD8`, `0x2FBAC`), step by step |
| `weathertest DUMP [POINTS] [STEPS]` | the weather (`src/weather/Fu1995Weather`): the thermals chosen (`0x7F558`), the wind (`0x17038`) and the lift (`0x171A4`) at random points, and the whole step (`0x7CCFC`) of each aircraft through both, until it nears the ground; and the puffs that show the thermals (`0x7FAB8`), each followed with ours. Needs fuview's build of the weather and core libraries |
| `trace DUMP OUT` | the addresses of every instruction one step executes |
| `setuptest DUMP` | the port of the aircraft set-up (`fuengine/Fu1995SetUp.h`), following the dump's code, against the game's (`0x42CC0`): every parameter of the five aircraft. Needs fuview's build of the engine and core libraries |
| `fu1995_params DUMP OUT` | **the parameters file** for the `fu1995` engine: runs the game's aircraft set-up (`0x42CC0`) for each of the five aircraft and writes what it sets |

Divide errors are handled as the game's own handler does (skipped, the quotient
saturated: see [`docs/FLIGHT_MODEL.md`](../../docs/FLIGHT_MODEL.md#the-propeller-0x742fc)),
so the flight model flies at full throttle. Sound (`0x1D704`, which reads from disk) is
stubbed in `frametest` and `lessontest`, which stubs the rest of what a lesson reads
from disk too (see its source); in `frametest` a crash reads more from disk and stops
the oracle. A fault prints the return addresses on the game's stack.

The parameters file holds numbers from your copy of the game. Keep it with your game
files; do not commit it. `flight_unlimited --data` needs no such file: it gets the same
numbers from `FLIGHT.EXE`. `flight_unlimited --engine fu1995 --params FILE` flies with it, as
does any program that sets `FU1995_PARAMS`.

`ENGINE_HOOK=1` makes the checks call the game's propeller (`0x742FC`) from the port
in place of the port's own; `bind.h` shows how a routine is hooked: the port's state is
written to the game's globals, the routine runs, and its results are read back.

## What it showed

On dump B the port matches the game to the bit for 300 frames (9 s) with any stick
position tried. At full throttle the propeller divides by zero, often: the blade's
speed squared overflows 16.16 and the square root of the wrapped sum is 0. The game
does not stop there; its divide-error handler saturates the quotient, and so do the
oracle and `Fixed16`. On the lesson dumps (loop, two-point and snap rolls) the port
matches 1,000 to 2,000 frames (30 to 60 s) at full throttle through up to 2,684 of
them. Still open: with every control at full deflection (−127 on all three axes) at
full throttle, frame 823 differs, the engine's acceleration first.
