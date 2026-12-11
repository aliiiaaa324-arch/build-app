"""App icon for Neon Legacy (original artwork): a Miami night - a striped neon sun sinking into the sea, palm
silhouettes, and an "NL" monogram drawn as glowing neon tubes, with a small BETA tag.

usage: python3 make_icon.py <out.png> [size]
"""
import math
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONT = "/usr/share/fonts/opentype/inter/InterDisplay-Black.otf"
FONT_SMALL = "/usr/share/fonts/opentype/inter/InterDisplay-Bold.otf"


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))


def gradient(size, stops):
    img = Image.new("RGB", (size, size))
    px = img.load()
    for y in range(size):
        t = y / (size - 1)
        for k in range(len(stops) - 1):
            if stops[k][0] <= t <= stops[k + 1][0]:
                u = (t - stops[k][0]) / (stops[k + 1][0] - stops[k][0])
                c = lerp(stops[k][1], stops[k + 1][1], u)
                break
        for x in range(size):
            px[x, y] = c
    return img


def palm(d, x, base, h, lean, s, col):
    # trunk: a curved, tapering chain of segments
    pts = []
    for i in range(21):
        t = i / 20
        pts.append((x + lean * h * t * t, base - h * t))
    for i in range(20):
        w = s * (0.034 - 0.018 * i / 20)
        d.line([pts[i], pts[i + 1]], fill=col, width=max(2, int(w)))
    tx, ty = pts[-1]
    # fronds: drooping arcs of leaflets
    for a in (-165, -135, -105, -70, -40, -10, 20):
        ang = math.radians(a)
        L = s * (0.17 if abs(a + 90) < 40 else 0.15)
        prev = (tx, ty)
        for j in range(1, 13):
            t = j / 12
            fx = tx + math.cos(ang) * L * t
            fy = ty + math.sin(ang) * L * t + (L * 0.55) * t * t
            d.line([prev, (fx, fy)], fill=col, width=max(2, int(s * 0.012 * (1 - t) + 2)))
            for side in (-1, 1):
                nx, ny = -math.sin(ang) * side, math.cos(ang) * side
                ll = s * 0.035 * (1 - t * 0.7)
                d.line([(fx, fy), (fx + nx * ll * 0.5 + math.cos(ang) * ll * 0.4, fy + ny * ll * 0.5 + ll * 0.5)], fill=col, width=max(1, int(s * 0.005)))
            prev = (fx, fy)


