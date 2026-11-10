"""Find Flight Unlimited in a DOSBox memory dump and read its known globals.

    dosbox_map.py MEMDUMP.BIN [--base LINEAR] [--exe FLIGHT.EXE]
                  [--read ADDR[:COUNT]]... [--breakpoints] [--lesson]

Make the dump in the DOSBox (or DOSBox-X) debugger while the game is running, from
a flat selector (check with SELINFO that its base is 0), e.g.

    MEMDUMPBIN ds:0 2000000

The addresses in docs/FORMATS.md are as research/le_load.py maps FLIGHT.EXE (code at
0x10000, data at 0x130000). DOS/4GW may load the objects elsewhere; this script finds
where by searching the dump for the world-scale setup (FLIGHT.EXE 0x6021C):

    BA 00 00 03 00     mov edx, 0x30000      (3.0 m per texel)
    BB 00 40 00 00     mov ebx, 0x4000
    89 15 <address>    mov [0x1AA12E], edx   (as relocated by the loader)

Its position gives the code shift and its operand the data shift. Every address in
our notes then maps to runtime as address + shift. (Strictly these are offsets in the
selector the dump was made from; with DOS/4GW's flat selectors, base 0, they are linear
addresses. Make the dump big enough to hold both objects: about 2.3 MB past wherever the
loader put them.)

Options:
  --base LINEAR     linear address of the dump's first byte (default 0)
  --exe FLIGHT.EXE  also compare the code in the dump with the exe as relocated by the
                    found shifts (a check that the shifts are right)
  --read ADDR[:N]   print N dwords (default 1) at one of our addresses, e.g. 0x18a190:4
  --breakpoints     print runtime addresses of useful code locations for BP
  --lesson          the lesson in progress: its manager (lesson number, mode, the
                    instructor's six-slot panel, what each step reported) and the
                    script object (the step it is on, its timers, the lesson's steps)
  --diff            with --exe: list the code ranges that differ from the exe (code
                    the game changed at run time, and selector fixups)
  --find V[:TOL]    search the whole dump for 16.16 values within TOL of V (default
                    0.5), at any byte offset outside the code; e.g. --find 160:2 for
                    an airspeed of about 160. Prints our address where it lies in the
                    exe's data
"""
import argparse
import math
import os
import struct
import sys

CODE_BASE, DATA_BASE = 0x10000, 0x130000      # le_load's (the LE file's preferred bases)
CODE_END, DATA_END = 0x120000, 0x23A530       # object ends (vsize)
SIGNATURE = bytes.fromhex('BA00000300BB004000008915')
SIGNATURE_AT = 0x6021C                        # our address of the signature
SCALE = 0x1AA12E                              # its operand: the world-scale global

# Data globals worth looking at: (our address, count, kind, label).
#   kind: fix = 16.16, deg = 16.16 shown also as low-16-bit angle in degrees, i32
GLOBALS = [
    (0x1AA12E, 1, 'fix', 'world scale (m per texel): 3.0 once a world is loaded'),
    (0x18A19C, 1, 'fix', 'elevator (> 0 pitches up)'),
    (0x18A198, 1, 'fix', 'aileron (> 0 rolls left)'),
    (0x18A190, 1, 'fix', 'rudder (> 0 yaws left)'),
    (0x18A194, 1, 'fix', 'throttle lever 0..127 (0 idle, 127 full); '
                         'the glider\'s airbrakes (127 = closed)'),
    (0x14AA14, 1, 'i32', 'current aircraft: 0 Extra, 1 Decathlon, 2 Pitts, 3 Sukhoi, '
                         '4 Grob'),
    (0x1AAA18, 4, 'fix', 'surface struct: aileron, -aileron, elevator, rudder'),
    (0x1AAA28, 1, 'fix', 'surface struct +0x10: the glider\'s airbrake; else engine '
                         'speed (playback stores RPM / 9.49 here)'),
    (0x1AAA34, 1, 'fix', 'surface struct +0x1C: wing-bend value'),
    (0x140094, 10, 'deg', 'model parameters of the last model drawn'),
    (0x19E04C, 1, 'fix', 'altimeter offset, ft, subtracted: reference ground x 3.28 '
                         '- field elevation (0x60F79)'),
    (0x1AC370, 2, 'fix', 'g-meter telltales: highest, lowest g so far (clamped to '
                         '+-10; 0x6CE64)'),
]

