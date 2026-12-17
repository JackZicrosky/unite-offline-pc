"""The game's own icon, from the owner's update dump, as launcher/unite.ico, .png and .res. usage: icon.py <update.nsp> <prod.keys>. Never prints keys."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys, struct, io, subprocess
from pathlib import Path
sys.path[:0] = [_P.W+r'']
from pipeline.nx.container import container_entries, common_tickets, nca_inventory, nca_ctr_key, NcaSection, nca_body, load_keys
from PIL import Image, ImageDraw
upd, keyfile = sys.argv[1:3]; O = Path(_P.R+'launcher'); keys = load_keys(keyfile); best = None
with open(upd, 'rb') as f:
    _, ents = container_entries(f, Path(upd).stat().st_size); tik = common_tickets(f, ents)
    for rec, hdr in nca_inventory(f, ents, keys):
        if rec['content_type'] != 2: continue            # 2 = control: name, icons
        s = NcaSection(f, rec['nca_offset'], hdr, 0, nca_ctr_key(hdr, keys, tik), nca_body(f, rec)); b = s.read(0, s.size); i = b.find(b'\xff\xd8\xff')
        while i >= 0 and best is None:
            try: best = Image.open(io.BytesIO(b[i:i + 0x20000])).convert('RGBA'); best.load()
            except Exception: best = None; i = b.find(b'\xff\xd8\xff', i + 1)
assert best, 'no icon found'
w = best.width; m = Image.new('L', (w * 4, w * 4), 0); ImageDraw.Draw(m).rounded_rectangle((0, 0, w * 4 - 1, w * 4 - 1), w * 4 * 18 // 100, 255); best.putalpha(m.resize((w, w), Image.LANCZOS))
best.save(O / 'unite.png'); best.save(O / 'unite.ico', sizes=[(n, n) for n in (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)])
(O / 'unite.rc').write_text('1 ICON "unite.ico"\n'); subprocess.run([_P.LLVM+'llvm-rc.exe', '/FO', 'unite.res', 'unite.rc'], cwd=O, check=True); print('icon', best.size)
