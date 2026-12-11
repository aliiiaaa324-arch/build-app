"""Procedural, tileable detail textures for the realistic characters (no external assets).

  skin_pores_nrm.png  - pores + fine skin creases as a tangent-space normal map
  skin_mottle.png     - subtle albedo variation (multiplied over the skin tone)
  iris_<colour>.png   - eye texture for a planar front projection: sclera with faint veins, limbal ring,
                        radial iris fibres with a collarette, crypts and pupil
  hair_strands.png / hair_strands_nrm.png - fine strands running along v

usage: python3 tools/make_skin_tex.py <out dir>
"""
import math
import os
import sys

import numpy as np
from PIL import Image

rng = np.random.default_rng(42)


def band_noise(n, lo, hi, aniso=1.0, seed=0):
    """Periodic band-pass noise (FFT filtered white noise), normalised to [-1, 1]."""
    r = np.random.default_rng(seed)
    w = r.normal(size=(n, n))
    fy = np.fft.fftfreq(n)[:, None] * n
    fx = np.fft.fftfreq(n)[None, :] * n
    f = np.sqrt((fx * aniso) ** 2 + fy ** 2)
    filt = np.exp(-((np.log(np.maximum(f, 1e-6)) - math.log(math.sqrt(lo * hi))) / (0.5 * math.log(hi / lo) + 1e-6)) ** 2)
    filt[0, 0] = 0
    out = np.real(np.fft.ifft2(np.fft.fft2(w) * filt))
    return out / np.abs(out).max()


def normal_from_height(h, strength):
    dx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * 0.5 * strength
    dy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * 0.5 * strength
    n = np.stack([-dx, dy, np.ones_like(h)], axis=-1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return ((n * 0.5 + 0.5) * 255).astype(np.uint8)


def periodic_dots(n, count, radius, seed):
    """Sum of gaussian dimples at random points, wrapped (tileable)."""
    r = np.random.default_rng(seed)
    img = np.zeros((n, n))
    img[r.integers(0, n, count), r.integers(0, n, count)] = r.uniform(0.5, 1.0, count)
    fy = np.fft.fftfreq(n)[:, None]
    fx = np.fft.fftfreq(n)[None, :]
    g = np.exp(-2 * (math.pi * radius) ** 2 * (fx ** 2 + fy ** 2))
    return np.real(np.fft.ifft2(np.fft.fft2(img) * g))


def skin(out):
    n = 1024
    pores = periodic_dots(n, 9000, 1.6, 1)
    pores /= pores.max()
    creases = band_noise(n, 20, 60, aniso=2.5, seed=2)
    creases2 = band_noise(n, 25, 70, aniso=0.4, seed=3)
    cross = -np.abs(creases) * 0.5 - np.abs(creases2) * 0.35    # thin valleys
    fine = band_noise(n, 120, 300, seed=4)
    h = -pores * 1.0 + cross * 0.45 + fine * 0.12
    Image.fromarray(normal_from_height(h, 5.0)).save(os.path.join(out, "skin_pores_nrm.png"))
    # mottling: low-frequency blotches, freckle-like specks, pores slightly darker
    blot = band_noise(n, 2, 8, seed=5)
    specks = periodic_dots(n, 500, 2.5, 6)
    specks /= specks.max()
    v = 0.93 + 0.05 * blot - 0.05 * specks - 0.05 * pores
    rgb = np.stack([v, v * (0.985 - 0.02 * blot), v * (0.975 - 0.025 * blot)], axis=-1)
    Image.fromarray((np.clip(rgb, 0, 1) * 255).astype(np.uint8)).save(os.path.join(out, "skin_mottle.png"))


def iris(out, name, inner, outer, seed):
    n = 512
    y, x = np.mgrid[0:n, 0:n]
    u = (x + 0.5) / n - 0.5
    v = (y + 0.5) / n - 0.5
    r = np.sqrt(u * u + v * v) * 2          # 1.0 = edge of the front hemisphere
    a = np.arctan2(v, u)
    rr = np.random.default_rng(seed)
    # sclera: off-white, warmer toward the corners, a few thin red veins
    rc = np.clip(r, 0, 1)
    sclera = np.stack([0.94 - 0.03 * rc ** 2, 0.93 - 0.06 * rc ** 2, 0.9 - 0.07 * rc ** 2], axis=-1)
    veins = np.zeros((n, n))
    for _ in range(14):
        a0 = rr.uniform(0, 2 * math.pi)
        wig = rr.uniform(0.02, 0.08)
        ph = rr.uniform(0, 6)
        dang = np.angle(np.exp(1j * (a - a0 - wig * np.sin(r * 18 + ph))))
        width = 0.006 + 0.004 * r
        veins += np.exp(-(dang * r / width) ** 2) * np.clip((r - 0.8) / 0.25, 0, 1) * rr.uniform(0.15, 0.4)
    veins = np.clip(veins, 0, 1)
    sclera = sclera * (1 - 0.5 * veins[..., None]) + np.array([0.75, 0.3, 0.3]) * 0.5 * veins[..., None]
    # anatomical size: iris ~11.5 mm on a 24 mm eyeball -> scale the iris layout down
    r = r / 0.78
    u = u / 0.78
    v = v / 0.78
    # iris: radius 0.6 (front-angle cos 0.8), limbal ring to 0.65, pupil 0.29
    R_IRIS, R_LIMB, R_PUP = 0.6, 0.66, 0.24
    t = np.clip((r - R_PUP) / (R_IRIS - R_PUP), 0, 1)
    fib = np.zeros((n, n))
    for k, amp in ((60, 0.5), (140, 0.35), (260, 0.25)):
        ph = rr.uniform(0, 2 * math.pi, 3)
        fib += amp * np.sin(a * k + ph[0] + 0.8 * np.sin(a * 7 + ph[1]) + 3 * t) * (0.6 + 0.4 * np.sin(a * 23 + ph[2]))
    fib = fib / 1.1
    col = inner[None, None, :] * (1 - t[..., None]) + outer[None, None, :] * t[..., None]
    col = col * (1 + 0.28 * fib[..., None])
    # collarette: a lighter, jagged ring around a third of the way out
    cr = 0.38 + 0.015 * np.sin(a * 13) + 0.01 * np.sin(a * 29)
    col *= (1 + 0.35 * np.exp(-((r - cr) / 0.02) ** 2))[..., None]
    # crypts: small dark holes
    crypt = np.zeros((n, n))
    for _ in range(26):
        ca = rr.uniform(0, 2 * math.pi)
        cr2 = rr.uniform(R_PUP + 0.06, R_IRIS - 0.05)
        cx, cy = math.cos(ca) * cr2 / 2, math.sin(ca) * cr2 / 2
        crypt += np.exp(-(((u - cx) ** 2 + (v - cy) ** 2) / (rr.uniform(0.004, 0.009) ** 2)))
    col *= (1 - 0.45 * np.clip(crypt, 0, 1))[..., None]
    # darker outer iris and limbal ring, soft edge into the sclera
    col *= (1 - 0.45 * np.clip((r - (R_IRIS - 0.08)) / 0.08, 0, 1))[..., None]
    img = sclera.copy()
    iris_m = r < R_IRIS
    img[iris_m] = col[iris_m]
    limb = (r >= R_IRIS - 0.01) & (r < R_LIMB)
    k = np.clip((r - R_IRIS) / (R_LIMB - R_IRIS), 0, 1)[..., None]
    lim_col = np.array([0.1, 0.08, 0.07]) * (1 - k) + sclera * k
    img[limb] = lim_col[limb]
    pupil = np.clip((R_PUP + 0.012 - r) / 0.024, 0, 1)[..., None]
    img = img * (1 - pupil) + np.array([0.015, 0.012, 0.012]) * pupil
    Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8)).save(os.path.join(out, "iris_%s.png" % name))


