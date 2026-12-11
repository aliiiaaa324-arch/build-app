# download a Poly Haven model (gltf, 1k) and pack it into a single GLB with embedded JPEG textures
import json, struct, sys, os, urllib.request, io
from PIL import Image
name, outdir, work = sys.argv[1], sys.argv[2], sys.argv[3]
os.makedirs(work, exist_ok=True)
def get(u):
    with urllib.request.urlopen(urllib.request.Request(u, headers={"User-Agent": "neon-legacy-asset-fetch"}), timeout=60) as r: return r.read()
files = json.loads(get(f"https://api.polyhaven.com/files/{name}"))
g = files["gltf"]["1k"]["gltf"]
J = json.loads(get(g["url"]))
inc = {k: get(v["url"]) for k, v in g.get("include", {}).items()}
bin_parts, views = [], []
def add(data, align=4):
    off = sum(len(b) for b in bin_parts)
    pad = (-off) % align
    if pad: bin_parts.append(b"\0" * pad); off += pad
    bin_parts.append(data); return off
# buffers -> one
assert len(J["buffers"]) == 1
bdata = inc[J["buffers"][0]["uri"]]
base = add(bdata)
for v in J["bufferViews"]: v["byteOffset"] = v.get("byteOffset", 0) + base; v["buffer"] = 0
for im in J.get("images", []):
    raw = inc[im.pop("uri")]
    img = Image.open(io.BytesIO(raw)); img.load()
    # normal/roughness maps stay linear; just re-encode as jpg (png alpha dropped where not needed)
    has_a = img.mode in ("RGBA", "LA") and img.getextrema()[-1][0] < 250
    buf = io.BytesIO()
    if has_a: img.save(buf, "PNG"); mt = "image/png"
    else: img.convert("RGB").save(buf, "JPEG", quality=88); mt = "image/jpeg"
    off = add(buf.getvalue())
    J["bufferViews"].append({"buffer": 0, "byteOffset": off, "byteLength": len(buf.getvalue())})
    im["bufferView"] = len(J["bufferViews"]) - 1; im["mimeType"] = mt
blob = b"".join(bin_parts); blob += b"\0" * ((-len(blob)) % 4)
J["buffers"] = [{"byteLength": len(blob)}]
js = json.dumps(J, separators=(",", ":")).encode(); js += b" " * ((-len(js)) % 4)
out = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(blob)) + struct.pack("<II", len(js), 0x4E4F534A) + js + struct.pack("<II", len(blob), 0x004E4942) + blob
open(os.path.join(outdir, name + ".glb"), "wb").write(out)
print(name, len(out) // 1024, "KB")
