"""Redo the HD replacements of opaque pictures (title / loading art, skies, map ground) with a detail-keeping method.

texpack.py upscaled everything with the anime model, which flattens painted detail and textures into smooth areas.
UI sprite sheets (mostly transparent) keep their anime-model replacements, which look right. For the rest:
  * art, skies, ground (opaque colour pictures): realesrgan-x4plus (the general model, which keeps texture), then
    Lanczos down to the replacement size (2x), mixed 25 % with a plain Lanczos 2x of the original so no invented detail
    strays from it;
  * normal maps (bluish or red-green data pictures) and flat masks: plain Lanczos 2x (an upscaler would bend the data).
python tools/reupscale.py <run folder> [--dry]   (close the game first)
--janai <model.onnx>: use an IllustrationJaNai 4x ONNX model instead (run with the venv python that has onnxruntime-gpu;
  tools/janai_up.py), downscaled to 2x, no blend: sharper and truer to painted art than x4plus.
--keep <hash,...>: pictures never touched (a replacement the player made by hand).
"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import argparse, subprocess, sys, tempfile
from pathlib import Path
from PIL import Image, ImageChops, ImageStat
sys.path.insert(0, str(Path(__file__).resolve().parent))
from texpack import keep_hidden_colour, resize_channels


def kind(im):
    small = im.convert('RGBA').resize((128, 128))
    st = ImageStat.Stat(small)
    m, sd = st.mean, st.stddev
    if m[2] > 235 and abs(m[0] - 128) < 20 and abs(m[1] - 128) < 20: return 'data'   # tangent-space normal map
    if any(sd[c] < 3 and (m[c] < 5 or m[c] > 250) for c in range(3)): return 'data'    # a channel held at 0 / 255: packed normal or mask map
    if sum(1 for v in small.split()[3].tobytes() if v < 250) > 128 * 128 * 0.10:
        return 'ui'                      # transparent: a sprite sheet or cut-out; keep its replacement
    return 'art'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('run', type=Path)
    ap.add_argument('--esrgan', type=Path, default=Path(__file__).resolve().parent.parent / 'ext' / 'realesrgan')
    ap.add_argument('--min', type=int, default=512, help='only pictures at least this wide or tall')
    ap.add_argument('--dry', action='store_true')
    ap.add_argument('--janai', type=Path)
    ap.add_argument('--keep', default='')
    a = ap.parse_args()
    dump, rep = a.run / 'textures' / 'dump', a.run / 'textures' / 'replace'
    exe = a.esrgan / 'realesrgan-ncnn-vulkan.exe'
    todo = {'art': [], 'data': [], 'ui': []}
    for f in sorted(dump.glob('*.tga')):
        w, h = map(int, f.stem.rsplit('_', 1)[1].split('x'))
        if max(w, h) < a.min or not (rep / f.name).exists() or f.stem.split('_')[0] in a.keep.split(','): continue
        im = Image.open(f).convert('RGBA')
        todo[kind(im)].append((f, im))
    print({k: len(v) for k, v in todo.items()})
    if a.dry:
        for k in ('art', 'data'): print(k, *[f.stem for f, _ in todo[k]])
        return
    for f, im in todo['data']:
        resize_channels(im, (im.width * 2, im.height * 2)).save(rep / f.name)
    if a.janai:
        sys.path.insert(0, str(Path(__file__).resolve().parent)); import janai_up
        for i, (f, im) in enumerate(todo['art']):
            size = (im.width * 2, im.height * 2)
            out = janai_up.run(str(a.janai), im).resize(size, Image.LANCZOS).convert('RGBA')
            out.putalpha(im.split()[3].resize(size, Image.LANCZOS))
            keep_hidden_colour(out, im).save(rep / f.name)
            print(f'{i + 1}/{len(todo["art"])} {f.stem}: janai', flush=True)
        return
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        for i, (f, im) in enumerate(todo['art']):
            src, big = t / 'in.png', t / 'out.png'
            im.convert('RGB').save(src)
            r = subprocess.run([str(exe), '-i', str(src), '-o', str(big), '-n', 'realesrgan-x4plus', '-s', '4', '-t', '256'],
                               cwd=a.esrgan, capture_output=True, creationflags=0x4000)   # (below-normal priority)
            size = (im.width * 2, im.height * 2)
            plain = resize_channels(im, size)
            if r.returncode or not big.exists():
                out = plain; note = 'esrgan failed: plain'
            else:
                up = Image.open(big).convert('RGB').resize(size, Image.LANCZOS)
                if ImageChops.difference(up.resize(im.size, Image.LANCZOS), im.convert('RGB')).convert('L').resize((1, 1), Image.BOX).getpixel((0, 0)) > 20:
                    out = plain; note = 'colours strayed: plain'
                else:
                    out = Image.blend(up, plain.convert('RGB'), 0.25).convert('RGBA'); out.putalpha(plain.split()[3]); note = 'x4plus'
                big.unlink()
            keep_hidden_colour(out, im).save(rep / f.name)
            print(f'{i + 1}/{len(todo["art"])} {f.stem}: {note}', flush=True)


if __name__ == '__main__':
    main()
