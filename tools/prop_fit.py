#!/usr/bin/env python3
"""Fit downloaded prop models (glb, CC BY / CC0) for the game: baked to world space, centred in x/z with the base at
y = 0, scaled to a real height (m), heavy meshes simplified to a triangle budget, textures shrunk (1024 px), and label
images that copy a real brand's trade dress painted over (blank).
usage: prop_fit.py <spec.json> <raw dir> <out dir>
spec: {"id": {"src": "x.glb", "height": 1.8, "budget": 40000, "blank_images": [33, 39], "yaw": 0}}"""
import io, json, os, struct, sys
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sf_cars import load, gather, mat_info

def simplify(P, N, UV, F, target):
    import fast_simplification
    if len(F) <= target: return P, N, UV, F
    # weld identical positions so the simplifier sees a connected surface; keep the first corner's uv / normal
    key, inv = np.unique(np.round(P, 5), axis=0, return_inverse=True)
    inv = inv.reshape(-1)
    first = np.full(len(key), -1); first[inv[::-1]] = np.arange(len(P))[::-1]
    Pw, Nw, Uw = P[first], N[first], UV[first]
    Fw = inv[F]
    Fw = Fw[(Fw[:, 0] != Fw[:, 1]) & (Fw[:, 1] != Fw[:, 2]) & (Fw[:, 0] != Fw[:, 2])]
    p2, f2, coll = fast_simplification.simplify(Pw.astype(np.float32), Fw.astype(np.int32), 1.0 - target / max(1, len(Fw)), return_collapses=True)
    # carry uv / normal from the nearest original vertex
    from scipy.spatial import cKDTree
    _, nn = cKDTree(Pw).query(p2)
    return p2.astype(np.float64), Nw[nn], Uw[nn], f2.astype(np.int64)

