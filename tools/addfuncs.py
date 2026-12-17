"""main.funcs.json + the helper functions that have no unwind record (called directly, or through a relocated pointer)."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import json, struct, bisect
W=_P.R+'v1.17.2/img/main'; raw=open(W+'.bin','rb').read(); F=json.load(open(W+'.funcs.json')); X=json.load(open(W+'.fix.json'))
fde={int(k,16):v for k,v in F['fde'].items()}; n0=len(fde); plt={int(k,16) for k in X['plt']}; add={int(k,16):v for k,v in X['add'].items()}
D=json.load(open(W+'.json'))['dynamic']; one=lambda k:D[k][0] if isinstance(D[k],list) else D[k]
st=sorted(fde); ptr=set()
for o in range(one('RELA'),one('RELA')+one('RELASZ'),24):
    _,info,a=struct.unpack_from('<QQq',raw,o)
    if info&0xffffffff==1027 and 0<a<117505864 and a%4==0 and a not in fde and a not in plt and a not in add:
        i=bisect.bisect_right(st,a)-1
        if a>=st[i]+fde[st[i]]: ptr.add(a)
allst=sorted(set(st)|set(add)|ptr|plt)
for a in ptr:
    lim=allst[bisect.bisect_right(allst,a)]; e=a
    while e<lim:
        w=struct.unpack_from('<I',raw,e)[0]
        if w==0: break
        e+=4
        if w==0xd65f03c0 or (w&0xfffffc1f)==0xd61f0000 or (w&0xfc000000)==0x14000000: break
    if e>a: add[a]=e-a
F['fde'].update({hex(k):v for k,v in add.items() if v>0}); json.dump(F,open(W+'.funcs2.json','w'))
print('functions',n0,'->',len(F['fde']),'| pointer-only helpers',len(ptr))
