# Ara 3D Gen character .glb -> a hair-only .glb (the "Hair" primitives with the full skeleton, no clips), used by the
# game to swap a hero's haircut: the hair is skinned with the hero's own bones. Usage: hair_only.py in.glb out.glb [maxTex]
import io, json, struct, sys
from PIL import Image, ImageFilter

src, dst = sys.argv[1], sys.argv[2]
MAX = int(sys.argv[3]) if len(sys.argv) > 3 else 1024
f = open(src, "rb").read()
jl = struct.unpack("<I", f[12:16])[0]
J = json.loads(f[20:20 + jl])
bl = struct.unpack("<I", f[20 + jl:24 + jl])[0]
B = f[20 + jl + 8:20 + jl + 8 + bl]
HAIR = ("hair", "buzz cut", "hair spikes", "braids", "beard")   # the beard comes along: a cut is a whole look
hair = [i for i, m in enumerate(J["materials"]) if m.get("name", "").lower() in HAIR]
if not any(J["materials"][i].get("name", "").lower() != "beard" for i in hair):
    sys.exit("no hair material in " + src)
DENSE = any(J["materials"][i].get("name", "").lower() == "buzz cut" for i in hair)
if not hair:
    sys.exit("no hair material in " + src)
out = bytearray()
views, accs, imgs, texs, mats = [], [], [], [], []
vmap, amap, imap, tmap = {}, {}, {}, {}


def view(vi, data=None):
    if vi in vmap and data is None:
        return vmap[vi]
    nv = {}
    if data is None:
        v = J["bufferViews"][vi]
        o = v.get("byteOffset", 0)
        data = B[o:o + v["byteLength"]]
        nv = {k: v[k] for k in ("byteStride", "target") if k in v}
    while len(out) % 4:
        out.append(0)
    nv.update({"buffer": 0, "byteOffset": len(out), "byteLength": len(data)})
    out.extend(data)
    views.append(nv)
    vmap[vi] = len(views) - 1
    return vmap[vi]


def acc(ai):
    if ai not in amap:
        a = dict(J["accessors"][ai])
        a["bufferView"] = view(a["bufferView"])
        accs.append(a)
        amap[ai] = len(accs) - 1
    return amap[ai]


def image(ii):
    if ii not in imap:
        im = J["images"][ii]
        o = J["bufferViews"][im["bufferView"]]
        raw = B[o.get("byteOffset", 0):o.get("byteOffset", 0) + o["byteLength"]]
        pic = Image.open(io.BytesIO(raw))
        if max(pic.size) > MAX:
            s = MAX / max(pic.size)
            pic = pic.resize((max(1, int(pic.size[0] * s)), max(1, int(pic.size[1] * s))), Image.LANCZOS)
        if DENSE and pic.mode in ("RGBA", "LA"):
            # a stubble shell (buzz cut) is drawn alpha-tested in the game: thicken its sparse strands into a solid cover
            pic = pic.convert("RGBA")
            a = pic.getchannel("A").filter(ImageFilter.GaussianBlur(2)).point(lambda v: min(255, v * 4))
            pic.putalpha(a)
        buf = io.BytesIO()
        pic.save(buf, "PNG", optimize=True)
        nv = view(-(ii + 1), buf.getvalue())
        imgs.append({"bufferView": nv, "mimeType": "image/png"})
        imap[ii] = len(imgs) - 1
    return imap[ii]


def tex(ti):
    if ti not in tmap:
        t = J["textures"][ti]
        texs.append({"source": image(t["source"])})
        tmap[ti] = len(texs) - 1
    return tmap[ti]


def remat(m):
    m = json.loads(json.dumps(m))
    for holder, key in ((m.get("pbrMetallicRoughness", {}), "baseColorTexture"), (m.get("pbrMetallicRoughness", {}), "metallicRoughnessTexture"),
                        (m, "normalTexture"), (m, "occlusionTexture")):
        if key in holder:
            holder[key] = {"index": tex(holder[key]["index"])}
    m.pop("extensions", None)
    return m


