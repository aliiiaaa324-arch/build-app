#!/usr/bin/env python3
"""Export the engine's human meshes (cpp/assets/humans/*.bin, MakeHuman CC0 based) to glTF binaries for the web game.

For each character the per-person shape morphs (body build, ethnicity, age, jaw, cheekbones, nose, brow) are baked
into the vertices, the skeleton is posed into a relaxed bind pose (arms hanging, legs straight) with linear-blend
skinning, the mesh is scaled to the character's height and turned to face +z (three.js convention: +y up, the
character's left on +x). Facial expression shapes (blinks, smile, brow raise, frown, open mouth) are kept as
sparse morph targets so the files stay small.

usage: export_web_humans.py <humans dir> <out dir>
"""
import json, os, struct, sys
import numpy as np


def load(path):
    d = open(path, "rb").read()
    assert d[:4] == b"NLHM"
    hl = struct.unpack("<I", d[4:8])[0]
    h = json.loads(d[8:8 + hl])
    n = h["vertexCount"]
    off = 8 + hl

    def take(cnt, dt, shape):
        nonlocal off
        a = np.frombuffer(d, dtype=dt, count=int(np.prod(shape)), offset=off).reshape(shape).copy()
        off += a.nbytes
        return a
    P = take(0, "<f4", (n, 3)); N = take(0, "<f4", (n, 3)); UV = take(0, "<f4", (n, 2)); C = take(0, "<f4", (n, 4))
    BI = take(0, "<u2", (n, 4)); BW = take(0, "<f4", (n, 4))
    secs = {}
    for name, cnt in zip(h["sections"], h["sectionCounts"]):
        secs[name] = take(0, "<u4", (cnt,))
    morphs = {}
    for name in h.get("morphs", []):
        morphs[name] = (take(0, "<f4", (n, 3)), take(0, "<f4", (n, 3)))
    return h, P, N, UV, C, BI, BW, secs, morphs


def align(a, b):
    """rotation matrix taking direction a onto direction b (shortest arc)"""
    a = a / np.linalg.norm(a); b = b / np.linalg.norm(b)
    v = np.cross(a, b); c = float(np.dot(a, b))
    if c > 0.999999:
        return np.eye(3)
    vx = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + vx + vx @ vx * (1.0 / (1.0 + c))


def about(p, R):
    M = np.eye(4); M[:3, :3] = R; M[:3, 3] = p - R @ p
    return M


def pt(M, p):
    return M[:3, :3] @ p + M[:3, 3]


def bind_pose(h):
    """pivots in the bind pose and the rest transforms that move the source mesh into it (as the C++ engine)"""
    bones, J = h["bones"], {k: np.array(v, float) for k, v in h["joints"].items()}
    j = lambda k: J.get(k, np.zeros(3))
    piv = {b: np.zeros(3) for b in bones}
    rest = {b: np.eye(4) for b in bones}
    piv.update(hips=j("pelvis"), spine=j("spine4"), chest=j("spine2"), neck=j("neck"), head=j("head"),
               jaw=j("head") + np.array([0.006, -0.012, 0]), breastL=j("breastL"), breastR=j("breastR"),
               pony1=j("pony1"), pony2=j("pony2"), pony3=j("pony3"), eyeL=j("eyeL"), eyeR=j("eyeR"))
    for s, sg in (("L", -1.0), ("R", 1.0)):
        sh, el, hand, fing = j("shoulder" + s), j("elbow" + s), j("hand" + s), j("fingers" + s)
        down = np.array([0.0, -1.0, 0.12 * sg])
        mArm = about(sh, align(el - sh, down))
        el2, hand2 = pt(mArm, el), pt(mArm, hand)
        mFore = about(el2, align(hand2 - el2, down)) @ mArm
        piv["clav" + s] = j("clavicle" + s); piv["arm" + s] = sh; piv["forearm" + s] = el2
        piv["hand" + s] = pt(mFore, hand); piv["fingers" + s] = pt(mFore, fing)
        rest["arm" + s] = mArm; rest["forearm" + s] = mFore; rest["hand" + s] = mFore; rest["fingers" + s] = mFore
        hp, kn, an, toe = j("hip" + s), j("knee" + s), j("ankle" + s), j("toe" + s)
        mLeg = about(hp, align(kn - hp, np.array([0.0, -1.0, 0.025 * sg])))
        kn2, an2 = pt(mLeg, kn), pt(mLeg, an)
        mShin = about(kn2, align(an2 - kn2, np.array([0.0, -1.0, 0.0]))) @ mLeg
        piv["thigh" + s] = hp; piv["shin" + s] = kn2; piv["foot" + s] = pt(mShin, an); piv["toe" + s] = pt(mShin, toe)
        rest["thigh" + s] = mLeg; rest["shin" + s] = mShin; rest["foot" + s] = mShin; rest["toe" + s] = mShin
    return piv, rest


