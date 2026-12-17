"""List or extract files of the game's RomFS.  romfs.py ls [regex] | get <regex> <outdir>"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import struct, sys, re, os, mmap
F=open(_P.R+r'v1.17.2\romfs.bin','rb'); m=mmap.mmap(F.fileno(),0,access=mmap.ACCESS_READ)
h=struct.unpack_from('<10Q',m,0); dirs,files,data=h[3],h[7],h[9]
def walk():
    st=[(0,'')]
    while st:
        o,p=st.pop()
        par,sib,child,fil,hs,n=struct.unpack_from('<6I',m,dirs+o)
        nm=m[dirs+o+24:dirs+o+24+n].decode('utf8','replace'); q=p+nm+'/' if n else p
        if sib!=0xffffffff: st.append((sib,p))
        if child!=0xffffffff: st.append((child,q))
        while fil!=0xffffffff:
            par,fs,do,ds,hs,n=struct.unpack_from('<IIQQII',m,files+fil)
            yield q+m[files+fil+32:files+fil+32+n].decode('utf8','replace'),data+do,ds
            fil=fs
if __name__=='__main__':
    r=re.compile(sys.argv[2] if len(sys.argv)>2 else '.')
    for n,o,s in sorted(walk()):
        if r.search(n):
            if sys.argv[1]=='get':
                d=os.path.join(sys.argv[3],n); os.makedirs(os.path.dirname(d),exist_ok=True); open(d,'wb').write(m[o:o+s])
            print(s,n)
