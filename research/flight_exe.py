"""FLIGHT.EXE explorer: strings, cross-references and disassembly by linear address.

    flight_exe.py FLIGHT.EXE strings PATTERN      strings matching a regex (bytes)
    flight_exe.py FLIGHT.EXE xrefs ADDR...        code that mentions each address
    flight_exe.py FLIGHT.EXE dis ADDR [BYTES]     disassemble (needs ndisasm)
    flight_exe.py FLIGHT.EXE imm VALUE...         instructions with this 32-bit
                                                  immediate (e.g. 0x347ae)

Addresses are linear (object base + offset) after le_load maps the objects;
file offsets are printed alongside. Code is object 1 (base 0x10000), data
object 3 (base 0x130000).
"""
import os, re, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from le_load import LEImage


def file_offset(img, addr):
    """File offset of a linear address (pages are contiguous per object here)."""
    i = img.obj_of(addr)
    if not i: return None
    o = img.objects[i - 1]
    rel = addr - o['base']
    page = o['pidx'] + rel // img.page_size
    d = img.raw; le = img.le
    page_tab = struct.unpack_from('<I', d, le + 0x48)[0]
    e = d[le + page_tab + 4 * (page - 1): le + page_tab + 4 * page]
    num = (e[0] << 16) | (e[1] << 8) | e[2]
    stub = 0
    for off in range(le - 0x40, -1, -2):
        if d[off:off + 2] == b'MZ' and struct.unpack_from('<I', d, off + 0x3c)[0] == le - off:
            stub = off; break
    data_pages = struct.unpack_from('<I', d, le + 0x80)[0] + stub
    return data_pages + (num - 1) * img.page_size + rel % img.page_size


def strings(img, pattern):
    for i, buf in img.mem.items():
        base = img.objects[i - 1]['base']
        for m in re.finditer(rb'[ -~\t\n]{3,}\x00', bytes(buf)):
            s = m.group()[:-1]
            if re.search(pattern.encode(), s):
                a = base + m.start()
                print(f'{a:#x} (file {file_offset(img, a):#x}): {s.decode()!r}')


def xrefs(img, addr):
    code = bytes(img.mem[1]); base = img.objects[0]['base']
    pat = struct.pack('<I', addr); out = []
    i = code.find(pat)
    while i >= 0:
        out.append(base + i); i = code.find(pat, i + 1)
    return out


def dis(img, addr, n=96):
    data = img.read(addr, n)
    with tempfile.NamedTemporaryFile(delete=False) as f:
        f.write(data); name = f.name
    try:
        r = subprocess.run(['ndisasm', '-b32', '-o', str(addr), name],
                           capture_output=True, text=True)
        return r.stdout
    finally:
        os.unlink(name)


def main():
    img = LEImage(sys.argv[1]); cmd = sys.argv[2]; args = sys.argv[3:]
    if cmd == 'strings':
        strings(img, args[0])
    elif cmd == 'xrefs':
        for a in args:
            for x in xrefs(img, int(a, 0)):
                print(f'{int(a, 0):#x} <- code {x:#x} (file {file_offset(img, x):#x})')
    elif cmd == 'dis':
        print(dis(img, int(args[0], 0), int(args[1], 0) if len(args) > 1 else 96))
    elif cmd == 'imm':
        for a in args:
            for x in xrefs(img, int(a, 0)):
                print(f'{int(a, 0):#x} at {x:#x} (file {file_offset(img, x):#x})')


if __name__ == '__main__':
    main()