# Instrument getters 0x4FC44..0x4FCE4: each stores [global] * scale (- [offset]).
# Playback (0x76CF0..0x76E6A) fills the globals from the recording; in flight the
# flight model does. (global, scale, constant added, global subtracted or 0, label)
GAUGES = [
    (0x1AC615, 0x23B64 / 65536, 0, 0, 'airspeed along the nose, m/s x 2.232 '
                                      '(m/s -> mph; the gauges take it as knots)'),
    (0x1ACA95, 0x1A1F / 65536, 0, 0, 'load, m/s^2 x 1/9.8 -> g'),
    (0x189644, 0x1EAC0 / 65536, 0, 0, 'vertical speed, m/s x 1.917 -> 100 ft/min (true: 1.9685)'),
    (0x189640, 0x347AE / 65536, 0, 0x19E04C, 'altitude z, m x 3.28 - [0x19e04c] -> ft'),
    (0x1AC619, 0x3333 / 65536, 10, 0, 'unknown, x 0.2 + 10'),
    (0x1ACD3C, 0x97D70 / 65536, 0, 0, 'engine speed x 9.49 -> RPM'),
]

# Code locations worth a breakpoint: (our address, label).
CODE = [
    (0x67850, 'draw aircraft with control-surface parameters'),
    (0xC2618, 'draw a model with parameters (interpreter entry)'),
    (0x116F8, 'fill the control-surface struct from the flight model'),
    (0x602A4, 'terrain height at (x, y)'),
    (0x783F0, 'Recording::next_recording_sample'),
    (0x78454, 'Recording::next_recording_status_sample'),
    (0x76489, 'recorder writes a sample\'s controls'),
    (0x76E2E, 'playback writes the controls back'),
    (0x436ED, 'opens towplane.%d'),
    # The lessons (see --lesson and docs/FORMATS.md, "Lesson scripts").
    (0x55A40, 'lesson: load LESSRES.RES into the lesson object'),
    (0x545E0, 'lesson: run the script, once a frame (eax = the lesson object)'),
    (0x54D5A, 'lesson: dispatch a step (ebx = type, esi = the lesson object, '
              '[esi] = step)'),
    (0x546A8, 'lesson: the step just changed (esi = the lesson object, [esi] = '
              'the new step); fires once a step'),
    (0x17530, 'lesson: say a line (type 47)'),
    (0x18AA8, 'lesson: say one of ecx prompts (edx = first clip, ebx = line)'),
    (0x54DA0, 'lesson: report (edx = slot 0..5, ebx = item) -> 0x4D978'),
    (0x54D70, 'lesson: report and show (edx = slot, ebx = item) -> 0x4D928'),
    (0x54DC0, 'lesson: abort the maneuver (edx = reason 0..8)'),
    (0x2D480, 'lesson: set a panel slot (eax = panel, edx = slot, ebx = item)'),
    (0x59910, 'lesson: the drift check every maneuver step makes (> 60 deg aborts)'),
    (0x593D8, 'lesson: a roll checkpoint (edx = checkpoint)'),
    (0x53260, 'lesson: a snap checkpoint (reads the elevator)'),
]

# The lessons. The manager object holds the lesson number and the instructor's
# method table (FLIGHT.EXE 0x4D306 stores 0x4FBD0 at +0x1B7A), so a dword equal to
# 0x4FBD0 + the code shift marks it. Offsets as the code uses them.
LESSON_VTABLE, MGR_VTABLE = 0x4FBD0, 0x1B7A
MGR_LESSON, MGR_MODE, MGR_RUN = 0x190, 0x1B3F, 0x1B5F
MGR_SCRIPT = 0xC1B          # pointer to the lesson object (its first dword: the step)
MGR_PANEL = 0x5A5           # the instructor's panel: six slots (0x2D480)
PANEL_ITEMS, PANEL_ON, PANEL_SINCE, PANEL_TOTAL, PANEL_NOW = 0x5D0, 0x600, 0x606, 0x61E, 0x63E
# Each slot's items are text objects, 41 a slot (0x2DC28 draws them): pointers at
# panel + 0x100 + slot * 0xA4 + item * 4. An object starts with its string (u16 line,
# u16 table: all in 0x226) and holds a pointer to the text at +0x18. The game builds
# them at 0x2D1xx..0x2D3xx.
PANEL_TEXTS, PANEL_SLOT, ITEMS, TEXT_PTR = 0x100, 0xA4, 41, 0x18
MGR_FAULTS = 0x1223         # item reported, by slot (x 0x100) and step (x 4)
# The grade (0x4F2A8, 0x4F750; fuview::gradeLesson): three penalties a step, 16.16,
# and what the debrief computed from them.
MGR_PENALTIES = (0x1823, 0x1923, 0x1A23)
MGR_GRADE = [(0x1B4F, 'score (shown / 10)', 1), (0x1B53, 'debrief: score item '
             '(100 heading, 101 altitude)', 1), (0x1B57, 'its penalty', 65536),
             (0x1B5B, 'altitude off the entry, m', 1),
             (0x1B4B, 'heading off the entry, deg (+: left)', 1),
             (0xC1F, 'extra points off', 1)]
