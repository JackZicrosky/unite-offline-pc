"""UNITE protobuf schema from the metadata, compared with SpiritUNITE's 1.26.1.1 one. Writes proto.pickle: {msg:{num:(name,type,repeated)}}, enums"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import pickle,re,glob
R=_P.R+r'v1.17.2/img/'; D=pickle.load(open(R+'il2cpp.pickle','rb'))
SC={'bool':'bool','ByteString':'bytes','double':'double','float':'float','int':'int32','long':'int64','string':'string','uint':'uint32','ulong':'uint64'}
M,E={},{}; sh=lambda n:n.rsplit('.',1)[-1]
for c in D['classes']:
    if c['ns']!='PbProtocol' and not c['name'].startswith('PbProtocol'): continue
    if c['enum']:
        E[c['name']]={f[0]:f[2] for f in c['fields'] if f[2] is not None}; continue
    num={f[0][:-11]:f[2] for f in c['fields'] if f[0].endswith('FieldNumber') and f[2] is not None}
    if not any('IMessage' in b for b in c['base']): continue
    P=dict(c['props']); m={}
    for n,i in num.items():
        t=P.get(n) or P.get(n+'_') ; rep=False
        if t is None: print('?',c['name'],n); continue
        g=re.match(r'.*(RepeatedField|MapField)<(.*)>$',t)
        if g: rep=True; t=g[2] if g[1]=='RepeatedField' else 'map<'+g[2]+'>'
        m[i]=(n,SC.get(t,t),rep)
    M[c['name']]=m
pickle.dump((M,E),open(R+'proto.pickle','wb'))
if __name__=='__main__':
    print(len(M),'messages',len(E),'enums')
    p=_P.S+'src/SpiritUnite.Core/Protobuf/pb_protocol.proto'
    X={};cur=None;stack=[]
    XE={}
    for l in open(p,encoding='utf8'):
        l=l.strip()
        a=re.match(r'(message|enum|oneof) (\w+)',l)
        if a: stack.append((a[1],a[2])); 
        if a and a[1]=='message': X['.'.join(n for k,n in stack if k=='message')]={}
        if a and a[1]=='enum': XE[a[2]]={}
        if l.startswith('}'): stack and stack.pop(); continue
        f=re.match(r'(repeated |optional )?([\w.<>, ]+?) (\w+) = (\d+)',l)
        if f and stack and not a:
            ms=[n for k,n in stack if k=='message']
            if stack[-1][0]=='enum': pass
            elif ms: X['.'.join(ms)][int(f[4])]=(f[3],f[2],bool(f[1]))
        g=re.match(r'(\w+) = (-?\d+)',l)
        if g and stack and stack[-1][0]=='enum': XE[stack[-1][1]][g[1]]=int(g[2])
    print('spirit',len(X),'messages',len(XE),'enums')
    print('only spirit',len(set(X)-set(M)),'only 1.17.2',len(set(M)-set(X)))
    norm=lambda n:n.replace('_','').lower()
    mov=0;bad=[]
    for n in set(M)&set(X):
        u={norm(f[0]):i for i,f in M[n].items()}; w={norm(f[0]):i for i,f in X[n].items()}
        z=[(k,u[k],w[k]) for k in u.keys()&w.keys() if u[k]!=w[k]]; gone=set(u)-set(w)
        if z or gone: bad.append((n,z[:4],list(gone)[:4]))
    print('shared messages whose fields moved or vanished',len(bad)); 
    for x in bad[:25]: print(x)
    pickle.dump((X,XE),open(R+'spirit.pickle','wb'))
