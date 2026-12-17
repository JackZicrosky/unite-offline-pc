"""Landing pads of every function from .eh_frame + .gcc_except_table -> img/<mod>.eh.json {function: [landing pads]}. usage: ehscan.py <mod>"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys, json, struct, collections
m = sys.argv[1]; W = _P.R+f'v1.17.2/img/{m}'; raw = open(W + '.bin', 'rb').read()
m0 = struct.unpack_from('<I', raw, 4)[0]; h = m0 + struct.unpack_from('<i', raw, m0 + 16)[0]; assert raw[h:h + 4] == bytes.fromhex('011b033b'), raw[h:h + 4].hex()
n = struct.unpack_from('<I', raw, h + 8)[0]
def ul(p):
    v = s = 0
    while True:
        b = raw[p]; p += 1; v |= (b & 127) << s; s += 7
        if not b & 128: return v, p
def ptr(p, enc):
    f = enc & 15
    if enc == 0xff: return None, p
    if f == 1: v, q = ul(p)
    else:
        k, l = {0: ('<Q', 8), 2: ('<H', 2), 3: ('<I', 4), 4: ('<Q', 8), 10: ('<h', 2), 11: ('<i', 4), 12: ('<q', 8)}[f]; v = struct.unpack_from(k, raw, p)[0]; q = p + l
    return (v + p if (enc & 0x70) == 0x10 and v else v), q
cies = {}; out = {}; st = collections.Counter(); encs = collections.Counter(); ops = collections.Counter()
for i in range(n):
    fs, fo = struct.unpack_from('<ii', raw, h + 12 + i * 8); fd = h + fo; ln, cp = struct.unpack_from('<II', raw, fd); c = fd + 4 - cp
    if c not in cies:
        p = c + 9; e = raw.index(0, p); aug = raw[p:e].decode(); p = e + 1; _, p = ul(p); p0 = p
        while raw[p] & 128: p += 1
        p += 1; _, p = ul(p); pe = le = None; fe = 0
        if aug[0] == 'z':
            _, p = ul(p)
            for ch in aug[1:]:
                if ch == 'R': fe = raw[p]; p += 1
                elif ch == 'L': le = raw[p]; p += 1
                elif ch == 'P': pe = raw[p]; _, p = ptr(p + 1, pe)
        cies[c] = (aug, fe, le, pe)
    aug, fe, le, pe = cies[c]; encs[(aug, fe, le, pe)] += 1
    a, p = ptr(fd + 8, fe); _, p = ptr(p, fe & 15); _, p = ul(p); assert a == h + fs
    if le is None: continue
    l, _ = ptr(p, le)
    if not l: st['no lsda'] += 1; continue
    p = l; e = raw[p]; p += 1; lps = a
    if e != 0xff: lps, p = ptr(p, e)
    e = raw[p]; p += 1
    if e != 0xff: _, p = ul(p)
    ce = raw[p]; p += 1; tl, p = ul(p); end = p + tl; s = set()
    while p < end:
        _, p = ptr(p, ce); _, p = ptr(p, ce); lp, p = ptr(p, ce); _, p = ul(p)
        if lp: s.add(lps + lp)
    st['with lsda'] += 1
    if s: out[hex(a)] = sorted(s); st['with landing pads'] += 1; st['pads'] += len(s)
F = {int(k, 16): v for k, v in json.load(open(W + '.funcs.json'))['fde'].items()}
bad = sum(1 for k, v in out.items() for x in v if not int(k, 16) < x < int(k, 16) + F.get(int(k, 16), 0))
json.dump(out, open(W + '.eh.json', 'w')); print(m, 'fdes', n, dict(st), 'pads outside their function', bad, {str(k): v for k, v in encs.items()})