mesh_node = next(i for i, n in enumerate(J["nodes"]) if "mesh" in n and "skin" in n)
mesh = J["meshes"][J["nodes"][mesh_node]["mesh"]]
prims = []
CT = {5120: ("b", 1), 5121: ("B", 1), 5122: ("h", 2), 5123: ("H", 2), 5125: ("I", 4), 5126: ("f", 4)}
NC = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def rows(ai):
    a = J["accessors"][ai]
    v = J["bufferViews"][a["bufferView"]]
    fmt, sz = CT[a["componentType"]]
    n = NC[a["type"]]
    st = v.get("byteStride", sz * n)
    o = v.get("byteOffset", 0) + a.get("byteOffset", 0)
    return [B[o + i * st:o + i * st + sz * n] for i in range(a["count"])], a


def packed(ai, keep):
    # only the vertices the hair uses, tightly packed, as a fresh accessor
    r, a = rows(ai)
    data = b"".join(r[i] for i in keep)
    nv = view(-1000 - len(views), data)
    na = {k: a[k] for k in ("componentType", "type", "normalized") if k in a}
    na.update({"bufferView": nv, "count": len(keep)})
    if a["type"] != "VEC4" and "min" in a and NC[a["type"]] == 3 and a["componentType"] == 5126:
        xs = [struct.unpack("<3f", r[i]) for i in keep]
        na["min"] = [min(x[k] for x in xs) for k in range(3)]
        na["max"] = [max(x[k] for x in xs) for k in range(3)]
    accs.append(na)
    return len(accs) - 1


for p in mesh["primitives"]:
    if p.get("material") not in hair:
        continue
    ir, ia = rows(p["indices"])
    fmt = CT[ia["componentType"]][0]
    idx = [struct.unpack("<" + fmt, x)[0] for x in ir]
    keep = sorted(set(idx))
    remap = {v: i for i, v in enumerate(keep)}
    q = {"attributes": {k: packed(v, keep) for k, v in p["attributes"].items() if k in ("POSITION", "NORMAL", "TEXCOORD_0", "JOINTS_0", "WEIGHTS_0", "TANGENT")}}
    nv = view(-2000 - len(views), struct.pack("<%dI" % len(idx), *[remap[i] for i in idx]))
    accs.append({"bufferView": nv, "componentType": 5125, "count": len(idx), "type": "SCALAR"})
    q["indices"] = len(accs) - 1
    mats.append(remat(J["materials"][p["material"]]))
    mats[-1]["name"] = "Beard" if J["materials"][p["material"]].get("name", "").lower() == "beard" else "Hair"
    q["material"] = len(mats) - 1
    prims.append(q)
skin = dict(J["skins"][J["nodes"][mesh_node]["skin"]])
skin["inverseBindMatrices"] = acc(skin["inverseBindMatrices"])
nodes = json.loads(json.dumps(J["nodes"]))
for i, n in enumerate(nodes):
    n.pop("mesh", None)
    n.pop("skin", None)
    if i == mesh_node:
        n["mesh"], n["skin"] = 0, 0
G = {"asset": J["asset"], "scene": 0, "scenes": J["scenes"], "nodes": nodes, "meshes": [{"name": "hair", "primitives": prims}],
     "skins": [skin], "materials": mats, "textures": texs, "images": imgs, "samplers": [{}], "accessors": accs,
     "bufferViews": views, "buffers": [{"byteLength": 0}]}
for t in texs:
    t["sampler"] = 0
while len(out) % 4:
    out.append(0)
G["buffers"][0]["byteLength"] = len(out)
js = json.dumps(G, separators=(",", ":")).encode()
while len(js) % 4:
    js += b" "
with open(dst, "wb") as o:
    o.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(out)))
    o.write(struct.pack("<II", len(js), 0x4E4F534A))
    o.write(js)
    o.write(struct.pack("<II", len(out), 0x004E4942))
    o.write(out)
print(dst, len(prims), "hair primitives,", len(out) // 1024, "KB")