SLOTS, STEPS = 6, 64
# The lesson object (esi in the interpreter); per-lesson copies of LESSRES.RES.
LO_MGR = 0x63
LO_TYPES, LO_OPTIONS = 0x9F, 0x95F          # bytes, lesson * 64 + step
LO_VALUES, LO_PARAMS = 0x121F, 0x351F       # dwords, lesson * 0x100 + step * 4
LO_ALTITUDES, LO_LAST = 0x581F, 0x58AB      # dwords, lesson * 4
LO_WEIGHTS, LO_SCORES = 0x59C3, 0x7CC3      # dwords, lesson * 0x100 + step * 4
LO_TIMES = [(0x37, 'step started'), (0x3B, 'now'), (0x3F, 'last prompt'),
            (0x5F, 'waits until'), (0x43, '+0x43'), (0x47, '+0x47'),
            (0x5B, '+0x5B (a rate)'), (0x0A, '+0x0A (an angle)'),
            (0x0E, '+0x0E (the reference the drift check uses)')]


def find_shifts(dump, base):
    """(code shift, data shift, position of the signature) or raises."""
    hits = []
    i = dump.find(SIGNATURE)
    while i >= 0:
        hits.append(i)
        i = dump.find(SIGNATURE, i + 1)
    if not hits:
        raise SystemExit('the world-scale setup (BA 00 00 03 00 BB 00 40 00 00 89 15) is '
                         'not in the dump: is FLIGHT.EXE running, and does the dump start '
                         'at linear 0 (or pass --base)?')
    if len(hits) > 1:
        print(f'warning: {len(hits)} copies of the signature; using the first', file=sys.stderr)
    at = hits[0]
    operand = struct.unpack_from('<I', dump, at + len(SIGNATURE))[0]
    return base + at - SIGNATURE_AT, operand - SCALE, base + at


class Memory:
    def __init__(self, dump, base, code_shift, data_shift):
        self.dump, self.base = dump, base
        self.code_shift, self.data_shift = code_shift, data_shift

    def runtime(self, addr):
        """Runtime linear address of one of our addresses."""
        if CODE_BASE <= addr < CODE_END:
            return addr + self.code_shift
        if DATA_BASE <= addr < DATA_END:
            return addr + self.data_shift
        return addr  # outside the exe's objects: taken as linear

    def linear(self, addr):
        """Dword at a runtime linear address, such as a pointer read from memory."""
        at = addr - self.base
        if not 0 <= at <= len(self.dump) - 4:
            return None
        return struct.unpack_from('<i', self.dump, at)[0]

    def dword(self, addr):
        at = self.runtime(addr) - self.base
        if not 0 <= at <= len(self.dump) - 4:
            return None
        return struct.unpack_from('<i', self.dump, at)[0]


