#!/usr/bin/env python3
"""Builds photo-real facade atlases for NEON LEGACY.

Each atlas is 4 x 4 window bays (13.6 m x 14 m) at 1024 px. Real CC0 wall scans from Poly Haven
(brick, plaster) are tiled at their physical size, then windows with frames, sills, lintels,
recessed glass, interiors, curtains and sky reflections are composited on top.
Outputs diffuse, normal (OpenGL), roughness, metalness and night-emission maps:
    Resources/fc_<style>_{d,n,r,m,e}.jpg
Styles: 0 NY pre-war buff brick, 1 glass curtain wall, 2 Miami art-deco stucco, 3 NY red-brick walk-up,
4 NY post-war white brick with wide windows.

usage: make_facades.py <poly-haven-source-dir> <Resources-dir>
"""
import math
import os
import random
import sys

from PIL import Image, ImageDraw, ImageFilter

S = 1024
BAY = S // 4
M_PER_PX_X = 13.6 / S
M_PER_PX_Y = 14.0 / S

SOURCES = {  # style -> (poly haven id, physical width in metres)
    0: ("brick_wall_003", 4.0),
    2: ("painted_plaster_wall", 2.0),
    3: ("brick_wall_006", 3.0),
    1: ("concrete_wall_008", 3.0),
    4: ("castle_brick_02_white", 2.5),
}


def tiled(path, metres, mode="RGB"):
    """Tile a texture across the atlas at its real-world size."""
    src = Image.open(path).convert(mode)
    px = max(8, int(round(metres / M_PER_PX_X)))
    py = max(8, int(round(metres / M_PER_PX_Y)))
    tile = src.resize((px, py), Image.LANCZOS)
    out = Image.new(mode, (S, S))
    for y in range(0, S, py):
        for x in range(0, S, px):
            out.paste(tile, (x, y))
    return out


def window_rects(style, col, row):
    x, y = col * BAY, row * BAY
    b = BAY
    if style == 1:
        return [(x + 3, y + 3, x + b - 3, y + b - 22)]
    if style == 2:
        return [(x + int(b * 0.14), y + int(b * 0.30), x + int(b * 0.86), y + int(b * 0.72))]
    if style == 3:
        return [(x + int(b * 0.2), y + int(b * 0.16), x + int(b * 0.46), y + int(b * 0.74)),
                (x + int(b * 0.54), y + int(b * 0.16), x + int(b * 0.8), y + int(b * 0.74))]
    if style == 4:
        return [(x + int(b * 0.08), y + int(b * 0.22), x + int(b * 0.92), y + int(b * 0.72))]
    return [(x + int(b * 0.2), y + int(b * 0.15), x + int(b * 0.8), y + int(b * 0.76))]


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))


def glass_pane(d, e, r, m, h, box, style, rnd, lit):
    """Recessed glass with an interior, curtains, reflections; frame handled by caller."""
    x0, y0, x1, y1 = box
    w, hgt = x1 - x0, y1 - y0
    # interior: dark room with a soft back wall gradient (lighter when lit)
    room = (rnd.randint(18, 34), rnd.randint(20, 36), rnd.randint(24, 42))
    for yy in range(y0, y1):
        t = (yy - y0) / max(1, hgt)
        sky = (120, 140, 165) if style != 1 else (95, 130, 150)
        # reflection: sky at the top fading to the dark interior, with a diagonal streak
        refl = max(0.0, 0.55 - t * 0.9)
        col = lerp(room, sky, refl)
        d.line([(x0, yy), (x1 - 1, yy)], fill=col)
    streak = rnd.uniform(0.2, 0.8)
    for k in range(3):
        sx = x0 + int(w * (streak + k * 0.07))
        d.line([(sx, y1), (sx + int(hgt * 0.45), y0)], fill=(150, 165, 185), width=1)
    # curtains / blinds
    c = rnd.random()
    if c < 0.35:
        shade = rnd.choice([(196, 186, 160), (170, 168, 160), (205, 200, 190), (120, 95, 80)])
        frac = rnd.uniform(0.25, 0.8)
        d.rectangle([x0, y0, x1 - 1, y0 + int(hgt * frac)], fill=shade)
        for yy in range(y0, y0 + int(hgt * frac), 4):
            d.line([(x0, yy), (x1 - 1, yy)], fill=tuple(int(v * 0.86) for v in shade))
        if lit:
            e.rectangle([x0, y0, x1 - 1, y0 + int(hgt * frac)], fill=(150, 120, 80))
    elif c < 0.55:
        shade = rnd.choice([(150, 40, 40), (200, 190, 170), (60, 70, 110), (220, 210, 190)])
        cw = int(w * rnd.uniform(0.15, 0.3))
        d.rectangle([x0, y0, x0 + cw, y1 - 1], fill=shade)
        d.rectangle([x1 - cw, y0, x1 - 1, y1 - 1], fill=shade)
    if lit:
        warm = rnd.random() < 0.8
        k = rnd.uniform(0.55, 1.0)
        top = (int(255 * k), int(205 * k), int(130 * k)) if warm else (int(180 * k), int(215 * k), int(255 * k))
        for yy in range(y0, y1):
            t = (yy - y0) / max(1, hgt)
            e.line([(x0, yy), (x1 - 1, yy)], fill=lerp(top, tuple(int(v * 0.45) for v in top), t))
    r.rectangle(box, fill=18)
    m.rectangle(box, fill=150 if style == 1 else 110)
    h.rectangle(box, fill=40)


