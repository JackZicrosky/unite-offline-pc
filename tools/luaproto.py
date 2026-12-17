"""Merge the game's own message definitions (dumped while it loads) into img/proto.pickle -> img/proto2.pickle"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import pickle,glob,os
D=_P.R+'v1.17.2/run/dump/'; I=_P.R+'v1.17.2/img/'
def flds(b):
    i=0
    def vi():
        nonlocal i; r=s=0
        while 1:
            c=b[i]; i+=1; r|=(c&127)<<s; s+=7
            if c<128: return r
    while i<len(b):
        k=vi(); t=k&7
        if t==0: yield k>>3,vi()
        elif t==2: n=vi(); yield k>>3,b[i:i+n]; i+=n
        elif t==5: yield k>>3,b[i:i+4]; i+=4
        elif t==1: yield k>>3,b[i:i+8]; i+=8
        else: raise ValueError(t)
T={1:'double',2:'float',3:'int64',4:'uint64',5:'int32',6:'fixed64',7:'fixed32',8:'bool',9:'string',12:'bytes',13:'uint32',15:'sfixed32',16:'sfixed64',17:'sint32',18:'sint64'}
M={};E={}
def enum(b,P=''):
    n=None;v={}
    for k,x in flds(b):
        if k==1: n=x.decode()
        if k==2:
            d=dict(flds(x)); z=d.get(2,0); v[d[1].decode()]=z-(1<<64) if z>>63 else z
    E[n]=v
def msg(b):
    n=None;f={}
    for k,x in flds(b):
        if k==1: n=x.decode()
        if k==2:
            d=dict(flds(x)); t=T.get(d.get(5)) or d[6].decode().rsplit('.',1)[-1]; f[d[3]]=(d[1].decode(),t,d.get(4)==3)
        if k==3: msg(x)
        if k==4: enum(x)
    M[n]=f
if __name__=='__main__':
    c=0
    for l in open(D+'names.txt',encoding='utf8'):
        k,n,s,name=l.rstrip('\n').split('\t')
        if k!='dread': continue
        b=open(D+'%s_%06d.bin'%(k,int(n)),'rb').read()
        if b[:1]!=b'\x0a' or b'.proto' not in b[:120]: continue
        try:
            for k2,x in flds(b):
                if k2==1:
                    for k3,y in flds(x):
                        if k3==4: msg(y)
                        if k3==5: enum(y)
            c+=1
        except Exception as e: print('bad',name,e)
    m,e=pickle.load(open(I+'proto.pickle','rb')); print(c,'files;',len(M),'messages, new',len(set(M)-set(m)),'; enums',len(E))
    dif=[(k,i,m[k].get(i),M[k].get(i)) for k in M if k in m for i in set(m[k])|set(M[k]) if (m[k].get(i) or (0,))[0:2]!=(M[k].get(i) or (1,))[0:2] and not (m[k].get(i) and M[k].get(i) and m[k][i][0].replace('_','').lower()==M[k][i][0].replace('_','').lower())]
    print('different from the C# side',len(dif),dif[:12])
    m.update(M); pickle.dump((m,E),open(I+'proto2.pickle','wb'))
