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
| `Fu1995Analyzer.h` | `fu1995`: the game's lesson code, as far as it is decoded |
| `tests/test_instructor.cpp` | unit tests, on made-up lessons and flights |

An analyzer is a black box like a flight engine, but it only watches:

    analyzer.reset(setup);                // a lesson, flown by whom
    every step:
      analyzer.update(state, controls);   // fuengine::AircraftState, Controls
      analyzer.events();                  // what happened in this update
      analyzer.progress();                // where it is now
    at the debrief: analyzer.grade();     // fuview::LessonGrade, if it grades

- **The setup** names the lesson and its script, the aircraft, who flies (the
  *instructor*, for a demonstration: the game narrates and drives the panel but grades
  nothing; or the *student*, with one of two runs of lines picked by past scores), the
  area's highest ground (the lesson's altitude is measured from it) and the lesson's
  demo recording, for analyzers that compare a flight with it.
- **Events**: the script moved on to a step; the instructor says a line (of a run);
  the panel shows an item in a slot (phase, stick, rudder, airspeed, throttle); a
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

The viewer follows a demo with the analyzer picked in its lesson panel; the game's
demo step times, checked against DOSBox, are in `tests/test_formats.cpp` (with the game
files).

## `fu1995`: the game's analyzer

`Fu1995Analyzer` is the interpreter at `0x545E0` and its checks as far as they are
decoded: the step conditions of level flight, 45° lines, loops, rolls and hammerheads
(checked against the game's step changes in five demos; 15 of the 35 demos run to their
debrief), the climb and dive, the lines said. It replaced `fuview::followLesson` and
gives the same results to the bit (checked on 4,000 random scripts over random flights,
every followed step type passed hundreds of times).

Not in yet, and what the student's side needs:

1. **The checks' penalties.** How the debrief adds them up is known and checked
   (`fuview::gradeLesson`), and so is how a step's penalties are made (the mean of
   its errors). The checks of fly level, the climb, the dive, the loop, the rolls
   (start, checkpoints, point) and the holds (inverted, knife edge) are ported to the
   bit (`Fu1995Checks.h`, below); the other maneuvers' are not, and `fu1995` doesn't use
   the ported ones yet: it doesn't grade (`AnalyzerInfo::grades` is false).
2. **The panel's hints**: which condition puts "push forward more", "pull back more"
   and the others in which slot. What the ported checks show is known (slot 0 says
   what is checked, slot 5 warns of a roll the wrong way; FORMATS.md), and the errors
   are in the slots' values; the items behind the errors are not.
3. **The steps it can't follow yet**: spins (32–36), snaps (30, 31), the tail slide
   (20), turns (27–29), the vertical roll (37, 38) and the rolling turn (39, 40); the
   pivot and vertical lines are guessed. Point rolls (12) and the holds (14, 15) are
   decoded in `Fu1995Checks.h` but not followed by `fu1995` yet.
4. **The aborts** (known: 0, a roll's climb off by more than 6 tolerances; 3, out of
   the loop's plane or the wings past 90° from a hold; 7, a skipped checkpoint, the
   climb more than 60° off in a roll, a point rolled back past 90°, a knife edge off by
   more than 9 tolerances), what the manager does after one (restarts the lesson, or
   retries the maneuver from its first step), and the extra penalty at the manager's
   `+0xC1F`.
5. **The student's climb**: the game climbs to the larger of 100 m and the lesson's
   altitude above the area's highest ground (`0x55018`), not their sum as `fu1995`
   guesses now; to fix when it uses the ported checks.

## Progress: the lesson code in the oracle (December 2026)

From dumps taken while the student flies a lesson (loop, two-point roll, snap, rudder
turn), `research/oracle/lessontest` runs the game's own lesson code natively, fed by the
game's own flight model, frame by frame, as the main loop does:

1. the aircraft step `0x60724(position 0x156BC8, velocity 0x156BD4, &frame time)` (from
   `0x621FD`): the flight model's frame `0x36BB4`, then the position, velocity and
   attitude matrix (`0x156BA0`) out;
2. the sample the lesson reads: the manager keeps the aircraft's recent samples in a
   history at `+0x1D4` (0x68-byte records: time, position `+0x10`, the body's velocity
   `+0x1C`, the matrix transposed `+0x28`, the body's acceleration `+0x58`; filled by
   `0x11D80`; count `+0x364`, current `+0x368`, so `+0x53C` from the manager). The main
   loop's `0x51CE8` (eax the manager, edx the position, ebx the matrix, ecx the game's
   clock's address) adds one and copies the airspeed, height and load into the manager;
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
loader copies all 35), so one dump may serve them all; a spin or snap lesson's dump is
the fallback if their checks keep state the loop's doesn't set up.

**Collect graded flights.** Recordings of lesson attempts with the game's score and
debrief line (or a dump at the debrief) are to the analyzers what the recorded tracks
are to the flight engines: `analyzeRecording()` on each, the grade against the game's.

**A homegrown analyzer.** The lesson's demo is the reference: align the student's
flight with it by attitude and flight path (time-warped, so the speed may differ), which
gives a continuous position along the maneuver; the deviations from the demo at that
position (bank, pitch, heading, speed, g) give penalties; their sign and the stick give
hints in plain words. It needs no decoding, works for every maneuver with a demo, and can
be compared with `fu1995` on the same flights.
