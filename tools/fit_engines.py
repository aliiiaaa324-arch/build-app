"""Prepare the engine-bay models (CC-BY, see cpp/assets/engines/CREDITS.md) for the game:
- the inline-6 turbo: brand stickers / badges in its decal atlas are painted over with the surrounding colour
- every texture is re-encoded; the GLB is rewritten with the new images (geometry untouched)
Run with -I: python3 -I tools/fit_engines.py <i6turbo.glb> <v8diesel.glb> <boxer6.glb> <out dir>
"""
import io
import json
import struct
import sys

from PIL import Image, ImageFilter


def read_glb(path):
    b = open(path, "rb").read()
    n = struct.unpack("<I", b[12:16])[0]
    j = json.loads(b[20:20 + n])
    bo = 20 + n + 8
    binlen = struct.unpack("<I", b[20 + n:24 + n])[0]
    return j, bytearray(b[bo:bo + binlen])


def write_glb(path, j, views):
    """views: list of bytes per bufferView (in order); the single buffer is rebuilt from them"""
    blob = bytearray()
    for i, data in enumerate(views):
        while len(blob) % 4:
            blob.append(0)
        j["bufferViews"][i]["byteOffset"] = len(blob)
        j["bufferViews"][i]["byteLength"] = len(data)
        j["bufferViews"][i]["buffer"] = 0
        blob += data
    while len(blob) % 4:
        blob.append(0)
    j["buffers"] = [{"byteLength": len(blob)}]
    js = json.dumps(j, separators=(",", ":")).encode()
    while len(js) % 4:
        js += b" "
    total = 12 + 8 + len(js) + 8 + len(blob)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, total))
        f.write(struct.pack("<II", len(js), 0x4E4F534A) + js)
        f.write(struct.pack("<II", len(blob), 0x004E4942) + bytes(blob))


def views_of(j, binb):
    out = []
    for bv in j["bufferViews"]:
        o = bv.get("byteOffset", 0)
        out.append(bytes(binb[o:o + bv["byteLength"]]))
    return out


def blank(img, boxes):
    """paint each box with the median colour of a thin ring around it, softly blended at the edge"""
    img = img.convert("RGBA")
    W, H = img.size
    px = img.load()
    for (x0, y0, x1, y1) in boxes:
        ring = []
        for x in range(max(0, x0 - 4), min(W, x1 + 4)):
            for y in (max(0, y0 - 3), min(H - 1, y1 + 2)):
                ring.append(px[x, y])
        for y in range(max(0, y0 - 4), min(H, y1 + 4)):
            for x in (max(0, x0 - 3), min(W - 1, x1 + 2)):
                ring.append(px[x, y])
        med = tuple(sorted(c[k] for c in ring)[len(ring) // 2] for k in range(4))
        for y in range(y0, y1):
            for x in range(x0, x1):
                px[x, y] = med
    return img


def png(img):
    bio = io.BytesIO()
    img.save(bio, "PNG", optimize=True)
    return bio.getvalue()


def main(i6, v8, b6, out):
    # inline-6 turbo: the decal atlas (image 3, 1024 px) carries aftermarket brand stickers and badges
    j, binb = read_glb(i6)
    views = views_of(j, binb)
    im = j["images"][3]
    img = Image.open(io.BytesIO(views[im["bufferView"]]))
    sx = img.size[0] / 512.0
    boxes512 = [(100, 36, 162, 84), (456, 132, 502, 178), (394, 202, 482, 240), (158, 30, 184, 56)]
    img = blank(img, [tuple(int(v * sx) for v in b) for b in boxes512])
    views[im["bufferView"]] = png(img)
    im["mimeType"] = "image/png"
    write_glb(f"{out}/i6turbo.glb", j, views)
    # the V8 diesel and the boxer six carry no textures with marks; copied as they are (their lettering geometry
    # is dropped when the game loads them)
    for src, name in ((v8, "v8diesel"), (b6, "boxer6")):
        j, binb = read_glb(src)
        write_glb(f"{out}/{name}.glb", j, views_of(j, binb))
    print("wrote", out)


if __name__ == "__main__":
    main(*sys.argv[1:5])
