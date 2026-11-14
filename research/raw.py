import os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fx, sys, bisect
by_target, entries = fx.callgraph()
ents = sorted(set(entries) | {0x2fbac, 0x39274, 0x7e064})
def raw(lo, hi):
    out = []
    for l in fx.dis(lo, hi-lo).splitlines():
        if not l or l[0] in ' -': continue
        out.append('%s %s' % (l[:8].lstrip('0'), l[28:].strip()))
    return out
for a in sys.argv[1].split(','):
    lo = int(a, 16); hi = ents[bisect.bisect_right(ents, lo)]
    if len(sys.argv) > 2: hi = min(hi, lo + int(sys.argv[2], 16))
    r = raw(lo, hi)
    print('== %x %d insns' % (lo, len(r)))
    print('\n'.join(r))