def build(style, src_dir, out_dir, layers=None):
    rnd = random.Random(100 + style)
    pid, metres = SOURCES[style]
    base = os.path.join(src_dir, pid)
    diffuse = tiled(base + ".jpg", metres)
    have_n = os.path.exists(base + "_nor_gl.jpg")
    have_r = os.path.exists(base + "_Rough.jpg")
    nrm = tiled(base + "_nor_gl.jpg", metres) if have_n else Image.new("RGB", (S, S), (128, 128, 255))
    rough = tiled(base + "_Rough.jpg", metres, "L") if have_r else Image.new("L", (S, S), 220)
    if style == 2:
        # stucco is painted; keep it bright so the per-building pastel tint shows
        diffuse = Image.blend(diffuse, Image.new("RGB", (S, S), (236, 234, 228)), 0.55)
    if style == 1:
        # curtain wall: concrete only shows on the slab edges; glass everywhere else
        diffuse = Image.blend(diffuse, Image.new("RGB", (S, S), (70, 78, 86)), 0.6)
    if layers is not None:
        layers["wall"] = diffuse.copy()

    emit = Image.new("RGB", (S, S), (0, 0, 0))
    metal = Image.new("L", (S, S), 0)
    height = Image.new("L", (S, S), 128)
    d, e = ImageDraw.Draw(diffuse), ImageDraw.Draw(emit)
    rr, mm, hh = ImageDraw.Draw(rough), ImageDraw.Draw(metal), ImageDraw.Draw(height)

    # horizontal features per floor
    for row in range(4):
        y = row * BAY
        if style == 2:   # deco "eyebrow" band over the windows + a fine line
            yb = y + int(BAY * 0.22)
            d.rectangle([0, yb, S, yb + 9], fill=(245, 244, 238))
            hh.rectangle([0, yb, S, yb + 9], fill=230)
            d.line([(0, yb + 10), (S, yb + 10)], fill=(150, 148, 140), width=2)
            yl = y + int(BAY * 0.9)
            d.rectangle([0, yl, S, yl + 3], fill=(225, 222, 214))
            hh.rectangle([0, yl, S, yl + 3], fill=190)
        if style == 0:   # limestone string course at each floor line
            yl = y + int(BAY * 0.9)
            d.rectangle([0, yl, S, yl + 8], fill=(198, 188, 168))
            d.line([(0, yl + 8), (S, yl + 8)], fill=(95, 88, 76), width=2)
            hh.rectangle([0, yl, S, yl + 8], fill=220)
            rr.rectangle([0, yl, S, yl + 8], fill=200)
        if style == 1:   # dark spandrel band at each slab
            ys = y + BAY - 22
            d.rectangle([0, ys, S, y + BAY], fill=(38, 44, 50))
            mm.rectangle([0, ys, S, y + BAY], fill=120)
            rr.rectangle([0, ys, S, y + BAY], fill=90)

    for row in range(4):
        for col in range(4):
            for box in window_rects(style, col, row):
                x0, y0, x1, y1 = box
                lit = rnd.random() < (0.5 if style == 1 else 0.42)
                if style == 1:
                    glass_pane(d, e, rr, mm, hh, box, style, rnd, lit)
                    # thin aluminium mullions
                    for xx in (x0, x1 - 2):
                        d.rectangle([xx, y0, xx + 2, y1], fill=(170, 176, 182))
                        mm.rectangle([xx, y0, xx + 2, y1], fill=230)
                        hh.rectangle([xx, y0, xx + 2, y1], fill=170)
                    continue
                # stone surround / lintel / sill
                trim = (214, 206, 190) if style in (0, 3) else (250, 249, 245)
                if style == 4:
                    trim = (150, 150, 148)
                if style in (0, 3):
                    d.rectangle([x0 - 6, y0 - 12, x1 + 6, y0 - 1], fill=trim)          # lintel
                    d.line([(x0 - 6, y0 - 1), (x1 + 6, y0 - 1)], fill=(110, 100, 88), width=2)
                    hh.rectangle([x0 - 6, y0 - 12, x1 + 6, y0 - 1], fill=205)
                d.rectangle([x0 - 7, y1, x1 + 7, y1 + 7], fill=trim)                    # sill
                d.line([(x0 - 7, y1 + 8), (x1 + 7, y1 + 8)], fill=(60, 55, 50), width=3)  # sill shadow
                hh.rectangle([x0 - 7, y1, x1 + 7, y1 + 7], fill=215)
                # painted frame
                frame = (120, 124, 128) if style == 4 else (235, 235, 230) if style != 3 else rnd.choice([(30, 30, 30), (235, 235, 230), (60, 70, 60)])
                d.rectangle(box, fill=frame)
                hh.rectangle(box, fill=90)
                inner = (x0 + 5, y0 + 5, x1 - 5, y1 - 5)
                # inner reveal shadow (window is recessed into the wall)
                d.rectangle([x0, y0, x1, y0 + 6], fill=(50, 48, 46))
                d.rectangle([x0, y0, x0 + 4, y1], fill=(70, 66, 62))
                glass_pane(d, e, rr, mm, hh, inner, style, rnd, lit)
                # mullions: sash split + muntins
                mx = (inner[0] + inner[2]) // 2
                my = inner[1] + int((inner[3] - inner[1]) * 0.5)
                if style == 2:
                    for k in (1, 2):
                        xx = inner[0] + (inner[2] - inner[0]) * k // 3
                        d.line([(xx, inner[1]), (xx, inner[3])], fill=frame, width=3)
                else:
                    d.line([(inner[0], my), (inner[2], my)], fill=frame, width=4)
                    d.line([(mx, inner[1]), (mx, inner[3])], fill=frame, width=3)
                # occasional AC unit hanging under NY windows
                if style in (0, 3, 4) and rnd.random() < 0.18:
                    ax = rnd.randint(inner[0], max(inner[0], inner[2] - 34))
                    d.rectangle([ax, my, ax + 30, my + 20], fill=(205, 205, 200))
                    for k in range(4):
                        d.line([(ax + 3, my + 4 + k * 4), (ax + 27, my + 4 + k * 4)], fill=(150, 150, 145))
                    hh.rectangle([ax, my, ax + 30, my + 20], fill=235)
                    e.rectangle([ax, my, ax + 30, my + 20], fill=(0, 0, 0))

    if layers is not None:
        layers["drawn"] = diffuse.copy()
    # grime: darker streaks below sills and toward the ground
    if style != 1:
        grime = Image.new("L", (S, S), 0)
        g = ImageDraw.Draw(grime)
        for row in range(4):
            for col in range(4):
                for (x0, y0, x1, y1) in window_rects(style, col, row):
                    for _ in range(4):
                        sx = rnd.randint(x0, x1)
                        g.line([(sx, y1 + 8), (sx + rnd.randint(-3, 3), y1 + 8 + rnd.randint(15, 45))],
                               fill=rnd.randint(20, 55), width=rnd.randint(2, 5))
        grime = grime.filter(ImageFilter.GaussianBlur(3))
        dark = Image.new("RGB", (S, S), (40, 36, 32))
        diffuse = Image.composite(dark, diffuse, grime)

    # combine the scanned wall normal with the window relief
    hb = height.filter(ImageFilter.GaussianBlur(1.2))
    hp = hb.load()
    npx = nrm.load()
    out_n = Image.new("RGB", (S, S))
    op = out_n.load()
    strength = 3.0
    for y in range(S):
        for x in range(S):
            dx = (hp[(x + 1) % S, y] - hp[(x - 1) % S, y]) / 255.0 * strength
            dy = (hp[x, (y + 1) % S] - hp[x, (y - 1) % S]) / 255.0 * strength
            nr, ng, nb = npx[x, y]
            wx, wy, wz = nr / 127.5 - 1, ng / 127.5 - 1, nb / 127.5 - 1
            # height gradient: image y grows downward, OpenGL green is up
            wx += -dx
            wy += dy
            l = math.sqrt(wx * wx + wy * wy + wz * wz) or 1
            op[x, y] = (int((wx / l * 0.5 + 0.5) * 255), int((wy / l * 0.5 + 0.5) * 255), int((wz / l * 0.5 + 0.5) * 255))

    if layers is not None:
        layers.update(diffuse=diffuse, height=height, rough=rough, metal=metal, emit=emit)
        return layers
    stem = os.path.join(out_dir, "fc_%d_" % style)
    diffuse.save(stem + "d.jpg", quality=88)
    out_n.save(stem + "n.jpg", quality=90)
    rough.resize((512, 512), Image.LANCZOS).save(stem + "r.jpg", quality=85)
    metal.resize((512, 512), Image.LANCZOS).save(stem + "m.jpg", quality=85)
    emit.resize((512, 512), Image.LANCZOS).save(stem + "e.jpg", quality=85)
    print("style", style, "done")


if __name__ == "__main__":
    src, out = sys.argv[1], sys.argv[2]
    for st in (0, 1, 2, 3, 4):
        build(st, src, out)
