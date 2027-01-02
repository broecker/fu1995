# The flight instructor's analysis

In a lesson, Flight Unlimited's instructor watches the student fly a maneuver: it
follows the lesson's script step by step (level, dive for speed, the pull, each
quarter of the loop, ...), says lines and shows hints on the panel as it goes, records
penalties, and grades the maneuver at the debrief. This is about doing the same here,
in two ways behind one interface, as with the flight engines: the game's own judgement,
carried over from `FLIGHT.EXE`, and homegrown ones that may do better.

What the game's data and code hold is in [FORMATS.md](FORMATS.md), "Lesson scripts";
this document is about the interface and the plan.

## The interface

`src/instructor` (`fuview_instructor`, namespace `fuinstructor`; on top of
`fuview_core` and `fuview_engine`):

| file | what |
|---|---|
| `LessonAnalyzer.h` | the interface; `LessonSetup`, `LessonEvent`, `LessonProgress`; `analyzeRecording()` |
| `AnalyzerRegistry.h` | analyzers by id |
| `LessonFollower.h` | an analyzer on a live flight, at the interval it wants |
| `Fu1995Analyzer.h` | `fu1995`: the game's lesson code |
| `tests/test_instructor.cpp` | unit tests, on made-up lessons and flights |

An analyzer is a black box like a flight engine, but it only watches:

    analyzer.reset(setup);                // a lesson, flown by whom
    every step:
      analyzer.update(state, controls);   // fuengine::AircraftState, Controls
      analyzer.events();                  // what happened in this update
      analyzer.progress();                // where it is now
    at the debrief: analyzer.grade();     // fu::LessonGrade, if it grades

- **The setup** names the lesson and its script, the aircraft, who flies (the
  *instructor*, for a demonstration: the game narrates and drives the panel but grades
  nothing; or the *student*, with one of two runs of lines picked by past scores), the
  area's highest ground (the lesson's altitude is measured from it) and the lesson's
  demo recording, for analyzers that compare a flight with it.
- **Events**: the script moved on to a step; the instructor says a line (of a run) or
  speaks up unbidden; the panel shows an item in a slot (phase, stick, rudder, airspeed, throttle); a
  penalty against a step; the maneuver aborted; the debrief. Events can carry text,
  for homegrown analyzers whose words aren't the game's, and say when they rest on a
  guessed rule.
- **Progress**: waiting, running, ended, aborted or unsupported (at a step the analyzer
  can't follow); the step; how far along the scored part of the maneuver, 0 to 1 (from
  the script's "begin" to its debrief; an analyzer that knows better refines it between
  steps); the panel as it is now.
- `analyzeRecording()` runs an analyzer over a recorded flight (a demo, or a student's
  attempt), stepping at the analyzer's rate (the game's lesson code runs at 20 Hz)
  between the samples, as the game does on a replay.

Because an analyzer only watches, several can follow one flight side by side: the
game's and a homegrown one, to compare. Switching is a matter of whose output is
shown. The lesson around the maneuver (the briefing, the instructor taking the controls
for the demo and handing them back) is the program's: it resets an analyzer for the
instructor while the demo replays, and for the student when the student flies.

- `LessonFollower` does the same for a live flight: it takes every step of the flight
  engine (`Simulation::keepSteps()` / `takeSteps()`, also from the simulation's thread, so
  a slow frame loses nothing) and interpolates between them at the analyzer's rate.
- **Hints** (`LessonProgress::hints`): what to correct now, in words, the largest error
  first. `fu1995` makes them of the errors in the panel's slots 1-3, which the penalties
  are made of: slot 2 above 0 is the nose too far up in the aircraft's own frame, slot 1
  rolled too far right (in a roll: its rate), slot 3 the nose too far right. These are not
  the game's hints, whose conditions aren't decoded. A unit test turns the aircraft as
  each hint says and checks that the error shrinks.

