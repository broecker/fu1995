"""Rough decompiler for Watcom 32-bit code: symbolic evaluation per basic block.

Output is for reading only. Registers are variables across blocks; within a block
their contents are expressions. imul+shrd 16 becomes fx(a*b). Unknown instructions
are emitted raw after flushing the state.
"""
import os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import re, sys, bisect, fx

R32 = ['eax', 'ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp', 'esp']
SUB = {'al': ('eax', 0xff), 'bl': ('ebx', 0xff), 'cl': ('ecx', 0xff), 'dl': ('edx', 0xff),
       'ax': ('eax', 0xffff), 'bx': ('ebx', 0xffff), 'cx': ('ecx', 0xffff), 'dx': ('edx', 0xffff),
       'si': ('esi', 0xffff), 'di': ('edi', 0xffff), 'bp': ('ebp', 0xffff),
       'ah': ('eax', 0xff00), 'bh': ('ebx', 0xff00), 'ch': ('ecx', 0xff00), 'dh': ('edx', 0xff00)}
NAMES = {}
def gname(v):
    if v in NAMES: return NAMES[v]
    if 0x130000 <= v < 0x23a530: return 'g%x' % v
    return None

def lines(lo, hi):
    out = []
    for l in fx.dis(lo, hi - lo).splitlines():
        if not l or l[0] == ' ' or l[0] == '-': continue
        a = int(l[:8], 16)
        txt = l[28:].strip() if len(l) > 28 else ''
        # ndisasm continuation lines start with spaces and '-' (handled above)
        out.append((a, txt))
    return out

def par(e):
    return e if re.fullmatch(r'[\w\.\[\]]+|-?0x[0-9a-f]+|-?\d+', e) else '(' + e + ')'

def hexs(v):
    v &= 0xffffffff
    if v >= 0x80000000: return '-%#x' % (0x100000000 - v)
    return '%#x' % v

