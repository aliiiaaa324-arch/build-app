import numpy as np, sys
from PIL import Image
src = sys.argv[1]; out = sys.argv[2]
N = 2048; ROWS = 16; PH = N // ROWS
rng = np.random.default_rng(7)
d = np.asarray(Image.open(src + '/wood_light_diff.jpg').convert('RGB'), np.float32) / 255
n = np.asarray(Image.open(src + '/wood_light_nrm.jpg').convert('RGB'), np.float32) / 255
S = d.shape[0]
# warm, lighter oak tone from the grain
lum = d.mean(axis=2, keepdims=True)
oak = np.array([0.56, 0.42, 0.30], np.float32)
D = np.zeros((N, N, 3), np.float32); NR = np.zeros((N, N, 3), np.float32)
R = np.zeros((N, N), np.float32)
yy, xx = np.mgrid[0:PH, 0:N]
for r in range(ROWS):
    x = int(rng.integers(0, N)); cuts = []
    pos = 0
    while pos < N:
        L = int(rng.integers(N // 4, N // 2));
        if N - pos - L < N // 6: L = N - pos
        cuts.append((pos, L)); pos += L
    for (p, L) in cuts:
        ox, oy = int(rng.integers(0, S)), int(rng.integers(0, S))
        tone = rng.uniform(0.86, 1.1); hue = rng.uniform(-0.04, 0.04)
        xs = (np.arange(L) + ox) % S; ys = (np.arange(PH) + oy) % S
        g = lum[np.ix_(ys, xs)]
        g = (g - g.mean()) / (g.std() + 1e-4) * 0.2 + 0.5
        col = oak * tone * (0.75 + 0.5 * g)
        col[..., 0] *= 1 + hue; col[..., 2] *= 1 - hue
        nn = n[np.ix_(ys, xs)].copy()
        cols = (np.arange(L) + p + x) % N
        D[r * PH:(r + 1) * PH][:, cols] = col
        NR[r * PH:(r + 1) * PH][:, cols] = nn
        rr = 0.42 + 0.12 * (1 - g[..., 0]) + rng.uniform(-0.04, 0.04)
        R[r * PH:(r + 1) * PH][:, cols] = rr
        # end seam
        c0 = (p + x) % N
        for k, s in ((0, 0.45), (1, 0.7)):
            cc = (c0 + k) % N
            D[r * PH:(r + 1) * PH, cc] *= s; R[r * PH:(r + 1) * PH, cc] = 0.8
            NR[r * PH:(r + 1) * PH, cc] = [0.5 + (0.25 if k == 0 else -0.25), 0.5, 1.0]
    # long seam at the top of each row
    D[r * PH] *= 0.42; D[r * PH + 1] *= 0.7; R[r * PH:r * PH + 2] = 0.8
    NR[r * PH] = [0.5, 0.75, 1.0]; NR[r * PH + 1] = [0.5, 0.25, 1.0]
D = np.clip(D, 0, 1)
Image.fromarray((D * 255).astype(np.uint8)).save(out + '/floor_oak_diff.jpg', quality=90)
Image.fromarray((np.clip(NR, 0, 1) * 255).astype(np.uint8)).save(out + '/floor_oak_nrm.jpg', quality=92)
Image.fromarray((np.clip(R, 0, 1) * 255).astype(np.uint8)).save(out + '/floor_oak_rough.jpg', quality=92)
