"""Read UNITE 1.17.2's IL2CPP metadata: types, fields, constants, method addresses.  Writes dump.cs + il2cpp.pickle"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import struct, pickle, numpy as np, sys
R=_P.R+r'v1.17.2/img/'
d=open(R+'global-metadata.dat','rb').read(); b=bytearray(open(R+'main.bin','rb').read())
h=struct.unpack_from('<68i',d,0)
rel=np.frombuffer(bytes(b[117506192:117506192+39556368]),dtype='<u8').reshape(-1,3)
k=rel[(rel[:,1]&0xffffffff)==0x403]; img=np.frombuffer(b,dtype=np.uint8)
q=np.frombuffer(b,dtype='<u8',count=len(b)//8); 
assert not (k[:,0]&7).any(); q[(k[:,0]>>3).astype(np.int64)]=k[:,2]
def tab(i,fmt,sz): return [struct.unpack_from(fmt,d,h[i]+o) for o in range(0,h[i+1],sz)]
S=h[6]
def s(i): e=d.index(b'\0',S+i); return d[S+i:e].decode('utf8','replace')
props=tab(10,'<iiiIi'.replace('iiiIi','5i'),20); meth=tab(12,'<6i4H',32); fdef=tab(16,'<3i',12); parm=tab(22,'<3i',12); fld=tab(24,'<3i',12)
gp=tab(26,'<iihhhh',16); itf=tab(34,'<i',4); td=tab(40,'<17i8H2I',92); im=tab(42,'<10i',40); gc=tab(30,'<4i',16)
N=len(td); lo=192823296>>3; a=q[lo:]
cand=[i for i in np.nonzero((a[:-4]==N)&(a[2:-2]==N))[0]]
print('types',N,'registration candidates',[hex((lo+i)*8) for i in cand])
mr=(lo+cand[0]-10); U=lambda p:int(q[p>>3])
ntypes,types=int(q[mr+6]),int(q[mr+7]); gcls=(int(q[mr]),int(q[mr+1])); ginst=(int(q[mr+2]),int(q[mr+3])); foff=int(q[mr+11])
PR={1:'void',2:'bool',3:'char',4:'sbyte',5:'byte',6:'short',7:'ushort',8:'int',9:'uint',10:'long',11:'ulong',12:'float',13:'double',14:'string',0x16:'TypedReference',0x18:'IntPtr',0x19:'UIntPtr',0x1c:'object'}
def full(i):
    t=td[i]; n=s(t[0]).split('`')[0]
    if t[4]>=0 : 
        o=tdecl(t[4]); 
        if o: return o+'.'+n
    return n
def tdecl(ti):
    p=U(types+8*ti); e=b[p+10]
    return full(struct.unpack_from('<i',b,p)[0]) if e in(0x11,0x12) else None
memo={}
def ty(p,dep=0):
    if p in memo: return memo[p]
    e=b[p+10]; v=U(p)
    if e in PR: r=PR[e]
    elif e in(0x11,0x12): r=full(v&0xffffffff)
    elif e==0x15:
        x=U(v)&0xffffffff if U(v)<N else 0; c=U(v+8)
        r=full(x)+'<'+', '.join(ty(U(U(c+8)+8*j),dep+1) for j in range(U(c)&0xffffffff))+'>' if c and dep<8 else full(x)
    elif e==0x1d: r=ty(v,dep+1)+'[]'
    elif e==0x14: r=ty(U(v),dep+1)+'[,]'
    elif e==0xf: r=ty(v,dep+1)+'*'
    elif e in(0x13,0x1e): r=s(gp[v&0xffffffff][1])
    else: r=f'?{e:x}'
    memo[p]=r; return r
T=lambda i: ty(U(types+8*i))
# code registration: module list, 91 images
names={s(x[0]) for x in im}; nm=len(im); mod={}
for i in np.nonzero(a[:-1]==nm)[0]:
    p=int(a[i+1]); 
    if not(192823296<=p<len(b)-8*nm and p%8==0): continue
    m0=U(p)
    if not(0<m0<len(b)-64 and m0%8==0): continue
    try:
        x=U(m0); e=b.index(0,x); n=bytes(b[x:e]).decode()
    except Exception: continue
    if n in names:
        for j in range(nm):
            m=U(p+8*j); x=U(m); mod[bytes(b[x:b.index(0,x)]).decode()]=(U(m+8),U(m+16))
        break
print('modules',len(mod))
defv={f[0]:(f[1],f[2]) for f in fdef}
def const(fi):
    if fi not in defv: return None
    t,di=defv[fi]
    if di<0: return None
    n=T(t); o=h[18]+di; f={'int':'<i','uint':'<I','long':'<q','ulong':'<Q','short':'<h','ushort':'<H','byte':'<B','sbyte':'<b','bool':'<?','float':'<f','double':'<d','char':'<H'}.get(n)
    if f: return struct.unpack_from(f,d,o)[0]
    if n=='string': l=struct.unpack_from('<i',d,o)[0]; return d[o+4:o+4+l].decode('utf8','replace') if l>=0 else None
out=open(R+'dump.cs','w',encoding='utf8'); classes=[]; addr={}
for x in im:
    img_n=s(x[0]); mp=mod.get(img_n)
    out.write(f'// Image {img_n}\n')
    for i in range(x[2],x[2]+x[3]):
        t=td[i]; n=full(i); ns=s(t[1]); isv=t[25]&1; ise=t[25]>>1&1
        base=[T(t[5])] if t[5]>=0 else []; base+= [T(itf[t[14]+j][0]) for j in range(t[23])]
        c=dict(ns=ns,name=n,enum=bool(ise),base=base,fields=[],props=[],methods=[],index=i)
        out.write(f'\n// Namespace: {ns}\n'+('enum' if ise else 'struct' if isv else 'class')+f' {n} : {", ".join(base)} // TypeDefIndex: {i}\n{{\n')
        fo=U(foff+8*i)
        for j in range(t[19]):
            f=fld[t[9]+j]; v=const(t[9]+j); o=struct.unpack_from('<i',b,fo+4*j)[0] if fo else -1; fn=s(f[0]); ft=T(f[1]); at=struct.unpack_from('<H',b,U(types+8*f[1])+8)[0]
            c['fields'].append((fn,ft,v,o,at)); out.write(f'\t{"static " if at&16 else ""}{"const " if at&64 else ""}{ft} {fn}'+(f' = {v!r}' if v is not None else '')+f'; // 0x{o&0xffffffff:X}\n')
        for j in range(t[18]):
            p=props[t[12]+j]; g=T(meth[t[10]+p[1]][2]) if p[1]>=0 else None; c['props'].append((s(p[0]),g)); out.write(f'\tprop {g} {s(p[0])}\n')
        for j in range(t[17]):
            m=meth[t[10]+j]; r=(m[5]&0xffffff)-1; ad=U(mp[1]+8*r) if mp and r<mp[0] else 0
            ps=[(T(parm[m[3]+z][2]),s(parm[m[3]+z][0])) for z in range(m[9])]; mn=s(m[0]); c['methods'].append((mn,T(m[2]),ps,ad))
            if ad: addr[ad]=f'{n}.{mn}'
            out.write(f'\t{T(m[2])} {mn}({", ".join(a+" "+z for a,z in ps)}) // {0x7100000000+ad:x}\n' if ad else f'\t{T(m[2])} {mn}(...) // abstract/generic\n')
        out.write('}\n'); classes.append(c)
lits=[]
for o in range(0,h[3],8):
    l,di=struct.unpack_from('<Ii',d,h[2]+o); lits.append(d[h[4]+di:h[4]+di+l].decode('utf8','replace'))
pickle.dump(dict(classes=classes,addr=addr,lits=lits),open(R+'il2cpp.pickle','wb'))
open(R+'lits.txt','w',encoding='utf8').write('\n'.join(f'{i}\t{x!r}' for i,x in enumerate(lits)))
print(len(classes),'classes',len(addr),'methods with addresses',len(lits),'strings')
