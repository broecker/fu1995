import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lgres import ResFile
rf = ResFile.open(sys.argv[1]); ents = {e.id: e for e in rf.entries}
def hx(b): return ' '.join(f'{x:02x}' for x in b)
def show(i, label):
    e = ents[i]; items = rf.items(e)
    print(f'0x{i:04x} {label:8} type=app{e.type-48}', ' | '.join(f'[{len(it)}] {hx(it[:24])}' for it in items))
for i in (0x0808, 0x0807): show(i, 'single')
print('app3 as int16:', struct.unpack('<10h', rf.load(ents[0x0808])))
print('app3 as int32:', struct.unpack('<5i', rf.load(ents[0x0808])))
print('app7 first 64 as int16:', struct.unpack('<32h', rf.load(ents[0x0807])[:64]))
for i in (0x0806, 0x0809, 0x080a, 0x0900, 0x0e13):
    if i in ents: show(i, 'grid')
for tile_app6 in (0x0908, 0x091b, 0x092e):
    show(tile_app6, 'app6'); 
    for k in range(1, 8): show(tile_app6 + k, f'lod{k-1}')
print('16-byte headers of first tiles, as int16:')
for t in range(6):
    b = 0x0908 + 19 * t
    print(f'  tile {t} app6={struct.unpack("<i", rf.load(ents[b]))[0]:#x}  hdr={struct.unpack("<8h", rf.items(ents[b+1])[0])}  hdr(lod6)={struct.unpack("<8h", rf.items(ents[b+7])[0])}')
