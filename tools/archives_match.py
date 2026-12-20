"""Find which game pictures (textures/dump) exist online at a higher resolution (files downloaded by archives_get.py) and
write those as replacements (textures/replace) in place of AI upscales.

A match: both pictures cropped to their visible part (alpha box), same shape within 4 %, colour fingerprints alike, and the
online picture, brought down to the game's size, gives back the game's picture (PSNR test). The replacement is the online
picture placed into the game picture's frame at the online picture's own scale (up to 4096 px), so it shows exactly where
the original did.

usage: archives_match.py <game run folder> <downloaded files folder> [--write] [--min-gain 1.3]
"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import os, sys, json, numpy as np
from PIL import Image

run, files = sys.argv[1], sys.argv[2]
WRITE = '--write' in sys.argv
GAIN = float(sys.argv[sys.argv.index('--min-gain') + 1]) if '--min-gain' in sys.argv else 1.3
D = os.path.join(run, 'textures', 'dump'); R = os.path.join(run, 'textures', 'replace')
F = 24


def load(path, flip):
    im = Image.open(path).convert('RGBA')
    return im.transpose(Image.FLIP_TOP_BOTTOM) if flip else im


def box(im):
    a = np.asarray(im)[:, :, 3]
    if a.min() > 250:
        return (0, 0, im.width, im.height)
    ys, xs = np.nonzero(a > 24)
    if len(xs) == 0:
        return None
    return (int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1)


def finger(im, b):
    c = im.crop(b).resize((F, F), Image.BILINEAR)
    x = np.asarray(c).astype(np.float32) / 255
    rgb = x[:, :, :3] * x[:, :, 3:] + 0.5 * (1 - x[:, :, 3:])   # on grey
    v = np.concatenate([rgb.ravel(), x[:, :, 3].ravel() * 0.5])
    return v


def norm(v):
    v = v - v.mean()
    return v / (np.linalg.norm(v) + 1e-6)


game = []
for f in sorted(os.listdir(D)):
    if not f.endswith('.tga'):
        continue
    w, h = map(int, f.rsplit('_', 1)[1][:-4].split('x'))
    if w * h < 48 * 48:
        continue
    try:
        im = load(os.path.join(D, f), True)
    except Exception:
        continue
    b = box(im)
    if b is None or (b[2] - b[0]) < 24 or (b[3] - b[1]) < 24:
        continue
    a = np.asarray(im)[:, :, :3].astype(np.float32)
    if a.std() < 6:      # flat colour or empty
        continue
    game.append((f, im, b, finger(im, b)))
print('game pictures', len(game), flush=True)

web = []
for f in sorted(os.listdir(files)):
    try:
        im = load(os.path.join(files, f), False)
    except Exception:
        continue
    b = box(im)
    if b is None:
        continue
    web.append((f, im, b, finger(im, b)))
print('online pictures', len(web), flush=True)

G = np.stack([norm(g[3]) for g in game]); W = np.stack([norm(w[3]) for w in web])
S = G @ W.T
ga = np.array([(g[2][2] - g[2][0]) / (g[2][3] - g[2][1]) for g in game]); wa = np.array([(w[2][2] - w[2][0]) / (w[2][3] - w[2][1]) for w in web])
shape_ok = np.abs(np.log(ga[:, None] / wa[None, :])) < 0.04


def psnr(a, b, alpha):
    m = alpha > 0.1
    if m.sum() < 100:
        return 0
    d = ((a - b) ** 2)[m].mean()
    return 10 * np.log10(255 ** 2 / max(d, 1e-3))


found = []
for i, (f, im, b, _) in enumerate(game):
    cand = np.where(shape_ok[i] & (S[i] > 0.9))[0]
    best = None
    for j in cand[np.argsort(-S[i][cand])][:5]:
        wf, wim, wb, _ = web[j]
        bw, bh = b[2] - b[0], b[3] - b[1]
        s = (wb[2] - wb[0]) / bw
        if s < GAIN:
            continue
        s = min(s, 4096 / max(im.width, im.height))
        W2, H2 = round(im.width * s), round(im.height * s)
        canvas = Image.new('RGBA', (W2, H2), (0, 0, 0, 0))
        part = wim.crop(wb).resize((round(bw * s), round(bh * s)), Image.LANCZOS)
        if b == (0, 0, im.width, im.height):
            canvas = part.resize((W2, H2), Image.LANCZOS)
        else:
            canvas.paste(part, (round(b[0] * s), round(b[1] * s)))
        back = np.asarray(canvas.resize(im.size, Image.LANCZOS)).astype(np.float32)
        orig = np.asarray(im).astype(np.float32)
        p = psnr(back[:, :, :3], orig[:, :, :3], orig[:, :, 3] / 255)
        if p > 27 and (best is None or p > best[0]):
            best = (p, wf, canvas, s)
    if best:
        found.append((f, best[1], round(best[0], 1), round(best[3], 2), best[2].size))
        if WRITE:
            best[2].transpose(Image.FLIP_TOP_BOTTOM).save(os.path.join(R, f))
    if i % 200 == 0:
        print(i, len(found), flush=True)

json.dump(found, open(os.path.join(files, '..', 'matches.json'), 'w'), indent=0)
print('matched', len(found))
for m in found[:40]:
    print(m)
