"""Move every function too big for clang to optimise in reasonable time into its own giant_<addr>.cpp (compile.py: -O0). Run after translate.py main."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import re, glob, os
D = _P.R+'v1.17.2/gen/main/'; LIMIT = 4_000_000
for p in sorted(glob.glob(D + 'tu_*.cpp')):
    if os.path.getsize(p) < LIMIT: continue
    s = open(p, encoding='utf8', newline='').read(); defs = list(re.finditer(r'^void (f_[0-9a-f]+)\([^;\n]*\{', s, re.M)); head = s[:defs[0].start()]; body = []; sigs = []; big = []
    for k, m in enumerate(defs):
        b = defs[k + 1].start() if k + 1 < len(defs) else len(s); t = s[m.start():b]
        if len(t) > LIMIT: big.append((m.group(1), len(t))); sigs.append(m.group(0)[:-1].rstrip() + ';\n'); open(D + f'giant_{m.group(1)[2:]}.cpp', 'w', encoding='utf8', newline='').write(head + t)
        else: body.append(t)
    if big: open(p, 'w', encoding='utf8', newline='').write(head + ''.join(sigs) + ''.join(body)); print(os.path.basename(p), 'moved', big)
print('giants', [os.path.basename(x) for x in glob.glob(D + 'giant_*.cpp')])
