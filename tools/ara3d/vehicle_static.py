# Ara 3D Gen vehicle props (skinned .glb) -> static .glb for the game's prop loader, split into moving parts.
# Every triangle goes to the part of its vertices' strongest joint, grouped by the rules below (rotor, tail rotor,
# turret ...); everything else is "body". A sidecar .json gives each part's pivot (the joint's bind position) so
# the game can spin rotors or turn the turret. Usage: vehicle_static.py in.glb out.glb kind
import json, struct, sys

src, dst, kind = sys.argv[1], sys.argv[2], sys.argv[3]
GROUPS = {
    "helicopter": [("rotor", ["Main_rotor", "Main_blade"]), ("tail", ["Tail_rotor", "Tail_blade"])],
    "tank": [("turret", ["Turret", "Tank_gun", "Tank_hatch", "Muzzle_flash"])],
    "jet": [],
    "pickup": [],
    "suv": [],
}[kind]
SKIP_MATS = {"muzzle flash", "jet exhaust glow"}

f = open(src, "rb").read()
jl = struct.unpack("<I", f[12:16])[0]
J = json.loads(f[20:20 + jl])
boff = 20 + jl + 8
bl = struct.unpack("<I", f[20 + jl:24 + jl])[0]
B = bytearray(f[boff:boff + bl])

CT = {5120: ("b", 1), 5121: ("B", 1), 5122: ("h", 2), 5123: ("H", 2), 5125: ("I", 4), 5126: ("f", 4)}
NC = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def read(ai):
    a = J["accessors"][ai]
    v = J["bufferViews"][a["bufferView"]]
    fmt, sz = CT[a["componentType"]]
    n = NC[a["type"]]
    stride = v.get("byteStride", sz * n)
    base = v.get("byteOffset", 0) + a.get("byteOffset", 0)
    out = []
    for i in range(a["count"]):
        o = base + i * stride
        vals = struct.unpack_from("<%d%s" % (n, fmt), B, o)
        if a.get("normalized") and fmt in "BH":
            vals = tuple(x / (255.0 if fmt == "B" else 65535.0) for x in vals)
        out.append(vals)
    return out


skin = J["skins"][0]
jnames = [J["nodes"][j].get("name", "") for j in skin["joints"]]
ibm = read(skin["inverseBindMatrices"])


def group_of(jn):
    for g, keys in GROUPS:
        if any(k in jn for k in keys):
            return g
    return "body"


def inv_affine(m):
    # column-major 4x4 -> pivot = translation of the inverse of the inverse bind matrix
    a = [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    R = [[a[r][c] for c in range(3)] for r in range(3)]
    t = [a[r][3] for r in range(3)]
    # inverse of rotation-scale part (general 3x3)
    det = (R[0][0] * (R[1][1] * R[2][2] - R[1][2] * R[2][1]) - R[0][1] * (R[1][0] * R[2][2] - R[1][2] * R[2][0])
           + R[0][2] * (R[1][0] * R[2][1] - R[1][1] * R[2][0]))
    inv = [[(R[(c + 1) % 3][(r + 1) % 3] * R[(c + 2) % 3][(r + 2) % 3] - R[(c + 1) % 3][(r + 2) % 3] * R[(c + 2) % 3][(r + 1) % 3]) / det
            for c in range(3)] for r in range(3)]
    return [-(inv[r][0] * t[0] + inv[r][1] * t[1] + inv[r][2] * t[2]) for r in range(3)]


pivots = {}
for gi, (g, keys) in enumerate(GROUPS):
    for ji, jn in enumerate(jnames):
        if any(k in jn for k in keys[:1]):
            pivots[g] = inv_affine(ibm[ji])
            break

mesh = J["meshes"][0]
new_meshes, new_nodes = [], []
parts = {}
extra = bytearray()
for p in mesh["primitives"]:
    mat = J["materials"][p["material"]].get("name", "").lower() if "material" in p else ""
    if mat in SKIP_MATS:
        continue
    idx = [i[0] for i in read(p["indices"])]
    js = read(p["attributes"]["JOINTS_0"])
    ws = read(p["attributes"]["WEIGHTS_0"])
    dom = [js[v][max(range(4), key=lambda k: ws[v][k])] for v in range(len(js))]
    buckets = {}
    for t in range(0, len(idx), 3):
        a, b, c = idx[t:t + 3]
        g = group_of(jnames[int(dom[a])])
        buckets.setdefault(g, []).extend((a, b, c))
    for g, tri in buckets.items():
        off = len(B) + len(extra)
        while off % 4:
            extra.append(0)
            off += 1
        start = len(B) + len(extra)
        extra += struct.pack("<%dI" % len(tri), *tri)
        J["bufferViews"].append({"buffer": 0, "byteOffset": start, "byteLength": 4 * len(tri), "target": 34963})
        J["accessors"].append({"bufferView": len(J["bufferViews"]) - 1, "componentType": 5125, "count": len(tri), "type": "SCALAR"})
        attrs = {k: v for k, v in p["attributes"].items() if k in ("POSITION", "NORMAL", "TEXCOORD_0")}
        prim = {"attributes": attrs, "indices": len(J["accessors"]) - 1}
        if "material" in p:
            prim["material"] = p["material"]
        parts.setdefault(g, []).append(prim)

B += extra
for g, prims in parts.items():
    new_meshes.append({"name": g, "primitives": prims})
    new_nodes.append({"name": g, "mesh": len(new_meshes) - 1})
J["meshes"] = new_meshes
J["nodes"] = new_nodes
J["scenes"] = [{"nodes": list(range(len(new_nodes)))}]
J["scene"] = 0
for k in ("skins", "animations"):
    J.pop(k, None)
J["buffers"] = [{"byteLength": len(B)}]
js_ = json.dumps(J, separators=(",", ":")).encode()
while len(js_) % 4:
    js_ += b" "
while len(B) % 4:
    B.append(0)
with open(dst, "wb") as o:
    o.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js_) + 8 + len(B)))
    o.write(struct.pack("<II", len(js_), 0x4E4F534A))
    o.write(js_)
    o.write(struct.pack("<II", len(B), 0x004E4942))
    o.write(B)
json.dump({"kind": kind, "parts": sorted(parts), "pivots": pivots}, open(dst[:-4] + ".json", "w"), indent=1)
print(dst, {g: sum(len(J["accessors"][pr["indices"]]["count"].__str__()) * 0 + J["accessors"][pr["indices"]]["count"] // 3 for pr in prims) for g, prims in parts.items()}, pivots)
