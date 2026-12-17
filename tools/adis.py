import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys,json,bisect
from capstone import *
W=_P.R+'v1.17.2/img/main'; raw=open(W+'.bin','rb').read(); md=Cs(CS_ARCH_ARM64,CS_MODE_ARM); md.skipdata=True
F={int(k,16):v for k,v in json.load(open(W+'.funcs2.json'))['fde'].items()}; st=sorted(F)
plt={int(a,16):v for a,v in json.load(open(_P.R+'v1.17.2/gen/main/report.json'))['plt_map'].items()}
# dis.py addr[:n] ...   n instructions before and after (default 30)
for q in sys.argv[1:]:
    a,n=(q.split(':')+['30'])[:2]; a=int(a,16)&0xfffffff; n=int(n); s=st[bisect.bisect_right(st,a)-1]; b=max(s,a-n*4); e=min(s+F[s],a+n*4)
    print('--- fn %#x size %d'%(s,F[s]))
    for x in md.disasm(raw[b:e],b): print('%s%#x %s %s %s'%('=>' if x.address==a else '  ',x.address,x.mnemonic,x.op_str,plt.get(int(x.op_str[1:],16),'')[:70] if x.mnemonic in('bl','b') and x.op_str[0]=='#' else ''))
