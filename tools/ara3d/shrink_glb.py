# shrink a .glb for mobile: every embedded image is resized to at most MAX px and re-encoded (JPEG when opaque)
import io, json, struct, sys
from PIL import Image
src, dst, MAX = sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 1024
f = open(src, "rb").read()
jl = struct.unpack("<I", f[12:16])[0]
J = json.loads(f[20:20 + jl])
boff = 20 + jl + 8
bl = struct.unpack("<I", f[20 + jl:24 + jl])[0]
B = f[boff:boff + bl]
views = J["bufferViews"]
data = [B[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]] for v in views]
# bake the "Skin details" overlay (make-up, freckles: an alpha-blended layer in the skin's UV space) into the skin colour
# map, since the game draws opaque skin only
def mat_img(name):
    for m in J.get("materials", []):
        if m.get("name", "").lower() == name:
            t = m.get("pbrMetallicRoughness", {}).get("baseColorTexture")
            if t is not None: return J["images"][J["textures"][t["index"]]["source"]].get("bufferView")
    return None
sk, dt = mat_img("skin"), mat_img("skin details")
if sk is not None and dt is not None:
    base = Image.open(io.BytesIO(data[sk])).convert("RGBA")
    over = Image.open(io.BytesIO(data[dt])).convert("RGBA").resize(base.size, Image.LANCZOS)
    comp = Image.alpha_composite(base, over).convert("RGB")
    buf = io.BytesIO(); comp.save(buf, "PNG"); data[sk] = buf.getvalue()
    for im in J["images"]:
        if im.get("bufferView") == sk: im["mimeType"] = "image/png"
    # the overlay is now in the skin: keep a 1-pixel transparent stand-in (the material is not drawn)
    buf = io.BytesIO(); Image.new("RGBA", (1, 1), (0, 0, 0, 0)).save(buf, "PNG"); data[dt] = buf.getvalue()
    for im in J["images"]:
        if im.get("bufferView") == dt: im["mimeType"] = "image/png"
for im in J.get("images", []):
    if "bufferView" not in im: continue
    bv = im["bufferView"]
    if bv == dt and sk is not None: continue
    orig = im.get("mimeType")
    img = Image.open(io.BytesIO(data[bv]))
    img.load()
    if img.mode == "P" or (img.mode not in ("RGB", "RGBA", "L", "LA") ): img = img.convert("RGBA")
    w, h = img.size
    s = min(1.0, MAX / max(w, h))
    if s < 1.0: img = img.resize((max(1, int(w * s)), max(1, int(h * s))), Image.LANCZOS)
    has_alpha = img.mode in ("RGBA", "LA") and img.getchannel("A").getextrema()[0] < 250
    out = io.BytesIO()
    if has_alpha:
        img.save(out, "PNG", optimize=True); im["mimeType"] = "image/png"
    else:
        img.convert("RGB").save(out, "JPEG", quality=85); im["mimeType"] = "image/jpeg"
    if len(out.getvalue()) < len(data[bv]) or s < 1.0: data[bv] = out.getvalue()
    else: im["mimeType"] = orig
nb = bytearray()
for i, v in enumerate(views):
    while len(nb) % 4: nb.append(0)
    v["byteOffset"] = len(nb); v["byteLength"] = len(data[i]); nb += data[i]
while len(nb) % 4: nb.append(0)
J["buffers"][0]["byteLength"] = len(nb)
js = json.dumps(J, separators=(",", ":")).encode()
while len(js) % 4: js += b" "
total = 12 + 8 + len(js) + 8 + len(nb)
with open(dst, "wb") as o:
    o.write(struct.pack("<III", 0x46546C67, 2, total))
    o.write(struct.pack("<II", len(js), 0x4E4F534A)); o.write(js)
    o.write(struct.pack("<II", len(nb), 0x004E4942)); o.write(nb)
