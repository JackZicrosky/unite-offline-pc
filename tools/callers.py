"""callers.py <addr|Class.method>...   who calls it (direct bl/b), by name.   callers.py -f <addr>  calls + strings inside a function"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys,pickle,struct,bisect,numpy as np,re
I=_P.R+'v1.17.2/img/'; P=pickle.load(open(I+'il2cpp.pickle','rb')); A=P['addr']; S=sorted(A)
d=np.fromfile(I+'main.bin',dtype='<u4',count=117505864//4)
def nm(a):
    i=bisect.bisect_right(S,a)-1; return f'{A[S[i]]}+{a-S[i]:#x}' if i>=0 and a-S[i]<0x8000 else hex(a)
def res(q):
    if re.fullmatch(r'(71)?[0-9a-fA-F]{6,10}',q): return [int(q,16)&0xfffffff]
    return [a for a,n in A.items() if n==q or n.endswith('.'+q)]
if __name__=='__main__':
    f=sys.argv[1]=='-f'
    br=np.nonzero(((d>>26)==0x25)|((d>>26)==5))[0]; im=(d[br]&0x3ffffff).astype(np.int64); im[im>=1<<25]-=1<<26; tg=br*4+im*4
    for q in sys.argv[2 if f else 1:]:
        for a in res(q):
            print('==',hex(0x7100000000+a),nm(a))
            if f:
                e=S[bisect.bisect_right(S,a)]
                for s,t in zip(br*4,tg):
                    if a<=s<e and not a<=t<e and t>0x2400000: print('  ',hex(s),'->',nm(int(t)),hex(int(t)))
            else:
                for s in br[tg==a]*4: print('  ',hex(int(s)),nm(int(s)))
