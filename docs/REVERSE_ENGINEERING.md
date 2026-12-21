# Decoding Flight Unlimited's flight model

The aim is an engine with the id `fu1995` behind the `FlightEngine` interface
(`src/engine`) that behaves as the game does. It may stay a black box: controls in, aircraft state out. This
is the plan for getting there. It was written before any of the flight model's code was
read: the addresses below are the ones [`FORMATS.md`](FORMATS.md) already documents
(linear addresses as mapped by `research/le_load.py`), and everything about the model
itself is still to be found out.


**Progress (November 2026).** Steps 1 to 6 are done for the model in flight, and the
oracle turned out simpler than planned: the game's code runs natively on a memory dump
(`research/oracle`). What was found and what is ported is in
[FLIGHT_MODEL.md](FLIGHT_MODEL.md): a fixed sub-step of 0.03 s, 16.16 fixed point
throughout, a five-group strip model with circulation tables, a blade-element
propeller. The port (`fu1995`) matches the game to the bit. The parameters are set in
code, not data, so for now they come from a dump of the player's game. Left: the
undercarriage, wind and thermals, a portable set-up, and step 7 against the recordings.

## Is it feasible?

Probably yes, for three reasons that the work on the rest of `FLIGHT.EXE` established.

1. **Its inputs and outputs are already located.** The recorder, the playback and the
   instruments all read or write the flight model's globals, and those are mapped:

   | address | what |
   |---|---|
   | `0x18A19C`, `0x18A198`, `0x18A190` | elevator, aileron, rudder as the flight model has them |
   | `0x18A194` | the throttle lever, 0…127 (the glider's airbrakes) |
   | `0x156BC8` | position x, y, z in metres |
   | `0x156BD4` | velocity in m/s |
   | `0x156BA0` | the orientation matrix (body x points aft) |
   | `0x189628`–`0x189648` | position, velocity and acceleration, per axis |
   | `0x1AC615` | airspeed along the nose, m/s |
   | `0x1ACA95` | load along the up axis, m/s² |
   | `0x1ACD3C`, `0x1896B0` | engine speed (RPM / 9.49) |
   | `0x14AA14` | the current aircraft, 0–4 |
   | `0x602A4` | terrain height at (x, y) |

   Playback (`0x76CF0`–`0x76E8B`) writes exactly the set of globals that the flight
   model otherwise produces, so it doubles as a list of the model's outputs. The code
   that writes them when no recording is playing is the flight model.

2. **Its parameters are probably in a known file.** `MODELRES.RES` `0x1a9a`–`0x1a9e`
   hold, per aircraft, a count, an offset table and named parts (`a0lflap`, …), which do
   not look like drawing data. Whatever reads them is the model's set-up. The six
   line-only models in the same file (polylines, no polygons, no known use) are a
   second candidate: outlines of the surfaces the forces are computed over. Both are
   guesses until the code that reads them is found; see step 3.

3. **There is ground truth.** The recordings give the model's outputs for known control
   values ([`Validation.h`](../src/engine/include/fuengine/Validation.h)), and DOSBox memory dumps give its complete internal state at
   an instant (`research/dosbox_map.py`).

What is not known, and decides how hard it is:

- **How big it is.** The model is said to compute forces over the aircraft's surfaces
  rather than use tables. If so there is more code than in a table-driven model, but it
  is the same routine applied to each surface.
- **Fixed or floating point.** Every calculation decoded so far (gauges, recordings,
  terrain, sound) is 16.16 fixed point with `imul` / `shrd 16`. If the flight model is
  too, a port can be exact to the bit with 64-bit integers. If it uses the x87, results
  will match to a tolerance unless its 80-bit arithmetic is reproduced.
- **Its time step.** Fixed, or the frame's? This sets `EngineInfo::step`, and a
  frame-dependent model would make the recordings depend on the machine they were made
  on.
- **Code that changes at run time.** About 1000 bytes of the code object differ between
  the file and a running game (`dosbox_map.py --diff`). If any of those are in the
  flight model, it has to be read from a dump, not from the file.

## Two ways to get a black box

**A. Port it.** Read the model's code and write it again as C++ behind `FlightEngine`,
function by function, keeping the game's arithmetic. The result has no dependency on the
executable, runs anywhere, and can be read and fixed. It does not need to be understood
to be correct, only to be checked.

**B. Host it.** Load `FLIGHT.EXE` from the player's own game files at run time and run
the model's routines in an x86 emulator, with its globals as the state. No porting
errors, but it needs an emulator in the program (and an x87 one if the model uses
floating point), it is slower, and it ships nothing that can be read.

The recommendation is A for the engine and B as the test: an emulator harness that runs
one step of the original code on a given state is the oracle that a port is checked
against, step by step. The harness is a development tool and need not ship. Either way
the engine reads its aircraft parameters from the player's game files; no game code or
data goes into the repository.

## The shape of the port

- **No globals.** The original keeps the flight model in globals, one aircraft at a
  time. In the port every one of them becomes a member of a state struct that the engine
  owns, so several aircraft can fly at once and an engine can run on its own thread.
  The address of each global stays in a comment, for checking against dumps.
- **One source, two number types.** If the model is 16.16 fixed point, it is written as
  templates over the number type ([`fufixed/Scalar.h`](../src/fixed/include/fufixed/Scalar.h)) and built twice. With `Fixed16` it does the
  game's arithmetic to the bit; that build is the one checked against the oracle. With
  `float` it is the same formulas without the 1/65536 grain or the overflow at 32768;
  that build can only be checked to a tolerance, and in aerobatics it will drift from
  the fixed build within seconds, as any two floating-point builds would. The game's
  constants go in by their bits (`scalarFromRaw<S>(0x9CCCC)`), so both builds start
  from the same numbers.
  - Where this stops: code that leans on the representation. Shifts used as divisions,
    values that are meant to wrap, table look-ups indexed by an angle's bits, and
    formats other than 16.16 (the recordings' rotation rows are 1.6 % short of unit
    length, which hints at one) each need a small named operation with a fixed and a
    float version, not a plain operator.
  - If the model turns out to use the x87 after all, the templates are still the way to
    choose between float and double; `Fixed16` is then not needed.
- **A fixed step**, whatever the original does: `EngineInfo::step`. If the original
  steps with the frame time, the port takes the step as a parameter and the validation
  shows which step the recordings were made with.

## Steps

1. **Find the step.** List the code that writes `0x156BC8`, `0x156BD4` and `0x156BA0`
   (`flight_exe.py xrefs`), drop the playback and recorder ranges, and confirm the rest
   in DOSBox with write breakpoints on those addresses while flying
   (`dosbox_map.py --breakpoints` gives the run-time addresses). Follow the callers up
   to the main loop (`src\flite\mainloop.cc`) to see what is called per frame, in what
   order, and with what time step.
2. **Find the inputs.** Who writes `0x18A190`–`0x18A19C`: that is the path from the
   joystick to the control values, which replaces the provisional `ControlScaling`
   (`AircraftState.h`). Likewise from the lever `0x18A194` to the engine speed `0x1ACD3C`.
3. **Decode the parameters.** The layout of `0x1a9a`–`0x1a9e`, from the code that reads
   them. This becomes a reader in `fuview_core`, like every other format. Settle the
   line-only models at the same time, two ways: which code loads their ids (the flight
   model's set-up, or only the renderer), and whether their polylines trace the wing,
   tailplane and fin of the five aircraft when drawn over the aircraft models. If they
   are the model's surfaces, the textbook model can use them too, in place of its own
   strips.
4. **Take stock of the state.** Every global the step reads or writes is the model's
   state. That list is what `reset()` has to fill from an `AircraftState`, and it shows
   what a recording's sample leaves out (the status records in the recordings, not yet
   decoded, may hold part of it).
5. **Build the oracle.** A harness that maps the executable (`le_load.py` already
   applies the fixups), sets the state and the controls, runs the step and reads the
   state back. Feed it states from recordings and from DOSBox dumps.
6. **Port, checking each function** against the oracle on the same inputs, to the bit if
   it is fixed point.
7. **Validate.** Run `validate()` over all the recordings for `fu1995`, `simple` and
   `ballistic`. The port should follow them far more closely than `simple`; what is left
   over is what the recordings do not hold. Then fly it.

Steps 1 to 4 are reading and can be done from the executable and the dumps alone. They
also decide whether the rest is a week or a month, so they come before any code.

## What is needed to start

- `FLIGHT.EXE` (the DOS version that the addresses in `FORMATS.md` refer to);
- the `RECORD` folder and `GENPILE/MODELRES.RES`, or the whole CD image;
- helpful, not required: a DOSBox dump taken in flight (`MEMDUMPBIN ds:0 2000000`), and
  later one each on the ground, in a stall and in a spin.

Game files are never committed; the work reads them from wherever they are kept.
