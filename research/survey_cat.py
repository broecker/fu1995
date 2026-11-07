"""Statistics of the app4 compounds in a scenery file: item counts and sizes."""
import os, sys, struct, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lgres import ResFile
rf = ResFile.open(sys.argv[1])
shapes = collections.Counter()
examples = {}
for e in rf.entries:
    if e.type != 48 + 4: continue
    items = rf.items(e)
    key = tuple(len(i) for i in items)
    shapes[key] += 1
    examples.setdefault(key, e.id)
for k, n in shapes.most_common(25):
    print(f'{n:4d} x items sizes {k}  e.g. 0x{examples[k]:04x}')
print(len(shapes), 'distinct shapes')
