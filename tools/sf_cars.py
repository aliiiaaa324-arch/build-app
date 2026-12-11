#!/usr/bin/env python3
"""Fit downloaded car models (Sketchfab, CC BY / CC0, glb) to the game's vehicle format.

The game wants: +z forward, +x left, ground at y = 0, the body in a node "body" and the four wheels in nodes
wheel_FL / wheel_FR / wheel_RL / wheel_RR with the pivot at the hub. Materials keep their own textures (shrunk for
iPhone) and get a role prefix the engine reads: nl_paint (index 0, the body colour), nl_glass, nl_head, nl_tail;
everything else stays as it is.

usage: sf_cars.py <spec.json> <raw dir> <out dir>
spec: {"id": {"src": "014.glb", "length": 4.6, "front": "+z" | "-z" | "+x" | "-x" | "auto", "kind": "car", ...}}
"""
import io, json, math, os, re, struct, sys
import numpy as np
from PIL import Image

DROP = re.compile(r"shadow|background|floor|ground|backdrop|studio|turntable|engine|mechanic|suspension|damper|spring|"
                  r"exhaust|radiator|filter|pedal|chassis-mech|driveshaft|axle|gearbox|transmission_|platform|plinth")
WHEEL = re.compile(r"wheel|tire|tyre|(?<![a-z])rim|rim(?![a-z])|hub|brake.?(disc|disk|caliper)|caliper|steelies|lugnut|spoke")
NOT_WHEEL = re.compile(r"steer|arch|well|fender|wheelhouse")
GLASS = re.compile(r"glass|window|windshield|windscreen|screen")
HEAD = re.compile(r"headl|head_l|head-l|lightw|light_w|lightglass|drl|front.?light|lights_emissive|lights$|emissive_cool|lightoff")
TAIL = re.compile(r"tail|lightr|light_r|rear.?light|rearled|red|brake.?light|stop")
PAINT = re.compile(r"paint|carpaint|car.?body|body|main|exterior")
TYRE = re.compile(r"tire|tyre|rubber|tread")


def load(p):
    b = open(p, "rb").read()
    jl = struct.unpack("<I", b[12:16])[0]
    j = json.loads(b[20:20 + jl])
    rest = b[20 + jl:]
    binb = rest[8:8 + struct.unpack("<I", rest[:4])[0]] if len(rest) >= 8 else b""
    return j, binb


def acc(j, b, i):
    a = j["accessors"][i]
    n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
    dt = np.dtype({5126: "<f4", 5125: "<u4", 5123: "<u2", 5121: "u1", 5122: "<i2", 5120: "i1"}[a["componentType"]])
    if "bufferView" not in a:
        return np.zeros((a["count"], n), dt)
    v = j["bufferViews"][a["bufferView"]]
    o = v.get("byteOffset", 0) + a.get("byteOffset", 0)
    st = v.get("byteStride") or n * dt.itemsize
    raw = np.frombuffer(b, dtype="u1", count=st * (a["count"] - 1) + n * dt.itemsize, offset=o)
    out = np.lib.stride_tricks.as_strided(raw, shape=(a["count"], n * dt.itemsize), strides=(st, 1))
    arr = np.frombuffer(out.copy().tobytes(), dtype=dt).reshape(a["count"], n).astype(np.float64)
    if a.get("normalized"):
        arr /= {5121: 255.0, 5123: 65535.0, 5120: 127.0, 5122: 32767.0}.get(a["componentType"], 1.0)
    return arr


def node_mat(n):
    if "matrix" in n:
        return np.array(n["matrix"], np.float64).reshape(4, 4).T
    T = np.eye(4); R = np.eye(4); S = np.eye(4)
    if "translation" in n: T[:3, 3] = n["translation"]
    if "scale" in n: S[[0, 1, 2], [0, 1, 2]] = n["scale"]
    if "rotation" in n:
        x, y, z, w = n["rotation"]
        R[:3, :3] = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return T @ R @ S


