import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import json,struct,bisect,collections
import numpy as np
W=_P.R+'v1.17.2/img/main'; raw=open(W+'.bin','rb').read(); img=np.frombuffer(raw,dtype='<u4',count=117505864//4)
F=json.load(open(W+'.funcs.json')); fde={int(k,16):v for k,v in F['fde'].items()}; st=sorted(fde)
D=json.load(open(W+'.json'))['dynamic']; one=lambda k:D[k][0] if isinstance(D[k],list) else D[k]
jr,js,sy,sr=one('JMPREL'),one('PLTRELSZ'),one('SYMTAB'),one('STRTAB'); got={}
for o in range(jr,jr+js,24):
    off,info,_=struct.unpack_from('<QQq',raw,o); n=struct.unpack_from('<I',raw,sy+24*(info>>32))[0]; got[off]=raw[sr+n:raw.index(b'\0',sr+n)].decode()
plt={}
for i in np.nonzero(img==0xd61f0220)[0]:
    a,l,d=int(img[i-3]),int(img[i-2]),int(img[i-1])
    if (a&0x9f00001f)!=0x90000010 or (l&0xffc003ff)!=0xf9400211: continue
    im=((a>>5&0x7ffff)<<2|(a>>29&3)); im-=(im>>20)<<21; pc=int(i-3)*4; g=(pc&~0xfff)+(im<<12)+((l>>10&0xfff)*8)
    if g in got: plt[pc]=got[g]
print('import slots',len(got),'stubs found',len(plt),'range',hex(min(plt)),hex(max(plt)))
pc=np.nonzero((img>>26)==0x25)[0]; im=(img[pc]&0x3ffffff).astype(np.int64); im[im>=1<<25]-=1<<26
c=collections.Counter(((pc+im)*4).tolist()); rest={t:n for t,n in c.items() if t not in fde and t not in plt}
print('remaining targets',len(rest),'calls',sum(rest.values())); add={}; odd=[]
for t in sorted(rest):
    i=bisect.bisect_right(st,t); lim=st[i] if i<len(st) else len(img)*4; nxt=min([x for x in rest if x>t]+[lim]); e=t; ok=False
    while e<min(nxt,lim):
        w=int(img[e//4]); e+=4
        if w==0 : e-=4; ok=True; break
        if w in(0xd65f03c0,) or (w&0xfffffc1f)==0xd61f0000 or (w&0xfc000000)==0x14000000: ok=True; break
    add[t]=e-t
    if not ok: odd.append((hex(t),e-t,rest[t]))
print('helper sizes',collections.Counter(add.values()).most_common(8),'uncertain ends',len(odd),odd[:8])
json.dump({'plt':{hex(k):v for k,v in plt.items()},'add':{hex(k):v for k,v in add.items()}},open(_P.R+'v1.17.2/img/main.fix.json','w'))
