"""Helpers over the mapped FLIGHT.EXE: references to address ranges, disassembly.

The executable is $FLIGHT_EXE, else data/flight.exe in the checkout. The linear
disassembly of the code object (ndisasm) is cached next to this script, in
.cache/code.asm.
"""
import struct, subprocess, tempfile, os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from le_load import LEImage
EXE = os.environ.get('FLIGHT_EXE', os.path.join(HERE, '..', 'data', 'flight.exe'))
IMG = LEImage(EXE)
ASM = os.path.join(HERE, '.cache', 'code.asm')
CODE = bytes(IMG.mem[1]); CBASE = 0x10000
DATA = bytes(IMG.mem[3]); DBASE = 0x130000

def refs(lo, hi):
    """Code positions holding a dword in [lo, hi)."""
    out = []
    for i in range(len(CODE) - 3):
        v = struct.unpack_from('<I', CODE, i)[0]
        if lo <= v < hi: out.append((CBASE + i, v))
    return out

_lines = None
def listing():
    global _lines
    if _lines is None:
        _lines = []
        if not os.path.exists(ASM):
            os.makedirs(os.path.dirname(ASM), exist_ok=True)
            with tempfile.NamedTemporaryFile(delete=False) as f:
                f.write(CODE); name = f.name
            with open(ASM, 'w') as out:
                subprocess.run(['ndisasm', '-b32', '-o', str(CBASE), name], stdout=out, check=True)
            os.unlink(name)
        for l in open(ASM):
            if l[0] == " ": continue
            a = int(l[:8], 16); _lines.append((a, l.rstrip("\n")))
    return _lines

def insn_at(addr):
    """The instruction containing addr (from the linear listing)."""
    L = listing(); import bisect
    i = bisect.bisect_right([a for a, _ in L], addr) - 1
    return L[i]

def dis(addr, n=128):
    data = IMG.read(addr, n)
    with tempfile.NamedTemporaryFile(delete=False) as f:
        f.write(data); name = f.name
    r = subprocess.run(['ndisasm', '-b32', '-o', str(addr), name], capture_output=True, text=True)
    os.unlink(name); return r.stdout

def dword(addr): return struct.unpack('<I', IMG.read(addr, 4))[0]
def sdword(addr): return struct.unpack('<i', IMG.read(addr, 4))[0]

import bisect, collections
_calls = None
def callgraph():
    """(callers by target, entry points sorted) from the direct calls in the listing."""
    global _calls
    if _calls is None:
        by_target = collections.defaultdict(list)
        for a, l in listing():
            m = re.search(r'\scall (0x[0-9a-f]+)$', l)
            if m:
                t = int(m.group(1), 16)
                if CBASE <= t < CBASE + len(CODE): by_target[t].append(a)
        _calls = (by_target, sorted(by_target))
    return _calls

def func_of(addr):
    by_target, entries = callgraph()
    i = bisect.bisect_right(entries, addr) - 1
    return entries[i] if i >= 0 else None

def callers(f):
    return callgraph()[0].get(f, [])