def gather(j, b):
    """every triangle primitive in world space: (name, material, P, N, UV, F)"""
    prims = []
    scene = j["scenes"][j.get("scene", 0)]

    def visit(ni, M):
        n = j["nodes"][ni]
        W = M @ node_mat(n)
        if "mesh" in n:
            mesh = j["meshes"][n["mesh"]]
            for pr in mesh["primitives"]:
                if pr.get("mode", 4) != 4 or "POSITION" not in pr["attributes"]:
                    continue
                P = acc(j, b, pr["attributes"]["POSITION"])
                P = (np.c_[P, np.ones(len(P))] @ W.T)[:, :3]
                NM = np.linalg.inv(W[:3, :3]).T
                if "NORMAL" in pr["attributes"]:
                    N = acc(j, b, pr["attributes"]["NORMAL"]) @ NM.T
                    N /= np.maximum(1e-9, np.linalg.norm(N, axis=1))[:, None]
                else:
                    N = None
                UV = acc(j, b, pr["attributes"]["TEXCOORD_0"]) if "TEXCOORD_0" in pr["attributes"] else np.zeros((len(P), 2))
                F = acc(j, b, pr["indices"]).reshape(-1, 3).astype(np.int64) if "indices" in pr else np.arange(len(P)).reshape(-1, 3)
                if np.linalg.det(W[:3, :3]) < 0:
                    F = F[:, [0, 2, 1]]
                if N is None:
                    N = np.zeros_like(P)
                    fn = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])
                    for k in range(3): np.add.at(N, F[:, k], fn)
                    N /= np.maximum(1e-9, np.linalg.norm(N, axis=1))[:, None]
                nm = (n.get("name", "") + " " + mesh.get("name", "")).lower()
                prims.append([nm, pr.get("material", -1), P, N, UV, F])
        for c in n.get("children", []):
            visit(c, W)
    for r in scene["nodes"]:
        visit(r, np.eye(4))
    return prims


def mat_info(j, i):
    if i < 0:
        return {"name": "", "color": [0.6, 0.6, 0.6, 1], "tex": None, "mr": None, "nrm": None, "emi": None, "alpha": "OPAQUE",
                "rough": 0.6, "metal": 0.0, "trans": 0.0, "emif": [0, 0, 0], "ds": False}
    m = j["materials"][i]
    ex = m.get("extensions", {})
    pbr = m.get("pbrMetallicRoughness", {})
    info = {"name": m.get("name", "").lower(), "alpha": m.get("alphaMode", "OPAQUE"), "ds": m.get("doubleSided", False),
            "color": pbr.get("baseColorFactor", [1, 1, 1, 1]), "tex": pbr.get("baseColorTexture", {}).get("index"),
            "mr": pbr.get("metallicRoughnessTexture", {}).get("index"), "rough": pbr.get("roughnessFactor", 1.0),
            "metal": pbr.get("metallicFactor", 1.0), "nrm": m.get("normalTexture", {}).get("index"),
            "emi": m.get("emissiveTexture", {}).get("index"), "emif": m.get("emissiveFactor", [0, 0, 0]),
            "trans": ex.get("KHR_materials_transmission", {}).get("transmissionFactor", 0.0)}
    sg = ex.get("KHR_materials_pbrSpecularGlossiness")
    if sg and "pbrMetallicRoughness" not in m:
        info["color"] = sg.get("diffuseFactor", [1, 1, 1, 1])
        info["tex"] = sg.get("diffuseTexture", {}).get("index")
        info["rough"] = 1.0 - sg.get("glossinessFactor", 1.0) * 0.9
        info["metal"] = 0.0
        info["mr"] = None
    return info


def img_bytes(j, b, tex, size, keep_alpha):
    src = j["textures"][tex].get("source")
    if src is None:
        for e in j["textures"][tex].get("extensions", {}).values():
            src = e.get("source")
    im = j["images"][src]
    v = j["bufferViews"][im["bufferView"]]
    data = b[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]
    img = Image.open(io.BytesIO(data))
    img = img.convert("RGBA" if keep_alpha else "RGB")
    if max(img.size) > size:
        r = size / max(img.size)
        img = img.resize((max(4, int(img.size[0] * r)), max(4, int(img.size[1] * r))), Image.LANCZOS)
    o = io.BytesIO()
    if keep_alpha:
        img.save(o, "PNG", optimize=True); return o.getvalue(), "image/png"
    img.save(o, "JPEG", quality=84, optimize=True); return o.getvalue(), "image/jpeg"


def tri_area(P, F):
    return 0.5 * np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1)