class Dec:
    def __init__(self, lo, hi, executed=None, extra_leaders=()):
        self.setcc = False
        self.ins = lines(lo, hi); self.lo, self.hi = lo, hi
        self.executed = executed or set()
        tg = set(extra_leaders)
        for a, t in self.ins:
            m = re.match(r'(j\w+|jmp)\s+(?:near |short )?(0x[0-9a-f]+)$', t)
            if m: tg.add(int(m.group(2), 16))
        self.leaders = tg
        self.out = []

    def reset_state(self):
        self.r = {k: k for k in R32}; self.esp = 0; self.flags = None; self.prod = None

    def emit(self, s): self.out.append('    ' + s)

    def flush(self, keep_flags=False):
        for k in R32:
            if k == 'esp': continue
            if self.r[k] != k:
                # avoid using updated regs in later assignments: use temps
                pass
        pend = [(k, self.r[k]) for k in R32 if k != 'esp' and self.r[k] != k]
        uses = any(any(re.search(r'\b%s\b' % k2, e) for k2, _ in pend) for _, e in pend)
        if uses and len(pend) > 1:
            for k, e in pend: self.emit('t_%s = %s;' % (k, e))
            for k, e in pend: self.emit('%s = t_%s;' % (k, k))
        else:
            for k, e in pend: self.emit('%s = %s;' % (k, e))
        for k in R32: self.r[k] = k
        if not keep_flags: self.flags = None

    def addr(self, m):
        # m: inside brackets
        m = m.replace('dword ', '')
        parts = re.findall(r'[+-]?[^+-]+', m)
        terms = []; const = 0
        for p in parts:
            p = p.strip(); sign = 1
            if p.startswith('+'): p = p[1:]
            elif p.startswith('-'): p = p[1:]; sign = -1
            p = p.strip()
            if re.fullmatch(r'0x[0-9a-f]+|\d+', p): const += sign * int(p, 0); continue
            mm = re.fullmatch(r'(\w+)\*(\d+)', p)
            if mm:
                terms.append(('-' if sign < 0 else '') + par(self.val(mm.group(1))) + '*' + mm.group(2)); continue
            if p == 'esp':
                const += sign * 0; terms.append('SP'); continue
            terms.append(('-' if sign < 0 else '') + par(self.val(p)))
        if 'SP' in terms:
            terms.remove('SP'); off = const + self.esp
            if not terms: return 'L%x' % off if off >= 0 else 'L_m%x' % -off, True
            const = off; terms.insert(0, 'ESP0')
        g = gname(const) if const else None
        base = ' + '.join(terms)
        if g and terms: return '%s[%s]' % (g, base), True
        if g: return g, True
        if not terms: return '[%s]' % hexs(const), True
        if const: base += ' + ' + hexs(const) if const > 0 else ' - ' + hexs(-const)
        return '[' + base + ']', True

    def val(self, op):
        op = op.strip()
        size = None
        mm = re.match(r'(byte|word|dword)\s+(.*)', op)
        if mm and not op.startswith('dword ['[:0]):
            size, op = mm.group(1), mm.group(2).strip()
        if op.startswith('['):
            a, _ = self.addr(op[1:-1])
            if size == 'byte': return 'B(%s)' % a
            if size == 'word': return 'W(%s)' % a
            return a
        if op in R32: return self.r[op]
        if op in SUB:
            b, msk = SUB[op]; v = self.r[b]
            if msk == 0xff00: return '((%s >> 8) & 0xff)' % par(v)
            return '(%s & %#x)' % (par(v), msk)
        op = op.replace('byte ', '').replace('dword ', '').replace('word ', '').replace('+', '')
        if re.fullmatch(r'-?0x[0-9a-f]+|-?\d+', op):
            v = int(op, 0)
            g = gname(v)
            return ('&' + g) if g else hexs(v)
        return '?' + op

    def store(self, dst, expr):
        dst = dst.strip()
        size = None
        mm = re.match(r'(byte|word|dword)\s+(.*)', dst)
        if mm: size, dst = mm.group(1), mm.group(2).strip()
        if dst in R32:
            self.r[dst] = expr; return
        if dst in SUB:
            b, msk = SUB[dst]
            if self.setcc and msk == 0xff:
                self.r[b] = expr; return
            self.flush(keep_flags=True)
            self.emit('%s = (%s & ~%#x) | (%s%s);' % (b, b, msk, par(expr), ' << 8' if msk == 0xff00 else ''))
            return
        if dst.startswith('['):
            a, _ = self.addr(dst[1:-1])
            # flush registers that are referenced? Stores don't change registers; but a later
            # load of the same memory must see the new value: we never cache loads, fine.
            # However register expressions that read this memory become stale: flush those.
            if any(k != 'esp' and a in self.r[k] and self.r[k] != k for k in R32):
                self.flush(keep_flags=True)
            pre = {'byte': 'B', 'word': 'W'}.get(size)
            self.emit('%s = %s;' % ('%s(%s)' % (pre, a) if pre else a, expr))
            return
        self.emit('/* ?store %s = %s */' % (dst, expr))

    def flush_one(self, k):
        if self.r[k] != k:
            self.emit('%s = %s;' % (k, self.r[k])); self.r[k] = k

    def binop(self, op, d, s, sym):
        a = self.val(d); b = self.val(s)
        e = '%s %s %s' % (par(a), sym, par(b))
        self.store(d, e); self.flags = ('res', e)

    def run(self):
        self.reset_state()
        out = self.out
        CC = {'jz': '==', 'je': '==', 'jnz': '!=', 'jne': '!=', 'jl': '<', 'jnge': '<', 'jg': '>', 'jnle': '>',
              'jle': '<=', 'jng': '<=', 'jge': '>=', 'jnl': '>=', 'jb': '<u', 'jc': '<u', 'jnae': '<u',
              'ja': '>u', 'jnbe': '>u', 'jbe': '<=u', 'jna': '<=u', 'jae': '>=u', 'jnc': '>=u', 'jnb': '>=u',
              'js': '<0', 'jns': '>=0'}
        for i, (a, t) in enumerate(self.ins):
            if a in self.leaders:
                self.flush()
                self.reset_state()
                out.append('L_%x:%s' % (a, '' if a in self.executed or not self.executed else '   // not executed'))
            m = re.match(r'(\w+)\s*(.*)$', t)
            if not m: continue
            mn, ops = m.group(1), m.group(2)
            opl = [o.strip() for o in re.split(r',(?![^\[]*\])', ops)] if ops else []
            try:
                self.step(a, mn, opl, t, CC)
            except Exception as ex:
                self.flush(); self.emit('/* %x: %s   (%s) */' % (a, t, ex))
        self.flush()
        return '\n'.join(out)

    def cond(self, cc):
        f = self.flags
        if f is None: return '?flags %s' % cc
        if f[0] == 'cmp':
            a, b = f[1], f[2]
            o = cc
            if o.endswith('u'): return '%s %s %s /*u*/' % (par(a), o[:-1], par(b))
            if o in ('<0', '>=0'): return '%s - %s %s' % (par(a), par(b), o[:-1] + ' 0')
            return '%s %s %s' % (par(a), o, par(b))
        if f[0] == 'test':
            a, b = f[1], f[2]
            e = a if a == b else '%s & %s' % (par(a), par(b))
            if cc in ('==', '!='): return '%s %s 0' % (par(e), cc)
            if cc == '<0': return '%s < 0' % par(e)
            if cc == '>=0': return '%s >= 0' % par(e)
            return '%s %s 0' % (par(e), cc.rstrip('u'))
        if f[0] == 'res':
            e = f[1]
            if re.fullmatch(r'\((.*[<>=!]=?.*)\)', e) and cc in ('==', '!='):
                return e if cc == '!=' else '!' + e
            if cc == '<0': return '%s < 0' % par(e)
            if cc == '>=0': return '%s >= 0' % par(e)
            return '%s %s 0' % (par(e), cc.rstrip('u'))
        return '?'

    def step(self, a, mn, ops, t, CC):
        r = self.r
        if mn == 'and' and ops[1] in ('0xff', 'dword 0xff') and getattr(self, 'lastset', None) == ops[0]:
            self.lastset = None
            self.flags = ('res', self.r[ops[0]]); return
        self.lastset = None
        if mn == 'mov' or mn == 'movsx' or mn == 'movzx':
            v = self.val(ops[1])
            if mn == 'movsx': v = 'sx(%s)' % v
            self.store(ops[0], v); return
        if mn == 'lea':
            ad, _ = self.addr(ops[1][1:-1])
            ad = ad[1:-1] if ad.startswith('[') else '&' + ad
            self.store(ops[0], ad); return
        if mn == 'xor' and ops[0] == ops[1]:
            self.store(ops[0], '0'); self.flags = ('res', '0'); return
        if mn in ('add', 'sub', 'and', 'or', 'xor'):
            sym = {'add': '+', 'sub': '-', 'and': '&', 'or': '|', 'xor': '^'}[mn]
            if ops[0] == 'esp' and mn in ('add', 'sub'):
                v = int(ops[1].replace('byte', '').replace('+', '').strip(), 0)
                self.esp += v if mn == 'add' else -v; return
            if mn == 'sub':
                a1, b1 = self.val(ops[0]), self.val(ops[1])
                self.binop(mn, ops[0], ops[1], sym); self.flags = ('cmp', a1, b1); return
            self.binop(mn, ops[0], ops[1], sym); return
        if mn in ('shl', 'sar', 'shr'):
            sym = {'shl': '<<', 'sar': '>>', 'shr': '>>>'}[mn]
            self.binop(mn, ops[0], ops[1].replace('byte ', ''), sym); return
        if mn == 'imul' and len(ops) == 1:
            x = self.val(ops[0]); y = r['eax']
            r['eax'] = 'LO(%s * %s)' % (par(y), par(x)); r['edx'] = 'HI(%s * %s)' % (par(y), par(x))
            self.prod = (y, x); return
        if mn == 'imul' and len(ops) == 3:
            self.store(ops[0], '%s * %s' % (par(self.val(ops[1])), self.val(ops[2]))); return
        if mn == 'imul' and len(ops) == 2:
            self.binop(mn, ops[0], ops[1], '*'); return
        if mn == 'shrd' and ops[0] == 'eax' and ops[1] == 'edx' and ops[2] == '0x10' and r['eax'].startswith('LO(') and self.prod:
            y, x = self.prod
            r['eax'] = 'fx(%s * %s)' % (par(y), par(x)); r['edx'] = 'HI(%s * %s)' % (par(y), par(x))
            self.prod = None; return
        if mn == 'shrd' and ops[0] == 'eax' and ops[1] == 'edx' and ops[2] == '0x10':
            r['eax'] = 'SHRD16(%s, %s)' % (r['edx'], r['eax']); return
        if mn == 'cdq':
            r['edx'] = 'SIGN(%s)' % r['eax']; return
        if mn == 'idiv' and len(ops) == 1:
            x = self.val(ops[0]); lo, hi = r['eax'], r['edx']
            num = lo if hi == 'SIGN(%s)' % lo else 'DX(%s:%s)' % (hi, lo)
            r['eax'] = '%s / %s' % (par(num), par(x)); r['edx'] = '%s %% %s' % (par(num), par(x)); return
        if mn == 'neg':
            v = self.val(ops[0]); self.store(ops[0], '-' + par(v)); self.flags = ('res', '-' + par(v)); return
        if mn == 'not':
            v = self.val(ops[0]); self.store(ops[0], '~' + par(v)); return
        if mn in ('inc', 'dec'):
            v = self.val(ops[0]); e = '%s %s 1' % (par(v), '+' if mn == 'inc' else '-')
            self.store(ops[0], e); self.flags = ('res', e); return
        if mn == 'cmp':
            self.flags = ('cmp', self.val(ops[0]), self.val(ops[1])); return
        if mn == 'test':
            self.flags = ('test', self.val(ops[0]), self.val(ops[1])); return
        if mn.startswith('set'):
            cc = 'j' + mn[3:]
            self.setcc = True
            self.store(ops[0], '(%s)' % self.cond(CC[cc])); self.setcc = False
            self.lastset = SUB.get(ops[0], (None,))[0]; return

        if mn == 'push':
            v = self.val(ops[0]); self.esp -= 4
            self.emit('L_m%x = %s;   // push' % (-self.esp, v) if self.esp < 0 else 'L%x = %s; // push' % (self.esp, v)); return
        if mn == 'pop':
            v = 'L_m%x' % -self.esp if self.esp < 0 else 'L%x' % self.esp
            self.esp += 4; self.store(ops[0], v); return
        if mn == 'call':
            self.flush()
            tgt = ops[0]
            if re.fullmatch(r'0x[0-9a-f]+', tgt): tgt = 'f%x' % int(tgt, 16)
            else: tgt = '(*%s)' % (self.val(tgt[6:] if tgt.startswith('dword ') else tgt))
            self.emit('eax = %s(eax, edx, ebx, ecx);   // esp%+d' % (tgt, self.esp))
            return
        if mn == 'ret':
            self.flush(); self.emit('return eax;'); return
        if mn == 'jmp':
            self.flush(keep_flags=True)
            self.emit('goto L_%x;' % int(ops[0].split()[-1], 16)); return
        if mn in CC:
            c = self.cond(CC[mn])
            self.flush(keep_flags=True)
            self.emit('if (%s) goto L_%x;' % (c, int(ops[0].split()[-1], 16))); return
        if mn == 'xchg':
            x, y = self.val(ops[0]), self.val(ops[1])
            self.store(ops[0], y); self.store(ops[1], x); return
        if mn == 'nop': return
        if mn == 'cwde':
            r['eax'] = 'sx16(%s)' % r['eax']; return
        if mn == 'movsd' and not ops:
            self.store('[edi]', self.val('[esi]'))
            r['esi'] = '%s + 4' % par(r['esi']); r['edi'] = '%s + 4' % par(r['edi']); return
        # raw fallback
        self.flush(); self.emit('/* %x: %s */' % (a, t))

if __name__ == '__main__':
    lo = int(sys.argv[1], 16); hi = int(sys.argv[2], 16)
    ex = set()
    if len(sys.argv) > 3:
        for f in sys.argv[3].split(','):
            ex |= set(int(l, 16) for l in open(f))
    print(Dec(lo, hi, ex).run())