def hair(out):
    w, h = 512, 1024
    r = np.random.default_rng(9)
    noise = r.normal(size=(h, w))
    fy = np.fft.fftfreq(h)[:, None] * h
    fx = np.fft.fftfreq(w)[None, :] * w
    # long along v (y), thin along u (x): strands
    filt = np.exp(-(fy / 3.0) ** 2) * (np.abs(fx) > 8) * np.exp(-(fx / 180.0) ** 2)
    s = np.real(np.fft.ifft2(np.fft.fft2(noise) * filt))
    s /= np.abs(s).max()
    clump = band_noise(512, 3, 10, seed=10)
    clump = np.array(Image.fromarray(((clump + 1) * 127.5).astype(np.uint8)).resize((w, h))) / 127.5 - 1
    v = np.clip(0.78 + 0.22 * s + 0.08 * clump, 0, 1)
    Image.fromarray((np.stack([v, v, v], -1) * 255).astype(np.uint8)).save(os.path.join(out, "hair_strands.png"))
    Image.fromarray(normal_from_height(s, 2.5)).save(os.path.join(out, "hair_strands_nrm.png"))


if __name__ == "__main__":
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    skin(out)
    iris(out, "brown", np.array([0.42, 0.25, 0.1]), np.array([0.22, 0.13, 0.06]), 1)
    iris(out, "hazel", np.array([0.5, 0.36, 0.14]), np.array([0.25, 0.3, 0.16]), 2)
    iris(out, "blue", np.array([0.55, 0.6, 0.58]), np.array([0.2, 0.33, 0.48]), 3)
    hair(out)
    print("ok")
