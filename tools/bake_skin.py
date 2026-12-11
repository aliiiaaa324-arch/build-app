#!/usr/bin/env python3
"""Bake high-resolution skin textures in the MakeHuman UV atlas (CC0 base mesh), procedurally, from anatomy.

Every texel of the atlas is mapped back to its point on the shaped body (rasterising the base mesh in UV space),
so detail can be placed by anatomy:
  height  -> normal map: pores (denser / deeper on the nose and cheeks), a fine criss-cross skin relief,
             forehead lines, crow's feet, nasolabial folds, tear troughs, lip lines, neck rings, knuckle creases
  albedo  -> multiplier on the per-person skin tone: blotchy mottling, flushed cheeks / nose / ears / knuckles /
             elbows / knees, darker under-eyes and eyelids, lips, areolae, individual eyebrow hairs, beard
             follicles and shadow (male), freckles and moles, faint veins
  rough   -> oily T-zone, moist lips, rougher pores / creases / stubble
usage: bake_skin.py <makehuman/data dir> <textures out dir> [size]
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_human as mh  # noqa: E402


def blur(img, sigma):
    """separable gaussian blur (wrap-around edges are irrelevant: the atlas border is empty)"""
    if sigma <= 0:
        return img
    if sigma > 2.5:
        # large kernels: multiply by the gaussian's spectrum
        h, w = img.shape
        fy = np.fft.fftfreq(h)[:, None]
        fx = np.fft.rfftfreq(w)[None, :]
        g = np.exp(-2 * (math.pi * sigma) ** 2 * (fx ** 2 + fy ** 2))
        return np.fft.irfft2(np.fft.rfft2(img.astype(np.float32)) * g, s=img.shape).astype(np.float32)
    r = int(math.ceil(sigma * 3))
    k = np.exp(-0.5 * (np.arange(-r, r + 1) / sigma) ** 2)
    k /= k.sum()
    out = img.astype(np.float32)
    for ax in (0, 1):
        acc = np.zeros_like(out)
        for i, w in enumerate(k):
            acc += w * np.roll(out, i - r, axis=ax)
        out = acc
    return out


def dir_blur(img, d, length):
    """blur along a pixel direction d (unit 2-vector), box of `length` taps: streaks / furrows"""
    acc = np.zeros_like(img)
    for i in range(-length, length + 1):
        acc += np.roll(np.roll(img, int(round(i * d[1])), axis=0), int(round(i * d[0])), axis=1)
    return acc / (2 * length + 1)


def fbm(shape, rng, scales):
    out = np.zeros(shape, np.float32)
    for sigma, amp in scales:
        n = rng.standard_normal(shape).astype(np.float32)
        n = blur(n, sigma)
        n /= n.std() + 1e-9
        out += amp * n
    return out


def reference(data, female):
    V0, faces = mh.load_obj(os.path.join(data, "3dobjs", "base.obj"))
    V = mh.shaped(data, V0, female)
    groups = {}
    for g, idx in faces:
        groups.setdefault(g, []).append(idx)

    def centroid(name):
        ids = sorted({i for f in groups[name] for i in f})
        return V[ids].mean(axis=0)
    body_ids = sorted({i for f in groups["body"] for i in f})
    ground = centroid("joint-ground")
    scale = 1.0 / (V[body_ids][:, 1].max() - ground[1])

    def to_game(p):
        q = (p - ground) * scale
        return np.stack([q[..., 2], q[..., 1], -q[..., 0]], axis=-1)
    J = {}
    for k, g in [("eyeL", "joint-l-eye"), ("eyeR", "joint-r-eye"), ("neck", "joint-neck"), ("head", "joint-head"),
                 ("jaw", "joint-jaw"), ("mouth", "joint-mouth"), ("elbowL", "joint-l-elbow"), ("elbowR", "joint-r-elbow"),
                 ("kneeL", "joint-l-knee"), ("kneeR", "joint-r-knee"), ("handL", "joint-l-hand"), ("handR", "joint-r-hand"),
                 ("headTop", "joint-head-2")]:
        J[k] = to_game(centroid(g))
    knuckles = []
    for s in "lr":
        for f in range(1, 6):
            for seg in (1, 2, 3):
                g = "joint-%s-finger-%d-%d" % (s, f, seg)
                if g in groups:
                    knuckles.append(to_game(centroid(g)))
    VT, uvf = mh.load_obj_uv(os.path.join(data, "3dobjs", "base.obj"))
    P = to_game(V)
    tri, tuv = [], []
    for vi, ti in uvf:
        for k in range(1, len(vi) - 1):
            tri.append((vi[0], vi[k], vi[k + 1]))
            tuv.append((VT[ti[0]], VT[ti[k]], VT[ti[k + 1]]))
    tri, tuv = np.array(tri), np.array(tuv)
    tuv[..., 1] = 1.0 - tuv[..., 1]
    N = mh.vertex_normals(P, tri)
    return P, N, tri, tuv, J, np.array(knuckles)


def rasterise(P, N, tri, tuv, S):
    """per-texel body position and normal (and a coverage mask) of the UV atlas"""
    pos = np.zeros((S, S, 3), np.float32)
    nrm = np.zeros((S, S, 3), np.float32)
    cov = np.zeros((S, S), bool)
    px = tuv * S - 0.5
    for t in range(len(tri)):
        a, b, c = px[t]
        x0, x1 = int(max(0, math.floor(min(a[0], b[0], c[0])))), int(min(S - 1, math.ceil(max(a[0], b[0], c[0]))))
        y0, y1 = int(max(0, math.floor(min(a[1], b[1], c[1])))), int(min(S - 1, math.ceil(max(a[1], b[1], c[1]))))
        if x1 < x0 or y1 < y0:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        den = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
        if abs(den) < 1e-12:
            continue
        w0 = ((b[1] - c[1]) * (gx - c[0]) + (c[0] - b[0]) * (gy - c[1])) / den
        w1 = ((c[1] - a[1]) * (gx - c[0]) + (a[0] - c[0]) * (gy - c[1])) / den
        w2 = 1 - w0 - w1
        m = (w0 >= -0.02) & (w1 >= -0.02) & (w2 >= -0.02)
        if not m.any():
            continue
        i0, i1, i2 = tri[t]
        W = np.stack([w0[m], w1[m], w2[m]], 1)
        pos[gy[m], gx[m]] = W @ P[[i0, i1, i2]]
        nrm[gy[m], gx[m]] = W @ N[[i0, i1, i2]]
        cov[gy[m], gx[m]] = True
    return pos, nrm, cov


def dilate(img, cov, passes):
    """push edge texels outward into empty space so mipmaps and bilinear filtering never pull in black"""
    img = img.copy()
    cov = cov.copy()
    for _ in range(passes):
        acc = np.zeros_like(img)
        cnt = np.zeros(cov.shape, np.float32)
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, -1), (1, -1), (-1, 1)):
            sc = np.roll(np.roll(cov, dy, 0), dx, 1)
            si = np.roll(np.roll(img, dy, 0), dx, 1)
            acc += si * sc[..., None] if img.ndim == 3 else si * sc
            cnt += sc
        new = (~cov) & (cnt > 0)
        if img.ndim == 3:
            img[new] = acc[new] / cnt[new][:, None]
        else:
            img[new] = acc[new] / cnt[new]
        cov = cov | new
    return img


def bake(data, out, female, S=2048, seed=11):
    tag = "female" if female else "male"
    rng = np.random.default_rng(seed + (7 if female else 0))
    P, N, tri, tuv, J, knuckles = reference(data, female)
    pos, nrm, cov = rasterise(P, N, tri, tuv, S)
    x, y, z = pos[..., 0], pos[..., 1], pos[..., 2]
    sc = S / 2048.0
    eye_y, eye_x = J["eyeL"][1], J["eyeL"][0]
    neck_y = J["neck"][1]
    head = (y > neck_y + 0.01) & cov
    face = head & (x > eye_x - 0.045)
    ff = face.astype(np.float32)

    def gauss3(c, r, aniso=(1, 1, 1)):
        d = (pos - np.array(c, np.float32)) * np.array(aniso, np.float32)
        return np.exp(-(np.linalg.norm(d, axis=-1) / r) ** 2)

    H = np.zeros((S, S), np.float32)         # height (relative, + up)
    A = np.ones((S, S, 3), np.float32)       # albedo multiplier
    R = np.ones((S, S), np.float32)          # roughness multiplier

    # ---- pores: sparse dimples, denser and deeper on the nose and cheeks, finer on the body
    nose_c = (eye_x + 0.03, eye_y - 0.022, 0.0)
    tzone = np.clip(gauss3(nose_c, 0.022) + gauss3((eye_x + 0.012, eye_y + 0.03, 0.0), 0.03, (1, 0.8, 0.6)) * 0.6, 0, 1)
    cheeks = np.clip(gauss3((eye_x - 0.004, eye_y - 0.026, 0.034), 0.022) + gauss3((eye_x - 0.004, eye_y - 0.026, -0.034), 0.022), 0, 1)
    poreDens = np.where(head, 0.16 + 0.12 * cheeks + 0.14 * tzone, 0.08)
    pores = (rng.random((S, S)) < poreDens).astype(np.float32)
    pores = blur(pores, 0.8 * sc) * (1.0 + 1.2 * (tzone + cheeks * 0.6) * ff)
    H -= pores * 4.5
    # fine criss-cross relief (skin "rhombic" texture): two oriented furrow families
    n1 = rng.standard_normal((S, S)).astype(np.float32)
    n2 = rng.standard_normal((S, S)).astype(np.float32)
    cross = dir_blur(n1, (0.707, 0.707), int(5 * sc)) + dir_blur(n2, (0.707, -0.707), int(5 * sc))
    cross = blur(cross, 0.6 * sc)
    cross /= cross.std() + 1e-9
    H += cross * np.where(face, 0.06, 0.12)

    # ---- anatomical creases (grooves = gaussian valleys)
    def groove(dist, width, depth):
        return -depth * np.exp(-(dist / width) ** 2)
    age = 0.9 if not female else 0.55
    # forehead lines: horizontal, fading at the temples and toward the hairline
    fh = face & (y > eye_y + 0.02) & (y < eye_y + 0.055)
    wav = np.sin((y - eye_y) * 2 * math.pi / 0.0075 + fbm((S, S), rng, [(12 * sc, 1.0)]) * 0.9)
    H += np.where(fh, -np.clip(wav, 0, 1) ** 3 * 1.4 * age, 0) * np.exp(-(z / 0.04) ** 4)
    # glabella (frown) lines between the brows
    for sg in (-1, 1):
        H += groove(np.abs(z - sg * 0.006), 0.0012, 1.0 * age) * gauss3((eye_x + 0.01, eye_y + 0.016, sg * 0.006), 0.009, (1, 0.6, 1)) * ff
    # crow's feet: radial lines from the outer eye corners
    for e in (J["eyeL"], J["eyeR"]):
        sg = np.sign(e[2])
        cpt = np.array([eye_x - 0.006, eye_y, e[2] + sg * 0.017])
        ang = np.arctan2(y - cpt[1], (z - cpt[2]) * sg)
        r = np.sqrt((y - cpt[1]) ** 2 + (z - cpt[2]) ** 2)
        mask = face & ((z - cpt[2]) * sg > -0.002) & (r < 0.016)
        H += np.where(mask, -np.clip(np.sin(ang * 16), 0, 1) ** 4 * np.clip(1 - r / 0.016, 0, 1) * 1.2 * age, 0)
        # tear trough / lower lid crease: an arc under the eye
        under = np.sqrt(((z - e[2]) / 0.016) ** 2 + ((y - (eye_y - 0.004)) / 0.010) ** 2)
        H += groove(under - 1.0, 0.07, 1.0) * ff * (y < eye_y)
        # upper lid crease
        lid = np.sqrt(((z - e[2]) / 0.015) ** 2 + ((y - (eye_y - 0.001)) / 0.0085) ** 2)
        H += groove(lid - 1.0, 0.06, 1.3) * ff * (y > eye_y)
    # nasolabial folds: from the nose wing to past the mouth corner
    lip_y = eye_y - 0.041
    for sg in (-1, 1):
        a = np.array([eye_y - 0.026, sg * 0.014])
        b = np.array([lip_y - 0.008, sg * 0.03])
        q = np.stack([y, z], -1)
        d = b - a
        t = np.clip(((q - a) @ d) / (d @ d), 0, 1)
        dist = np.linalg.norm(q - (a + t[..., None] * d), axis=-1)
        H += groove(dist, 0.0018, 2.2 * (0.7 + 0.3 * age)) * ff * (x > eye_x - 0.005)
    # lips: vertical lines, glossy, coloured with a sharper vermilion border
    lipm = np.zeros((S, S), np.float32)
    for cy, hh, ww in ((lip_y + 0.0034, 0.0032, 0.0142), (lip_y - 0.0032, 0.0034, 0.0128)):
        lipm = np.maximum(lipm, np.exp(-((y - cy) / hh) ** 6) * np.exp(-(z / ww) ** 6))
    lipm *= ff * (x > eye_x - 0.006)
    H += lipm * np.clip(np.sin(z * 2 * math.pi / 0.0016) , 0, 1) ** 2 * -0.8
    # neck rings
    nk = cov & (y < J["jaw"][1] - 0.01) & (y > neck_y - 0.02)
    H += np.where(nk, -np.clip(np.sin((y - neck_y) * 2 * math.pi / 0.012 + fbm((S, S), rng, [(20 * sc, 1.0)])), 0, 1) ** 6 * 1.0 * (x > J["neck"][0]), 0)
    # knuckle creases: rings around finger joints
    if len(knuckles):
        kn = np.zeros((S, S), np.float32)
        hand_m = cov & (y < J["handL"][1] + 0.05) & (np.abs(z) > 0.12)
        hp = pos[hand_m]
        best = np.full(len(hp), 1e9, np.float32)
        for k in knuckles:
            best = np.minimum(best, np.linalg.norm(hp - k, axis=1))
        kv = np.clip(np.sin(best * 2 * math.pi / 0.0035), 0, 1) ** 4 * np.exp(-(best / 0.008) ** 2)
        kn[hand_m] = kv
        H -= kn * 1.6
        A[..., 1] -= kn * 0.05
        A[..., 2] -= kn * 0.06
    # elbows and knees: wrinkled, slightly darker / flushed skin
    for jn in ("elbowL", "elbowR", "kneeL", "kneeR"):
        g = gauss3(J[jn], 0.03)
        H += g * fbm((S, S), rng, [(1.5 * sc, 0.6), (4 * sc, 0.4)]) * 0.6
        A *= 1 - g[..., None] * np.array([0.03, 0.08, 0.08], np.float32)

    # ---- expression wrinkle map: deep creases that only appear when muscles bunch the skin, blended per region by
    # the expression weights at runtime (forehead: brows raised; glabella: frown; eyes: smile / squint)
    HW = np.zeros((S, S), np.float32)
    mF = np.zeros((S, S), np.float32); mG = np.zeros((S, S), np.float32)
    wav2 = np.sin((y - eye_y) * 2 * math.pi / 0.0068 + fbm((S, S), rng, [(10 * sc, 1.0)]) * 1.1)
    fore = face & (y > eye_y + 0.016) & (y < eye_y + 0.06)
    fl = np.where(fore, -np.clip(wav2, 0, 1) ** 2.5 * 3.5, 0) * np.exp(-(z / 0.045) ** 4)
    HW += fl
    mF = np.maximum(mF, blur((fore & (np.abs(z) < 0.05)).astype(np.float32), 6 * sc))
    gl = np.zeros((S, S), np.float32)
    for sg in (-1, 1):
        gl += groove(np.abs(z - sg * 0.0055), 0.0011, 3.0) * gauss3((eye_x + 0.012, eye_y + 0.015, sg * 0.0055), 0.011, (1, 0.55, 1))
    gl += groove(np.abs(y - (eye_y + 0.009)), 0.0012, 1.6) * gauss3((eye_x + 0.016, eye_y + 0.009, 0), 0.007, (1, 1, 0.8))   # procerus bunching
    HW += gl * ff
    mG = np.maximum(mG, gauss3((eye_x + 0.012, eye_y + 0.013, 0), 0.016, (1, 0.8, 1)) * ff)
    ce = np.zeros((S, S), np.float32)
    for e in (J["eyeL"], J["eyeR"]):
        sg = np.sign(e[2])
        cpt = np.array([eye_x - 0.006, eye_y, e[2] + sg * 0.016])
        ang = np.arctan2(y - cpt[1], (z - cpt[2]) * sg)
        r = np.sqrt((y - cpt[1]) ** 2 + (z - cpt[2]) ** 2)
        m = face & ((z - cpt[2]) * sg > -0.003) & (r < 0.02)
        ce += np.where(m, -np.clip(np.sin(ang * 13 + fbm((S, S), rng, [(6 * sc, 0.5)])), 0, 1) ** 3 * np.clip(1 - r / 0.02, 0, 1) * 3.2, 0)
        under = np.sqrt(((z - e[2]) / 0.015) ** 2 + ((y - (eye_y - 0.007)) / 0.008) ** 2)
        ce += groove(under - 1.0, 0.09, 2.0) * ff * (y < eye_y)       # lower-lid bunching when smiling
    for sg in (-1, 1):
        a2 = np.array([eye_y - 0.024, sg * 0.0145]); b2 = np.array([lip_y - 0.01, sg * 0.032])
        q = np.stack([y, z], -1); d2 = b2 - a2
        t2 = np.clip(((q - a2) @ d2) / (d2 @ d2), 0, 1)
        ce += groove(np.linalg.norm(q - (a2 + t2[..., None] * d2), axis=-1), 0.0022, 2.5) * ff   # deeper smile folds
    HW += ce * ff
    HW = np.where(cov, HW, 0.0)

    # ---- albedo variation
    mott = fbm((S, S), rng, [(40 * sc, 0.6), (12 * sc, 0.3), (4 * sc, 0.1)])
    A *= (1 + 0.03 * mott)[..., None]
    red = fbm((S, S), rng, [(25 * sc, 1.0)])
    A[..., 1] *= 1 - 0.025 * np.clip(red, 0, 3)
    A[..., 2] *= 1 - 0.02 * np.clip(red, 0, 3)
    flush = np.clip(cheeks * 0.9 + gauss3(nose_c, 0.012) * 0.8 + gauss3((eye_x - 0.0, lip_y - 0.02, 0), 0.012) * 0.3, 0, 1) * ff
    A *= 1 - flush[..., None] * np.array([0.0, 0.17, 0.13], np.float32)
    # ears: thin, flushed
    ear = head * np.clip((np.abs(z) - 0.04) / 0.006, 0, 1) * np.clip((eye_x - 0.04 - x) / 0.01, 0, 1) \
        * np.clip((y - (eye_y - 0.04)) / 0.008, 0, 1) * np.clip((eye_y + 0.02 - y) / 0.008, 0, 1)
    A *= 1 - ear[..., None] * np.array([0.02, 0.16, 0.18], np.float32)
    # under-eye darkness (bluish) and eyelids
    for e in (J["eyeL"], J["eyeR"]):
        ue = gauss3((e[0] + 0.004, eye_y - 0.011, e[2]), 0.009, (1, 1.6, 0.9)) * ff
        A *= 1 - ue[..., None] * np.array([0.12, 0.13, 0.08], np.float32)
        lid = gauss3((e[0] + 0.003, eye_y + 0.006, e[2]), 0.01, (1, 2.0, 0.8)) * ff
        A *= 1 - lid[..., None] * np.array([0.08, 0.12, 0.1], np.float32)
    # lips
    A = A * (1 - lipm[..., None]) + A * lipm[..., None] * np.array([0.92, 0.6, 0.6] if female else [0.88, 0.66, 0.64], np.float32)
    R *= 1 - 0.38 * lipm
    # areolae (MakeHuman atlas: the nipple poles of the torso chart) and the navel
    uu, vv = np.meshgrid((np.arange(S) + 0.5) / S, (np.arange(S) + 0.5) / S)
    for cu in (0.3225, 0.4355):
        d = np.sqrt((uu - cu) ** 2 + (vv - 0.2975) ** 2)
        ar = np.clip((0.0135 * (1.15 if female else 1.0) - d) / 0.003, 0, 1)
        A *= 1 - ar[..., None] * np.array([0.25, 0.38, 0.36], np.float32)
        H += np.exp(-(d / 0.004) ** 2) * 1.5 - ar * fbm((S, S), rng, [(1.0 * sc, 1.0)]) * 0.3
    nav = np.sqrt((uu - 0.379) ** 2 + (vv - 0.434) ** 2)
    H += groove(nav, 0.004, 4.0)
    # freckles, moles
    fr = (rng.random((S, S)) < 0.0009).astype(np.float32)
    frm = blur(fr, 1.2 * sc) * 6
    frmask = np.clip(gauss3(nose_c, 0.04) * ff + (cov & (y > neck_y - 0.12) & (y < neck_y) & (x < J["neck"][0])).astype(np.float32), 0, 1)
    A *= 1 - np.clip(frm * frmask, 0, 0.35)[..., None] * np.array([0.6, 0.85, 1.0], np.float32)
    for _ in range(14):
        k = rng.integers(0, len(tri))
        c = P[tri[k]].mean(0)
        g = gauss3(c, 0.0016 + rng.random() * 0.0012)
        A *= 1 - np.clip(g * 1.4, 0, 0.6)[..., None] * np.array([0.55, 0.68, 0.72], np.float32)
        H += g * 0.8
    # faint veins: inner wrists / forearms and temples
    vn = np.abs(fbm((S, S), rng, [(3 * sc, 1.0)]))
    veins = np.clip(1 - vn / 0.12, 0, 1) ** 2
    vm = np.zeros((S, S), np.float32)
    for hn, en in (("handL", "elbowL"), ("handR", "elbowR")):
        a, b = J[hn], J[en]
        d = b - a
        t = np.clip(((pos - a) @ d) / (d @ d), 0, 1)
        dist = np.linalg.norm(pos - (a + t[..., None] * d), axis=-1)
        vm += (dist < 0.035) * (t < 0.6) * 0.8
    for e in (J["eyeL"], J["eyeR"]):
        vm += gauss3((eye_x - 0.03, eye_y + 0.012, e[2] * 1.9), 0.013) * 0.6
    A *= 1 - (veins * np.clip(vm, 0, 1))[..., None] * np.array([0.05, 0.03, -0.02], np.float32) * cov[..., None]

    # ---- hair in the skin: individual eyebrow hairs and (male) beard follicles, drawn as strokes in UV space
    hair_layer = Image.new("L", (S * 2, S * 2), 0)
    dr = ImageDraw.Draw(hair_layer)

    def texel_finder(mask):
        """(y, z) on the front of the face -> texel (col, row), by nearest texel of the masked region"""
        rr, cc = np.nonzero(mask)
        yz = np.stack([y[rr, cc], z[rr, cc]], 1)

        def f(py, pz):
            i = np.argmin((yz[:, 0] - py) ** 2 + (yz[:, 1] - pz) ** 2)
            return np.array([cc[i] + 0.5, rr[i] + 0.5])
        return f
    for sd, e in (("L", J["eyeL"]), ("R", J["eyeR"])):
        sg = np.sign(e[2])
        bm = face & ((z - e[2]) * sg > -0.014) & ((z - e[2]) * sg < 0.03) & (y > eye_y + 0.003) & (y < eye_y + 0.03) \
            & (x > eye_x - 0.03) & (nrm[..., 0] > 0.0)
        if bm.sum() < 50:
            continue
        find = texel_finder(bm)
        nb = 900 if not female else 650
        for _ in range(nb):
            lat = rng.uniform(-0.009, 0.022)              # + toward the temple
            arch = eye_y + 0.0124 + 0.003 * math.exp(-((lat - 0.004) / 0.012) ** 2) - 0.003 * min(max(lat / 0.025, 0), 1) ** 2
            thick = (0.0028 if not female else 0.002) - 0.0011 * min(max(lat / 0.028, 0), 1)
            yy = arch + rng.normal(0, thick * 0.55)
            zz = e[2] + sg * lat
            # inner hairs point up, outer hairs lie along the arch toward the temple
            tdir = min(max((lat + 0.01) / 0.03, 0), 1)
            ang = (1 - tdir) * 1.25 + tdir * 0.22 + rng.normal(0, 0.15)
            L = rng.uniform(0.004, 0.008)
            y1, z1 = yy + math.sin(ang) * L, zz + sg * math.cos(ang) * L
            p0 = find(yy, zz) * 2
            p1 = p0 + (find(y1, z1) - find(yy, zz)) * 2
            dr.line([tuple(p0), tuple(p1)], fill=int(rng.uniform(150, 255)), width=max(1, int(round(1.2 * sc))))
    if not female:
        # beard: follicle dots and short stubble hairs over jaw, chin, upper lip and upper neck
        dyf = y - eye_y
        jawzone = head & (dyf < -0.03) & (x > eye_x - 0.06)
        lipgap = np.exp(-((dyf + 0.041) / 0.0045) ** 4) * np.exp(-(z / 0.016) ** 6)
        neckb = cov & (y < J["jaw"][1] + 0.005) & (y > J["jaw"][1] - 0.03) & (x > J["neck"][0] - 0.01)
        beard = (jawzone | neckb).astype(np.float32) * (1 - lipgap)
        beard *= np.clip((x - (eye_x - 0.065)) / 0.02, 0, 1)
        beard = blur(beard, 3 * sc) * (1 - blur(cheeks * (dyf > -0.03), 4 * sc) * 0.6)
        # stubble reads as a blue-grey shadow with a fine grain of follicles (hair tips just under the surface)
        A *= 1 - (beard * 0.2)[..., None] * np.array([1.0, 0.92, 0.78], np.float32)
        fol = (rng.random((S, S)) < 0.22 * beard).astype(np.float32)
        A *= 1 - (blur(fol, 0.5 * sc) * 0.12)[..., None]
        beardHair = blur(fol, 0.5 * sc) * 0.5
        R *= 1 + 0.15 * beard
    hl = np.asarray(hair_layer.resize((S, S), Image.LANCZOS), np.float32) / 255.0
    if not female:
        hl = np.maximum(hl, np.clip(beardHair, 0, 1))
    # hair mask (albedo alpha = 1 - coverage): the shader tints these hairs with the person's hair colour
    hairmask = hl.copy()
    A *= 1 - (hl * 0.25)[..., None]      # skin under the hairs is slightly shadowed
    H += hl * 0.8

    # ---- roughness
    R *= 1 - 0.22 * np.clip(tzone, 0, 1) * ff
    R *= 1 + 0.25 * np.clip(-H, 0, 3) / 3
    # hairline: skin under the hair darkens like thinning hair density
    # (done per-vertex in make_human with the real hair field)

    # ---- normal map from height
    pad = int(8 * sc)
    H = np.where(cov, H, 0.0)
    Hs = blur(dilate(H, cov, pad + 2), 0.5 * sc)
    k = 0.35 / sc
    gx = (np.roll(Hs, -1, 1) - np.roll(Hs, 1, 1)) * 0.5
    gy = (np.roll(Hs, -1, 0) - np.roll(Hs, 1, 0)) * 0.5
    nmap = np.stack([-gx * k, -gy * k, np.ones_like(gx)], -1)
    nmap /= np.linalg.norm(nmap, axis=-1, keepdims=True)
    pad = int(8 * sc)
    nmap = dilate(nmap, cov, pad)
    A = dilate(np.clip(A, 0, 1.2), cov, pad)
    R = dilate(np.clip(R, 0.3, 1.6), cov, pad)
    nm8 = ((nmap * 0.5 + 0.5) * 255).clip(0, 255).astype(np.uint8)
    Hw = blur(dilate(HW, cov, pad + 2), 0.6 * sc)
    gxw = (np.roll(Hw, -1, 1) - np.roll(Hw, 1, 1)) * 0.5
    gyw = (np.roll(Hw, -1, 0) - np.roll(Hw, 1, 0)) * 0.5
    mFd, mGd = dilate(np.clip(mF, 0, 1), cov, pad), dilate(np.clip(mG, 0, 1), cov, pad)
    mGd = np.minimum(mGd, 1 - mFd * 0.5)
    wr8 = np.stack([np.clip(-gxw * k * 0.5 + 0.5, 0, 1), np.clip(-gyw * k * 0.5 + 0.5, 0, 1), mFd, mGd], -1)
    Image.fromarray((wr8 * 255).astype(np.uint8), "RGBA").save(os.path.join(out, "skin_%s_wrinkle.png" % tag), optimize=True)
    # albedo multiplier is stored / 1.2 so flushes and highlights above 1 survive (shader tint absorbs the factor)
    al8 = (np.clip(A / 1.2, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)   # sRGB encoded
    hm = dilate(np.clip(hairmask, 0, 1), cov, pad)
    al8 = np.concatenate([al8, ((1 - hm) * 255).astype(np.uint8)[..., None]], -1)
    r8 = (np.clip(R / 1.6, 0, 1) * 255).astype(np.uint8)
    os.makedirs(out, exist_ok=True)
    Image.fromarray(al8, "RGBA").save(os.path.join(out, "skin_%s_albedo.png" % tag), optimize=True)
    Image.fromarray(nm8).save(os.path.join(out, "skin_%s_normal.png" % tag), optimize=True)
    Image.fromarray(r8).save(os.path.join(out, "skin_%s_rough.jpg" % tag), quality=90)
    print(tag, "coverage %.1f%%" % (100 * cov.mean()))


if __name__ == "__main__":
    data, out = sys.argv[1], sys.argv[2]
    S = int(sys.argv[3]) if len(sys.argv) > 3 else 2048
    for fem in (False, True):
        bake(data, out, fem, S)
