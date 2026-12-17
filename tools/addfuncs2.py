"""Functions without unwind records, sized by following every path from their start. usage: addfuncs2.py main|sdk|subsdk0  -> <mod>.funcs2.json"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys, json, struct, bisect, os
import numpy as np
mod = sys.argv[1]; W = _P.R+f'v1.17.2/img/{mod}'; raw = open(W + '.bin', 'rb').read(); J = json.load(open(W + '.funcs.json')); meta = json.load(open(W + '.json'))
fde = {int(k, 16): v for k, v in J['fde'].items()}; n0 = len(fde); TE = meta['segments'][0]['size'] & ~3; im = np.frombuffer(raw, dtype='<u4', count=TE // 4); iw = im.astype(np.int64)
plt = set()
if os.path.exists(W + '.fix.json'): plt = {int(k, 16) for k in json.load(open(W + '.fix.json'))['plt']}
# import stubs: adrp x16 / ldr x17,[x16] / add x16 / br x17 (16 bytes each), and PLT0 before them
for p in np.nonzero((im & 0xffffffff) == 0xd61f0220)[0]:
    if p >= 3 and (im[p - 3] & 0x9f00001f) == 0x90000010 and (im[p - 2] & 0xffc003ff) == 0xf9400211: plt.add(int(p - 3) * 4)
base = sorted(fde); bend = [a + fde[a] for a in base]
def known(a): i = bisect.bisect_right(base, a) - 1; return i >= 0 and a < bend[i]
def inplt(a): return (a & ~15) in plt or (a & ~3) in plt or any((a - k) in plt for k in (4, 8, 12))
def gapend(a): i = bisect.bisect_right(base, a); return base[i] if i < len(base) else TE
def sx(v, b): return v - (1 << b) if v >> (b - 1) else v
def targets(a, w):
    """(kind, target): kind b / cond / bl / ret / br"""
    if (w & 0xfc000000) == 0x14000000: return 'b', a + sx(w & 0x3ffffff, 26) * 4
    if (w & 0xfc000000) == 0x94000000: return 'bl', a + sx(w & 0x3ffffff, 26) * 4
    if (w & 0xff000010) == 0x54000000 or (w & 0x7e000000) == 0x34000000: return 'cond', a + sx(w >> 5 & 0x7ffff, 19) * 4
    if (w & 0x7e000000) == 0x36000000: return 'cond', a + sx(w >> 5 & 0x3fff, 14) * 4
    if (w & 0xfffffc1f) == 0xd65f0000: return 'ret', 0
    if (w & 0xfffffc1f) == 0xd61f0000: return 'br', 0
    return None, 0
starts = set()
def want(a): return 0 <= a < TE and not a & 3 and a not in fde and not known(a) and not inplt(a) and int(im[a // 4]) != 0
pc = np.nonzero((im >> 26) == 0x25)[0]; o = iw[pc] & 0x3ffffff; o[o >= 1 << 25] -= 1 << 26      # calls and tail jumps out of known functions
for t in np.unique((pc + o) * 4): starts.add(int(t)) if want(int(t)) else None
pc = np.nonzero((im >> 26) == 5)[0]; o = iw[pc] & 0x3ffffff; o[o >= 1 << 25] -= 1 << 26
for p, t in zip(pc * 4, (pc + o) * 4):
    if want(int(t)) and known(int(p)): starts.add(int(t))
m0 = struct.unpack_from('<I', raw, 4)[0]; dy = m0 + struct.unpack_from('<i', raw, m0 + 4)[0]; D = {}
while True:
    t, v = struct.unpack_from('<QQ', raw, dy); dy += 16
    if not t: break
    D[t] = v
r = np.frombuffer(raw, dtype='<u8', count=D[8] // 8, offset=D[7]).reshape(-1, 3)
for a in np.unique(r[((r[:, 1] & 0xffffffff) == 1027) & (r[:, 2] < TE) & (r[:, 2] > 16), 2]): starts.add(int(a)) if want(int(a)) else None
if 36 in D:
    nx = 0
    def rl(o):
        v = struct.unpack_from('<Q', raw, o)[0] if o + 8 <= len(raw) else 0
        if 16 < v < TE and want(v): starts.add(v)
    for k in range(D[36], D[36] + D[35], 8):
        e = struct.unpack_from('<Q', raw, k)[0]
        if not e & 1: rl(e); nx = e + 8
        else:
            for b in range(63):
                if e >> (b + 1) & 1: rl(nx + 8 * b)
            nx += 504
for p in np.nonzero((im & 0x9f000000) == 0x90000000)[0]:                                        # adrp + add: function pointers made in code
    w = int(im[p]); v = sx((w >> 5 & 0x7ffff) << 2 | (w >> 29 & 3), 21); pg = ((int(p) * 4) & ~0xfff) + (v << 12)
    if not (0 <= pg < TE): continue
    for j in range(p + 1, min(p + 9, len(im))):
        x = int(im[j])
        if (x & 0xffc00000) == 0x91000000 and (x >> 5 & 31) == (w & 31):
            a = pg + (x >> 10 & 0xfff); starts.add(a) if want(a) else None; break
        if (x & 31) == (w & 31): break
strong = set(starts); add = {}; jt = 0                  # strong: called or pointed at. weak: only jumped to; cutting there is safe (a jump to a start is a tail call)
while True:
    new = set(); ns = set(); cur = sorted(starts); stc = sorted(strong); add = {}; jt = 0
    for a in cur:
        lim = min(gapend(a), TE); i = bisect.bisect_right(cur, a); nxs = min(cur[i] if i < len(cur) else TE, lim)
        i = bisect.bisect_right(stc, a); nst = min(stc[i] if i < len(stc) else TE, lim)
        seen = set(); work = [a]; hi = a; table = False
        while work:
            q = work.pop()
            while q < lim and q not in seen and not inplt(q):
                w = int(im[q // 4])
                if w == 0 or (q != a and q in starts): break
                seen.add(q); hi = max(hi, q + 4); k, t = targets(q, w)
                if k in ('b', 'cond') and a <= t < nxs: work.append(t)
                if k == 'br' and any((int(im[z // 4]) & 0x9f000000) == 0x10000000 for z in range(max(a, q - 64), q, 4)): table = True
                if (w & 0x9f000000) == 0x10000000:                                             # adr: a jump table's first case
                    t = q + sx((w >> 5 & 0x7ffff) << 2 | (w >> 29 & 3), 21)
                    if a < t < nst: work.append(t)
                if k in ('b', 'ret', 'br') or (w & 0xffe0001f) == 0xd4200000: break
                q += 4
        if table: hi = max(hi, nst); jt += 1                                                   # its cases reach to the next real function
        while hi > a and im[hi // 4 - 1] == 0: hi -= 4
        if hi > a: add[a] = hi - a
        for q in range(a, hi, 4):                                                              # every way out of it, walked or not
            k, t = targets(q, int(im[q // 4]))
            if k == 'bl' and want(t) and t not in strong: ns.add(t)
            elif k in ('b', 'cond') and not a <= t < hi and want(t) and t not in starts: new.add(t)
    if not new and not ns - strong: break
    strong |= ns; starts |= new | ns
J['fde'].update({hex(k): v for k, v in sorted(add.items())}); json.dump(J, open(W + '.funcs2.json', 'w'))
cut = [hex(a) for a in add if any(a < b < a + add[a] for b in (base[bisect.bisect_right(base, a)],) if bisect.bisect_right(base, a) < len(base))]
print(mod, 'functions', n0, '->', len(J['fde']), '| added', len(add), '| with jump tables', jt, '| running into a known function', len(cut))

# jumps into the middle of a function with an unwind record: a second, overlapping function from there to that one's end
S = {int(k, 16): v for k, v in J['fde'].items()}; todo = sorted(S.items()); mids = 0
while todo:
    nxt = []
    for a, n in todo:
        for q in range(a, a + n, 4):
            w = int(im[q // 4])
            if (w >> 26) != 5 and (w & 0x7c000000) != 0x34000000 and (w & 0xff000010) != 0x54000000: continue
            k, t = targets(q, w)
            if k in ('b', 'cond') and not a <= t < a + n and t not in S and not inplt(t) and 0 <= t < TE:
                i = bisect.bisect_right(base, t) - 1
                if i >= 0 and t < bend[i]: S[t] = bend[i] - t; nxt.append((t, S[t])); mids += 1
                else: print('nowhere', hex(q), hex(t))
    todo = nxt
J['fde'] = {hex(k): v for k, v in sorted(S.items())}; json.dump(J, open(W + '.funcs2.json', 'w')); print(mod, 'functions entered in the middle', mids, 'total', len(S))
