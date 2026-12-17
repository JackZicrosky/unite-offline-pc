"""Port SpiritUNITE's pb_protocol.proto to 1.17.2: its names, 1.17.2's field numbers/types. Fields 1.17.2 lacks get numbers the game never reads."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import pickle,re
SRC=_P.S+'src/SpiritUnite.Core/Protobuf/pb_protocol.proto'
DST=_P.R+'server/src/src/SpiritUnite.Core/Protobuf/pb_protocol.proto'
M,E=pickle.load(open(_P.R+'v1.17.2/img/proto2.pickle','rb')); nz=lambda n:n.replace('_','').lower()
KEEP={'FrameCmdPkg'}   # sint32 is hand-annotated in SpiritUNITE
D={k.rsplit('.',1)[-1]:v for k,v in E.items()}
out=[];msg=enum=None;n=add=0;types=[];ed=[]
for l in open(SRC,encoding='utf8'):
    a=re.match(r'\s*(message|enum) (\w+)',l)
    if a and a[1]=='message': msg=a[2]; m={nz(f[0]):(i,f) for i,f in M.get(msg,{}).items()}; used=set(M.get(msg,{})); nxt=400000
    if a and a[1]=='enum': enum=a[2]
    if enum:
        g=re.match(r'(\s*)(\w+) = (-?\d+);',l)
        if g and enum in D:
            b={nz(k):v for k,v in D[enum].items()}; v=b.get(nz(g[2]),b.get(nz(g[2]).replace(nz(enum),'',1)))
            if v is not None and v!=int(g[3]):
                if not enum.startswith('PB_MACRO'): ed.append((enum,g[2],int(g[3]),v))
                l=f'{g[1]}{g[2]} = {v};\n'
        if '}' in l: enum=None
    elif msg in M:
        f=re.match(r'(\s*)((?:repeated |optional )?)([\w.<>, ]+?) (\w+) = (\d+)(.*)',l)
        if f and not a:
            k=nz(f[4])
            if k in m:
                i,(nm,t,rep)=m[k]
                if i!=int(f[5]): n+=1
                l=f'{f[1]}{f[2]}{f[3]} {f[4]} = {i}{f[6]}\n'
                if msg not in KEEP and (t,rep)!=(f[3],f[2].startswith('repeated')) and 'map' not in t and t in('int32','string','int64','uint32','uint64','bool','float','double','bytes'): types.append((msg,f[4],f[3],t,rep))
            else:
                i=int(f[5])
                if i in used: 
                    while nxt in used: nxt+=1
                    i=nxt; used.add(i)
                else: used.add(i)
                add+=1; l=f'{f[1]}{f[2]}{f[3]} {f[4]} = {i}{f[6]}\n'
    out.append(l)
t=''.join(out)
def al(m):
    v=re.findall(r' = (-?\d+);',m[0]); return m[0] if len(set(v))==len(v) or 'allow_alias' in m[0] else m[0].replace('{','{\n  option allow_alias = true;',1)
t=re.sub(r'enum \w+ \{[^}]*\}',al,t)
open(DST,'w',encoding='utf8',newline='\n').write(t); print(n,'renumbered',add,'kept for 1.26 only'); print(types)

print(len(ed),'enum values moved',ed[:60])