EXPR = ["blinkL", "blinkR", "smile", "browUp", "frown", "mouthOpen"]
# body-shape targets kept live on the playable characters: weight gain / loss and muscle change during play
BODY = ["heavy", "thin", "muscle"]


def export(src, dst, weights, height, expr=EXPR):
    h, P, N, UV, C, BI, BW, secs, morphs = load(src)
    for k, w in weights.items():
        if k in morphs and w:
            P += morphs[k][0] * w
            N += morphs[k][1] * w
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-8)
    bones = h["bones"]
    piv, rest = bind_pose(h)
    Ms = np.stack([rest[b] for b in bones])                # (B,4,4)
    # linear blend skinning into the bind pose
    W = BW / np.maximum(BW.sum(1, keepdims=True), 1e-8)
    Mv = np.einsum("vk,vkij->vij", W, Ms[BI.astype(int)])  # (n,4,4)
    P = np.einsum("vij,vj->vi", Mv[:, :3, :3], P) + Mv[:, :3, 3]
    N = np.einsum("vij,vj->vi", Mv[:, :3, :3], N)
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-8)
    ex = []
    for k in expr:
        if k not in morphs:
            continue
        dp = np.einsum("vij,vj->vi", Mv[:, :3, :3], morphs[k][0])
        dn = np.einsum("vij,vj->vi", Mv[:, :3, :3], morphs[k][1])
        ex.append((k, dp, dn))
    # height and orientation: source faces +x, three.js characters face +z (x' = -z, z' = x)
    def conv(a, scale=True):
        a = a * (height if scale else 1.0)
        return np.stack([-a[:, 2], a[:, 1], a[:, 0]], 1).astype("<f4")
    P = conv(P); N = conv(N, False)
    ex = [(k, conv(dp), conv(dn, False)) for k, dp, dn in ex]
    pv = {b: conv(piv[b][None])[0] for b in bones}

    blobs, views, accs = [], [], []

    def view(data, target=None):
        off = sum(len(b) for b in blobs)
        blobs.append(data + b"\0" * ((-len(data)) % 4))
        v = {"buffer": 0, "byteOffset": off, "byteLength": len(data)}
        if target:
            v["target"] = target
        views.append(v)
        return len(views) - 1

    def acc(arr, comp, typ, target=None, minmax=False, norm=False):
        a = {"bufferView": view(arr.tobytes(), target), "componentType": comp, "count": int(arr.shape[0]), "type": typ}
        if norm:
            a["normalized"] = True
        if minmax:
            a["min"] = arr.min(0).tolist(); a["max"] = arr.max(0).tolist()
        accs.append(a)
        return len(accs) - 1

    def sparse(arr):
        idx = np.nonzero(np.abs(arr).max(1) > 1e-6)[0].astype("<u4")
        a = {"componentType": 5126, "count": int(arr.shape[0]), "type": "VEC3"}
        if len(idx):
            a["sparse"] = {"count": int(len(idx)),
                           "indices": {"bufferView": view(idx.tobytes()), "componentType": 5125},
                           "values": {"bufferView": view(arr[idx].astype("<f4").tobytes())}}
        if len(idx):
            a["min"] = arr[idx].min(0).tolist(); a["max"] = arr[idx].max(0).tolist()
        else:
            a["min"] = [0, 0, 0]; a["max"] = [0, 0, 0]
        accs.append(a)
        return len(accs) - 1

    aP = acc(P, 5126, "VEC3", 34962, True)
    aN = acc(N, 5126, "VEC3", 34962)
    aUV = acc(UV.astype("<f4"), 5126, "VEC2", 34962)
    aC = acc(np.clip(C * 255 + 0.5, 0, 255).astype("<u1"), 5121, "VEC4", 34962, norm=True)
    aJ = acc(BI.astype("<u2"), 5123, "VEC4", 34962)
    aW = acc((BW / np.maximum(BW.sum(1, keepdims=True), 1e-8)).astype("<f4"), 5126, "VEC4", 34962)
    targets = [{"POSITION": sparse(dp), "NORMAL": sparse(dn)} for _, dp, dn in ex]
    big = P.shape[0] > 65535
    prims, mats = [], []
    for name, idx in secs.items():
        if len(idx) < 3:
            continue
        ai = acc(idx.astype("<u4" if big else "<u2"), 5125 if big else 5123, "SCALAR", 34963)
        mats.append({"name": name, "pbrMetallicRoughness": {"baseColorFactor": [0.8, 0.8, 0.8, 1], "metallicFactor": 0}})
        p = {"attributes": {"POSITION": aP, "NORMAL": aN, "TEXCOORD_0": aUV, "COLOR_0": aC, "JOINTS_0": aJ,
                            "WEIGHTS_0": aW}, "indices": ai, "material": len(mats) - 1}
        if targets:
            p["targets"] = targets
        prims.append(p)
    # skeleton: identity rotations, translations relative to the parent pivot
    nodes = []
    for i, b in enumerate(bones):
        par = h["parents"][i]
        t = pv[b] - (pv[par] if par else 0)
        nodes.append({"name": b, "translation": [float(x) for x in t], "children": []})
    for i, b in enumerate(bones):
        par = h["parents"][i]
        if par:
            nodes[bones.index(par)]["children"].append(i)
    for nd in nodes:
        if not nd["children"]:
            del nd["children"]
    ibm = np.zeros((len(bones), 16), "<f4")
    for i, b in enumerate(bones):
        M = np.eye(4); M[:3, 3] = -pv[b]
        ibm[i] = M.T.reshape(-1)                       # column-major
    aI = acc(ibm, 5126, "MAT4")
    mesh_node = len(nodes)
    nodes.append({"name": "Body", "mesh": 0, "skin": 0})
    nodes.append({"name": "Human", "children": [0, mesh_node]})
    gltf = {"asset": {"version": "2.0", "generator": "neon-legacy export_web_humans"},
            "scene": 0, "scenes": [{"nodes": [len(nodes) - 1]}], "nodes": nodes,
            "meshes": [{"name": "Body", "primitives": prims,
                        "extras": {"targetNames": [k for k, _, _ in ex]}}],
            "materials": mats, "skins": [{"joints": list(range(len(bones))), "inverseBindMatrices": aI, "skeleton": 0}],
            "accessors": accs, "bufferViews": views,
            "buffers": [{"byteLength": sum(len(b) for b in blobs)}]}
    js = json.dumps(gltf, separators=(",", ":")).encode()
    js += b" " * ((-len(js)) % 4)
    bin_ = b"".join(blobs)
    with open(dst, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(bin_)))
        f.write(struct.pack("<II", len(js), 0x4E4F534A)); f.write(js)
        f.write(struct.pack("<II", len(bin_), 0x004E4942)); f.write(bin_)
    print("%-28s %6d verts %2d bones %d expr  %.2f MB" % (os.path.basename(dst), P.shape[0], len(bones), len(ex),
                                                          os.path.getsize(dst) / 1e6))


