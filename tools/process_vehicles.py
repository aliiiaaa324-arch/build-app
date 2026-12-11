#!/usr/bin/env python3
"""Prepare the CC0 vehicle models (mint.gg free 3D models, CC0 1.0) for the web game.

- scales each model to its real-world length, puts the ground at y = 0 and the front toward +z;
- splits separate wheel islands into their own nodes with the pivot at the wheel centre (so they can spin and steer);
- re-encodes the embedded textures smaller for iPhone (base colour 1024, metal/rough and normal 512).

usage: process_vehicles.py <in dir> <out dir>
"""
import io, json, os, struct, sys
import numpy as np
from PIL import Image

# id: (source, real length in m, front is -z in the source, kind)
VEHICLES = {
    "sedan_silver": ("silver-sedan-car", 4.85, False, "car"),
    "sedan_black": ("black-sedan-car", 4.85, False, "car"),
    "sedan_blue": ("blue-sedan-car", 4.8, False, "car"),
    "sedan_red": ("red-sedan-car", 4.8, False, "car"),
    "sedan_90s": ("1990s-family-sedan", 4.75, False, "car"),
    "taxi": ("yellow-taxi-cab", 4.95, False, "car"),
    "police": ("black-and-white-police-car", 5.0, False, "car"),
    "police_suv": ("police-suv", 5.05, False, "car"),
    "police_bike": ("police-motorcycle", 2.25, False, "bike"),
    "police_heli": ("police-helicopter", 12.5, False, "heli"),
    "sports_red": ("red-sports-car", 4.5, False, "car"),
    "sports_white": ("white-sports-car", 4.5, False, "car"),
    "supercar": ("widebody-supercar", 4.6, False, "car"),
    "muscle": ("modern-muscle-car", 4.8, False, "car"),
    "suv_black": ("black-suv", 5.0, False, "car"),
    "suv_white": ("white-suv", 5.0, False, "car"),
    "crossover": ("silver-crossover-suv", 4.6, False, "car"),
    "hatchback": ("blue-hatchback-car", 4.1, False, "car"),
    "minivan": ("blue-minivan", 5.0, False, "car"),
    "sportbike": ("red-sport-bike-motorcycle", 2.05, False, "bike"),
    "cruiser": ("black-cruiser-motorcycle", 2.4, False, "bike"),
    "pickup": ("blue-pickup-truck", 5.7, False, "car"),
    "boxtruck": ("white-box-truck", 7.4, False, "truck"),
    "semi": ("semi-truck-tractor", 6.6, False, "truck"),
    "bus": ("city-transit-bus", 12.0, False, "bus"),
    "van": ("white-delivery-van", 5.9, False, "car"),
    "ambulance": ("white-ambulance", 6.6, False, "truck"),
    "firetruck": ("red-fire-truck", 9.8, False, "truck"),
    "speedboat": ("red-speedboat", 7.2, False, "boat"),
    "jetski": ("jet-ski", 3.2, False, "boat"),
    "airliner": ("white-passenger-airplane", 38.0, False, "plane"),
    "offroad_lifted": ("lifted-suv", 4.9, False, "car"),
    "offroad_baja": ("baja-trophy-truck", 5.6, False, "car"),
    "offroad_rally": ("rally-raid-suv", 4.9, False, "car"),
    "offroad_pickup": ("lifted-pickup-truck", 5.8, False, "car"),
    "atv": ("red-atv-quad-bike", 2.1, False, "bike4"),
    "dirtbike": ("green-motocross-bike", 2.15, False, "bike"),
    "sedan_navy": ("navy-blue-sedan-car", 4.85, False, "car"),
    "sedan_gold": ("gold-sedan-car", 4.85, False, "car"),
    "taxi_white": ("white-taxi-sedan", 4.85, False, "car"),
    "fastback": ("four-door-fastback-sedan", 4.95, False, "car"),
    "rally_sedan": ("rally-sedan", 4.6, False, "car"),
    "drift_sedan": ("drift-sedan", 4.6, False, "car"),
    "sports_blue": ("blue-sports-car", 4.5, False, "car"),
    "sports_yellow": ("yellow-sports-car", 4.5, False, "car"),
    "sports_orange": ("orange-sports-car", 4.5, False, "car"),
    "sports_gray": ("gray-sports-car", 4.5, False, "car"),
    "sports_green": ("green-sports-car", 4.5, False, "car"),
    "hypercar": ("electric-hypercar", 4.7, False, "car"),
    "gt_coupe": ("grand-tourer-coupe", 4.8, False, "car"),
    "lux_coupe": ("luxury-coupe", 4.9, False, "car"),
    "boat_fishing": ("center-console-fishing-boat", 7.5, False, "boat"),
    "yacht": ("luxury-motor-yacht", 22.0, False, "boat"),
    "police_boat": ("police-patrol-boat", 9.0, False, "boat"),
    "pontoon": ("pontoon-party-boat", 7.5, False, "boat"),
    "powerboat": ("offshore-racing-powerboat", 11.0, False, "boat"),
    "rib": ("rigid-inflatable-boat", 6.0, False, "boat"),
    "water_taxi": ("water-taxi-boat", 9.0, False, "boat"),
    "kaprees": ("1980s-boxy-sedan", 5.4, False, "car"),
    "kaprees_90": ("1990s-luxury-sedan", 5.45, False, "car"),
    "landcruiser_white": ("white-luxury-suv", 4.98, False, "car"),
    "landcruiser_gold": ("champagne-gold-suv", 4.98, False, "car"),
    "lux_suv": ("silver-luxury-suv", 4.95, False, "car"),
    "lux_sedan": ("champagne-luxury-sedan", 5.1, False, "car"),
    "lux_sedan_navy": ("navy-blue-luxury-sedan", 5.1, False, "car"),
    "lux_sedan_brown": ("brown-luxury-sedan", 5.1, False, "car"),
}