def state(mem):
    """The aircraft's state: what the recorder samples, and the load."""
    def fix3(addr):
        v = [mem.dword(addr + 4 * k) for k in range(3)]
        return None if None in v else [x / 65536 for x in v]
    pos, vel = fix3(0x156BC8), fix3(0x156BD4)
    load = mem.dword(0x1ACA95)
    print('aircraft state (what the recorder samples; metres, x east, y north, z up):')
    if pos:
        print(f'  0x156bc8 position   ({pos[0]:.1f}, {pos[1]:.1f}, {pos[2]:.1f}) m  '
              f'(the recorder subtracts [0x1acd58] from z)')
    if vel:
        speed = math.sqrt(sum(c * c for c in vel))
        print(f'  0x156bd4 velocity   ({vel[0]:.2f}, {vel[1]:.2f}, {vel[2]:.2f}) m/s')
        print(f'           speed      {speed:.1f} m/s = {speed * 3.6:.0f} km/h = '
              f'{speed * 1.94384:.0f} kn (over the ground: airspeed unless there '
              f'is wind)')
        print(f'           vertical   {vel[2]:+.1f} m/s = {vel[2] * 196.85:+.0f} ft/min')
    if load is not None:
        print(f'  0x1aca95 load       {load / 65536:.2f} m/s^2 along the up axis = '
              f'{load / 65536 / 9.8:.2f} g')
    rows = [fix3(0x156BA0 + 12 * k) for k in range(3)]
    if vel and None not in rows:
        print('  0x156ba0 rotation   rows ' + '  '.join(
            '(' + ', '.join(f'{c:+.3f}' for c in r) + ')' for r in rows))
        dot = lambda a, b: sum(x * y for x, y in zip(a, b))
        cols = [[rows[i][k] for i in range(3)] for k in range(3)]
        # Column 0 points aft: the recorder stores its negation as the sample's
        # forward row (0x763E6), and playback sets [0x1ac615] = -velocity . column 0.
        print(f'           along the nose {-dot(vel, cols[0]):.1f} m/s '
              f'= {-dot(vel, cols[0]) * 1.94384:.0f} kn (-velocity . column 0; '
              f'what playback stores as the airspeed)')
    print()
    print('instrument inputs (the getters at 0x4fc44..0x4fce4 scale these for the gauges):')
    for addr, scale, add, offset, label in GAUGES:
        v = mem.dword(addr)
        if v is None:
            continue
        sub = mem.dword(offset) / 65536 if offset else 0.
        shown = v / 65536 * scale + add - sub
        print(f'  {addr:#08x} {v / 65536:10.3f}  -> {shown:9.2f}  {label}')
    airspeed_needle(mem)
    altimeter(mem)
    print()


def altimeter(mem):
    """The altimeter reference (0x60F79..0x60FB1, at world set-up):
    [0x19E04C] = height(reference point) x 3.28 - elevation, with the elevation a
    whole number of feet at [[0x1AA17C] + 0x134]. The altimeter shows
    z x 3.28 - [0x19E04C], so on the reference ground it reads the elevation."""
    world, offset = mem.dword(0x1AA17C), mem.dword(0x19E04C)
    if not world or offset is None:
        return
    elev = mem.linear(world + 0x134)  # a runtime pointer: no shift
    if elev is None:
        return
    ground = (offset / 65536 + elev) / 3.28
    print(f'  altimeter: field elevation {elev} ft = {elev * 0.3048:.0f} m '
          f'([[0x1aa17c] {world:#x}] + 0x134); reference ground at z = {ground:.1f} m, '
          f'so altitude = z {elev / 3.28 - ground:+.1f} m')


def airspeed_needle(mem):
    """The airspeed needle (0x6CFB0..0x6D08D): per aircraft, mph x scale clamped to
    [min, max], then a piecewise-linear table of needle angles (percent of a turn)
    every `step` units."""
    craft, mph = mem.dword(0x14AA14), mem.dword(0x1AC615)
    if craft is None or mph is None or not 0 <= craft < 5:
        return
    entry = [mem.dword(0x1AC378 + 16 * craft + 4 * k) for k in range(4)]
    table = [mem.dword(0x1AC3C8 + 56 * craft + 4 * k) for k in range(14)]
    if None in entry or None in table:
        return
    low, high, step, scale = (x / 65536 for x in entry)
    print(f'  airspeed needle (aircraft {craft}): entry 0x{0x1AC378 + 16 * craft:x} '
          f'min {low:.2f}, max {high:.2f}, step {step:.2f}, scale {scale:.4f} '
          f'(the gauges take "mph" as knots: 1 = knots dial, 1.852 = km/h)')
    print('    angles 0x{:x}: '.format(0x1AC3C8 + 56 * craft)
          + ' '.join(f'{t / 65536:.3f}' for t in table))
    if step <= 0:
        return
    v = min(max(mph / 65536 * 0x23B64 / 65536 * scale, low), high)
    i = min(int(v / step), 12)
    t0, t1 = table[i] / 65536, table[i + 1] / 65536
    angle = t0 + (t1 - t0) * (v - i * step) / step
    # 0x6D095: angle / 100 x [0x1B1C74] (2 pi): the table is in percent of a turn.
    print(f'    dial value {v:.1f}, needle at {angle:.2f}% of a turn = '
          f'{angle * 3.6:.1f} deg clockwise from the top')