# playable characters and crowd variants: (source, weights, height, expressions)
CHARS = {
    # Marco: Latino, athletic, sun-weathered, mid thirties
    "marco": ("human_male_hero", {"muscle": 0.95, "heavy": 0.12, "caucasian": 0.45, "african": 0.12, "age": 0.3, "jaw": 0.6,
                                  "cheekbones": 0.35, "brow": 0.3, "nose": 0.15}, 1.83, EXPR + BODY),
    # Dana: getaway driver turned broker, late twenties
    "dana": ("human_female_hero", {"muscle": 0.2, "caucasian": 0.6, "asian": 0.1, "age": -0.1, "cheekbones": 0.4,
                                   "jaw": -0.2}, 1.71, EXPR + BODY),
    # Theo: ex-detective, African-American, heavy-set, early fifties
    "theo": ("human_male_hero", {"heavy": 0.25, "muscle": 0.6, "african": 0.85, "age": 0.65, "jaw": 0.35,
                                 "nose": 0.3, "brow": 0.2}, 1.88, EXPR + BODY),
    "crowd_m1": ("human_male", {"caucasian": 0.6, "age": 0.2}, 1.78, ["blinkL", "blinkR", "mouthOpen"] + BODY),
    "crowd_m2": ("human_male", {"african": 0.8, "heavy": 0.35, "age": 0.4}, 1.80, ["blinkL", "blinkR", "mouthOpen"] + BODY),
    "crowd_m3": ("human_male", {"asian": 0.7, "thin": 0.3, "age": -0.1}, 1.72, ["blinkL", "blinkR", "mouthOpen"] + BODY),
    "crowd_f1": ("human_female", {"caucasian": 0.5, "age": 0.0}, 1.66, ["blinkL", "blinkR", "mouthOpen"] + BODY),
    "crowd_f2": ("human_female", {"african": 0.7, "heavy": 0.2, "age": 0.3}, 1.69, ["blinkL", "blinkR", "mouthOpen"] + BODY),
    "crowd_m_swim": ("human_male_swim", {"muscle": 0.4, "caucasian": 0.4}, 1.80, ["blinkL", "blinkR"] + BODY),
    "crowd_f_swim": ("human_female_swim", {"thin": 0.2, "caucasian": 0.3, "african": 0.3}, 1.68, ["blinkL", "blinkR"] + BODY),
}

if __name__ == "__main__":
    src, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    only = sys.argv[3:]
    for name, (base, w, ht, ex) in CHARS.items():
        if only and name not in only:
            continue
        export(os.path.join(src, base + ".bin"), os.path.join(out, name + ".glb"), w, ht, ex)