def load(p):
    b = open(p, "rb").read()
    jl = struct.unpack("<I", b[12:16])[0]
    j = json.loads(b[20:20 + jl])
    return j, b[20 + jl + 8:]


def acc(j, bin_, i):
    a = j["accessors"][i]; v = j["bufferViews"][a["bufferView"]]
    n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
    dt = np.dtype({5126: "<f4", 5125: "<u4", 5123: "<u2", 5121: "u1"}[a["componentType"]])
    o = v.get("byteOffset", 0) + a.get("byteOffset", 0)
    st = v.get("byteStride") or n * dt.itemsize
    raw = np.frombuffer(bin_, dtype="u1", count=st * (a["count"] - 1) + n * dt.itemsize, offset=o)
    out = np.lib.stride_tricks.as_strided(raw, shape=(a["count"], n * dt.itemsize), strides=(st, 1))
    return np.frombuffer(out.copy().tobytes(), dtype=dt).reshape(a["count"], n)


def islands(F, nv):
    par = np.arange(nv)

    def find(x):
        r = x
        while par[r] != r:
            r = par[r]
        while par[x] != r:
            par[x], x = r, par[x]
        return r
    for a, b, c in F:
        ra = find(a); par[find(b)] = ra; par[find(c)] = ra
    return np.array([find(i) for i in range(nv)])


def image_bytes(j, bin_, idx, size, quality=82):
    im = j["images"][idx]; v = j["bufferViews"][im["bufferView"]]
    data = bin_[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]
    img = Image.open(io.BytesIO(data)).convert("RGB")
    if max(img.size) > size:
        img = img.resize((size, size), Image.LANCZOS)
    o = io.BytesIO(); img.save(o, "JPEG", quality=quality, optimize=True)
    return o.getvalue()


