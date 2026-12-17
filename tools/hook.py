"""Make game functions hookable: each offset in tools/hooks.txt gets its body renamed o_<offset>; engine/runtime/unite_hooks.cpp
defines f_<offset> and may call o_<offset>.  Run before go.sh; recompiles only the files that changed."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import re,subprocess,sys,json,bisect,glob,os
G=_P.R+'v1.17.2/gen/main/'; want={int(l.split()[0],16)&0xfffffff for l in open(_P.R+'tools/hooks.txt') if l.strip() and l[0]!='#'}
idx=_P.R+'v1.17.2/img/main.defs.json'
if not os.path.exists(idx):
    D={}
    for f in glob.glob(G+'*.cpp'):
        for m in re.finditer(r'^void [fo]_([0-9a-f]+)\(Ctx\* __restrict cx\) \{',open(f,encoding='utf8').read(),re.M): D[m[1]]=os.path.basename(f)
    json.dump(D,open(idx,'w'))
D=json.load(open(idx)); by={}
hooked={int(x,16) for x in json.load(open(idx+'.hooked'))} if os.path.exists(idx+'.hooked') else set()
for a in want^hooked: by.setdefault(D['%x'%a],[]).append(a)
for f,l in by.items():
    s=open(G+f,encoding='utf8',newline='').read()
    for a in l:
        x='%x'%a; F=f'void f_{x}(Ctx* __restrict cx) {{'; O=f'void f_{x}(Ctx* __restrict);void o_{x}(Ctx* __restrict cx) {{'
        p,q=(F,O) if a in want else (O,F); assert s.count(p)==1,(x,f,s.count(p)); s=s.replace(p,q)
    open(G+f,'w',encoding='utf8',newline='').write(s); print(f,['%x'%a for a in l])
json.dump(['%x'%a for a in want],open(idx+'.hooked','w'))
if by and "--no-compile" not in sys.argv: sys.exit(subprocess.run([sys.executable,_P.R+'tools/compile.py','6','main']).returncode)
