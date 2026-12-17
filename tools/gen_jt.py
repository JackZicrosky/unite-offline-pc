"""Jump tables gen.py does not recognise: ldrsw off, [table, idx, lsl #2]; add t, table, off; br t, with the index or table kept on the stack
(unoptimised code). The table is read until an entry leaves the function; extra entries only add unused labels."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import struct
def sx(v, b): return v - (1 << b) if v >> (b - 1) else v
def find(img, br, start, end, text_end):
    w = lambda a: struct.unpack_from('<I', img, a)[0]
    lo = max(start, br - 64 * 4); t = w(br) >> 5 & 31; a = br - 4; tab = None
    while a >= lo:                                           # add xt, xA, xB
        x = w(a)
        if x & 31 == t and (x & 0xffe0fc00) == 0x8b000000: break
        if x & 31 == t and (x & 0xffc00000) != 0xf9000000 and (x & 0x3b400000) == 0x39400000: return None   # loaded: a pointer, not a table sum
        a -= 4
    else: return None
    regs = {x >> 5 & 31, x >> 16 & 31}; q = a - 4; base = None
    while q >= lo:                                           # ldrsw xoff, [xbase, xidx, lsl #2]
        y = w(q)
        if (y & 0xffe0fc00) == 0xb8a07800 and y & 31 in regs: base = y >> 5 & 31; break
        q -= 4
    if base is None: return None
    r = q - 4
    while r >= lo:                                           # adrp xbase ; add xbase, xbase, #lo
        y = w(r)
        if (y & 0xffc00000) == 0x91000000 and y & 31 == base:
            src = y >> 5 & 31; imm = y >> 10 & 0xfff; p = r - 4
            while p >= lo:
                z = w(p)
                if (z & 0x9f00001f) == 0x90000000 | src:
                    tab = (p & ~0xfff) + (sx((z >> 5 & 0x7ffff) << 2 | (z >> 29 & 3), 21) << 12) + imm; break
                p -= 4
            break
        r -= 4
    if tab is None or not text_end <= tab < len(img) - 4: return None
    out = []
    for i in range(4096):
        e = tab + struct.unpack_from('<i', img, tab + i * 4)[0]
        if e & 3 or not start <= e < end: break
        out.append(e)
    return sorted(set(out)) or None
def install(G):
    E = G.Emitter; orig = E.jump_table
    def jump_table(self, insns, i, start, end):
        t = orig(self, insns, i, start, end)
        if t: return t
        t = find(self.img, insns[i][0], start, end, max(self.fde) + 4)
        if t: self.stats['br_jumptable_u'] += 1
        return t
    E.jump_table = jump_table
if __name__ == '__main__':
    import json, sys, bisect, array
    for m in ('main', 'sdk', 'subsdk0'):
        W = _P.R+f'v1.17.2/img/{m}'; import os
        F = {int(k, 16): v for k, v in json.load(open(W + ('.funcs2.json' if os.path.exists(W + '.funcs2.json') else '.funcs.json')))['fde'].items()}; st = sorted(F); raw = open(W + '.bin', 'rb').read(); te = st[-1] + F[st[-1]]
        im = array.array('I'); im.frombytes(raw[:te & ~3]); n = hit = 0; ex = []; miss = []
        for k, x in enumerate(im):
            if (x & 0xfffffc1f) != 0xd61f0000: continue
            a = k * 4; s = st[bisect.bisect_right(st, a) - 1]
            if a >= s + F[s]: continue
            n += 1; t = find(raw, a, s, s + F[s], te)
            if t: hit += 1; ex.append((hex(a), len(t)))
            else:                                            # suspicious: the function goes on after the br and nothing known branches there
                b = [im[z] for z in range(max(s // 4, k - 12), k)]
                if any((y & 0xffe0fc00) in (0xb8a07800, 0x78607800, 0x38606800, 0x38606800 | 0x1000) for y in b): miss.append(hex(a))
        print(m, 'br', n, 'table form found', hit, 'crash one', [e for e in ex if e[0] == '0x23c87e4'], '| table-like but not this form', len(miss), miss[:8])
