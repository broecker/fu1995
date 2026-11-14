"""Aggregate an oracle trace: executed instructions per function (unique and total)."""
import os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sys, collections, bisect, fx
t = [int(l, 16) for l in open(sys.argv[1])]
by_target, entries = fx.callgraph()
extra = [int(x, 16) for x in sys.argv[2:]]
ents = sorted(set(entries) | set(extra))
# Function = most recent entry at or below; better: track call stack by observing calls.
def f_of(a):
    i = bisect.bisect_right(ents, a) - 1
    return ents[i]
tot = collections.Counter(); uniq = collections.defaultdict(set)
for a in t:
    f = f_of(a); tot[f] += 1; uniq[f].add(a)
print('unique total', len(set(t)))
for f, n in sorted(tot.items(), key=lambda x: -len(uniq[x[0]])):
    print('%#8x  unique %5d  executed %6d' % (f, len(uniq[f]), n))
