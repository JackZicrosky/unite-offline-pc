"""HD UI pictures for Pokemon UNITE (engine: runtime/nvn/vulkan/texpack_impl.h).

1. Play with Settings > Graphics > "Dump UI pictures" on (or UNITE_TEX_DUMP=1): the game writes every UI picture it
   loads to <run>/textures/dump/<hash>_<w>x<h>.tga.
2. python tools/texpack.py <run folder> [--esrgan <folder with realesrgan-ncnn-vulkan.exe>] [--scale 2]
   upscales each new dump with Real-ESRGAN (realesrgan-x4plus-anime, free and local: github.com/xinntao/Real-ESRGAN,
   realesrgan-ncnn-vulkan release) and writes <run>/textures/replace/<same name>.tga.
3. The next start draws the replacements ("[texpack]" lines in the log). Delete a file in textures/replace to get the
   game's own picture back; any image editor can open and change them (32-bit TGA).

Grey-only pictures (effect masks, gradients, glows) are skipped: upscaling them changes nothing you can see.
Needs Pillow.
"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import argparse, os, shutil, subprocess, sys, tempfile
from pathlib import Path
from PIL import Image


def is_mask(im):
    rgb = im.convert('RGB').resize((64, 64))
    r, g, b = rgb.split()
    return r.tobytes() == g.tobytes() == b.tobytes()


def mean_diff(a, b):
    a, b = a.resize((128, 128)), b.resize((128, 128))
    return sum(abs(x - y) for x, y in zip(a.tobytes(), b.tobytes())) / (128 * 128)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('run', type=Path)
    ap.add_argument('--esrgan', type=Path, default=Path(__file__).resolve().parent.parent / 'ext' / 'realesrgan')
    ap.add_argument('--scale', type=float, default=2.0, help='size of the replacement against the original (default 2)')
    ap.add_argument('--model', default='realesrgan-x4plus-anime')
    ap.add_argument('--redo', action='store_true', help='also redo pictures that already have a replacement')
    a = ap.parse_args()
    dump, rep = a.run / 'textures' / 'dump', a.run / 'textures' / 'replace'
    exe = a.esrgan / 'realesrgan-ncnn-vulkan.exe'
    if not exe.exists(): exe = a.esrgan / 'realesrgan-ncnn-vulkan'
    if not exe.exists(): sys.exit(f'Real-ESRGAN not found in {a.esrgan}')
    rep.mkdir(parents=True, exist_ok=True)
    todo, masks = [], 0
    for f in sorted(dump.glob('*.tga')):
        if not a.redo and (rep / f.name).exists(): continue
        im = Image.open(f).convert('RGBA')
        if is_mask(im): masks += 1; continue
        todo.append((f, im))
    print(f'{len(todo)} pictures to upscale ({masks} grey masks skipped)', flush=True)
    if not todo: return
    work = Path(tempfile.mkdtemp(prefix='texpack-'))
    try:
        (work / 'in').mkdir(); (work / 'out').mkdir()
        # (colour and transparency as two pictures: realesrgan-ncnn-vulkan's own alpha came out empty or wrong in 2 of 3)
        for f, im in todo:
            im.convert('RGB').save(work / 'in' / (f.stem + '.png'))
            if im.getchannel('A').getextrema() != (255, 255):
                Image.merge('RGB', [im.getchannel('A')] * 3).save(work / 'in' / (f.stem + '__a.png'))
        r = subprocess.run([str(exe), '-i', str(work / 'in'), '-o', str(work / 'out'), '-n', a.model, '-s', '4', '-f', 'png'],
                           cwd=str(exe.parent), stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                           creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        done = 0
        for f, im in todo:
            o = work / 'out' / (f.stem + '.png')
            if not o.exists(): print('not upscaled:', f.name); continue
            w, h = round(im.width * a.scale), round(im.height * a.scale)
            big = Image.open(o).convert('RGB').resize((w, h), Image.LANCZOS)
            oa = work / 'out' / (f.stem + '__a.png')
            want = im.getchannel('A').resize((w, h), Image.LANCZOS)
            alpha = Image.open(oa).convert('L').resize((w, h), Image.LANCZOS) if oa.exists() else Image.new('L', (w, h), 255)
            if mean_diff(alpha, want) > 6: alpha = want   # (the model's alpha strayed: the plain resize's)
            big.putalpha(alpha)
            big.save(rep / f.name)   # (uncompressed 32-bit TGA)
            done += 1
        print(f'{done} replacements written to {rep}' + (f' (Real-ESRGAN exit {r.returncode})' if r.returncode else ''))
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    main()
