"""gen.py for UNITE: main's mid-text import stubs + the vector / crypto instructions the stock recompiler lacks
(unite_simd.h). FPSR.QC (the sticky saturation flag) is not modelled, as in gen.py's own saturating forms."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys, re
sys.path.insert(0, _P.W+'engine/tools/recomp')
import gen as G
E, varr, velem, imm, UF, SF, UT, ST = G.Emitter, G.varr, G.velem, G.imm, G.UF, G.SF, G.UT, G.STT
_orig = G.plt_map
def plt_map(img, info, got, text_end, nslots=0):
    out = _orig(img, info, got, text_end, nslots)
    return out or _orig(img, info, got, 0x243b720, nslots)
G.plt_map = plt_map
V = lambda r: f'c->v[{r}]'
def F(e, sg): return (SF if sg else UF)[e]
def TY(e, sg): return (ST if sg else UT)[e]
def put(d, cnt, dst, body, init='vzero()'): return f'{{ V128 r_ = {init}; LANES(0, {cnt}, r_.{dst} = {body}); {V(d)} = r_; }}'
def add(name, fn, override=False):
    old = getattr(E, 'i_' + name, None)
    if old and not override: raise SystemExit('gen.py already has i_' + name)
    setattr(E, 'i_' + name, (lambda self, a, ops, f=fn, o=old: f(self, a, ops, o)))
def is_v(o): return bool(G.VREG.match(o))
# three-register widening: long[i] = acc + n[i] * m[i]
def mull(sg, hi, acc):
    def f(self, a, ops, old):
        if not is_v(ops[0]): return old(self, a, ops)
        d, cnt, e = varr(ops[0]); n, _, s = varr(ops[1]); o = cnt if hi else 0; t = TY(e, sg); el = G.VELEM.match(ops[2])
        m = f'{V(int(el[1]))}.{F(s, sg)}[{int(el[3], 0)}]' if el else f'{V(varr(ops[2])[0])}.{F(s, sg)}[i + {o}]'
        p = f'({UT[e]})(({t}){V(n)}.{F(s, sg)}[i + {o}] * ({t}){m})'
        return put(d, cnt, f'{UF[e]}[i]', f'({UT[e]})({V(d)}.{UF[e]}[i] + {p})' if acc else p)
    return f
for sg, p in ((True, 's'), (False, 'u')):
    for hi in (0, 1):
        for acc, nm in ((False, 'mull'), (True, 'mlal')):
            k = p + nm + ('2' if hi else '')
            if k in ('smull', 'umull'): add(k, mull(sg, hi, acc), True)
            elif not hasattr(E, 'i_' + k): add(k, mull(sg, hi, acc))
# narrowing: body(x) over the wide lane; the "2" forms keep the low half
def narrow(hi, sg, body):
    def f(self, a, ops, old):
        d, cnt, e = varr(ops[0]); n, _, w = varr(ops[1]); k = cnt // 2 if hi else cnt
        return put(d, k, f'{UF[e]}[i + {k if hi else 0}]', f'({UT[e]})' + body(f'{V(n)}.{F(w, sg)}[i]', ops, e, w), V(d) if hi else 'vzero()')
    return f
rnd = lambda x, s: f'(((__int128){x} + ((__int128)1 << {s - 1})) >> {s})'
for hi in (0, 1):
    z = '2' if hi else ''
    T = {'shrn': narrow(hi, False, lambda x, o, e, w: f'({x} >> {imm(o[2])})'),
         'sqshrn': narrow(hi, True, lambda x, o, e, w: f'un_sat<{ST[e]}>({x} >> {imm(o[2])})'),
         'sqrshrn': narrow(hi, True, lambda x, o, e, w: f'un_sat<{ST[e]}>({rnd(x, imm(o[2]))})'),
         'uqxtn': narrow(hi, False, lambda x, o, e, w: f'un_sat<{UT[e]}>({x})'),
         'addhn': narrow(hi, False, lambda x, o, e, w: f'(({UT[w]})({x} + {V(varr(o[2])[0])}.{UF[w]}[i]) >> {e})')}
    for k, fn in T.items():
        if not hasattr(E, 'i_' + k + z): add(k + z, fn)
def same(sg, body):
    def f(self, a, ops, old):
        d, cnt, e = varr(ops[0]); fl = F(e, sg); x = f'{V(varr(ops[1])[0])}.{fl}[i]'
        y = f'{V(varr(ops[2])[0])}.{fl}[i]' if len(ops) > 2 and is_v(ops[2]) else (imm(ops[2]) if len(ops) > 2 else None)
        return put(d, cnt, f'{UF[e]}[i]', f'({UT[e]})' + body(x, y, f'{V(d)}.{UF[e]}[i]', e, TY(e, sg)))
    return f
add('usra', same(False, lambda x, s, d, e, t: f'({d} + ' + ('0' if s >= e else f'({x} >> {s})') + ')'))
add('sri', same(False, lambda x, s, d, e, t: f'({d})' if s >= e else f'(({d} & ~({t})(({t})~({t})0 >> {s})) | ({x} >> {s}))'))
add('uqadd', same(False, lambda x, y, d, e, t: f'un_sat<{t}>((__int128){x} + {y})'))
add('sqshl', same(True, lambda x, y, d, e, t: f'un_sqshl<{t}>({x}, (s8){y})'))
add('srshl', same(True, lambda x, y, d, e, t: f'un_srshl<{t}>({x}, (s8){y})'))
add('sqrdmulh', same(True, lambda x, y, d, e, t: f'un_sat<{t}>(((__int128)2 * {x} * {y} + ((__int128)1 << {e - 1})) >> {e})'))
add('abs', same(True, lambda x, y, d, e, t: f'({x} < 0 ? ({UT[e]})0 - ({UT[e]}){x} : ({UT[e]}){x})'))
for p, s in (('smaxp', 's'), ('umaxp', 'u')):
    add(p, lambda self, a, ops, old, s=s: self._pairwise(ops, lambda x, y: f'({x} > {y} ? {x} : {y})', s))
def addlp(sg, acc):
    def f(self, a, ops, old):
        d, cnt, e = varr(ops[0]); n, _, s = varr(ops[1]); x = f'{V(n)}.{F(s, sg)}'; t = TY(e, sg)
        return put(d, cnt, f'{UF[e]}[i]', f'({UT[e]})(' + (f'{V(d)}.{UF[e]}[i] + ' if acc else '') + f'({t}){x}[2 * i] + ({t}){x}[2 * i + 1])')
    return f
for k, sg, acc in (('uaddlp', 0, 0), ('saddlp', 1, 0), ('sadalp', 1, 1), ('uadalp', 0, 1)):
    if not hasattr(E, 'i_' + k): add(k, addlp(sg, acc))
def saddw(hi):
    def f(self, a, ops, old):
        d, cnt, e = varr(ops[0]); n = varr(ops[1])[0]; m, _, s = varr(ops[2])
        return put(d, cnt, f'{UF[e]}[i]', f'({UT[e]})({V(n)}.{UF[e]}[i] + ({UT[e]})({ST[e]}){V(m)}.{SF[s]}[i + {cnt if hi else 0}])')
    return f
for k, hi in (('saddw', 0), ('saddw2', 1)):
    if not hasattr(E, 'i_' + k): add(k, saddw(hi))
def uaddlv(self, a, ops, old):
    c_, d = G.freg(ops[0]); n, cnt, s = varr(ops[1])
    return f'{{ V128 r_ = vzero(); u64 t_ = 0; LANES(0, {cnt}, t_ += {V(n)}.{UF[s]}[i]); r_.d[0] = t_; {V(d)} = r_; }}'
add('uaddlv', uaddlv)
def addp(self, a, ops, old):
    if is_v(ops[0]): return old(self, a, ops)
    d = G.freg(ops[0])[1]; n = varr(ops[1])[0]
    return f'{{ V128 r_ = vzero(); r_.d[0] = {V(n)}.d[0] + {V(n)}.d[1]; {V(d)} = r_; }}'
add('addp', addp, True)
def sshr(self, a, ops, old):
    if is_v(ops[0]): return old(self, a, ops)
    d = G.freg(ops[0])[1]; n = G.freg(ops[1])[1]
    return f'{{ V128 r_ = vzero(); r_.sd[0] = {V(n)}.sd[0] >> {min(imm(ops[2]), 63)}; {V(d)} = r_; }}'
add('sshr', sshr, True)
def fcvtn2(self, a, ops, old):
    d, _, e = varr(ops[0]); n, _, w = varr(ops[1])
    if (e, w) != (32, 64): raise G.Unhandled('fcvtn2 half')
    return f'{{ V128 r_ = {V(d)}; LANES(0, 2, r_.f[i + 2] = (float){V(n)}.fd[i]); {V(d)} = r_; }}'
add('fcvtn2', fcvtn2)
def rev(bits):
    def f(self, a, ops, old):
        if not is_v(ops[0]): return old(self, a, ops)
        d, cnt, e = varr(ops[0]); n = varr(ops[1])[0]
        return put(d, cnt, f'{UF[e]}[i]', f'{V(n)}.{UF[e]}[i ^ {bits // e - 1}]')
    return f
add('rev16', rev(16), True); add('rev32', rev(32), True)
N = lambda o: int(re.match(r'[a-z]+(\d+)', o)[1])
vf = lambda fn: (lambda self, a, ops, old: f'{V(N(ops[0]))} = {fn(*[N(x) for x in ops])};')
add('aese', vf(lambda d, n: f'un_aese({V(d)}, {V(n)})')); add('aesd', vf(lambda d, n: f'un_aesd({V(d)}, {V(n)})'))
add('aesmc', vf(lambda d, n: f'un_aesmc({V(n)})')); add('aesimc', vf(lambda d, n: f'un_aesimc({V(n)})'))
def pmull(hi):
    def f(self, a, ops, old):
        if not ops[0].endswith('.1q'): raise G.Unhandled('pmull shape')
        return f'{V(N(ops[0]))} = un_pmull({V(N(ops[1]))}.d[{hi}], {V(N(ops[2]))}.d[{hi}]);'
    return f
add('pmull', pmull(0)); add('pmull2', pmull(1))
add('sha256h', vf(lambda d, n, m: f'un_sha256h({V(d)}, {V(n)}, {V(m)}, true)'))
add('sha256h2', vf(lambda d, n, m: f'un_sha256h({V(n)}, {V(d)}, {V(m)}, false)'))
add('sha256su0', vf(lambda d, n: f'un_sha256su0({V(d)}, {V(n)})')); add('sha256su1', vf(lambda d, n, m: f'un_sha256su1({V(d)}, {V(n)}, {V(m)})'))
for k, i in (('sha1c', 0), ('sha1p', 1), ('sha1m', 2)):
    add(k, vf(lambda d, n, m, i=i: f'un_sha1({V(d)}, {V(n)}.s[0], {V(m)}, {i})'))
add('sha1su0', vf(lambda d, n, m: f'un_sha1su0({V(d)}, {V(n)}, {V(m)})')); add('sha1su1', vf(lambda d, n: f'un_sha1su1({V(d)}, {V(n)})'))
add('sha1h', lambda self, a, ops, old: f'{{ V128 r_ = vzero(); r_.s[0] = un_rol({V(N(ops[1]))}.s[0], 30); {V(N(ops[0]))} = r_; }}')
# hints, cache maintenance of code that never changes, unsigned pointers
for k in ('wfe', 'sevl'): add(k, lambda self, a, ops, old: '_mm_pause();')
for k in ('ic', 'autia1716', 'autib1716'): add(k, lambda self, a, ops, old: '/* no effect here */;')
def mrs(self, a, ops, old):
    return G.W(ops[0], '0x8444c004ull') if ops[1] == 'ctr_el0' else old(self, a, ops)
add('mrs', mrs, True)
if __name__ == '__main__':
    import os; sys.path.insert(0, _P.R+'tools'); import gen_eh; gen_eh.install(os.environ['UNITE_MOD']); import gen_jt; gen_jt.install(G)
    G.main()