def find(mem, value, tol):
    """Byte offsets (any alignment, outside the code) whose 16.16 dword is within tol
    of value."""
    import numpy as np
    raw = np.frombuffer(mem.dump, dtype=np.uint8)
    lo, hi = round((value - tol) * 65536), round((value + tol) * 65536)
    hits = []
    for align in range(4):
        n = (len(raw) - align) // 4
        v = raw[align:align + 4 * n].view('<i4')
        idx = np.nonzero((v >= lo) & (v <= hi))[0]
        hits.extend(int(align + 4 * i) for i in idx)
    # Skip the code object: a variable won't live there, and byte patterns in
    # instructions match by chance.
    c0 = CODE_BASE + mem.code_shift - mem.base
    c1 = CODE_END + mem.code_shift - mem.base
    return sorted(h for h in hits if not c0 <= h < c1)


def ours(mem, linear):
    """Our address for a runtime one, if it lies in the exe's code or data."""
    for base, end, shift in ((CODE_BASE, CODE_END, mem.code_shift),
                             (DATA_BASE, DATA_END, mem.data_shift)):
        if base <= linear - shift < end:
            return linear - shift
    return None


def u8(mem, addr):
    at = addr - mem.base
    return mem.dump[at] if 0 <= at < len(mem.dump) else None


def c_string(mem, addr, limit=60):
    at = addr - mem.base
    if not 0 <= at < len(mem.dump):
        return None
    end = mem.dump.find(b'\0', at, at + limit)
    return mem.dump[at:end if end >= 0 else at + limit].decode('cp437')


def panel_item(mem, panel, slot, item):
    """'0x226 #n "text"' for a slot's item, from its text object, or ''."""
    if item is None or not 0 <= item < ITEMS:
        return ''
    obj = mem.linear(panel + PANEL_TEXTS + PANEL_SLOT * slot + 4 * item)
    if not obj:
        return ''
    at = (obj & 0xffffffff) - mem.base
    if not 0 <= at < len(mem.dump) - 4:
        return ''
    line, table = struct.unpack_from('<HH', mem.dump, at)
    text = c_string(mem, mem.linear(obj + TEXT_PTR) or 0)
    return f'{table:#x} #{line:#x}' + (f' "{text}"' if text else '')