def process(src, dst, length, flip, kind):
    j, b = load(src)
    prim = j["meshes"][0]["primitives"][0]
    P = acc(j, b, prim["attributes"]["POSITION"]).astype(np.float64)
    N = acc(j, b, prim["attributes"]["NORMAL"]).astype(np.float64)
    UV = acc(j, b, prim["attributes"]["TEXCOORD_0"]).astype(np.float32)
    F = acc(j, b, prim["indices"]).reshape(-1, 3).astype(np.int64)
    # orientation: longest axis -> z, front -> +z, ground at 0, centred
    ext = P.max(0) - P.min(0)
    if ext[0] > ext[2] and kind not in ("plane", "heli"):
        P = P[:, [2, 1, 0]] * [1, 1, -1]; N = N[:, [2, 1, 0]] * [1, 1, -1]
    if flip:
        P[:, [0, 2]] *= -1; N[:, [0, 2]] *= -1
    s = length / (P[:, 2].max() - P[:, 2].min())
    P *= s
    c = (P.max(0) + P.min(0)) / 2
    P -= [c[0], P[:, 1].min(), c[2]]
    # wheel islands (cars / trucks with separate wheels)
    q = np.round(P / 1e-4).astype(np.int64)
    _, inv = np.unique(q, axis=0, return_inverse=True); inv = inv.reshape(-1)
    lab = islands(inv[F], inv.max() + 1)[inv]          # per vertex
    flab = lab[F[:, 0]]
    groups = {}
    ids, counts = np.unique(flab, return_counts=True)
    order = ids[np.argsort(-counts)]
    body_id = order[0]
    wheels = []
    H = P[:, 1].max()
    for l in order[1:]:
        vm = lab == l
        pts = P[vm]
        mn, mx = pts.min(0), pts.max(0)
        d = mx - mn
        # a wheel: touches the ground, roughly round in side view, small
        if (flab == l).sum() > 300 and mn[1] < 0.05 * H + 0.02 and abs(d[1] - d[2]) < 0.25 * max(d[1], d[2]) and d[1] < 0.6 * H:
            wheels.append(l)
    names = []
    if len(wheels) in (2, 4, 6):
        wheels.sort(key=lambda l: (-P[lab == l][:, 2].mean(), P[lab == l][:, 0].mean()))
    else:
        wheels = []
    parts = [("body", np.isin(flab, [l for l in order if l not in wheels]), None)]
    wheel_info = []
    for k, l in enumerate(wheels):
        pts = P[lab == l]
        ctr = (pts.min(0) + pts.max(0)) / 2
        front = ctr[2] > 0
        left = ctr[0] > 0     # +x is the car's left when it faces +z
        nm = "wheel_" + ("F" if front else "R") + ("L" if left else "R") + (str(k) if len(wheels) > 4 else "")
        parts.append((nm, flab == l, ctr))
        wheel_info.append({"name": nm, "center": ctr.round(4).tolist(), "radius": float(round((pts.max(0) - pts.min(0))[1] / 2, 4))})

    blobs, views, accs = [], [], []

    def view(data, target=None):
        off = sum(len(x) for x in blobs)
        blobs.append(data + b"\0" * ((-len(data)) % 4))
        v = {"buffer": 0, "byteOffset": off, "byteLength": len(data)}
        if target:
            v["target"] = target
        views.append(v); return len(views) - 1

    def addacc(arr, comp, typ, target=None, minmax=False):
        a = {"bufferView": view(arr.tobytes(), target), "componentType": comp, "count": int(arr.shape[0]), "type": typ}
        if minmax:
            a["min"] = arr.min(0).tolist(); a["max"] = arr.max(0).tolist()
        accs.append(a); return len(accs) - 1

    imgs = []
    for i, size in ((0, 1024), (1, 512), (2, 512)):
        imgs.append({"bufferView": view(image_bytes(j, b, i, size)), "mimeType": "image/jpeg"})
    meshes, nodes = [], []
    for nm, fsel, ctr in parts:
        Fp = F[fsel]
        used = np.unique(Fp)
        remap = np.full(len(P), -1); remap[used] = np.arange(len(used))
        Pp = P[used] - (ctr if ctr is not None else 0)
        prim = {"attributes": {"POSITION": addacc(Pp.astype("<f4"), 5126, "VEC3", 34962, True),
                               "NORMAL": addacc(N[used].astype("<f4"), 5126, "VEC3", 34962),
                               "TEXCOORD_0": addacc(UV[used].astype("<f4"), 5126, "VEC2", 34962)},
                "indices": addacc(remap[Fp].reshape(-1).astype("<u2" if len(used) < 65536 else "<u4"),
                                  5123 if len(used) < 65536 else 5125, "SCALAR", 34963),
                "material": 0}
        meshes.append({"name": nm, "primitives": [prim]})
        nd = {"name": nm, "mesh": len(meshes) - 1}
        if ctr is not None:
            nd["translation"] = [float(x) for x in ctr]
        nodes.append(nd)
    ext = (P.max(0) - P.min(0)).round(3).tolist()
    nodes.append({"name": "vehicle", "children": list(range(len(nodes))),
                  "extras": {"wheels": wheel_info, "size": ext, "kind": kind}})
    gl = {"asset": {"version": "2.0", "generator": "neon-legacy process_vehicles (source: mint.gg, CC0 1.0)"},
          "scene": 0, "scenes": [{"nodes": [len(nodes) - 1]}], "nodes": nodes, "meshes": meshes,
          "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicRoughnessTexture": {"index": 1},
                                                  "metallicFactor": 1, "roughnessFactor": 1},
                         "normalTexture": {"index": 2}}],
          "textures": [{"source": 0, "sampler": 0}, {"source": 1, "sampler": 0}, {"source": 2, "sampler": 0}],
          "samplers": [{"magFilter": 9729, "minFilter": 9987}], "images": imgs,
          "accessors": accs, "bufferViews": views, "buffers": [{"byteLength": sum(len(x) for x in blobs)}]}
    js = json.dumps(gl, separators=(",", ":")).encode(); js += b" " * ((-len(js)) % 4)
    binb = b"".join(blobs)
    with open(dst, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(js) + len(binb)))
        f.write(struct.pack("<II", len(js), 0x4E4F534A)); f.write(js)
        f.write(struct.pack("<II", len(binb), 0x004E4942)); f.write(binb)
    return ext, len(wheel_info), os.path.getsize(dst)


if __name__ == "__main__":
    src, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    manifest = {}
    for vid, (name, L, flip, kind) in VEHICLES.items():
        p = os.path.join(src, name + ".glb")
        if not os.path.exists(p):
            print("missing", name); continue
        ext, nw, size = process(p, os.path.join(out, vid + ".glb"), L, flip, kind)
        manifest[vid] = {"source": "https://mint.gg/free-3d-models/" + name, "license": "CC0-1.0", "kind": kind,
                         "size": ext, "wheels": nw}
        print("%-14s %-6s %s wheels=%d %.2f MB" % (vid, kind, ext, nw, size / 1e6))
    json.dump(manifest, open(os.path.join(out, "manifest.json"), "w"), indent=1)