- **Guidance** (`LessonProgress::guidance`): the same errors as an attitude, for the
  game's arrow and stick symbols (`fu/FuLessonArrow.h`; [FORMATS.md](FORMATS.md),
  "The arrow and the stick symbols"). `flight_unlimited` draws the arrow before the pilot's eye
  in every view, and the symbols nearer the middle than the game, clear of its windows.
- **The trail's colour** (`LessonProgress::worstError`): the largest error in any slot. The
  view of the flight path (`fu/FuFlightTrail.h`; [FORMATS.md](FORMATS.md), "The
  flight path's view") is green up to 8, as in the game. The game drops a crumb every
  fourth frame, so its trail's length depends on the computer; ours is always 15 s.

`flight_unlimited`'s Lesson window (`src/flight/FlightLesson`) flies a lesson as the student with
the analyzer picked there. `InstructorVoice` speaks the lines, one after another; at most
two wait, then the oldest is dropped (ours: how the game handles a line said over another
isn't decoded). While it speaks the analyzer makes no remarks, as in the game
(`setVoiceBusy()`). The comments of the debrief are text only: their clips aren't decoded.

After a failed maneuver the lesson starts again by itself, as in the game
([FORMATS.md](FORMATS.md), "Between two tries"): `LessonBreak` keeps the 2 s, the tip and
the climb back when the airplane was too low. The game goes on like this after a finished
maneuver too; here that stays on the score until T. It doesn't offer the demo again after
bad scores. The student's
lines are always the first of the two runs, since the scores of earlier flights aren't looked up.

The first time in a lesson the instructor demonstrates it, as the game's modes 11 to 13 do
([FORMATS.md](FORMATS.md), "The demonstration"). `Flight::startDemo()` sets the student's
flight aside and replays `DEMO.nn` with the `replay` engine; the analyzer runs on it as
`Flyer::Instructor`, so it narrates and grades nothing. `placedDemo()` (`FuRecording.h`)
decides where it flies. Ours, not the game's: the student's try starts by itself 3 s after
the last line of the demo's script, or when the recording ends, and "first time" means since
the program started, as the logbook isn't read for it.

The viewer follows a demo with the analyzer picked in its lesson panel; the game's
demo step times, checked against DOSBox, are in `tests/test_formats.cpp` (with the game
files).

## `fu1995`: the game's analyzer

`Fu1995Analyzer` is the interpreter at `0x545E0` and its checks, ported to the bit
(`fu1995::interpretFrame`, `Fu1995Checks.h`): each 1/20 s it clears the panel, tracks
the aircraft, runs the step's check and every step it goes on to, and the manager
accumulates the penalties. Ported: the steps that go on by themselves (begin, say,
wait, back), the climb, the dive for speed, fly level, the loop (the pull and its
checkpoints), rolls (the start, the checkpoints, the point of a point roll), the holds
(inverted, knife edge), 45° lines and the rolls on them, vertical lines, the hammerhead,
the spins, the snaps, the turns, the tail slide, the vertical roll, the rolling turn, the
level game and the debriefs with their exit: every step type the 35 lessons use. (Lessons
3 and 34 are only demos, and lesson 32 is unfinished in the game: it says "Under
construction!" and never ends.) So it follows a lesson as the game does, shows what the
game's panel shows (Panel events), says what it says (Say; Remark for the instructor speaking up), records the step penalties
(Penalty, as each step is left), aborts as it aborts (Abort, with the reason), and
grades the student at the debrief with `fu::gradeLesson`, on the altitude and
heading off the entry as the debrief's first frame takes them.

It gets an `AircraftState`, not the game's samples: the axes, position, velocity and
acceleration go into the game's 16.16 numbers as they are, the roll rate is
`angularVelocity.y`, and without an acceleration (recordings don't hold one) the part
along the up axis comes from the load, as the game's playback works it out. On the
game's own flight model, `research/oracle/analyzertest` measures what that input costs
(below); the rest is exact.

The demonstration's climb passes at once (the game lifts the airplane first), its
voice is never free for a remark (the recorder plays), and the game skips its
debrief (the interpreter's flag, `0x544EC` from mode 13), so it isn't graded.

Not in yet, and what the student's side needs:

1. **The panel's hints**: which condition puts "push forward more", "pull back more"
   and the others in which slot. What the ported checks show is known (slot 0 says
   what is checked, slot 5 warns of a roll the wrong way, the debrief's lines of text
   are item 38 in slots 1–3; FORMATS.md), and the errors are in the slots' values
   (`Fu1995Analyzer::checks()`); the items behind the errors are not.
2. **After an abort** the manager restarts the lesson or retries the maneuver from its
   first step (not decoded): the analyzer stops at the abort.
3. **The extra penalty** at the manager's `+0xC1F`: nothing in the code is found to
   write it; the grade takes 0.
4. **The engine's axes**: the `fu1995` engine publishes its attitude from the float
   quaternion, normalized, where the game builds its own matrix in 16.16 (from the
   aircraft step `0x60724`); they differ by about 0.2° (0.5° at most), which is what
   is left of the analyzer's differences from the game. Publishing the game's matrix
   would close that.

## Progress: the lesson code in the oracle (December 2026)

From dumps taken while the student flies a lesson (loop, two-point roll, snap, rudder
turn), `research/oracle/lessontest` runs the game's own lesson code natively, fed by the
game's own flight model, frame by frame, as the main loop does:

1. the aircraft step `0x60724(position 0x156BC8, velocity 0x156BD4, &frame time)` (from
   `0x621FD`): the flight model's frame `0x36BB4`, then the position, velocity and
   attitude matrix (`0x156BA0`) out;
2. the sample the lesson reads: the manager keeps the aircraft's recent samples in a
   history at `+0x1D4` (0x68-byte records: the frame's length, position `+0x10`, the body's velocity
   `+0x1C`, the matrix transposed `+0x28`, the body's acceleration `+0x58`; filled by
   `0x11D80`; count `+0x364`, current `+0x368`, so `+0x53C` from the manager). The main
   loop's `0x51CE8` (eax the manager, edx the position, ebx the matrix, ecx the
   address of the frame's length) adds one and copies the airspeed, height and load into the manager;
   with the flight model's roll rate, that is all the lesson code knows of the aircraft;
3. the manager's frame `0x4DA98(manager, &clock)` (the lesson's own clock, `+0x3B` of the
   lesson object): the tracking (`0x56344`, `0x56294`), the panel, the mode's handler,
   which in mode 3 runs the interpreter (`0x545E0` through `0x544FC`).

With the stick held back from the loop lesson's "begin pull", the game's instructor goes
through the pull and the checkpoints, the panel says "looping...", and penalties grow
where the loop stalls. Next: probe each check with chosen flights to decode its
penalties and hints, and port them into `fu1995`.

**A whole lesson, judged and graded by the game.** `lessontest --pilot` flies the lesson
by the script's step types (climb, dive for speed, level, a steady pull through the loop,
level again) and `--from-step N` rewinds the lesson to an earlier step. From the loop's
level dump rewound to the dive, the game's own code took the flight through every
checkpoint to the debrief and graded it: score 71, debrief item 4, 46 m low, 1° left.
Disk access is stubbed where the lesson reaches it: sound (`0x1D704`), the instructor's
clips (`0x1C0E4`), resources (`0x407D0`, a placeholder string: the debrief formats
coaching lines from `0x25C` with it) and the abort's screen (the manager's method
`0x4D8DC`, mode 7). A too-hard pull ends in an abort the game's way: reason 7, the loop
past the next checkpoint before this one counted.

**The grade, to the bit.** That flight exposed a difference: `gradeLesson` said 70. The
game computes in 16.16 and divides the altitude by 5 as an integer; `gradeLesson` now
does the same, with the shared `Fixed16` (`src/fixed`, whose divisions saturate as the
game's divide-error handler makes them), and `research/oracle/gradetest` checks it
against the game's routines on random penalties for all 35 lessons: over 137,000
grades, all four debrief types, no difference. It also matches the seven loops flown in DOSBox (four from 2026-12-20:
scores 3.6, 6.6, 6.4 and 5.8). The game shows the altitude as metres × 3.28, truncated.

**The loop's checks, to the bit.** With `lessontest --engine` the port of the flight
model flies the game's lesson code: its state goes into the game's memory each frame,
and every frame, panel and penalty matches the game's own flight model on all four
dumps. Reading the code behind the loop lesson's steps (FORMATS.md, "What the checks
measure") gave how a step is scored: each check writes signed errors into panel slots
1–3, and every frame the manager adds |error| to the step's running mean, errors of 3
or less as 0. The loop's checkpoints judge roundness (the normal acceleration against
what a circle of the curvature flown a radian into the loop needs at this speed, times
3) and staying in the plane (the bank near level, the up axis's bearing near vertical);
fly level judges the climb, split by the bank, and the bank.

`fuinstructor/Fu1995Checks.h` ports them on the game's own numbers: the tracking, the
level test, the plane check, the start of the pull and the checkpoints, and the
penalties. `research/oracle/checktest` flies lessons with the probe pilot set
differently each run (pull, aileron and rudder in the loop, level flight held off
level, a third of the runs rough enough to abort) and compares everything the port
computes with the game, frame by frame: 1,200 flights on the four dumps, about 970,000
frames, identical, aborts and their reasons included. The exceptions are 37 frames with
the nose within about a degree of vertical, where the game's arcsine reads past its
tables into its own code; `fufixed::lg::atan2InTables` says which.

**The climb, dive, rolls and holds, to the bit** (2026-12-21). Read the same way from
the two-point roll lesson's steps, and ported with what the checks show on the panel
(slot 0's item for every check, slot 5's warning, the record of them per step), the
instructor's remarks (when, not which of the three clips), the per-frame panel clear,
and fly level's own handler around the level test. `checktest` now covers types 4, 7,
9–15 and 41 (`--lesson N` flies another lesson's script from a dump, `--lower M`
starts lower so the climb has work to do, `--busy P` makes the instructor's voice busy
at random): about 1,300 flights through 18 lessons on all four dumps, identical apart
from the frames past the arcsine's tables. The pilot rolls with the aileron held,
holds the bank at a point, inverted or on a knife edge, and flies the whole two-point
roll lesson to a grade (61).

**The analyzer on the game's checks** (2026-12-21). The interpreter's frame is ported
too (`fu1995::interpretFrame`: the steps a frame runs one after another, begin on
step 0, say and wait, the debriefs' exit and the grade's inputs), and `checktest` now
compares whole frames of it with the game's, every field the port keeps: whole lessons
from the climb to the debrief on the loop and two-point roll dumps, identical apart
from the arcsine's frames. `Fu1995Analyzer` runs it. `research/oracle/analyzertest`
flies lessons with the probe pilot and feeds the analyzer the `fu1995` engine's
`AircraftState` of each frame, as a host would, next to the game's code on the same
flight. About 380 flights through 8 lessons: on the same step in 99.9% of the frames, a
step entered in the same frame 96–99% of the time and within two frames 99.8%; 159
flights graded by both, 138 with the same score and 21 one point apart (the loop's
roundness takes the most from the engine's axes), the same debrief line in all;
aborts the same, with the same reason, but one in 22.

**The hammerhead, spins and 45° lines, to the bit** (2026-12-23). From three more dumps
(the hammerhead at "begin pull", the spin in level flight, the 45° climbing roll at the
start of its roll): types 16, 17, 21–26, 32 and 34–36, with the sample history the end of
a spin reads. The rules fitted to the demos are gone. The probe pilot now flies vertical
lines, the pivot, 45° lines with rolls, and the stall, spin and recovery. `checktest`, 19
settings through lessons 5, 6, 9, 12, 14, 16–20, 22, 24–27 and 31: 2,120 flights, about 2.4
million frames, identical apart from the frames past the arcsine's tables. The inverted
hammerhead and vertical parts of lessons 26 and 27 were not reached: the pilot aborts in
the loop before them. `analyzertest`, 270 flights through 8 lessons: 107 graded by both,
102 with the same score and 5 one point apart, the same debrief line in all, and all 32
aborts the same. One flight the game graded the analyzer did not finish: a hold's timer
started over on the engine's slightly different axes.

What came out of the code (FORMATS.md has the tests): the hammerhead's line ends on the
climb rate, not the airspeed; a 45° line is judged by the nose, not the flight path; a
spin's checkpoints cost no points; and the game never counts a spin as started if it is
entered heading within 16° of due east, which the port reproduces.

**The snaps and turns, to the bit** (2026-12-24). From a dump of the snap roll at its start
and one of the rudder turn: types 27–31. `checktest` through lessons 1, 5, 6, 12, 14–16,
21, 23, 24 and 30, 15 settings and 840 flights: identical apart from the frames past the
arcsine's tables. `analyzertest`, 300 flights through lessons 1, 15, 21, 23 and 30: 118
graded by both, 113 with the same score and the rest within two points, the same debrief
line in all. Of 66 aborts 63 were the same. The three others, and one flight that only the
game graded, passed a threshold by a hair on one side: a rate or an angle that differs in
its last digits, from the engine's axes.

A snap is judged only by whether the wing is stalled, not by its roll rate or where it
points, and the game's slips are kept: the inside snap's error grows towards the stall,
and rolling into a turn ends when the bank is off, not on. A slow flat turn, near 0.05
rad/s, may not count as started.

The demos of the hammerhead and half Cuban, which moved from fitted rules to the ported
checks on 2026-12-23, keep the game's step times: `tests/test_formats.cpp` passes on the
game's files.

**The last lessons, to the bit** (2026-12-24). The tail slide, the vertical roll, the
rolling turn, level under a speed and the level game (types 5, 6, 8, 20, 37–40 and 51),
from the code in the dumps above, with no dump of their own lessons. `checktest`, over
900 flights through lessons 2, 8, 28, 29, 32 and 33 and again through 5, 14–16, 1, 21 and
24: identical apart from the frames past the arcsine's tables. The probe pilot seldom
gets through the vertical roll lesson: 13 of 200 flights reached its last level flight or
debrief. `analyzertest`, 300 flights through lessons 2, 8, 28, 29 and 33: 109 graded by
both, 104 with the same score and 5 one point apart (all in lesson 8), the same debrief
line in all, and 70 of 72 aborts the same; the other two were a loop's checkpoint skipped
in the game and not in the analyzer.

## Plan

**Run the game's lesson code on a dump.** The flight model was ported to the bit by
running `FLIGHT.EXE`'s own routines natively on a DOSBox memory dump
(`research/oracle`): states in, results out, compared with the port step by step. The
lesson code is a smaller version of the same problem. With a dump taken while the
student flies a lesson, the oracle can set the aircraft's state, call the interpreter
(`0x545E0`) once per frame and read back the step, the panel slots and the three
penalty tables (`+0x1823`, `+0x1923`, `+0x1A23`). That turns each check into a function
to probe with chosen states, rather than something to infer from a few dumps, and gives
a reference for the port that needs no game run. Its calls into the sound and the panel
drawing are hooked out, as `bind.h` does for the flight model.

What it needs: a dump that starts at linear 0 (like dumps A and B), taken in a lesson
while the student flies (the manager's mode 3), ideally the loop lesson at its
"fly level" step before the pull. Other lessons' scripts are loaded with it (the
loader copies all 35), so one dump may serve them all; the hammerhead, spin and 45°
climbing roll were decoded from dumps of their own lessons.

**Collect graded flights.** Recordings of lesson attempts with the game's score and
debrief line (or a dump at the debrief) are to the analyzers what the recorded tracks
are to the flight engines: `analyzeRecording()` on each, the grade against the game's.

**A homegrown analyzer.** The lesson's demo is the reference: align the student's
flight with it by attitude and flight path (time-warped, so the speed may differ), which
gives a continuous position along the maneuver; the deviations from the demo at that
position (bank, pitch, heading, speed, g) give penalties; their sign and the stick give
hints in plain words. It needs no decoding, works for every maneuver with a demo, and can
be compared with `fu1995` on the same flights.
