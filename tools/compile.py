"""Compile translated modules for the owner's PC only (Zen 3), at below-normal priority. Skips finished objects.
usage: compile.py <jobs> <module>..."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys, os, glob, subprocess, time
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0, _P.W+'')
from recomp.toolchain import msvc_env
env = msvc_env(); env = env[0] if isinstance(env, tuple) else env
W = _P.R+'v1.17.2/'; RT = _P.W+'engine/runtime'
CXX = _P.LLVM+'clang++.exe'
FL = ('--target=x86_64-pc-windows-msvc -std=c++20 -O2 ' + _P.CPU + ' -fdenormal-fp-math=dynamic -fno-math-errno '
      '-Wno-everything -D_CRT_SECURE_NO_WARNINGS -DNOMINMAX -D_USE_MATH_DEFINES -gline-tables-only -fms-runtime-lib=dll '
      '-fno-exceptions -DNXR_GAME_ID=2').split() + ['-I' + RT, '-I'+_P.R+'tools', '-include', 'unite_simd.h']
jobs = int(sys.argv[1]); work = []
for m in sys.argv[2:]:
    os.makedirs(W + 'obj/' + m, exist_ok=True)
    for s in sorted(glob.glob(W + f'gen/{m}/*.cpp')):
        o = W + f'obj/{m}/' + os.path.basename(s)[:-4] + '.o'
        if not (os.path.exists(o) and os.path.getmtime(o) > os.path.getmtime(s)): work.append((s, o))
print(len(work), 'files to compile, jobs', jobs, flush=True); t0 = time.time(); done = 0; fails = []
def one(a):
    s, o = a
    for extra in ([], ['-fno-slp-vectorize']):
        try:
            r = subprocess.run([CXX, *(FL if not any(g in s for g in ('giant_243f1b0', 'giant_24bbb20', 'giant_2521300')) else [x if x != '-O2' else '-O0' for x in FL]), *extra, '-c', s, '-o', o + '.tmp'], env=env, capture_output=True, text=True, errors='replace', creationflags=0x4000 | 0x08000000, timeout=900)
        except subprocess.TimeoutExpired:
            return s, 'compiler stopped after 15 minutes'
        if r.returncode == 0: os.replace(o + '.tmp', o); return s, None
    return s, (r.stdout + r.stderr)[:1500]
with ThreadPoolExecutor(jobs) as ex:
    for s, err in ex.map(one, work):
        done += 1
        if err: fails.append(s); print('FAIL', s, err, flush=True)
        if done % 25 == 0 or done == len(work):
            e = time.time() - t0; print(time.strftime('%I:%M:%S %p'), f'{done}/{len(work)} {e:.0f}s, about {e/done*(len(work)-done)/60:.0f} min left', flush=True)
print('failed', len(fails), fails[:10])
sys.exit(bool(fails))
