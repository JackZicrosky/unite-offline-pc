"""C++ exceptions + setjmp / longjmp: functions with landing pads run inside __try and can be re-entered at a pad (engine: unite_eh.cpp)."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import os, re, json
import gen as G
E = G.Emitter; SJ = {'setjmp', '_setjmp'}
def install(mod):
    if os.environ.get('UNITE_NOEH'): return
    pads = {int(k, 16): v for k, v in json.load(open(_P.R+f'v1.17.2/img/{mod}.eh.json')).items()}
    st = {'plt': {}}; pm = G.plt_map
    def plt_map(img, info, got, text_end, nslots=0):
        out = pm(img, info, got, text_end, nslots); st['plt'] = out; return out
    G.plt_map = plt_map
    E.labels = property(lambda s: s._labels, lambda s, v: (v.update(s.__dict__.get('_lps', ())), setattr(s, '_labels', v))[1])
    orig = E.function; TAIL = re.compile(r'\[\[clang::musttail\]\] return ([A-Za-z_0-9]+)\(cx\);')
    sj_pc = {}
    def setjmp_calls(self, start, end):
        if 'names' not in st:      # setjmp's import stubs, then every bl to one
            import array
            names = self.imports
            sj = {a for a, v in st['plt'].items() if (names[v] if isinstance(v, int) else v) in SJ}; st['names'] = 1
            im = array.array('I'); top = max(self.fde) + self.fde[max(self.fde)]; im.frombytes(bytes(self.img[:top & ~3])); hit = []
            for i, w in enumerate(im):
                if w >> 26 == 0x25:
                    o = w & 0x3ffffff
                    if i * 4 + (o - (1 << 26) if o >> 25 else o) * 4 in sj: hit.append(i * 4 + 4)
            sj_pc['all'] = hit; print('setjmp stubs', [hex(x) for x in sj], 'calls', [hex(x - 4) for x in sj_pc['all']])
        return [x for x in sj_pc['all'] if start < x < end]
    def function(self, start):
        end = start + self.fde[start]; lps = sorted(set(pads.get(start, ())) | set(setjmp_calls(self, start, end)))
        self._lps = lps
        try: s = orig(self, start)
        finally: self._lps = ()
        if not lps: return s
        head, rest = s.split('\n', 1); pro, rest = rest.split('\n', 1); k = rest.rindex('\n}\n'); body, post = rest[:k], rest[k + 3:]
        assert pro.startswith('LCtx lc_(cx);') and head.endswith('{'), (hex(start), head, pro[:60])
        body, nt = TAIL.subn(r'{ tail_ = \1; goto T_; }', body); self.stats['eh_funcs'] += 1; self.stats['eh_pads'] += len(lps)
        sw = ' '.join(f'case {p:#x}: goto L_{p:x};' for p in lps)
        return (f'{head}\n{pro}\nconst u64 cfa_ = (*cx).sp; u64 lp_ = 0;{" void (*tail_)(Ctx* __restrict);" if nt else ""}\nA_:;\n__try {{\n'
                f'switch (lp_) {{ case 0: break; {sw} default: __builtin_unreachable(); }}\n{body}\n'
                f'}} __except (un_eh_filter(_exception_info(), cfa_, IMGBASE + {start:#x}ull, IMGBASE + {end:#x}ull)) {{ }}\n'
                f'lp_ = un_eh_pad() - IMGBASE; un_lsi_all(cx, lc_); goto A_;\n' + ('T_: [[clang::musttail]] return tail_(cx);\n' if nt else '') + '}\n' + post)
    E.function = function
    return st
