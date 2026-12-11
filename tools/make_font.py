#!/usr/bin/env python3
"""Glyph atlas for the C++ HUD: Latin (ASCII + Latin-1 symbols), Arabic letters and Arabic presentation forms
(the C++ side shapes Arabic into isolated / initial / medial / final forms and lays it out right-to-left).
Fonts (SIL Open Font License, free to embed and redistribute): Inter for Latin, Noto Sans Arabic for Arabic,
both variable fonts set to SemiBold. Rasterised large (64 px em, 2048 atlas) so HUD text stays crisp on Retina screens.
usage: make_font.py <latin.ttf> <arabic.ttf> <out dir>   -> font.png (white, coverage in alpha), font.json (metrics)"""
import json
import os
import sys

from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

SIZE = 64          # rasterised em size in pixels
PAD = 4
W = 2048


def load(ttf, weight):
    f = ImageFont.truetype(ttf, SIZE)
    try:
        axes = f.get_variation_axes()
        f.set_variation_by_axes([weight if a["name"] in (b"Weight", "Weight") else a["default"] for a in axes])
    except OSError:
        pass   # a static font
    return f


def main(latin_ttf, arabic_ttf, out):
    lmap, amap = TTFont(latin_ttf).getBestCmap(), TTFont(arabic_ttf).getBestCmap()
    latin, arabic = load(latin_ttf, 600), load(arabic_ttf, 600)
    cps = [(c, latin) for c in list(range(0x20, 0x7F)) + [0xB0, 0xD7, 0x2022, 0x2605, 0x2606, 0x2192, 0x2190] if c in lmap]
    cps += [(c, arabic) for c in list(range(0x0600, 0x0670)) + list(range(0xFE70, 0xFEFD)) if c in amap]
    # stars and arrows Inter lacks come from DejaVu when installed
    dv = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
    if os.path.exists(dv):
        dmap, dfont = TTFont(dv).getBestCmap(), ImageFont.truetype(dv, SIZE)
        have = {c for c, _ in cps}
        cps += [(c, dfont) for c in (0x2605, 0x2606, 0x2192, 0x2190, 0x2022) if c not in have and c in dmap]
    font = latin
    asc, desc = font.getmetrics()
    atlas = Image.new("L", (W, W), 0)
    draw = ImageDraw.Draw(atlas)
    x = y = PAD
    rowh = 0
    glyphs = {}
    for c, font in cps:
        ch = chr(c)
        l, t, r, b = font.getbbox(ch, anchor="ls")
        w, h = max(r - l, 1), max(b - t, 1)
        if x + w + PAD > W:
            x, y = PAD, y + rowh + PAD
            rowh = 0
        draw.text((x - l, y - t), ch, font=font, fill=255, anchor="ls")
        adv = font.getlength(ch)
        # metrics in em units (1.0 = SIZE px): quad offset from the pen (baseline), size, advance
        glyphs[str(c)] = [x, y, w, h, l / SIZE, t / SIZE, w / SIZE, h / SIZE, adv / SIZE]
        x += w + PAD
        rowh = max(rowh, h)
    H = 256
    while H < y + rowh + PAD:
        H *= 2
    atlas = atlas.crop((0, 0, W, H))
    img = Image.merge("RGBA", (Image.new("L", (W, H), 255),) * 3 + (atlas,))
    img.save(os.path.join(out, "font.png"), optimize=True)
    with open(os.path.join(out, "font.json"), "w") as f:
        json.dump({"size": SIZE, "w": W, "h": H, "ascent": asc / SIZE, "descent": desc / SIZE, "glyphs": glyphs}, f)
    print(len(glyphs), "glyphs, atlas rows used", y + rowh)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], sys.argv[3])
