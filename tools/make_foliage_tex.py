"""Procedural foliage textures with alpha (no external assets).

  palm_frond.png  - pinnate palm frond: rachis along v, leaflets angled toward the tip (RGBA)
  palm_bark.png   - ringed palm trunk bark (tileable along v)
  leaf_cluster.png - broadleaf cluster card for street trees (RGBA)

usage: python3 tools/make_foliage_tex.py <out dir>
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

rng = np.random.default_rng(3)


def frond(out):
    W, H = 512, 1024
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    cx = W // 2
    # leaflets: from base (bottom) to tip (top); length peaks at 40% of the frond
    n = 64
    for i in range(n):
        t = i / (n - 1)
        y = H - 40 - t * (H - 80)
        length = (W * 0.47) * math.sin(math.pi * (0.08 + 0.92 * t)) ** 0.8 * (1 - 0.25 * t)
        for side in (-1, 1):
            a_ = math.radians(26 + 16 * t) + rng.normal(0, 0.05)
            ex = cx + side * length * math.cos(a_)
            ey = y - length * math.sin(a_)
            base_w = 7 + 4 * (1 - t)
            g = rng.uniform(0.8, 1.05)
            col = (int(70 * g), int(120 * g), int(40 * g), 255)
            # leaflet as a tapered polygon with a slight droop
            mx, my = (cx + ex) / 2, (y + ey) / 2 + 10 * (1 - t)
            nx, ny = -(ey - y), (ex - cx)
            ln = math.hypot(nx, ny) + 1e-6
            nx, ny = nx / ln * base_w * 0.5, ny / ln * base_w * 0.5
            d.polygon([(cx, y - base_w * 0.3), (mx + nx, my + ny), (ex, ey), (mx - nx, my - ny), (cx, y + base_w * 0.3)], fill=col)
            # occasional dry/brown leaflet tips
            if rng.random() < 0.12:
                d.line([(mx, my), (ex, ey)], fill=(140, 120, 60, 255), width=3)
    # midrib (rachis)
    for k in range(6):
        d.line([(cx - 3 + k, H - 10), (cx - 1 + k * 0.3, 20)], fill=(150, 140, 90, 255), width=1)
    img = img.filter(ImageFilter.SMOOTH)
    a = np.array(img).astype(np.float32)
    # subtle lengthwise vein shading on leaflets
    yy, xx = np.mgrid[0:H, 0:W]
    shade = 0.88 + 0.12 * np.sin(xx * 0.9 + yy * 0.25)
    a[..., :3] *= shade[..., None]
    a[..., 3] = np.where(a[..., 3] > 100, 255, 0)
    Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).save(os.path.join(out, "palm_frond.png"))


def bark(out):
    W, H = 256, 512
    y = np.arange(H)[:, None].repeat(W, 1).astype(np.float32)
    x = np.arange(W)[None, :].repeat(H, 0).astype(np.float32)
    rings = np.abs(np.sin(y / H * math.pi * 10 + 0.06 * np.sin(x / W * math.pi * 2))) ** 6
    noise = rng.normal(0, 1, (H, W)).astype(np.float32)
    noise = np.array(Image.fromarray(((noise + 3) * 40).clip(0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.2)), dtype=np.float32) / 255
    fib = 0.5 + 0.5 * np.sin(x * 0.6 + noise * 6)
    v = 0.55 + 0.25 * fib * (1 - rings) - 0.35 * rings + 0.15 * (noise - 0.5)
    col = np.stack([v * 0.62, v * 0.55, v * 0.45], -1)
    Image.fromarray((col.clip(0, 1) * 255).astype(np.uint8)).save(os.path.join(out, "palm_bark.png"))


def leaves(out):
    W = H = 512
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    for i in range(1100):
        r = math.sqrt(rng.random()) * W * 0.46
        a = rng.random() * math.tau
        cx, cy = W / 2 + math.cos(a) * r, H / 2 + math.sin(a) * r
        s = rng.uniform(9, 17)
        ang = rng.random() * math.tau
        g = rng.uniform(0.7, 1.15)
        col = (int(60 * g), int(105 * g), int(38 * g), 255)
        pts = []
        for k in range(10):
            t = k / 9 * math.tau
            px = math.cos(t) * s
            py = math.sin(t) * s * 0.5
            pts.append((cx + px * math.cos(ang) - py * math.sin(ang), cy + px * math.sin(ang) + py * math.cos(ang)))
        d.polygon(pts, fill=col)
    a = np.array(img.filter(ImageFilter.SMOOTH)).astype(np.float32)
    a[..., 3] = np.where(a[..., 3] > 110, 255, 0)
    Image.fromarray(a.astype(np.uint8)).save(os.path.join(out, "leaf_cluster.png"))


if __name__ == "__main__":
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    frond(out)
    bark(out)
    leaves(out)
    print("ok")
