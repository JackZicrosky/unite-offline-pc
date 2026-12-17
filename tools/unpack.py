"""Unpack the owner's UNITE base + update dumps: ExeFS (hash-checked) and the merged RomFS image. Never prints keys."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys, struct, hashlib, io, time
from pathlib import Path
sys.path.insert(0, _P.W+r'')
from pipeline.nx import romfs as R
from pipeline.nx.bktr import CRYPT_CTR_EX, BktrSection
from pipeline.nx.container import (CRYPT_CTR, CRYPT_NONE, FS_PFS0, FS_ROMFS, NcaSection, load_keys, nca_body,
                                   partition_entries, program_sections, update_program)
from pipeline.nx.common import require
BASE, UPD = '0100939011ED4000', '0100939011ED4800'
base, upd, keyfile, out, what = sys.argv[1], sys.argv[2], sys.argv[3], Path(sys.argv[4]), sys.argv[5]
keys = load_keys(keyfile)
with open(base, 'rb') as fb, open(upd, 'rb') as fu:
    _, _, prog, hdr, key = update_program(fu, keys, Path(upd).stat().st_size, UPD)
    used = [i for i in range(4) if struct.unpack_from('<I', hdr, 0x240 + 16 * i)[0]]
    print('program NCA', prog['name'], 'sections', [(i, hdr[0x400 + 512*i + 2], hdr[0x400 + 512*i + 3], 'crypt', hdr[0x400 + 512*i + 4]) for i in used])
    if what == 'exefs':
        s = [NcaSection(fu, prog['nca_offset'], hdr, i, key, nca_body(fu, prog)) for i in used if hdr[0x400 + 512*i + 4] != CRYPT_CTR_EX]
        s = [x for x in s if x.kind == FS_PFS0][0]
        bs, lv = struct.unpack_from('<II', s.fs, 0x28); ho, hs, po, ps = struct.unpack_from('<QQQQ', s.fs, 0x30)
        hashes = s.read(ho, hs); require(hashlib.sha256(hashes).digest() == s.fs[8:40], 'ExeFS hash-table mismatch')
        pfs = s.read(po, ps)
        for n, p in enumerate(range(0, ps, bs)):
            require(hashlib.sha256(pfs[p:p+bs]).digest() == hashes[n*32:n*32+32], f'block {n} mismatch')
        d = out / 'exefs'; d.mkdir(parents=True, exist_ok=True)
        for name, off, size in partition_entries(io.BytesIO(pfs), 0, len(pfs)):
            (d / name).write_bytes(pfs[off:off+size]); print(f'{size:>12} {name}')
        print('ExeFS verified')
    else:
        _, _, _, bsec = program_sections(fb, keys, Path(base).stat().st_size, BASE)
        idx = [i for i in used if hdr[0x400 + 512*i + 4] == CRYPT_CTR_EX and (hdr[0x400 + 512*i + 2], hdr[0x400 + 512*i + 3]) == tuple(FS_ROMFS)]
        require(len(idx) == 1, 'expected one patched RomFS')
        sec = BktrSection(fu, prog['nca_offset'], hdr, idx[0], key, R.find_romfs_section(bsec), nca_body(fu, prog, None))
        t = time.time(); r = R.extract_image(sec, out / 'romfs.bin'); print('RomFS verified', {k: v for k, v in r.items() if k in ('romfs_size', 'romfs_sha256')}, f'{time.time()-t:.0f}s')