def lesson(mem):
    """The lesson in progress, found by the instructor's method table."""
    key = struct.pack('<I', (LESSON_VTABLE + mem.code_shift) & 0xffffffff)
    hits, i = [], mem.dump.find(key)
    c0 = CODE_BASE + mem.code_shift - mem.base
    c1 = CODE_END + mem.code_shift - mem.base
    while i >= 0:
        if not c0 <= i < c1:  # not the code that stores it (0x4D306, ...)
            hits.append(mem.base + i - MGR_VTABLE)
        i = mem.dump.find(key, i + 1)
    print(f'\nlessons: {len(hits)} object(s) with the instructor\'s method table '
          f'{LESSON_VTABLE + mem.code_shift:#x} at +{MGR_VTABLE:#x}')
    for mgr in hits:
        number, mode = mem.linear(mgr + MGR_LESSON), mem.linear(mgr + MGR_MODE)
        run = u8(mem, mgr + MGR_RUN)
        script = mem.linear(mgr + MGR_SCRIPT)
        modes = {3: 'the student flies', 11: 'demo: starting', 12: 'demo: '
                 'lifting to altitude', 13: 'demo: the instructor flies DEMO.nn'}
        print(f'manager at {mgr:#x}: lesson {number}, mode {mode} '
              f'({modes.get(mode, "?")}), run byte {run} (0/1: a/b; 255: no '
              f'score yet, so the demo comes first)')
        panel = mgr + MGR_PANEL
        now = mem.linear(panel + PANEL_NOW)
        print(f'  panel at {panel:#x} (now {now / 65536 if now is not None else "?"}):')
        for k in range(SLOTS):
            item = mem.linear(panel + PANEL_ITEMS + 4 * k)
            on = u8(mem, panel + PANEL_ON + k)
            since = mem.linear(panel + PANEL_SINCE + 4 * k)
            total = mem.linear(panel + PANEL_TOTAL + 4 * k)
            fmt = lambda v: '?' if v is None else f'{v / 65536:.2f}'
            print(f'    slot {k}: item {item:3}  shown {on}  since {fmt(since)}  '
                  f'total {fmt(total)}  {panel_item(mem, panel, k, item)}')
        print('    the items each slot can show (item: string):')
        for k in range(SLOTS):
            items = [(i, panel_item(mem, panel, k, i)) for i in range(ITEMS)]
            items = [f'{i}: {t.split(" ", 2)[1]}' for i, t in items if t]
            print(f'      slot {k}: ' + (', '.join(items) or '-'))
        print(f'  reports by step (+{MGR_FAULTS:#x}; slot: item; -1 = none):')
        for step in range(STEPS):
            got = [(k, mem.linear(mgr + MGR_FAULTS + 0x100 * k + 4 * step))
                   for k in range(SLOTS)]
            got = [(k, v) for k, v in got if v is not None and v != -1]
            if got:
                print(f'    step {step:2d}: ' + '  '.join(
                    f'{k}: {v} {panel_item(mem, panel, k, v)}' for k, v in got))
        print('  penalties by step (16.16; +0x1823, +0x1923, +0x1a23):')
        for step in range(STEPS):
            p = [mem.linear(mgr + t + 4 * step) or 0 for t in MGR_PENALTIES]
            if any(p):
                print(f'    step {step:2d}: ' + '  '.join(f'{v / 65536:8.3f}' for v in p))
        print('  the grade (valid once the debrief ran):')
        for off, label, scale in MGR_GRADE:
            v = mem.linear(mgr + off)
            if v is not None:
                print(f'    +{off:#06x} {v / scale:10.3f}  {label}')
        if script is None or mem.linear(script + LO_MGR) != mgr:
            print(f'  lesson object: [+{MGR_SCRIPT:#x}] = {script} does not point back')
            continue
        step = mem.linear(script)
        print(f'  lesson object at {script:#x}: step {step} (64: ended)')
        for off, label in LO_TIMES:
            v = mem.linear(script + off)
            if v is not None:
                print(f'    +{off:#04x} {v / 65536:12.4f}  ({v & 0xffffffff:#010x})  {label}')
        if number is None or not 0 <= number < 35:
            continue
        last = mem.linear(script + LO_LAST + 4 * number)
        alt = mem.linear(script + LO_ALTITUDES + 4 * number)
        print(f'    lesson {number}: steps 0..{last}, climbs to {alt} ft')
        for i in range(0, (last if last is not None and 0 <= last < STEPS else 0) + 1):
            t = u8(mem, script + LO_TYPES + 64 * number + i)
            o = u8(mem, script + LO_OPTIONS + 64 * number + i)
            v = mem.linear(script + LO_VALUES + 0x100 * number + 4 * i)
            p = mem.linear(script + LO_PARAMS + 0x100 * number + 4 * i)
            w = mem.linear(script + LO_WEIGHTS + 0x100 * number + 4 * i)
            k = mem.linear(script + LO_SCORES + 0x100 * number + 4 * i)
            mark = '>' if i == step else ' '
            print(f'   {mark}{i:2d} type {t:2d}  param {p & 0xffffffff:#8x}  '
                  f'value {v / 65536:9.4f}  option {o}  score {k} x {w / 65536:.3g}')


def show(value, kind):
    if value is None:
        return 'outside the dump'
    if kind == 'i32':
        return f'{value} ({value & 0xffffffff:#x})'
    s = f'{value / 65536:12.4f}   ({value & 0xffffffff:#010x})'
    if kind == 'deg':
        low = value & 0xffff  # an angle uses the low 16 bits: 65536 = one turn
        s += f'   {(low - 0x10000 if low >= 0x8000 else low) * 360 / 65536:+8.2f} deg if an angle'
    return s


def check_code(exe, mem, ranges=None):
    """Fraction of the code object that matches the exe relocated by the shifts. With a
    list for `ranges`, appends (our start, our end) of each differing run (runs closer
    than 16 bytes are merged)."""
    here = os.path.dirname(os.path.abspath(__file__))
    sys.path.insert(0, here)
    from le_load import LEImage
    img = LEImage(exe, {1: CODE_BASE + mem.code_shift, 3: DATA_BASE + mem.data_shift})
    code = bytes(img.mem[1])[:CODE_END - CODE_BASE]
    start = CODE_BASE + mem.code_shift - mem.base
    if start < 0 or start + len(code) > len(mem.dump):
        return None
    got = mem.dump[start:start + len(code)]
    same = 0
    run = None
    for i, (a, b) in enumerate(zip(code, got)):
        if a == b:
            same += 1
            continue
        if ranges is not None:
            if run and i - run[1] <= 16:
                run[1] = i + 1
            else:
                if run:
                    ranges.append((CODE_BASE + run[0], CODE_BASE + run[1]))
                run = [i, i + 1]
    if ranges is not None and run:
        ranges.append((CODE_BASE + run[0], CODE_BASE + run[1]))
    return same / len(code)