def process(src, dst, sp):
    j, b = load(src)
    prims = gather(j, b)
    allP = np.concatenate([p[2] for p in prims])
    if sp.get("yaw"):
        a = np.radians(sp["yaw"]); R = np.array([[np.cos(a), 0, np.sin(a)], [0, 1, 0], [-np.sin(a), 0, np.cos(a)]])
        for p in prims: p[2] = p[2] @ R.T; p[3] = p[3] @ R.T
        allP = np.concatenate([p[2] for p in prims])
    lo, hi = allP.min(0), allP.max(0)
    s = sp["height"] / (hi[1] - lo[1])
    c = np.array([(lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2])
    for p in prims: p[2] = (p[2] - c) * s
    total = sum(len(p[5]) for p in prims)
    budget = sp.get("budget", 60000)
    if total > budget:
        out = []
        for p in prims:
            t = max(12, int(len(p[5]) * budget / total))
            P, N, UV, F = simplify(p[2][p[5].reshape(-1)], p[3][p[5].reshape(-1)], p[4][p[5].reshape(-1)], np.arange(len(p[5]) * 3).reshape(-1, 3), t)
            out.append([p[0], p[1], P, N, UV, F])
        prims = out
    # output: one mesh per material
    mats = [mat_info(j, i) for i in range(len(j.get("materials", [])))]
    blank = set(sp.get("blank_images", []))
    rest = b
    blobs, views, accs, images, textures, tex_map = [], [], [], [], [], {}
    def view(data, target=None):
        off = sum(len(x) for x in blobs)
        blobs.append(data + b"\0" * ((-len(data)) % 4))
        v = {"buffer": 0, "byteOffset": off, "byteLength": len(data)}
        if target: v["target"] = target
        views.append(v); return len(views) - 1
    def addacc(arr, comp, typ, target=None, minmax=False):
        a = {"bufferView": view(arr.tobytes(), target), "componentType": comp, "count": int(arr.shape[0]), "type": typ}
        if minmax: a["min"] = arr.min(0).tolist(); a["max"] = arr.max(0).tolist()
        accs.append(a); return len(accs) - 1
    def texture(ti):
        if ti is None: return None
        if ti in tex_map: return tex_map[ti]
        srcI = j["textures"][ti].get("source")
        im = j["images"][srcI]
        v = j["bufferViews"][im["bufferView"]]
        data = b[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]
        img = Image.open(io.BytesIO(data))
        alpha = img.mode in ("RGBA", "LA", "P") and np.array(img.convert("RGBA"))[:, :, 3].min() < 250
        img = img.convert("RGBA" if alpha else "RGB")
        if srcI in blank:   # a label imitating a real brand: its plain background colour only
            a = np.array(img.convert("RGB")).reshape(-1, 3)
            col = tuple(int(x) for x in np.median(a, axis=0))
            img = Image.new("RGB", img.size, col); alpha = False
        if max(img.size) > 1024:
            r = 1024 / max(img.size); img = img.resize((max(4, int(img.size[0] * r)), max(4, int(img.size[1] * r))), Image.LANCZOS)
        o = io.BytesIO()
        if alpha: img.save(o, "PNG", optimize=True); mime = "image/png"
        else: img.save(o, "JPEG", quality=86, optimize=True); mime = "image/jpeg"
        images.append({"bufferView": view(o.getvalue()), "mimeType": mime})
        textures.append({"source": len(images) - 1, "sampler": 0})
        tex_map[ti] = len(textures) - 1
        return tex_map[ti]
    by_mat = {}
    for p in prims: by_mat.setdefault(p[1], []).append(p)
    meshes, nodes, out_mats = [], [], []
    for mi, plist in by_mat.items():
        P = np.concatenate([p[2][p[5].reshape(-1)] for p in plist]).astype("<f4")
        N = np.concatenate([p[3][p[5].reshape(-1)] for p in plist]).astype("<f4")
        UV = np.concatenate([p[4][p[5].reshape(-1)] for p in plist]).astype("<f4")
        m = mats[mi] if mi >= 0 else mat_info(j, -1)
        om = {"name": m["name"] or f"m{mi}", "pbrMetallicRoughness": {"baseColorFactor": list(m["color"]), "metallicFactor": float(m["metal"]), "roughnessFactor": float(m["rough"])},
              "doubleSided": bool(m["ds"])}
        if m["alpha"] != "OPAQUE": om["alphaMode"] = m["alpha"]
        t = texture(m["tex"])
        if t is not None: om["pbrMetallicRoughness"]["baseColorTexture"] = {"index": t}
        t = texture(m["mr"])
        if t is not None: om["pbrMetallicRoughness"]["metallicRoughnessTexture"] = {"index": t}
        t = texture(m["nrm"])
        if t is not None: om["normalTexture"] = {"index": t}
        out_mats.append(om)
        n = len(P)
        prim = {"attributes": {"POSITION": addacc(P, 5126, "VEC3", 34962, True), "NORMAL": addacc(N, 5126, "VEC3", 34962),
                               "TEXCOORD_0": addacc(UV, 5126, "VEC2", 34962)},
                "indices": addacc(np.arange(n, dtype="<u4"), 5125, "SCALAR", 34963), "material": len(out_mats) - 1}
        meshes.append({"name": om["name"], "primitives": [prim]}); nodes.append({"name": om["name"], "mesh": len(meshes) - 1})
    binb = b"".join(blobs)
    gl = {"asset": {"version": "2.0", "generator": "neon-legacy prop_fit", "copyright": sp.get("credit", "")}, "scene": 0,
          "scenes": [{"nodes": list(range(len(nodes)))}], "nodes": nodes, "meshes": meshes, "materials": out_mats,
          "samplers": [{"magFilter": 9729, "minFilter": 9987}], "textures": textures, "images": images,
          "accessors": accs, "bufferViews": views, "buffers": [{"byteLength": len(binb)}]}
    if not textures: del gl["textures"]; del gl["images"]
    js = json.dumps(gl, separators=(",", ":")).encode(); js += b" " * ((-len(js)) % 4)
    with open(dst, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(js) + len(binb)))
        f.write(struct.pack("<II", len(js), 0x4E4F534A)); f.write(js)
        f.write(struct.pack("<II", len(binb), 0x004E4942)); f.write(binb)
    allP = np.concatenate([p[2] for p in prims])
    return dict(tris=sum(len(p[5]) for p in prims), size=(allP.max(0) - allP.min(0)).round(2).tolist(), mb=round(os.path.getsize(dst) / 1e6, 2))

if __name__ == "__main__":
    spec = json.load(open(sys.argv[1])); raw, out = sys.argv[2], sys.argv[3]
    os.makedirs(out, exist_ok=True)
    for pid, sp in spec.items():
        print(pid, process(os.path.join(raw, sp["src"]), os.path.join(out, pid + ".glb"), sp))