def process(src, dst, spec):
    j, b = load(src)
    prims = gather(j, b)
    mats = [mat_info(j, i) for i in range(len(j.get("materials", [])))]
    mname = lambda i: mats[i]["name"] if i >= 0 else ""
    extra_drop = [re.compile(x) for x in spec.get("drop", [])]
    keep = []
    for p in prims:
        key = p[0] + " " + mname(p[1])
        if DROP.search(key) or any(x.search(key) for x in extra_drop):
            continue
        keep.append(p)
    prims = keep
    # orientation: up is y; the long horizontal axis becomes z
    allP = np.concatenate([p[2] for p in prims])
    lo, hi = allP.min(0), allP.max(0)
    rot = np.eye(3)
    front = spec.get("front", "auto")
    if front == "auto":
        # headlamps (or the opposite of the tail lamps) show the nose
        ext = hi - lo
        ax = 0 if ext[0] > ext[2] else 2
        mid = (lo + hi) / 2
        hs, ts = [], []
        for p in prims:
            nm = mname(p[1]) + " " + p[0]
            if HEAD.search(nm) and not TAIL.search(nm): hs.append(p[2][:, ax].mean() - mid[ax])
            elif TAIL.search(nm) and not HEAD.search(nm): ts.append(p[2][:, ax].mean() - mid[ax])
        sgn = 1.0
        if hs: sgn = 1.0 if np.mean(hs) > 0 else -1.0
        elif ts: sgn = -1.0 if np.mean(ts) > 0 else 1.0
        front = ("+" if sgn > 0 else "-") + ("x" if ax == 0 else "z")
    # rotation about y taking the nose direction to +z
    if front == "+z": rot = np.eye(3)
    elif front == "-z": rot = np.diag([-1.0, 1.0, -1.0])
    elif front == "+x": rot = np.array([[0, 0, -1.0], [0, 1, 0], [1.0, 0, 0]])
    elif front == "-x": rot = np.array([[0, 0, 1.0], [0, 1, 0], [-1.0, 0, 0]])
    for p in prims:
        p[2] = p[2] @ rot.T; p[3] = p[3] @ rot.T
    allP = np.concatenate([p[2] for p in prims])
    lo, hi = allP.min(0), allP.max(0)
    s = spec["length"] / (hi[2] - lo[2])
    c = np.array([(lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2])
    for p in prims:
        p[2] = (p[2] - c) * s
    allP = np.concatenate([p[2] for p in prims])
    H = allP[:, 1].max()
    # wheels: triangles of wheel-named parts, by quadrant
    wre = re.compile(spec["wheel_re"]) if "wheel_re" in spec else WHEEL
    wheel_tris = {k: [] for k in range(4)}    # FL FR RL RR
    names = ["wheel_FL", "wheel_FR", "wheel_RL", "wheel_RR"]
    body = []   # (material, P, N, UV, F)
    cand = []
    for p in prims:
        key = p[0] + " " + mname(p[1])
        if wre.search(key) and not NOT_WHEEL.search(key):
            cand.append(p)
        else:
            body.append(p)
    # wheel parts sit low: faces of those parts above 60% of the height (badges, trim with odd names) stay body
    nc = []
    for p in cand:
        cy = p[2][p[5]][:, :, 1].mean(1)
        lowf = cy < H * 0.6
        if (~lowf).any(): body.append([p[0], p[1], p[2], p[3], p[4], p[5][~lowf]])
        if lowf.any(): nc.append([p[0], p[1], p[2], p[3], p[4], p[5][lowf]])
    cand = nc
    if not cand:
        raise SystemExit(f"{src}: no wheel parts found")
    cP = np.concatenate([p[2][p[5]].mean(1) for p in cand])
    zmid = (cP[:, 2].min() + cP[:, 2].max()) / 2
    # wheel bounds from the low tyre faces (below the axle height) in each quadrant
    q = lambda C: np.where(C[:, 2] > zmid, 0, 2) + np.where(C[:, 0] > 0, 0, 1)
    bounds = []
    for k in range(4):
        pts = []
        for p in cand:
            C = p[2][p[5]].mean(1); sel = q(C) == k
            if sel.any(): pts.append(p[2][np.unique(p[5][sel])])
        if not pts:
            raise SystemExit(f"{src}: wheel {names[k]} missing")
        pts = np.concatenate(pts)
        tyre = []
        for p in cand:
            if not TYRE.search(p[0] + " " + mname(p[1])): continue
            C = p[2][p[5]].mean(1); sel = q(C) == k
            if sel.any(): tyre.append(p[2][np.unique(p[5][sel])])
        ref = np.concatenate(tyre) if tyre else pts
        # the hub: the tyre ring's box after dropping far outliers (a spare tyre, stray trim)
        med = np.median(ref, axis=0)
        ok = (np.hypot(ref[:, 1] - med[1], ref[:, 2] - med[2]) < 0.6) & (np.abs(ref[:, 0] - med[0]) < 0.35)
        r2 = ref[ok] if ok.sum() > 20 else ref
        mn, mx = r2.min(0), r2.max(0)
        R = float(min(mx[1] - mn[1], mx[2] - mn[2]) / 2)
        ctr = np.array([(mn[0] + mx[0]) / 2, mn[1] + R, (mn[2] + mx[2]) / 2])
        x0, x1 = mn[0], mx[0]
        bounds.append((ctr, R, x0, x1))
    for p in cand:
        C = p[2][p[5]].mean(1); Q = q(C)
        far = np.zeros(len(C), bool)
        for k in range(4):
            ctr, R = bounds[k][0], bounds[k][1]
            sel = Q == k
            dd = np.hypot(C[:, 1] - ctr[1], C[:, 2] - ctr[2])
            far |= sel & ((dd > R * 1.15) | (np.abs(C[:, 0] - ctr[0]) > 0.45))
        if far.any(): body.append([p[0], p[1], p[2], p[3], p[4], p[5][far]])
        for k in range(4):
            sel = (Q == k) & ~far
            if sel.any(): wheel_tris[k].append((p[1], p[2], p[3], p[4], p[5][sel]))
    # the steering wheel: its own part, so the game can turn it about its column
    SW = re.compile(spec.get("steer_re", r"steer.?(ing)?.?wheel(?!.*(base|column|shaft))|wheel.?steer|lenkrad|volant"))
    steer_parts = [p for p in body if SW.search(p[0])]
    body = [p for p in body if not SW.search(p[0])]
    steer_axis = None
    if steer_parts:
        sp = np.concatenate([p[2][np.unique(p[5])] for p in steer_parts])
        sc = (sp.min(0) + sp.max(0)) / 2
        w, V = np.linalg.eigh(np.cov((sp - sc).T))
        ax = V[:, 0]                      # least spread: the column axis (wheel face normal)
        if ax[2] > 0: ax = -ax            # pointing back toward the driver (the nose is +z)
        steer_axis = (sc, ax)
    # rims and hubs under other names: triangles wholly inside a wheel's cylinder join that wheel
    nb = []
    for (mi, P, N, UV, F, *_r) in [(p[1], p[2], p[3], p[4], p[5]) for p in body]:
        moved = np.zeros(len(F), bool)
        if PAINT.search(mname(mi)) or (spec.get("paint") and re.search(spec["paint"], mname(mi))):
            nb.append((mi, P, N, UV, F)); continue
        for k, (ctr, R, x0, x1) in enumerate(bounds):
            d = np.hypot(P[:, 1] - ctr[1], P[:, 2] - ctr[2])
            inside = (d < R * 0.9) & (P[:, 0] > x0 - 0.01) & (P[:, 0] < x1 + 0.01)
            sel = inside[F].all(1) & ~moved
            if sel.any():
                wheel_tris[k].append((mi, P, N, UV, F[sel])); moved |= sel
        if (~moved).any():
            nb.append((mi, P, N, UV, F[~moved]))
    body = nb
    # material roles
    area = {}
    for (mi, P, N, UV, F) in body:
        area[mi] = area.get(mi, 0) + tri_area(P, F).sum()
    role = {}
    for i, m in enumerate(mats):
        nm = m["name"]
        if HEAD.search(nm) and not TAIL.search(nm): role[i] = "head"
        elif TAIL.search(nm) and not HEAD.search(nm) and (GLASS.search(nm) or "light" in nm or "led" in nm or "lamp" in nm): role[i] = "tail"
        elif GLASS.search(nm) or m["trans"] > 0.3 or (m["alpha"] == "BLEND" and m["color"][3] < 0.7): role[i] = "glass"
    for k, v in spec.get("roles", {}).items():
        for i, m in enumerate(mats):
            if re.search(k, m["name"]): role[i] = v
    paint = spec.get("paint")
    if paint is not None:
        pi = [i for i, m in enumerate(mats) if re.search(paint, m["name"])]
        pi = max(pi, key=lambda i: area.get(i, 0)) if pi else None
    else:
        cands = [i for i in area if i >= 0 and i not in role and PAINT.search(mats[i]["name"]) and not TYRE.search(mats[i]["name"])]
        if not cands: cands = [i for i in area if i >= 0 and i not in role and not TYRE.search(mats[i]["name"])]
        pi = max(cands, key=lambda i: area[i]) if cands else None
    if pi is not None: role[pi] = "paint"
    # output material order: paint first, then every other used material
    used = sorted({t[0] for t in body} | {t[0] for k in wheel_tris for t in wheel_tris[k]} | {p[1] for p in steer_parts}, key=lambda i: (i != pi, i))
    remap = {m: k for k, m in enumerate(used)}

    blobs, views, accs = [], [], []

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

    images, textures, tex_cache = [], [], {}

    def texture(ti, size, alpha):
        if ti is None: return None
        key = (ti, size, alpha)
        if key not in tex_cache:
            data, mime = img_bytes(j, b, ti, size, alpha)
            images.append({"bufferView": view(data), "mimeType": mime})
            textures.append({"source": len(images) - 1, "sampler": 0})
            tex_cache[key] = len(textures) - 1
        return tex_cache[key]

    out_mats = []
    for mi in used:
        m = mats[mi] if mi >= 0 else mat_info(j, -1)
        r = role.get(mi, "")
        alpha = m["alpha"] if m["alpha"] in ("MASK", "BLEND") else "OPAQUE"
        om = {"name": ("nl_" + r + ":" if r else "") + m["name"],
              "pbrMetallicRoughness": {"baseColorFactor": [float(x) for x in m["color"]],
                                       "metallicFactor": float(m["metal"]), "roughnessFactor": float(m["rough"])},
              "doubleSided": bool(m["ds"])}
        if alpha != "OPAQUE": om["alphaMode"] = alpha
        t = texture(m["tex"], 1024, alpha != "OPAQUE")
        if t is not None: om["pbrMetallicRoughness"]["baseColorTexture"] = {"index": t}
        t = texture(m["mr"], 512, False)
        if t is not None: om["pbrMetallicRoughness"]["metallicRoughnessTexture"] = {"index": t}
        t = texture(m["nrm"], 512, False)
        if t is not None: om["normalTexture"] = {"index": t}
        t = texture(m["emi"], 512, False)
        if t is not None: om["emissiveTexture"] = {"index": t}
        if any(m["emif"]): om["emissiveFactor"] = [float(x) for x in m["emif"]]
        out_mats.append(om)

    def mesh_of(parts, origin):
        by = {}
        for (mi, P, N, UV, F) in parts:
            by.setdefault(mi, []).append((P, N, UV, F))
        prs = []
        for mi, lst in by.items():
            Ps, Ns, Us, Fs, base = [], [], [], [], 0
            for (P, N, UV, F) in lst:
                u = np.unique(F)
                rm = np.full(len(P), -1); rm[u] = np.arange(len(u))
                Ps.append(P[u] - origin); Ns.append(N[u]); Us.append(UV[u]); Fs.append(rm[F] + base); base += len(u)
            P = np.concatenate(Ps).astype("<f4"); N = np.concatenate(Ns).astype("<f4"); UV = np.concatenate(Us).astype("<f4")
            F = np.concatenate(Fs).reshape(-1).astype("<u4")
            prs.append({"attributes": {"POSITION": addacc(P, 5126, "VEC3", 34962, True), "NORMAL": addacc(N, 5126, "VEC3", 34962),
                                       "TEXCOORD_0": addacc(UV, 5126, "VEC2", 34962)},
                        "indices": addacc(F, 5125, "SCALAR", 34963), "material": remap[mi]})
        return prs

    # the steering wheel's centre (the game seats the driver behind it); estimated for a left-hand drive car if unnamed
    st = [tri for tri in body if re.search(r"steer", (mname(tri[0])))]
    stp = [p_ for p_ in prims if re.search(r"steer", p_[0])]
    pts = [p_[2][np.unique(p_[5])] for p_ in stp] + [tri[1][np.unique(tri[4])] for tri in st]
    allB = np.concatenate([t_[1][np.unique(t_[4])] for t_ in body])
    if steer_axis is not None:
        steer = steer_axis[0]; steer_src = "model"
    elif pts:
        sp = np.concatenate(pts); steer = (sp.min(0) + sp.max(0)) / 2; steer_src = "model"
    else:
        bl, bh = allB.min(0), allB.max(0)
        steer = np.array([bh[0] * 0.38, bh[1] * 0.62, bl[2] + (bh[2] - bl[2]) * 0.56]); steer_src = "estimate"
    nodes, meshes, wheel_info = [], [], []
    meshes.append({"name": "body", "primitives": mesh_of(body, np.zeros(3))}); nodes.append({"name": "body", "mesh": 0})
    for k in range(4):
        ctr, R, x0, x1 = bounds[k]
        meshes.append({"name": names[k], "primitives": mesh_of(wheel_tris[k], ctr)})
        nodes.append({"name": names[k], "mesh": len(meshes) - 1, "translation": [float(x) for x in ctr]})
        wheel_info.append({"name": names[k], "center": ctr.round(4).tolist(), "radius": float(round(R, 4))})
    # marker: one tiny triangle at the steering wheel centre (node "nl_steer")
    ax = steer_axis[1] if steer_axis is not None else np.array([0.0, 0.42, -0.91])
    perp = np.cross(ax, [1.0, 0, 0]); perp /= max(1e-9, np.linalg.norm(perp))
    tri = (np.array([[0, 0, 0], ax * 0.01, perp * 0.001]) + steer).astype("<f4")
    meshes.append({"name": "nl_steer", "primitives": [{"attributes": {"POSITION": addacc(tri, 5126, "VEC3", 34962, True)},
                                                        "indices": addacc(np.array([0, 1, 2], "<u4"), 5125, "SCALAR", 34963),
                                                        "material": 0}]})
    nodes.append({"name": "nl_steer", "mesh": len(meshes) - 1})
    if steer_parts:
        meshes.append({"name": "nl_wheel", "primitives": mesh_of([(p[1], p[2], p[3], p[4], p[5]) for p in steer_parts], np.zeros(3))})
        nodes.append({"name": "nl_wheel", "mesh": len(meshes) - 1})
    allP = allB
    ext = (allP.max(0) - allP.min(0)).round(3).tolist()
    nodes.append({"name": "vehicle", "children": list(range(len(nodes))),
                  "extras": {"wheels": wheel_info, "size": ext, "kind": spec.get("kind", "car")}})
    gl = {"asset": {"version": "2.0", "generator": "neon-legacy sf_cars", "copyright": spec.get("credit", "")},
          "scene": 0, "scenes": [{"nodes": [len(nodes) - 1]}], "nodes": nodes, "meshes": meshes, "materials": out_mats,
          "textures": textures, "samplers": [{"magFilter": 9729, "minFilter": 9987}], "images": images,
          "accessors": accs, "bufferViews": views, "buffers": [{"byteLength": sum(len(x) for x in blobs)}]}
    if not textures: del gl["textures"]; del gl["images"]
    js = json.dumps(gl, separators=(",", ":")).encode(); js += b" " * ((-len(js)) % 4)
    binb = b"".join(blobs)
    with open(dst, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(js) + len(binb)))
        f.write(struct.pack("<II", len(js), 0x4E4F534A)); f.write(js)
        f.write(struct.pack("<II", len(binb), 0x004E4942)); f.write(binb)
    tris = sum(len(t[4]) for t in body) + sum(len(t[4]) for k in wheel_tris for t in wheel_tris[k])
    roles = {v: out_mats[remap[i]]["name"] for i, v in role.items() if i in remap}
    return dict(steer=steer_src, size=ext, tris=tris, mb=round(os.path.getsize(dst) / 1e6, 2), front=front,
                radius=[round(w["radius"], 3) for w in wheel_info], paint=out_mats[0]["name"],
                glass=sum(1 for m in out_mats if m["name"].startswith("nl_glass")),
                head=sum(1 for m in out_mats if m["name"].startswith("nl_head")),
                tail=sum(1 for m in out_mats if m["name"].startswith("nl_tail")))


if __name__ == "__main__":
    spec = json.load(open(sys.argv[1])); raw, out = sys.argv[2], sys.argv[3]
    only = set(sys.argv[4].split(",")) if len(sys.argv) > 4 else None
    os.makedirs(out, exist_ok=True)
    for vid, sp in spec.items():
        if (only and vid not in only) or (not only and sp.get("skip")): continue
        try:
            r = process(os.path.join(raw, sp["src"]), os.path.join(out, vid + ".glb"), sp)
            print(vid, r)
        except SystemExit as e:
            print(vid, "FAILED", e)
