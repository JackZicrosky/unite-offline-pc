"""Decode UNITE's 224aef tables.  databin.py <outdir>"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import zipfile,zlib,struct,os,sys
from cryptography.hazmat.primitives.ciphers import Cipher,algorithms,modes
MK=_P.table_key()
def nh(b,h=0):
    for c in b: h=(31*h+c)&0xffffffff
    return h
def dec(env,name):
    assert env[:3]==b'\x22\x4a\xef'; s=struct.pack('<I',nh(name.upper().encode()))
    d=Cipher(algorithms.AES(bytes(a^s[i%4] for i,a in enumerate(MK))),modes.CBC(bytes(16))).decryptor(); p=d.update(env[4:])+d.finalize(); p=p[:-env[3]]
    assert struct.unpack_from('<I',p)[0]==nh(p[4:],17); return zlib.decompress(p[4:],-15)
Z=zipfile.ZipFile(_P.R+'probe/x/Data/StreamingAssets/Main/6e839316.zip')
if __name__=='__main__':
    import re
    names=set(re.findall(r'databin_[\w.]+',open(_P.R+'server/src/tools/convert_databins.py').read()))|set(re.findall(r'databin_[\w.]+',open(_P.R+'v1.17.2/img/lits.txt',encoding='utf8').read()))
    names|={'databin_BattlePassActivityOption','databin_BattlePassActivityReward','databin_BallLotteryAward','databin_BallLotteryPoolAward','databin_BallLotteryPoolOpen','databin_BallLotteryProgressScheme','databin_SerialLoginActivity','databin_SerialLoginReward'}   # event passes: named only in the game's code
    have={x.filename for x in Z.infolist()}; os.makedirs(sys.argv[1],exist_ok=True); ok=0;bad=[]
    for n in sorted(names):
        f=f'{nh(n.encode())}.bytes'
        if f in have:
            try: open(f'{sys.argv[1]}/{n}.bin','wb').write(dec(Z.read(f),n)); ok+=1
            except Exception as e: bad.append((n,repr(e)))
    print(len(names),'names',ok,'decoded of',len(have),bad[:5])
