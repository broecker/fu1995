import os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fx, re, bisect, sys
L = fx.listing(); addrs = [a for a, _ in L]
by_target, entries = fx.callgraph()
extra = set(int(x, 16) for x in sys.argv[2:])
ents = sorted(set(entries) | extra)
def end_of(f):
    i = bisect.bisect_right(ents, f)
    return ents[i] if i < len(ents) else f + 0x100
def body(f):
    i = bisect.bisect_left(addrs, f); e = end_of(f); out = []
    while i < len(L) and L[i][0] < e: out.append(L[i]); i += 1
    return out
def info(f):
    b = body(f); calls = []; ind = []; fpu = 0
    for a, l in b:
        m = re.search(r'\scall (0x[0-9a-f]+)$', l)
        if m: calls.append(int(m.group(1), 16))
        elif ' call ' in l: ind.append(l.split(None, 2)[2])
        if re.search(r'\sf[a-z]+\s', l + ' ') and re.search(r'\s(fld|fst|fmul|fadd|fdiv|fsub|fild|fist|fcom|fsqrt|fsin|fcos|fpatan|fxch|fchs|fabs)', l): fpu += 1
    return len(b), end_of(f) - f, sorted(set(calls)), ind, fpu
seen = set()
def walk(f, d=0, maxd=6):
    n, sz, calls, ind, fpu = info(f)
    print('  ' * d + f'{f:#x} insns={n} bytes={sz:#x} fpu={fpu}' + (f' ind={ind}' if ind else '') + (' (seen)' if f in seen else ''))
    if f in seen or d >= maxd: return
    seen.add(f)
    for c in calls: walk(c, d + 1, maxd)
walk(int(sys.argv[1], 16))