def parse_read(s):
    addr, _, n = s.partition(':')
    return int(addr, 0), int(n, 0) if n else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('dump')
    ap.add_argument('--base', type=lambda s: int(s, 0), default=0)
    ap.add_argument('--exe')
    ap.add_argument('--read', action='append', default=[], type=parse_read)
    ap.add_argument('--breakpoints', action='store_true')
    ap.add_argument('--lesson', action='store_true')
    ap.add_argument('--diff', action='store_true')
    ap.add_argument('--find', action='append', default=[],
                    type=lambda s: (float(s.partition(':')[0]),
                                    float(s.partition(':')[2] or 0.5)))
    a = ap.parse_args()

    dump = open(a.dump, 'rb').read()
    code_shift, data_shift, at = find_shifts(dump, a.base)
    mem = Memory(dump, a.base, code_shift, data_shift)
    print(f'world-scale setup found at linear {at:#x} (ours {SIGNATURE_AT:#x})')
    print(f'code: ours + {code_shift:#x}  (object at {CODE_BASE + code_shift:#x})')
    print(f'data: ours + {data_shift:#x}  (object at {DATA_BASE + data_shift:#x})')
    if (CODE_BASE + code_shift) % 0x1000 or (DATA_BASE + data_shift) % 0x1000:
        print('warning: the objects are not page-aligned, so the dump probably does '
              'not start at linear 0 (MEMDUMPBIN with a segment or selector whose '
              'base is not 0): pass that base as --base (SELINFO shows it)')
    ranges = [] if a.diff else None
    if a.diff and not a.exe:
        raise SystemExit('--diff needs --exe FLIGHT.EXE')
    if a.exe:
        match = check_code(a.exe, mem, ranges)
        if match is None:
            print('code check: the code object is not wholly inside the dump')
        else:
            print(f'code check: {match:.2%} of the code object matches FLIGHT.EXE '
                  f'({"good" if match > 0.99 else "suspicious: wrong shifts or a different exe"})')
        if ranges:
            print(f'{len(ranges)} differing ranges (ours; '
                  f'spanning {sum(e - s for s, e in ranges)} bytes):')
            for s_, e_ in ranges:
                at = s_ + mem.code_shift - mem.base
                print(f'  {s_:#08x}..{e_:#08x} ({e_ - s_:4d} bytes)  '
                      f'now {mem.dump[at:at + min(e_ - s_, 16)].hex(" ")}')
    print()
    state(mem)
    for addr, n, kind, label in GLOBALS:
        rt = mem.runtime(addr)
        print(f'{addr:#08x} -> {rt:#010x}  {label}')
        for k in range(n):
            print(f'    [{k}] {show(mem.dword(addr + 4 * k), kind)}')
    for value, tol in a.find:
        hits = find(mem, value, tol)
        print(f'\n16.16 values within {tol} of {value}: {len(hits)}')
        for h in hits[:200]:
            lin = mem.base + h
            o = ours(mem, lin)
            where = f'ours {o:#08x}' if o is not None else 'heap / outside the exe'
            v = struct.unpack_from('<i', mem.dump, h)[0] / 65536
            print(f'  {lin:#010x}  {v:10.4f}   {where}')
        if len(hits) > 200:
            print(f'  ... {len(hits) - 200} more; narrow the tolerance')
    for addr, n in a.read:
        print(f'{addr:#08x} -> {mem.runtime(addr):#010x}')
        for k in range(n):
            print(f'    [{k}] {show(mem.dword(addr + 4 * k), "fix")}')
    if a.lesson:
        lesson(mem)
    if a.breakpoints:
        print('\ncode (BP at the runtime address, with the flat code selector):')
        for addr, label in CODE:
            print(f'{addr:#08x} -> {mem.runtime(addr):#010x}  {label}')


if __name__ == '__main__':
    main()
