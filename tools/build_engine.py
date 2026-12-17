"""Build the UNITE engine copy's runtime for Zen 3 and link it with the game objects. usage: build_engine.py [rt|link|all]"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys, os, subprocess, glob, re, time
sys.path.insert(0, _P.W+'')
from recomp.toolchain import msvc_env
env = msvc_env(); env = dict(env[0] if isinstance(env, tuple) else env)
R = _P.R+''; B = _P.LLVM+''; OUT = R + 'v1.17.2/rt'; what = sys.argv[1] if len(sys.argv) > 1 else 'all'
env['TOTK_APP_ICON_RES'] = R + 'launcher/unite.res'
env.update(CC=B + 'clang.exe', CXX=B + 'clang++.exe', VULKAN_SDK=_P.VULKAN)
import shutil
ninja = shutil.which('ninja') or next(iter(glob.glob(os.path.dirname(sys.executable) + '/**/ninja.exe', recursive=True)))
subprocess.run([sys.executable, '-I', _P.W+'engine/tools/recomp/mkninja_win.py', '--root', R + 'engine', '--gen', R + 'v1.17.2/gen/main', '--out', OUT, '--obj', R + 'v1.17.2/obj',
                '--vcpkg', R + 'engine/third_party/opus', '--prebuilt-gen', '--rt-exclude', 'totk_*,dbatch_probe.cpp,pc_gameplay.cpp,nvn/totk_game_patches.c',
                '--rt-extra', 'game/none.cpp,game/unite.cpp', '--define', 'NXR_GAME_ID=2', '--exe', 'unite.exe'], env=env, check=True, stdout=subprocess.DEVNULL)
n = open(OUT + '/build.ninja').read().replace('-march=x86-64-v3', _P.CPU)
for m in ('main', 'sdk', 'subsdk0'):        # objects whose source is gone would define functions twice
    for o in glob.glob(f'{R}v1.17.2/obj/{m}/*.o'):
        if not os.path.exists(f'{R}v1.17.2/gen/{m}/' + os.path.basename(o)[:-2] + '.cpp'): print('outdated object removed', os.path.basename(o)); os.remove(o)
objs = [o.replace('\\', '/') for m in ('main', 'sdk', 'subsdk0') for o in sorted(glob.glob(f'{R}v1.17.2/obj/{m}/*.o'))]
n = re.sub(r'(build \S*unite\.exe: link)(.*)', lambda m: m[1] + ' ' + ' '.join(o.replace(':', '$:') for o in objs) + ' ' + ' '.join(x for x in m[2].split() if '/rt/' in x), n)
open(OUT + '/build.ninja', 'w', newline='\n').write(n)
t = time.time(); target = ['objs-rt'] if what == 'rt' else []
r = subprocess.run([ninja, '-C', OUT, '-j', '6', '-k', '0'] + target, env=env, capture_output=True, text=True, errors='replace', creationflags=0x4000)
o = r.stdout + r.stderr; errs = [l for l in o.splitlines() if re.search(r'error|undefined|FAILED', l)]
print('exit', r.returncode, f'{time.time()-t:.0f}s', '| error lines', len(errs)); print('\n'.join(x[:260] for x in errs[:45])); print(o[-300:]); sys.exit(r.returncode)