def main(out, size=1024):
    S = size * 2   # supersampled, then reduced
    img = gradient(S, [(0.0, (14, 6, 38)), (0.38, (58, 12, 92)), (0.6, (170, 30, 120)), (0.7, (250, 110, 90)), (0.701, (24, 10, 52)), (1.0, (8, 4, 24))])
    d = ImageDraw.Draw(img)
    horizon = int(S * 0.7)
    # stars
    import random
    rnd = random.Random(7)
    for _ in range(140):
        x, y = rnd.randrange(S), rnd.randrange(int(S * 0.45))
        r = rnd.choice((2, 2, 3, 4))
        d.ellipse([x - r, y - r, x + r, y + r], fill=(255, 230, 255))
    # the sun: a warm disc cut by widening dark bands towards the horizon
    sun = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    sd = ImageDraw.Draw(sun)
    cx, cy, R = S // 2, int(S * 0.6), int(S * 0.3)
    for y in range(cy - R, horizon):
        t = (y - (cy - R)) / (2 * R)
        c = lerp((255, 236, 120), (255, 60, 140), min(1, t * 1.6))
        dx = int(math.sqrt(max(0, R * R - (y - cy) ** 2)))
        band = (y - (cy - R * 0.1)) > 0 and int((y - cy) / (S * 0.022)) % 2 == 1 and (y - cy) > 0
        if not band:
            sd.line([(cx - dx, y), (cx + dx, y)], fill=c + (255,))
    glow = sun.filter(ImageFilter.GaussianBlur(S * 0.03))
    img.paste(glow, (0, 0), glow)
    img.paste(sun, (0, 0), sun)
    d = ImageDraw.Draw(img)
    # sea: reflections of the sun as broken streaks
    for k in range(18):
        y = horizon + int((k + 1) ** 1.45 * S * 0.006)
        if y >= S:
            break
        w = int(R * (0.95 - k * 0.04))
        c = lerp((255, 120, 150), (90, 30, 110), k / 18)
        for seg in range(-3, 4):
            x0 = cx + seg * w // 3 - w // 8
            d.line([(x0, y), (x0 + w // 5, y)], fill=c, width=max(2, S // 400))
    # a downtown skyline on the horizon, its windows lit
    rnd2 = random.Random(11)
    x = int(S * 0.04)
    while x < S * 0.96:
        w = rnd2.randint(int(S * 0.035), int(S * 0.08))
        h = rnd2.randint(int(S * 0.05), int(S * 0.2)) * (1.4 if abs(x - S / 2) < S * 0.22 else 1.0)
        top = horizon - int(h)
        d.rectangle([x, top, x + w, horizon], fill=(22, 8, 44))
        for wy in range(top + S // 120, horizon - S // 160, S // 90):
            for wx in range(x + S // 200, x + w - S // 200, S // 110):
                if rnd2.random() < 0.38:
                    c = rnd2.choice(((255, 200, 120), (255, 120, 200), (120, 220, 255)))
                    d.rectangle([wx, wy, wx + S // 400, wy + S // 300], fill=c)
        x += w + rnd2.randint(0, int(S * 0.012))
    # palms against the sky
    palm(d, int(S * 0.12), horizon + S * 0.02, S * 0.5, 0.18, S, (10, 4, 22))
    palm(d, int(S * 0.9), horizon + S * 0.02, S * 0.42, -0.22, S, (10, 4, 22))
    # the NL monogram: heavy italic letters filled with the sunset (gold -> coral -> magenta -> violet), a thin
    # light rim and a soft glow, sitting over the sun
    font = ImageFont.truetype("/usr/share/fonts/opentype/inter/InterDisplay-BlackItalic.otf", int(S * 0.44))
    text = "NL"
    bb = d.textbbox((0, 0), text, font=font)
    tx = (S - (bb[2] - bb[0])) // 2 - bb[0]
    ty = int(S * 0.16) - bb[1]
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).text((tx, ty), text, font=font, fill=255)
    rim = Image.new("L", (S, S), 0)
    ImageDraw.Draw(rim).text((tx, ty), text, font=font, fill=255, stroke_width=int(S * 0.014), stroke_fill=255)
    shadow = rim.filter(ImageFilter.GaussianBlur(S * 0.03))
    img.paste(Image.new("RGB", (S, S), (40, 0, 60)), (int(S * 0.012), int(S * 0.02)), shadow)
    img.paste(Image.new("RGB", (S, S), (255, 70, 190)), (0, 0), rim.filter(ImageFilter.GaussianBlur(S * 0.02)).point(lambda v: int(v * 0.7)))
    img.paste(Image.new("RGB", (S, S), (255, 245, 250)), (0, 0), rim)
    y0, y1 = bb[1] + ty, bb[3] + ty
    fill = gradient(S, [(0.0, (255, 214, 102)), (0.35, (255, 140, 90)), (0.62, (255, 60, 150)), (0.85, (190, 50, 200)), (1.0, (110, 40, 210))])
    fill = fill.crop((0, 0, S, S)).resize((S, max(1, y1 - y0)))
    layer = Image.new("RGB", (S, S))
    layer.paste(fill, (0, y0))
    inner = mask.filter(ImageFilter.MinFilter(5))
    img.paste(layer, (0, 0), inner)
    # a gloss line across the upper third of the letters
    gl = Image.new("L", (S, S), 0)
    ImageDraw.Draw(gl).rectangle([0, y0 + (y1 - y0) * 0.30, S, y0 + (y1 - y0) * 0.33], fill=110)
    from PIL import ImageChops
    img.paste(Image.new("RGB", (S, S), (255, 255, 255)), (0, 0), ImageChops.multiply(gl, inner))
    # the name and the BETA tag
    d = ImageDraw.Draw(img)
    f2 = ImageFont.truetype(FONT_SMALL, int(S * 0.075))
    name = "NEON LEGACY"
    b2 = d.textbbox((0, 0), name, font=f2)
    nx = (S - (b2[2] - b2[0])) // 2 - b2[0]
    ny = int(S * 0.6)
    shadow = Image.new("L", (S, S), 0)
    ImageDraw.Draw(shadow).text((nx, ny), name, font=f2, fill=255)
    img.paste(Image.new("RGB", (S, S), (255, 60, 170)), (0, 0), shadow.filter(ImageFilter.GaussianBlur(S * 0.012)))
    d.text((nx, ny), name, font=f2, fill=(255, 245, 250))
    f3 = ImageFont.truetype(FONT_SMALL, int(S * 0.05))
    tag = "BETA"
    b3 = d.textbbox((0, 0), tag, font=f3)
    tw, th = b3[2] - b3[0], b3[3] - b3[1]
    px_, py_ = S - tw - int(S * 0.13), int(S * 0.08)
    d.rounded_rectangle([px_ - S * 0.025, py_ - S * 0.018, px_ + tw + S * 0.025, py_ + th + S * 0.03], radius=int(S * 0.02), fill=(80, 230, 255))
    d.text((px_ - b3[0], py_ - b3[1] + S * 0.006), tag, font=f3, fill=(20, 8, 40))
    img = img.resize((size, size), Image.LANCZOS)
    img.save(out)
    print("wrote", out)


if __name__ == "__main__":
    main(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 1024)
