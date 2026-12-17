"""xref.py <hex addr or text>...: code that loads the address of a string (adrp+add) in main.bin"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys,numpy as np,bisect,json
d=open(_P.R+'v1.17.2/img/main.bin','rb').read(); T=0x23c0000+0x7000000
js=json.load(open(_P.R+'v1.17.2/img/main.defs.json')); ks=sorted(int(k.replace('f_',''),16) for k in js)
w=np.frombuffer(d[:0x9800000],'<u4'); ad=np.nonzero((w&0x9f000000)==0x90000000)[0]
def find(t):
    r=[]
    for j in range(1,12):
        i=ad[ad+j<len(w)]; n=w[i+j]; a=w[i]; m=((n&0xffc00000)==0x91000000)&((n>>5&31)==(a&31)); i=i[m]; n=n[m]; a=a[m]
        imm=((a>>5&0x7ffff).astype(np.int64)<<2)|(a>>29&3); imm[imm>=1<<20]-=1<<21
        v=((i.astype(np.int64)*4)&~0xfff)+(imm<<12)+(n>>10&0xfff); r+=[int(x)*4+j*4 for x in i[v==t]]
    return sorted(set(r))
for q in sys.argv[1:]:
    try: t=[int(q,16)]
    except ValueError:
        t=[];p=d.find(q.encode())
        while p>=0 and len(t)<6:
            s=d.rfind(b'\0',0,p)+1; t.append(s); p=d.find(q.encode(),p+1)
    for a in t:
        e=d.index(b'\0',a); print(hex(a),d[a:e][:100]); 
        for x in find(a): print('   at',hex(x),'in fn',hex(ks[bisect.bisect_right(ks,x)-1]))
