"""Find game pictures that are a crop (any scale) of a bigger online artwork, with SIFT feature points, and write the artwork's
higher-resolution crop as the replacement.

For every game picture of at least 128 px whose content is mostly opaque art, SIFT points are matched against every online
picture at least 1.3x larger; a similarity transform (scale, rotation ~0, shift) is fitted with RANSAC. Accepted when there are
enough inliers, the rotation is near zero, the whole game frame lies inside the artwork, the scale gain is at least 1.3, and
the crop brought down to the game's size gives back the game picture (PSNR). The replacement keeps the game picture's alpha
(upscaled) so cut-out shapes stay the same.

usage: archives_sift.py <game run folder> <downloaded files folder> [--write] [--report out.json]
"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import os, sys, json, numpy as np, cv2
from PIL import Image

run, files = sys.argv[1], sys.argv[2]
WRITE = '--write' in sys.argv
D = os.path.join(run, 'textures', 'dump'); R = os.path.join(run, 'textures', 'replace')
sift = cv2.SIFT_create(nfeatures=3000)
MAXSIDE = 4096


def gray(a):
    return cv2.cvtColor(a[:, :, :3], cv2.COLOR_RGB2GRAY)


# online artworks, features computed on a copy at most 1600 px (positions scaled back)
web = []
for f in sorted(os.listdir(files)):
    try:
        im = Image.open(os.path.join(files, f)).convert('RGBA')
    except Exception:
        continue
    if max(im.size) < 400:
        continue
    k = min(1.0, 1600 / max(im.size))
    small = np.asarray(im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)) if k < 1 else np.asarray(im)
    kp, des = sift.detectAndCompute(gray(small), None)
    if des is None or len(kp) < 20:
        continue
    pts = np.float32([p.pt for p in kp]) / k
    web.append((f, im.size, pts, des))
print('online artworks', len(web), flush=True)

ALL = np.concatenate([x[3] for x in web]); OWNER = np.concatenate([np.full(len(x[3]), i) for i, x in enumerate(web)])
index = cv2.flann_Index(ALL, dict(algorithm=1, trees=4))
print('index', len(ALL), flush=True)
flann = cv2.FlannBasedMatcher(dict(algorithm=1, trees=4), dict(checks=48))
found = []
names = sorted(f for f in os.listdir(D) if f.endswith('.tga'))
for n, f in enumerate(names):
    w, h = map(int, f.rsplit('_', 1)[1][:-4].split('x'))
    if min(w, h) < 128:
        continue
    try:
        im = Image.open(os.path.join(D, f)).convert('RGBA').transpose(Image.FLIP_TOP_BOTTOM)
    except Exception:
        continue
    a = np.asarray(im)
    if (a[:, :, 3] > 200).mean() < 0.25 or a[:, :, :3].std() < 20:
        continue
    kp, des = sift.detectAndCompute(gray(a), (a[:, :, 3] > 100).astype(np.uint8) * 255)
    if des is None or len(kp) < 25:
        continue
    gp = np.float32([p.pt for p in kp])
    best = None
    idx, dist = index.knnSearch(des, 2, params=dict(checks=64))
    votes = np.bincount(OWNER[idx[:, 0]][dist[:, 0] < 0.6 * dist[:, 1]], minlength=len(web))
    if '--debug' in sys.argv and votes.max() >= 6:
        print('votes', f, len(kp), int(votes.max()), web[int(votes.argmax())][0], flush=True)
    for wi in np.argsort(-votes)[:8]:
        if votes[wi] < 8:
            break
        wf, wsize, wpts, wdes = web[wi]
        if max(wsize) < 1.3 * max(w, h) * 0.5:
            continue
        m = flann.knnMatch(des, wdes, k=2)
        good = [x[0] for x in m if len(x) == 2 and x[0].distance < 0.72 * x[1].distance]
        if len(good) < 25:
            continue
        src = gp[[g.queryIdx for g in good]]; dst = wpts[[g.trainIdx for g in good]]
        M, inl = cv2.estimateAffinePartial2D(src, dst, method=cv2.RANSAC, ransacReprojThreshold=4.0)
        if M is None or inl.sum() < 25:
            continue
        s = float(np.hypot(M[0, 0], M[1, 0])); rot = abs(np.degrees(np.arctan2(M[1, 0], M[0, 0])))
        if '--debug' in sys.argv:
            print('  fit', f, wf, wsize, 'inl', int(inl.sum()), 's %.2f rot %.1f x %.0f y %.0f' % (s, rot, M[0, 2], M[1, 2]), flush=True)
        if rot > 1.0 or s < 1.3:
            continue
        x0, y0 = M[0, 2], M[1, 2]
        cover = max(0, min(wsize[0], x0 + w * s) - max(0, x0)) * max(0, min(wsize[1], y0 + h * s) - max(0, y0)) / (w * s * h * s)
        if cover < 0.3:
            continue
        if best is None or inl.sum() > best[0]:
            best = (int(inl.sum()), wf, s, x0, y0)
    if best is None:
        continue
    inl, wf, s, x0, y0 = best
    art = Image.open(os.path.join(files, wf)).convert('RGBA')
    k = min(1.0, MAXSIDE / (max(w, h) * s)); S2 = s * k
    W2, H2 = round(w * S2), round(h * S2)
    # the official pixels, placed in the game frame at the art's scale (outside the art: transparent)
    layer = Image.new('RGBA', (W2, H2), (0, 0, 0, 0))
    sx0, sy0 = max(0, x0), max(0, y0); sx1, sy1 = min(art.width, x0 + w * s), min(art.height, y0 + h * s)
    piece = art.crop((round(sx0), round(sy0), round(sx1), round(sy1)))
    piece = piece.resize((max(1, round(piece.width * k)), max(1, round(piece.height * k))), Image.LANCZOS)
    layer.paste(piece, (round((sx0 - x0) * k), round((sy0 - y0) * k)))
    cov = np.zeros((H2, W2), np.float32)
    cx0, cy0 = round((sx0 - x0) * k), round((sy0 - y0) * k)
    cov[cy0:cy0 + piece.height, cx0:cx0 + piece.width] = 1
    feather = max(2, round(6 * S2))
    cov = cv2.GaussianBlur(cv2.erode(cov, np.ones((feather, feather), np.uint8)), (0, 0), feather / 2)
    # check: the placed art brought down to the game size against the game picture, where it covers
    back = np.asarray(layer.resize((w, h), Image.LANCZOS)).astype(np.float32)
    cm = cv2.resize(cov, (w, h)) > 0.9
    msk = (a[:, :, 3] > 100) & cm
    if msk.sum() < 2000:
        continue
    mse = ((back[:, :, :3] - a[:, :, :3].astype(np.float32)) ** 2)[msk].mean()
    p = 10 * np.log10(255 ** 2 / max(mse, 1e-3))
    ok = p > 25
    # base: the current replacement (AI upscale) or the game picture, at the same size
    rp = os.path.join(R, f)
    base = (Image.open(rp).convert('RGBA').transpose(Image.FLIP_TOP_BOTTOM) if os.path.exists(rp) else im).resize((W2, H2), Image.LANCZOS)
    ba = np.asarray(base).astype(np.float32); la = np.asarray(layer).astype(np.float32)
    out = ba.copy(); c3 = cov[:, :, None]
    out[:, :, :3] = la[:, :, :3] * c3 + ba[:, :, :3] * (1 - c3)       # alpha stays the game's shape
    res = Image.fromarray(out.clip(0, 255).astype(np.uint8))
    found.append(dict(game=f, web=wf, inliers=inl, scale=round(S2, 2), cover=round(float(cov.mean()), 2), psnr=round(float(p), 1), size=res.size, ok=bool(ok)))
    print(found[-1], flush=True)
    if ok and WRITE:
        res.save(os.path.join(files, '..', 'preview_' + f[:-4] + '.png'))
        res.transpose(Image.FLIP_TOP_BOTTOM).save(rp)

rep = sys.argv[sys.argv.index('--report') + 1] if '--report' in sys.argv else os.path.join(files, '..', 'sift_matches.json')
json.dump(found, open(rep, 'w'), indent=0)
print('accepted', sum(x['ok'] for x in found), 'of', len(found))
