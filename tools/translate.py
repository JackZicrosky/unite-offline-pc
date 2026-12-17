"""Translate a module with gen_unite.py in shares, then replace only the files whose text changed (so compile.py redoes only those).
usage: translate.py main|sdk|subsdk0"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import subprocess, sys, time, json, os, shutil, filecmp
m = sys.argv[1]; W = _P.R+'v1.17.2/'; S = _P.W+'tools/engine/genshard.py'; t = time.time()
N, fj, extra = {'main': (4, 'main.funcs2.json', ['--lctx-mem', '38309', '--lctx-keep', '25502c0,257cda0,25a72e0,25d5330,26454c0,27fd120,2f6dd50']),
                'sdk': (2, 'sdk.funcs2.json', ['--base', '0x7180000000', '--prefix', 's']),
                'subsdk0': (2, 'subsdk0.funcs.json', ['--base', '0x7190000000', '--prefix', 'u'])}[m]
opt = extra + ['--plt-all', '--simd', '--nanrun', '--vdirect']; tmp = W + f'gen/{m}.new'; out = W + f'gen/{m}'
parts = [f'{tmp}.part{i}' for i in range(N)]
for d in parts + [tmp]: shutil.rmtree(d, ignore_errors=True)
os.environ['UNITE_MOD'] = m
ps = [subprocess.Popen([sys.executable, '-I', S, _P.R+'tools/gen_unite.py', str(i), str(N), W + 'img/' + m, W + 'img/' + fj, d] + opt,
      stdout=open(d + '.log', 'w'), stderr=subprocess.STDOUT, creationflags=0x4000 | 0x08000000) for i, d in enumerate(parts)]
rcs = [p.wait() for p in ps]
if any(rcs): print('FAILED', rcs, open(parts[[bool(x) for x in rcs].index(True)] + '.log').read()[-2000:]); sys.exit(1)
subprocess.run([sys.executable, '-I', S, '--merge', tmp] + parts, check=True, creationflags=0x08000000)
new, old = set(os.listdir(tmp)), set(os.listdir(out)); ch = 0
for f in new:
    if f not in old or not filecmp.cmp(f'{tmp}/{f}', f'{out}/{f}', shallow=False): shutil.copyfile(f'{tmp}/{f}', f'{out}/{f}'); ch += 1
for f in old - new: os.remove(f'{out}/{f}')
for d in parts + [tmp]: shutil.rmtree(d, ignore_errors=True)
r = json.load(open(out + '/report.json'))
print(m, 'functions', r['functions'], 'unhandled', r['unhandled_total'], r['unhandled'][:12], 'bl_unknown', r['stats'].get('bl_unknown', 0), '| files', len(new), 'changed', ch, 'removed', len(old - new), f'{time.time()-t:.0f}s', flush=True)
