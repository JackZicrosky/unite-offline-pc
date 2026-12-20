"""Upscale one picture with an IllustrationJaNai ONNX model (DirectML), in tiles with overlap.
python janai_up.py <model.onnx> <in.png> <out.png> [tile]"""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import sys, numpy as np, onnxruntime as ort
from PIL import Image
_S = {}
def run(model, im, tile=384, pad=24):
    if model not in _S:
        so = ort.SessionOptions(); so.log_severity_level = 3; ort.preload_dlls()
        _S[model] = ort.InferenceSession(model, so, providers=['CUDAExecutionProvider', 'CPUExecutionProvider'])
    s = _S[model]
    i = s.get_inputs()[0]; dt = np.float16 if 'float16' in i.type else np.float32
    a = np.asarray(im.convert('RGB'), np.float32) / 255; H, W = a.shape[:2]; sc = None; out = None
    for y in range(0, H, tile):
        for x in range(0, W, tile):
            y0, x0, y1, x1 = max(0, y - pad), max(0, x - pad), min(H, y + tile + pad), min(W, x + tile + pad)
            t = a[y0:y1, x0:x1]; th, tw = t.shape[:2]; m = 16
            t = np.pad(t, ((0, -th % m), (0, -tw % m), (0, 0)), mode='reflect')   # (window models need multiples of 16)
            r = s.run(None, {i.name: t.transpose(2, 0, 1)[None].astype(dt)})[0][0].transpose(1, 2, 0).astype(np.float32)
            k = r.shape[0] // t.shape[0]; r = r[:th * k, :tw * k]
            if sc is None: sc = r.shape[0] // (y1 - y0); out = np.zeros((H * sc, W * sc, 3), np.float32)
            ty, tx = (y - y0) * sc, (x - x0) * sc; h, w = (min(H, y + tile) - y) * sc, (min(W, x + tile) - x) * sc
            out[y * sc:y * sc + h, x * sc:x * sc + w] = r[ty:ty + h, tx:tx + w]
    return Image.fromarray((np.clip(out, 0, 1) * 255 + 0.5).astype(np.uint8))
if __name__ == '__main__':
    run(sys.argv[1], Image.open(sys.argv[2]), int(sys.argv[4]) if len(sys.argv) > 4 else 384).save(sys.argv[3])
