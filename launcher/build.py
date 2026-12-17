import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys,os,subprocess
sys.path.insert(0,_P.W+'')
from recomp.toolchain import msvc_env
env=msvc_env(); env=dict(env[0] if isinstance(env,tuple) else env); D=_P.R+'launcher/'
sys.exit(subprocess.run([_P.LLVM+'clang++.exe','-O2','-std=c++20',_P.CPU,'-Wno-pragma-pack',D+'launcher.cpp',D+'unite.res','-o',(sys.argv[1] if len(sys.argv)>1 else _P.R+'Pok\u00e9mon Unite.exe'),'-Wl,/SUBSYSTEM:WINDOWS'],env=env).returncode)
