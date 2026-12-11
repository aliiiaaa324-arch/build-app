#!/usr/bin/env python3
"""High-resolution facade atlases (2K base + 4K PC variant) for NEON LEGACY.

The window layout, interiors, trims and grime come from make_facades.py (drawn at 1024 px). The wall itself is
re-tiled at full resolution from the 4K CC0 Poly Haven scans, so brick and plaster stay sharp up close.
Writes fc_<style>_{d,n}.jpg at 2048 px, fc_<style>_{d,n}_4k.jpg at 4096 px and _8k at 8192 px (strong PCs and phones).
Roughness, metalness and emission keep make_facades.py's 512 px maps.

usage: make_facades_hd.py <poly-haven-4k-source-dir> <textures-dir>
"""
import os
import sys

import numpy as np
from PIL import Image, ImageFilter

import make_facades as F


def tiled(path, metres, size, mode="RGB"):
    src = Image.open(path).convert(mode)
    px = max(8, int(round(metres / (13.6 / size))))
    py = max(8, int(round(metres / (14.0 / size))))
    tile = np.asarray(src.resize((px, py), Image.LANCZOS))
    reps = (size // py + 2, size // px + 2) + ((1,) if tile.ndim == 3 else ())
    return np.tile(tile, reps)[:size, :size]


def build(style, src, out):
    L = F.build(style, src, out, layers={})
    pid, metres = F.SOURCES[style]
    base = os.path.join(src, pid)
    for size, suffix in ((2048, ""), (4096, "_4k"), (8192, "_8k")):
        up = lambda im, rs=Image.BICUBIC: np.asarray(im.resize((size, size), rs)).astype(np.float32)
        wall = tiled(base + ".jpg", metres, size).astype(np.float32)
        if style == 2:
            wall = wall * 0.45 + np.array([236, 234, 228], np.float32) * 0.55
        if style == 1:
            wall = wall * 0.4 + np.array([70, 78, 86], np.float32) * 0.6
        w1, d1, g1 = (np.asarray(L[k]).astype(np.float32) for k in ("wall", "drawn", "diffuse"))
        # where make_facades drew windows, trims and sills
        mask = (np.abs(d1 - w1).max(axis=2) > 6).astype(np.uint8) * 255
        mask = Image.fromarray(mask).filter(ImageFilter.MaxFilter(3))
        m = up(mask, Image.BILINEAR)[..., None] / 255.0
        # grime: the ratio the streaks darkened the drawn atlas by, smooth
        ratio = np.clip((g1.mean(axis=2) + 1) / (d1.mean(axis=2) + 1), 0, 1.2)
        ratio = up(Image.fromarray((ratio * 200).astype(np.uint8)), Image.BILINEAR)[..., None] / 200.0
        diff = (wall * (1 - m) + up(L["drawn"]) * m) * ratio
        Image.fromarray(np.clip(diff, 0, 255).astype(np.uint8)).save(os.path.join(out, "fc_%d_d%s.jpg" % (style, suffix)), quality=90)

        # normals: the scanned wall normal off the windows, flat on them, plus the window relief
        wn = tiled(base + "_nor_gl.jpg", metres, size).astype(np.float32) / 127.5 - 1 \
            if os.path.exists(base + "_nor_gl.jpg") else np.dstack([np.zeros((size, size)), np.zeros((size, size)), np.ones((size, size))])
        n = wn * (1 - m) + np.array([0, 0, 1], np.float32) * m
        h = up(L["height"].filter(ImageFilter.GaussianBlur(1.2)), Image.BICUBIC) / 255.0
        k = 3.0 * 1024 / size
        dx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * k * (size / 1024)
        dy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * k * (size / 1024)
        n[..., 0] -= dx
        n[..., 1] += dy
        n /= np.linalg.norm(n, axis=2, keepdims=True) + 1e-6
        Image.fromarray(((n * 0.5 + 0.5) * 255).astype(np.uint8)).save(os.path.join(out, "fc_%d_n%s.jpg" % (style, suffix)), quality=92)
    # the small maps as make_facades writes them
    stem = os.path.join(out, "fc_%d_" % style)
    L["rough"].resize((512, 512), Image.LANCZOS).save(stem + "r.jpg", quality=85)
    L["metal"].resize((512, 512), Image.LANCZOS).save(stem + "m.jpg", quality=85)
    L["emit"].resize((512, 512), Image.LANCZOS).save(stem + "e.jpg", quality=85)
    print("style", style, "hd done", flush=True)


if __name__ == "__main__":
    for st in (0, 1, 2, 3, 4):
        build(st, sys.argv[1], sys.argv[2])
