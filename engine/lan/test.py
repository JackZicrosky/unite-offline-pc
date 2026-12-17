import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')), 'tools')); import paths as _P
import sys,os,subprocess
sys.path.insert(0,_P.W+'')
from recomp.toolchain import msvc_env
env=msvc_env(); env=dict(env[0] if isinstance(env,tuple) else env); D=_P.R+'engine/lan/'
r=subprocess.run([_P.LLVM+'clang++.exe','-O1','-std=c++20','-Wno-pragma-pack','-D_CRT_SECURE_NO_WARNINGS','-D_WINSOCK_DEPRECATED_NO_WARNINGS',D+'lan_test.cpp','-o',D+'lan_test.exe'],env=env).returncode
sys.exit(r or subprocess.run([D+'lan_test.exe'],timeout=120).returncode)
