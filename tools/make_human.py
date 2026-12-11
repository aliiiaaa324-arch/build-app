#!/usr/bin/env python3
"""Builds the realistic skinned human bodies for NEON LEGACY from the CC0 MakeHuman base mesh.

Input: a MakeHuman checkout (makehuman/data: 3dobjs/base.obj, targets/macrodetails, rigs/default_weights.mhw).
Only CC0 assets are read (base mesh, targets, skin weights); no MakeHuman program code is used.

Steps
  1. body + eyeballs + hair-cap helper from base.obj, shaped with the male/female macro targets
  2. joint positions from the joint-* helper groups
  3. MakeHuman's 139 skin-weight bones merged onto the game's 13 animated bones
  4. clothing regions per face (shirt, sleeves, trousers, shorts zones, shoes, skin)
  5. vertex colours for irises, pupils, eyebrows and lips
  6. quadric-error half-edge-collapse simplification (face kept denser) to a mobile budget
  7. writes Resources/human_<male|female>.bin

Game space: +x forward, +y up, +z to the character's right side; height normalised to 1.0.
usage: make_human.py <makehuman/data dir> <Resources dir>
"""
import heapq
import json
import math
import os
import struct
import sys

import numpy as np

BONES = ["hips", "torso", "head", "armL", "elbowL", "armR", "elbowR", "legL", "kneeL", "footL", "legR", "kneeR", "footR"]
SECTIONS = ["skin", "shirt", "sleeve", "upperArmLow", "forearm", "pants", "thighLow", "shin", "shoes", "eyes", "hair",
            "teeth", "lashes", "hairCards", "hairShell"]


# full skeleton (C++ engine): spine chain, neck, jaw, clavicles, hands, fingers and toes
FULL = ["hips", "spine", "chest", "neck", "head", "jaw",
        "clavL", "armL", "forearmL", "handL", "fingersL", "clavR", "armR", "forearmR", "handR", "fingersR",
        "thighL", "shinL", "footL", "toeL", "thighR", "shinR", "footR", "toeR",
        "breastL", "breastR", "pony1", "pony2", "pony3", "eyeL", "eyeR"]
FULL_PARENT = ["", "hips", "spine", "chest", "neck", "head",
               "chest", "clavL", "armL", "forearmL", "handL", "chest", "clavR", "armR", "forearmR", "handR",
               "hips", "thighL", "shinL", "footL", "hips", "thighR", "shinR", "footR",
               "chest", "chest", "head", "pony1", "pony2", "head", "head"]
NB = 13


def bone_map_full(name):
    side = "R" if name.endswith(".R") else "L"
    base = name.split(".")[0]
    if base in ("root", "spine05") or base.startswith("pelvis"):
        return [("hips", 1.0)]
    if base == "spine04":
        return [("hips", 0.4), ("spine", 0.6)]
    if base == "spine03":
        return [("spine", 1.0)]
    if base == "spine02":
        return [("spine", 0.4), ("chest", 0.6)]
    if base.startswith("breast"):
        return [("breast" + side, 0.85), ("chest", 0.15)]
    if base in ("spine01",):
        return [("chest", 1.0)]
    if base.startswith("clavicle"):
        return [("clav" + side, 1.0)]
    if base == "neck01":
        return [("neck", 0.7), ("chest", 0.3)]
    if base == "neck02":
        return [("neck", 1.0)]
    if base == "neck03":
        return [("neck", 0.4), ("head", 0.6)]
    if base.startswith(("jaw", "tongue")) or base in ("oris05", "oris07", "special04"):
        return [("jaw", 1.0)]
    if base.startswith(("head", "eye", "levator", "special", "oculi", "oris", "orbicularis", "risorius")):
        return [("head", 1.0)]
    if base.startswith("shoulder01"):
        return [("arm" + side, 0.75), ("clav" + side, 0.25)]
    if base.startswith("upperarm"):
        return [("arm" + side, 1.0)]
    if base.startswith("lowerarm"):
        return [("forearm" + side, 1.0)]
    if base.startswith(("wrist", "metacarpal", "finger1")):
        return [("hand" + side, 1.0)]
    if base.startswith("finger"):
        return [("fingers" + side, 1.0)]
    if base.startswith("upperleg"):
        return [("thigh" + side, 1.0)]
    if base.startswith("lowerleg"):
        return [("shin" + side, 1.0)]
    if base.startswith("foot"):
        return [("foot" + side, 1.0)]
    if base.startswith("toe"):
        return [("toe" + side, 1.0)]
    raise ValueError("unmapped bone " + name)


def bone_map(name):
    side = None
    if name.endswith(".L"):
        side = "L"
    elif name.endswith(".R"):
        side = "R"
    base = name.split(".")[0]
    def s(b):
        # MakeHuman .L is the model's left (+x in MH) -> our -z -> the "L" bones of the game rig
        return b + (side or "L")
    if base in ("root", "spine05") or base.startswith("pelvis"):
        return [("hips", 1.0)]
    if base == "spine04":
        return [("hips", 0.5), ("torso", 0.5)]
    if base in ("spine03", "spine02", "spine01", "neck01") or base.startswith(("clavicle", "breast")):
        return [("torso", 1.0)]
    if base.startswith(("neck02", "neck03", "head", "jaw", "eye", "tongue", "levator", "special", "oculi", "oris",
                        "orbicularis", "risorius")):
        return [("head", 1.0)]
    if base.startswith(("shoulder01", "upperarm")):
        return [(s("arm"), 1.0)]
    if base.startswith(("lowerarm", "wrist", "metacarpal", "finger")):
        return [(s("elbow"), 1.0)]
    if base.startswith("upperleg"):
        return [(s("leg"), 1.0)]
    if base.startswith("lowerleg"):
        return [(s("knee"), 1.0)]
    if base.startswith(("foot", "toe")):
        return [(s("foot"), 1.0)]
    raise ValueError("unmapped bone " + name)


def load_obj(path):
    V, faces = [], []
    group = None
    with open(path) as f:
        for line in f:
            if line.startswith("v "):
                _, x, y, z = line.split()[:4]
                V.append((float(x), float(y), float(z)))
            elif line.startswith("g "):
                group = line[2:].strip()
            elif line.startswith("f "):
                idx = [int(p.split("/")[0]) - 1 for p in line.split()[1:]]
                faces.append((group, idx))
    return np.array(V, dtype=np.float64), faces


def apply_target(V, path, w):
    if w == 0 or not os.path.exists(path):
        return
    with open(path) as f:
        for line in f:
            if not line.strip() or line.startswith("#"):
                continue
            p = line.split()
            V[int(p[0])] += w * np.array([float(p[1]), float(p[2]), float(p[3])])


def shaped(data, V0, female):
    V = V0.copy()
    g = "female" if female else "male"
    mac = os.path.join(data, "targets", "macrodetails")
    apply_target(V, os.path.join(mac, "universal-%s-young-averagemuscle-averageweight.target" % g), 1.0)
    for race in ("caucasian", "african", "asian"):
        apply_target(V, os.path.join(mac, "%s-%s-young.target" % (race, g)), 1.0 / 3)
    if not female:
        apply_target(V, os.path.join(mac, "universal-male-young-maxmuscle-averageweight.target"), 0.3)
        apply_target(V, os.path.join(mac, "universal-male-young-averagemuscle-averageweight.target"), -0.3)
    # adult, defined base face instead of the soft "young average": cheekbones, brow, jaw
    T_ = os.path.join(data, "targets")
    sculpt = [("head/head-age-incr", 0.3), ("cheek/l-cheek-bones-incr", 0.3), ("cheek/r-cheek-bones-incr", 0.3),
              ("cheek/l-cheek-volume-decr", 0.2), ("cheek/r-cheek-volume-decr", 0.2), ("eyebrows/eyebrows-trans-down", 0.15)]
    if not female:
        sculpt += [("chin/chin-prominent-incr", 0.25), ("chin/chin-width-incr", 0.2), ("forehead/forehead-nubian-incr", 0.2)]
    for t, w in sculpt:
        apply_target(V, os.path.join(T_, t + ".target"), w)
    return V


# per-person face blend shapes (runtime weights), after the three body morphs heavy / thin / muscle
FACE_MORPHS = ["african", "asian", "caucasian", "age", "jaw", "cheekbones", "nose", "brow"]
# facial expressions (runtime animation): MakeHuman's sculpted FACS-style expression units (CC0), averaged over its
# three ancestry variants so they fit every face
EXPR_MORPHS = [("blinkL", [("eye-left-closure", 1.0)]), ("blinkR", [("eye-right-closure", 1.0)]),
               ("smile", [("mouth-corner-puller", 1.0)]),
               ("browUp", [("eyebrows-left-up", 1.0), ("eyebrows-right-up", 1.0)]),
               ("browInner", [("eyebrows-left-inner-up", 1.0), ("eyebrows-right-inner-up", 1.0)]),
               ("frown", [("eyebrows-left-down", 1.0), ("eyebrows-right-down", 1.0)]),
               ("mouthOpen", [("mouth-open", 1.0)]),
               ("sad", [("mouth-depression", 1.0)]),
               ("squint", [("eye-left-slit", 1.0), ("eye-right-slit", 1.0)])]


def expression_deltas(data, V):
    out = []
    base = os.path.join(data, "targets", "expression", "units")
    for _, parts in EXPR_MORPHS:
        D = np.zeros_like(V)
        for race in ("african", "asian", "caucasian"):
            for t, w in parts:
                apply_target(D, os.path.join(base, race, t + ".target"), w / 3.0)
        out.append(D)
    return out


def face_morph_deltas(data, V, female):
    """Position deltas (MakeHuman space) for FACE_MORPHS, relative to the shaped base."""
    g = "female" if female else "male"
    mac = os.path.join(data, "targets", "macrodetails")
    T_ = os.path.join(data, "targets")
    out = []
    races = []
    for race in ("african", "asian", "caucasian"):
        D = np.zeros_like(V)
        apply_target(D, os.path.join(mac, "%s-%s-young.target" % (race, g)), 1.0)
        races.append(D)
    mean = sum(races) / 3.0
    out += [r - mean for r in races]          # ethnicity relative to the 1/3 mix of the base
    D = np.zeros_like(V)
    apply_target(D, os.path.join(mac, "universal-%s-old-averagemuscle-averageweight.target" % g), 1.0)
    apply_target(D, os.path.join(mac, "universal-%s-young-averagemuscle-averageweight.target" % g), -1.0)
    apply_target(D, os.path.join(T_, "head/head-age-incr.target"), 0.5)
    out.append(D)
    for parts in ([("chin/chin-width-incr", 1.0), ("chin/chin-prominent-incr", 0.6), ("chin/chin-bones-incr", 0.5)],
                  [("cheek/l-cheek-bones-incr", 1.0), ("cheek/r-cheek-bones-incr", 1.0),
                   ("cheek/l-cheek-volume-decr", 0.5), ("cheek/r-cheek-volume-decr", 0.5)],
                  [("nose/nose-hump-incr", 0.8), ("nose/nose-flaring-incr", 0.6), ("nose/nose-point-width-incr", 0.4)],
                  [("eyebrows/eyebrows-trans-down", 0.7), ("eyebrows/eyebrows-angle-down", 0.4), ("forehead/forehead-nubian-incr", 0.6)]):
        D = np.zeros_like(V)
        for t, w in parts:
            apply_target(D, os.path.join(T_, t + ".target"), w)
        out.append(D)
    return out


def load_obj_uv(path, group="body"):
    """texture coordinates of one group of an OBJ: (VT array, list of (vertex ids, vt ids) per face)"""
    VT, faces, g = [], [], None
    with open(path) as f:
        for line in f:
            if line.startswith("vt "):
                VT.append(tuple(float(x) for x in line.split()[1:3]))
            elif line.startswith("g "):
                g = line[2:].strip()
            elif line.startswith("f ") and g == group:
                ids = [p.split("/") for p in line.split()[1:]]
                faces.append(([int(a[0]) - 1 for a in ids], [int(a[1]) - 1 for a in ids]))
    return np.array(VT), faces


def uv_islands(faces, nvt):
    """connected UV charts: faces sharing a texture vertex belong to the same island"""
    parent = np.arange(nvt)

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for _, vt in faces:
        r0 = find(vt[0])
        for t in vt[1:]:
            r = find(t)
            if r != r0:
                parent[r] = r0
    return np.array([find(vt[0]) for _, vt in faces])


def closest_on_tris(p, a, b, c):
    """closest points of p (n,3) on triangles a,b,c (n,3): returns barycentrics (n,3) and squared distances"""
    ab, ac, ap = b - a, c - a, p - a
    d00 = (ab * ab).sum(1); d01 = (ab * ac).sum(1); d11 = (ac * ac).sum(1)
    d20 = (ap * ab).sum(1); d21 = (ap * ac).sum(1)
    den = np.maximum(d00 * d11 - d01 * d01, 1e-20)
    v = (d11 * d20 - d01 * d21) / den
    w = (d00 * d21 - d01 * d20) / den
    bary = np.stack([1 - v - w, v, w], 1)
    inside = (bary >= 0).all(1)
    best = np.where(inside[:, None], bary, 0)
    # outside: clamp to the nearest edge
    bestd = np.where(inside, 0, np.inf)
    q = a * best[:, :1] + b * best[:, 1:2] + c * best[:, 2:3]
    bestd = np.where(inside, ((p - q) ** 2).sum(1), np.inf)
    for (x, y, ix, iy) in ((a, b, 0, 1), (b, c, 1, 2), (a, c, 0, 2)):
        e = y - x
        t = np.clip(((p - x) * e).sum(1) / np.maximum((e * e).sum(1), 1e-20), 0, 1)
        q = x + e * t[:, None]
        d = ((p - q) ** 2).sum(1)
        better = d < bestd
        bb = np.zeros_like(bary)
        bb[:, ix] = 1 - t
        bb[:, iy] = t
        best = np.where(better[:, None], bb, best)
        bestd = np.where(better, d, bestd)
    return best, bestd


def nearest_rows(q, r, k=1, chunk=3000):
    """indices of the k nearest rows of r for each row of q (brute force, chunked)"""
    rr = (r * r).sum(1)
    out = np.zeros((len(q), k), dtype=np.int64)
    for s in range(0, len(q), chunk):
        qq = q[s:s + chunk]
        d = rr[None, :] - 2 * qq @ r.T
        if k == 1:
            out[s:s + chunk, 0] = d.argmin(1)
        else:
            out[s:s + chunk] = np.argpartition(d, k, axis=1)[:, :k]
    return out


def project_mh_uv(P, T, faces_mask, refP, refUVc, refTri, refIsl, k=10):
    """MakeHuman texture coordinates for the faces of a derived mesh (cut / simplified / offset): each face finds
    its place on the reference mesh, each corner is projected onto nearby reference faces of the same UV chart,
    preferring the chart side next to the face centre (charts are cut open along seams). Corners of one vertex
    with different UVs become separate vertices. Returns (face ids, unique (vertex, u, v) keys, corner->key, key uv)."""
    rc = refP[refTri].mean(1)
    fids = np.nonzero(faces_mask)[0]

    def proj(pts, cand):
        uvs = np.zeros((len(pts), cand.shape[1], 2)); ds = np.zeros((len(pts), cand.shape[1]))
        for j in range(cand.shape[1]):
            t = refTri[cand[:, j]]
            bary, d = closest_on_tris(pts, refP[t[:, 0]], refP[t[:, 1]], refP[t[:, 2]])
            uvs[:, j] = (refUVc[cand[:, j]] * bary[:, :, None]).sum(1)
            ds[:, j] = d
        return uvs, ds
    cent = P[T[fids]].mean(1)
    cc = nearest_rows(cent, rc, k=k)
    cu, cd = proj(cent, cc)
    jb = cd.argmin(1)
    fuv = cu[np.arange(len(fids)), jb]
    fisl = refIsl[cc[np.arange(len(fids)), jb]]
    corners = P[T[fids]].reshape(-1, 3)
    kc = nearest_rows(corners, rc, k=k)
    uu, dd = proj(corners, kc)
    fisl3, fuv3 = np.repeat(fisl, 3), np.repeat(fuv, 3, axis=0)
    score = dd + 0.004 * ((uu - fuv3[:, None, :]) ** 2).sum(2) + 1.0 * (refIsl[kc] != fisl3[:, None])
    jbest = score.argmin(1)
    cuv = uu[np.arange(len(corners)), jbest]
    # corners whose nearby reference faces all lie on another chart (a simplified face straddling a seam):
    # project onto the face's own chart, clamping to its border
    miss = np.nonzero(refIsl[kc[np.arange(len(corners)), jbest]] != fisl3)[0]
    for I in np.unique(fisl3[miss]):
        sel = miss[fisl3[miss] == I]
        tris = np.nonzero(refIsl == I)[0]
        kk = min(6, len(tris) - 1)
        cand = tris[nearest_rows(corners[sel], rc[tris], k=kk)]
        u2, d2 = proj(corners[sel], cand)
        cuv[sel] = u2[np.arange(len(sel)), d2.argmin(1)]
    keys = np.concatenate([T[fids].reshape(-1, 1).astype(np.float64), np.round(cuv * 4096.0)], 1)
    uk, first_idx, inv = np.unique(keys, axis=0, return_index=True, return_inverse=True)
    inv = inv.ravel()
    kuv = cuv[first_idx]
    return fids, uk[:, 0].astype(np.int64), inv, kuv

def tri_normals(P, T):
    n = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
    return n


def vertex_normals(P, T):
    fn = tri_normals(P, T)
    N = np.zeros_like(P)
    for k in range(3):
        np.add.at(N, T[:, k], fn)
    l = np.linalg.norm(N, axis=1, keepdims=True)
    l[l == 0] = 1
    return N / l


def simplify(P, T, target, importance, region=None, protect=None):
    """Half-edge collapse with quadric error metrics; kept vertices are original vertices."""
    n = len(P)
    Q = np.zeros((n, 4, 4))
    fn = tri_normals(P, T)
    ln = np.linalg.norm(fn, axis=1)
    ok = ln > 1e-12
    for t, nn, l in zip(T[ok], fn[ok], ln[ok]):
        a, b, c = nn / l
        d = -np.dot(nn / l, P[t[0]])
        K = np.outer([a, b, c, d], [a, b, c, d]) * l
        for v in t:
            Q[v] += K
    # boundary edges get a strong perpendicular plane so open borders keep their shape
    edge_count = {}
    for t in T:
        for i in range(3):
            e = tuple(sorted((t[i], t[(i + 1) % 3])))
            edge_count[e] = edge_count.get(e, 0) + 1
    for (a, b), cnt in edge_count.items():
        if cnt == 1:
            Q[a] += np.eye(4) * 50
            Q[b] += np.eye(4) * 50
    vfaces = [set() for _ in range(n)]
    tris = [list(t) for t in T]
    alive = [True] * len(tris)
    for fi, t in enumerate(tris):
        for v in t:
            vfaces[v].add(fi)
    parent = list(range(n))
    border = [False] * n if protect is None else [bool(x) for x in protect]
    if region is not None:
        for t in T:
            if len({region[x] for x in t}) > 1:
                for x in t:
                    border[x] = True

    def cost(u, v):
        p = np.append(P[v], 1.0)
        return float(p @ (Q[u] + Q[v]) @ p) * max(importance[u], importance[v])

    heap = []
    ver = [0] * n
    for (a, b) in edge_count:
        heapq.heappush(heap, (cost(a, b), a, b, ver[a], ver[b]))
        heapq.heappush(heap, (cost(b, a), b, a, ver[b], ver[a]))
    alive_count = len(tris)
    while alive_count > target and heap:
        c, u, v, vu, vv = heapq.heappop(heap)
        if parent[u] != u or parent[v] != v or ver[u] != vu or ver[v] != vv:
            continue
        if border[u]:
            continue
        # collapse u -> v: reject if any surviving face around u flips
        flip = False
        for fi in vfaces[u]:
            if not alive[fi]:
                continue
            t = tris[fi]
            if v in t:
                continue
            old = np.cross(P[t[1]] - P[t[0]], P[t[2]] - P[t[0]])
            nt = [v if x == u else x for x in t]
            new = np.cross(P[nt[1]] - P[nt[0]], P[nt[2]] - P[nt[0]])
            lo, ln_ = np.linalg.norm(old), np.linalg.norm(new)
            # reject folds (normal turning > ~35 deg) and slivers (poor area / perimeter^2 ratio)
            if ln_ < 1e-14 or np.dot(old, new) < 0.82 * lo * ln_:
                flip = True
                break
            e2 = sum(float(np.dot(P[nt[k]] - P[nt[(k + 1) % 3]], P[nt[k]] - P[nt[(k + 1) % 3]])) for k in range(3))
            if ln_ / max(e2, 1e-18) < 0.06:
                flip = True
                break
        if flip:
            continue
        parent[u] = v
        Q[v] += Q[u]
        for fi in list(vfaces[u]):
            if not alive[fi]:
                continue
            t = tris[fi]
            if v in t:
                alive[fi] = False
                alive_count -= 1
                for x in t:
                    vfaces[x].discard(fi)
                continue
            tris[fi] = [v if x == u else x for x in t]
            vfaces[v].add(fi)
        vfaces[u] = set()
        ver[v] += 1
        nbrs = set()
        for fi in vfaces[v]:
            if alive[fi]:
                nbrs.update(tris[fi])
        nbrs.discard(v)
        for w in nbrs:
            ver[w] += 1
        for w in nbrs:
            heapq.heappush(heap, (cost(v, w), v, w, ver[v], ver[w]))
            heapq.heappush(heap, (cost(w, v), w, v, ver[w], ver[v]))
    idx = np.array([i for i, a in enumerate(alive) if a], dtype=np.int64)
    out = np.array([tris[i] for i in idx], dtype=np.int64)
    return out, idx


def cut_mesh(P, W, T, part, f, vmask):
    """Split every body triangle the iso-line f = 0 crosses, so clothing borders follow clean lines."""
    side = f >= 0
    P, W = list(P), list(W)
    cache = {}

    def edge_pt(a, b):
        key = (min(a, b), max(a, b))
        if key not in cache:
            s = f[a] / (f[a] - f[b])
            P.append(P[a] + s * (P[b] - P[a]))
            w = W[a] + s * (W[b] - W[a])
            W.append(w / max(w.sum(), 1e-9))
            cache[key] = len(P) - 1
        return cache[key]

    outT, outPart = [], []
    for t, pn in zip(T, part):
        sd = side[t]
        if pn != "body" or sd.all() or (~sd).all() or not vmask[t].all():
            outT.append(t)
            outPart.append(pn)
            continue
        k = [i for i in range(3) if sd[i] != sd[(i + 1) % 3] and sd[i] != sd[(i + 2) % 3]][0]
        a, b, c = t[k], t[(k + 1) % 3], t[(k + 2) % 3]
        ab, ac = edge_pt(a, b), edge_pt(a, c)
        for nt in ((a, ab, ac), (ab, b, c), (ab, c, ac)):
            outT.append(nt)
            outPart.append(pn)
    return np.array(P), np.array(W), np.array(outT), np.array(outPart)


def part_of_vertex(T, part, n):
    out = np.array(["body"] * n, dtype=object)
    for pname in set(part):
        if pname != "body":
            out[np.unique(T[part == pname])] = pname
    return out


def cavity_ao(P, T, N, skip):
    """Per-vertex ambient occlusion estimate (0..1) from how far the surface lies below its smoothed self
    at three neighbourhood sizes (mesh units: height-normalised, ~1 = body height)."""
    e = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
    e = np.concatenate([e, e[:, ::-1]])
    cnt = np.bincount(e[:, 0], minlength=len(P)).astype(float)
    cnt[cnt == 0] = 1
    Ps = P.copy()
    occ = np.zeros(len(P))
    done = 0
    for iters, scale, wgt in ((3, 0.0025, 0.35), (14, 0.008, 0.35), (45, 0.02, 0.3)):
        for _ in range(iters - done):
            acc = np.zeros_like(P)
            np.add.at(acc, e[:, 0], Ps[e[:, 1]])
            Ps = acc / cnt[:, None]
        done = iters
        d = ((Ps - P) * N).sum(axis=1)          # > 0: the neighbourhood rises around the vertex (concave)
        occ += wgt * np.clip(d / scale, 0, 1.5)
    ao = np.clip(1.0 - occ * 0.6, 0.35, 1.0)
    ao[skip] = 1.0
    if os.environ.get("AO_STATS"):
        print("ao percentiles", np.percentile(ao, [1, 5, 25, 50, 75, 95]).round(3))
    return ao


def grow_hair_cards(SP, SN, STRI, donorP, donorW, female, hero, eye_c, tie, pony, rng):
    """Strand cards over the hair cap (SP/SN: cap surface, STRI: its triangles) following a hairstyle flow field.
    Men: short cut combed back from a side parting. Women: hair pulled back into the tie, plus a bundle of cards
    around the ponytail (pony = list of (centre, radius) rings). Bone weights and blend-shape deltas are copied from
    the nearest donor vertex (scalp / ponytail tube). Returns P, N, W, UV, colour, triangles (local indices)."""
    P, N, Wr, UV, C, T = [], [], [], [], [], []

    def donor(q):
        return donorW[int(np.argmin(((donorP - q) ** 2).sum(axis=1)))]

    def snap(q):
        i = int(np.argmin(((SP - q) ** 2).sum(axis=1)))
        return SP[i], SN[i]

    def flow(q, n):
        if female:
            f = tie - q
            if q[0] > 0.035:
                # front of the head: a side parting at z = -0.012; hair sweeps across toward the far side first
                side = 1.0 if q[2] > -0.012 else -1.0
                k = min(1.0, (q[0] - 0.035) / 0.035)
                f = f / max(np.linalg.norm(f), 1e-9) + np.array([0.0, -0.15, side * 1.3 * k])
        else:
            # combed back; a soft sweep away from a left parting keeps neighbouring cards parallel
            f = np.array([-1.0, -0.3, 0.12 * np.tanh((q[2] + 0.012) / 0.01)])
        f = f - n * np.dot(f, n)
        l = np.linalg.norm(f)
        return f / l if l > 1e-6 else np.array([-1.0, 0.0, 0.0])

    def ribbon(pts, nrm, width, column, shade, wrow, taper=0.5):
        base = len(P)
        m = len(pts)
        for k in range(m):
            d = pts[min(k + 1, m - 1)] - pts[max(k - 1, 0)]
            side = np.cross(nrm[k], d)
            side /= max(np.linalg.norm(side), 1e-9)
            w = width * (1.0 - taper * k / (m - 1))
            for sgn in (-1.0, 1.0):
                P.append(pts[k] + side * (w * 0.5 * sgn))
                N.append(nrm[k])
                Wr.append(wrow)
                UV.append(((column + (0.02 if sgn < 0 else 0.98)) / 4.0, k / (m - 1)))
                C.append(shade)
        for k in range(m - 1):
            a = base + 2 * k
            T.append((a, a + 1, a + 3))
            T.append((a, a + 3, a + 2))

    if os.environ.get("HAIR_DEBUG"):
        print("HAIR tie", tie, "eye", eye_c, "cap min", SP.min(axis=0), "max", SP.max(axis=0))
    ta = np.linalg.norm(np.cross(SP[STRI[:, 1]] - SP[STRI[:, 0]], SP[STRI[:, 2]] - SP[STRI[:, 0]]), axis=1)
    ncards = (2600 if hero else 1300) if female else 0   # men: the shell layers carry the short hair
    segs = 6 if female else 3
    for ci, ti in enumerate(rng.choice(len(STRI), size=ncards, p=ta / ta.sum())):
        b = rng.random(3)
        b /= b.sum()
        tri = STRI[ti]
        q = (SP[tri] * b[:, None]).sum(axis=0)
        n = SN[tri].mean(axis=0)
        n /= np.linalg.norm(n)
        L = np.linalg.norm(tie - q) * rng.uniform(1.0, 1.08) if female else rng.uniform(0.016, 0.03)
        width = rng.uniform(0.004, 0.0065) if female else rng.uniform(0.0022, 0.0038)
        lt = rng.random()                          # 0 = innermost layer .. 1 = outermost
        layer = (0.0006 + 0.0024 * lt) if female else (0.0003 + 0.0012 * lt)
        pts, nrm = [], []
        for k in range(segs + 1):
            if k > 0:
                q, n = snap(q + flow(q, n) * (L / segs))
            pts.append(q + n * (layer + (0.0015 if female else 0.0006) * k / segs))
            nrm.append(n)
            if female and k > 0 and np.linalg.norm(tie - q) < 0.008:
                break
        if len(pts) >= 2:
            ribbon(pts, nrm, width * 1.6, ci % 4, (0.72 + 0.28 * lt) * rng.uniform(0.95, 1.0), donor(pts[0]))
    if female and hero:
        # face-framing curtain: long strands from the front hairline at the temples that fall beside the face to
        # the jaw, kept outside the cheek (|z| grows as they drop), slightly back of the face plane
        eye_y = eye_c[1]
        front = SP[(SP[:, 0] > 0.045) & (np.abs(SP[:, 2]) > 0.02) & (np.abs(SP[:, 2]) < 0.046) & (SP[:, 1] > eye_y + 0.02)]
        for ci in range(320):
            q0 = front[int(rng.integers(0, len(front)))]
            sg = 1.0 if q0[2] > 0 else -1.0
            n0 = np.array([0.4, 0.3, sg * 0.86]); n0 /= np.linalg.norm(n0)
            yb = eye_y - rng.uniform(0.055, 0.085)               # tip: around the jaw line
            zr = rng.uniform(0.049, 0.056)
            m = 9
            pts, nrm = [], []
            for k in range(m + 1):
                t = k / m
                y = q0[1] + (yb - q0[1]) * t
                zz = sg * max(abs(q0[2]) + (zr - abs(q0[2])) * min(1.0, t * 2.5), abs(q0[2])) + sg * 0.006 * t * t
                xx = q0[0] + (q0[0] - 0.02 - q0[0]) * t + rng.normal(0, 0.0007) - 0.012 * t
                out = 0.0015 + 0.002 * np.sin(np.pi * t)
                p = np.array([xx, y, zz]) + n0 * out
                pts.append(p)
                nn = np.array([0.25, 0.0, sg]); nn /= np.linalg.norm(nn)
                nrm.append(nn)
            ribbon(pts, nrm, rng.uniform(0.005, 0.008), ci % 4, rng.uniform(0.78, 1.0), donor(pts[0]), taper=0.6)
    if female and pony:
        # ponytail bundle: cards wound around the tube from the tie to the tip, with a gentle twist
        for ci in range(260 if hero else 140):
            a0 = rng.uniform(0, 2 * np.pi)
            twist = rng.uniform(-0.6, 0.6)
            lift = rng.uniform(0.001, 0.004)
            end = len(pony) - int(rng.integers(0, 3))
            pts, nrm = [], []
            for k in range(1, end):
                c, r = pony[k]
                t = (k - 1) / max(end - 2, 1)
                a = a0 + twist * t
                rad = np.array([np.cos(a) * 0.9, 0.0, np.sin(a)])
                rad /= np.linalg.norm(rad)
                pts.append(c + rad * (r + lift) * np.array([0.9, 1.0, 1.15]))
                nrm.append(rad)
            if len(pts) >= 2:
                ribbon(pts, nrm, rng.uniform(0.008, 0.013), ci % 4, rng.uniform(0.8, 1.0), donor(pts[len(pts) // 2]), taper=0.7)
    return (np.array(P), np.array(N), np.array(Wr), np.array(UV), np.array(C), np.array(T, dtype=np.int64))


def grow_brow_hairs(SP, SN, SW, eyes, female, hero, rng):
    """3D eyebrows: small strand cards lying on the brow skin (SP/SN/SW: candidate skin vertices with their weights),
    rooted along the arch; inner hairs point up, the rest sweep out along the arch toward the temple; several
    overlapping layers so the brow has depth and a soft, broken edge. Same output format as grow_hair_cards."""
    P, N, Wr, UV, C, T = [], [], [], [], [], []

    def snap(y, z):
        i = int(np.argmin((SP[:, 1] - y) ** 2 + (SP[:, 2] - z) ** 2))
        return SP[i].copy(), SN[i] / np.linalg.norm(SN[i]), SW[i]
    count = (150 if hero else 70) if not female else (80 if hero else 45)
    for e in eyes:
        sg = 1.0 if e[2] > 0 else -1.0
        eye_y = e[1]
        for ci in range(count):
            lat = rng.uniform(-0.009, 0.022)                     # + toward the temple
            arch = eye_y + 0.0124 + 0.003 * np.exp(-((lat - 0.004) / 0.012) ** 2) - 0.003 * min(max(lat / 0.025, 0), 1) ** 2
            thick = (0.0028 if not female else 0.0012) - 0.0011 * min(max(lat / 0.028, 0), 1)
            y0 = arch + rng.normal(-0.2, 0.5) * thick * 0.6
            z0 = e[2] + sg * lat
            t = min(max((lat + 0.01) / 0.03, 0), 1)
            ang = (1 - t) * 1.3 + t * 0.2 + rng.normal(0, 0.12)   # angle above the lateral axis
            L = rng.uniform(0.0035, 0.0065) * (1.1 if not female else 0.9)
            pts, nrm = [], []
            p0, n0, w0 = snap(y0, z0)
            for k in range(3):
                f = k / 2.0
                yy = y0 + np.sin(ang) * L * f
                zz = z0 + sg * np.cos(ang) * L * f
                q, n, _ = snap(yy, zz)
                lift = 0.00025 + 0.00045 * np.sin(np.pi * f) + 0.0002 * rng.random()
                pts.append(q + n * lift)
                nrm.append(n)
            base = len(P)
            width = rng.uniform(0.0008, 0.0014) * (1.2 if not female else 0.7)
            col = rng.integers(0, 4)
            for k in range(3):
                d = pts[min(k + 1, 2)] - pts[max(k - 1, 0)]
                side = np.cross(nrm[k], d)
                side /= max(np.linalg.norm(side), 1e-9)
                w = width * (1.0 - 0.5 * k / 2)
                for sgn in (-1.0, 1.0):
                    P.append(pts[k] + side * (w * 0.5 * sgn))
                    N.append(nrm[k])
                    Wr.append(w0)
                    UV.append(((col + (0.02 if sgn < 0 else 0.98)) / 4.0, 0.15 + 0.85 * k / 2))
                    C.append(rng.uniform(0.55, 0.85))
            for k in range(2):
                a = base + 2 * k
                T.append((a, a + 1, a + 3))
                T.append((a, a + 3, a + 2))
    return (np.array(P), np.array(N), np.array(Wr), np.array(UV), np.array(C), np.array(T, dtype=np.int64))


def build(data, female, hero=False, target=5200, outfit="street", rig="basic"):
    swim = outfit == "swim"
    V0, faces = load_obj(os.path.join(data, "3dobjs", "base.obj"))
    V = shaped(data, V0, female)
    groups = {}
    for g, idx in faces:
        groups.setdefault(g, []).append(idx)
    VTx, uvfaces = load_obj_uv(os.path.join(data, "3dobjs", "base.obj"))

    def centroid(name):
        ids = sorted({i for f in groups[name] for i in f})
        return V[ids].mean(axis=0)

    # MH -> game axes: x_game = z_mh (forward), y = y, z_game = -x_mh; normalise height to 1
    def conv(p):
        return np.stack([p[..., 2], p[..., 1], -p[..., 0]], axis=-1)

    body_faces = groups["body"]
    body_ids = sorted({i for f in body_faces for i in f})
    ground = centroid("joint-ground")
    top = V[body_ids][:, 1].max()
    scale = 1.0 / (top - ground[1])

    def to_game(p):
        q = (p - np.array([ground[0], ground[1], ground[2]])) * scale
        return conv(q)

    J = {}
    for name, grp in [("pelvis", "joint-pelvis"), ("neck", "joint-neck"), ("head", "joint-head"),
                      ("shoulderL", "joint-l-shoulder"), ("shoulderR", "joint-r-shoulder"),
                      ("elbowL", "joint-l-elbow"), ("elbowR", "joint-r-elbow"),
                      ("handL", "joint-l-hand"), ("handR", "joint-r-hand"),
                      ("hipL", "joint-l-upper-leg"), ("hipR", "joint-r-upper-leg"),
                      ("kneeL", "joint-l-knee"), ("kneeR", "joint-r-knee"),
                      ("ankleL", "joint-l-ankle"), ("ankleR", "joint-r-ankle"),
                      ("eyeL", "joint-l-eye"), ("eyeR", "joint-r-eye"), ("mouth", "joint-mouth"), ("spine1", "joint-spine-1"),
                      ("spine2", "joint-spine-2"), ("spine3", "joint-spine-3"), ("spine4", "joint-spine-4"),
                      ("clavicleL", "joint-l-clavicle"), ("clavicleR", "joint-r-clavicle"), ("jaw", "joint-jaw"),
                      ("headTop", "joint-head-2"), ("footL2", "joint-l-foot-2"), ("footR2", "joint-r-foot-2"),
                      ("toeL", "joint-l-toe-3-1"), ("toeR", "joint-r-toe-3-1"),
                      ("fingersL", "joint-l-finger-3-1"), ("fingersR", "joint-r-finger-3-1")]:
        J[name] = to_game(centroid(grp))

    # skin weights onto game bones
    mhw = json.load(open(os.path.join(data, "rigs", "default_weights.mhw")))["weights"]
    # columns [0, NB) = basic 13-bone rig (drives region logic), [NB, NB+len(FULL)) = full skeleton
    W = np.zeros((len(V), NB + len(FULL)))
    for bname, lst in mhw.items():
        for (gb, k) in bone_map(bname):
            bi = BONES.index(gb)
            for vi, w in lst:
                W[vi, bi] += w * k
        for (gb, k) in bone_map_full(bname):
            bi = NB + FULL.index(gb)
            for vi, w in lst:
                W[vi, bi] += w * k
    for a, b in ((0, NB), (NB, NB + len(FULL))):
        s = W[:, a:b].sum(axis=1, keepdims=True)
        s[s == 0] = 1
        W[:, a:b] /= s
    # blend shapes (morph targets): body-weight / muscle deltas carried through cuts and simplification
    # as extra attribute columns so they stay aligned with every generated vertex
    g = "female" if female else "male"
    mac = os.path.join(data, "targets", "macrodetails")
    MB = NB + len(FULL)
    morph_cols = []
    for tgt in ("averagemuscle-maxweight", "averagemuscle-minweight", "maxmuscle-averageweight"):
        D = np.zeros_like(V)
        apply_target(D, os.path.join(mac, "universal-%s-young-%s.target" % (g, tgt)), 1.0)
        apply_target(D, os.path.join(mac, "universal-%s-young-averagemuscle-averageweight.target" % g), -1.0)
        morph_cols.append(conv(D * scale))
    if rig == "full":
        for D in face_morph_deltas(data, V, female) + expression_deltas(data, V):
            morph_cols.append(conv(D * scale))
    W = np.concatenate([W] + morph_cols, axis=1)

    # assemble mesh: body + eyes + hair cap
    parts = [("body", groups["body"]), ("eyeL", groups["helper-l-eye"]), ("eyeR", groups["helper-r-eye"])]
    if hero:
        parts += [("teeth", groups["helper-upper-teeth"]), ("teeth", groups["helper-lower-teeth"]),
                  ("tongue", groups["helper-tongue"])]
        for g in ("helper-l-eyelashes-2", "helper-r-eyelashes-2"):   # upper lashes only
            parts.append(("lashes", groups[g]))
    tri, tri_part = [], []
    for pname, fl in parts:
        for f in fl:
            for k in range(1, len(f) - 1):
                tri.append((f[0], f[k], f[k + 1]))
                tri_part.append(pname)
    tri = np.array(tri)
    used = sorted({i for t in tri for i in t})
    remap = {o: n for n, o in enumerate(used)}
    P = to_game(V[used])
    Wu = W[used]
    T = np.array([[remap[i] for i in t] for t in tri])
    part = np.array(tri_part)
    # eyes & hair helpers: rigid to the head
    for pname in ("eyeL", "eyeR", "teeth", "tongue", "lashes"):
        ids = np.unique(T[part == pname])
        Wu[ids, :MB] = 0
        Wu[ids, BONES.index("head")] = 1
        Wu[ids, NB + FULL.index({"tongue": "jaw", "eyeL": "eyeL", "eyeR": "eyeR"}.get(pname, "head"))] = 1


    # ---- regions: clothing borders are cut into the mesh along smooth lines, then each triangle is labelled
    def proj_t(p, a, b):
        d = b - a
        return np.clip(((p - a) @ d) / (d @ d), -1, 2)

    waist_y = J["pelvis"][1] + 0.045
    neck_y = J["neck"][1] - 0.004

    def neckline(p):
        # crew neck: dips toward the front
        fwd = np.clip((p[..., 0] - J["neck"][0]) / 0.045, 0, 1)
        return neck_y - 0.016 * fwd ** 1.5

    def wsum(Wm, names):
        return Wm[:, [BONES.index(n) for n in names]].sum(axis=1)

    cuts = [(lambda P_, W_: P_[:, 1] - neckline(P_), lambda P_, W_: wsum(W_, ["head", "torso"]) > 0.4),
            (lambda P_, W_: P_[:, 1] - waist_y, lambda P_, W_: wsum(W_, ["torso", "hips", "legL", "legR"]) > 0.6)]
    for sd in ("L", "R"):
        cuts += [(lambda P_, W_, sd=sd: proj_t(P_, J["shoulder" + sd], J["elbow" + sd]) - 0.42,
                  lambda P_, W_, sd=sd: wsum(W_, ["arm" + sd, "elbow" + sd]) > 0.6),
                 (lambda P_, W_, sd=sd: proj_t(P_, J["elbow" + sd], J["hand" + sd]) - 0.93,
                  lambda P_, W_, sd=sd: wsum(W_, ["elbow" + sd]) > 0.6),
                 (lambda P_, W_, sd=sd: proj_t(P_, J["hip" + sd], J["knee" + sd]) - 0.45,
                  lambda P_, W_, sd=sd: wsum(W_, ["leg" + sd, "knee" + sd]) > 0.6),
                 (lambda P_, W_, sd=sd: P_[:, 1] - (J["ankle" + sd][1] + 0.012),
                  lambda P_, W_, sd=sd: wsum(W_, ["knee" + sd, "foot" + sd]) > 0.6)]
    eye_c = J["eyeL"]

    def hair_field(P_):
        # height above the hairline: forehead with slightly receding temples, sideburns, above the ears, nape
        dx = P_[:, 0] - eye_c[0]
        az = np.abs(P_[:, 2])
        xs = [-0.2, -0.082, -0.07, -0.044, -0.037, -0.03, -0.022, -0.017, 0.05]
        if female:
            ys = [-0.058, -0.058, -0.03, 0.014, -0.012, -0.012, 0.034, 0.036, 0.036]
        else:
            ys = [-0.05, -0.05, -0.02, 0.014, -0.014, -0.014, 0.038, 0.04, 0.04]
        hl = np.interp(dx, xs, ys) + 0.0025 * np.clip(az / 0.035, 0, 1) ** 2 * (dx > -0.022)
        return (P_[:, 1] - eye_c[1]) - hl

    cuts.append((lambda P_, W_: hair_field(P_), lambda P_, W_: W_[:, BONES.index("head")] > 0.3))

    # ---- swimwear: bikini top band with cups, high-cut bikini brief (female); trunks reuse the pants line
    tw = Wu[:, BONES.index("torso")]
    chest = (tw > 0.5) & (np.abs(P[:, 2]) > 0.025) & (np.abs(P[:, 2]) < 0.075) & (P[:, 1] < neck_y - 0.06) & (P[:, 1] > neck_y - 0.22)
    bust = P[chest][np.argmax(P[chest][:, 0])] if chest.any() else J["spine1"]
    bust_y, bust_z = float(bust[1]), float(abs(bust[2]))
    J["breastL"] = np.array([float(bust[0]) - 0.04, bust_y, -bust_z])
    J["breastR"] = np.array([float(bust[0]) - 0.04, bust_y, bust_z])
    for k in (1, 2, 3):
        J["pony%d" % k] = J["head"].copy()
    cx = float(J["spine1"][0]) + 0.02
    mid = (np.abs(P[:, 2]) < 0.01) & (wsum(Wu, ["hips", "legL", "legR"]) > 0.5) & (P[:, 1] < J["pelvis"][1])
    crotch_y = float(P[mid][:, 1].min()) if mid.any() else float(J["pelvis"][1]) - 0.06

    def front(P_):
        return np.clip((P_[:, 0] - cx) / 0.05 + 0.5, 0, 1)

    def top_lo(P_):
        fr = front(P_)
        return bust_y - 0.028 * fr - 0.012 * (1 - fr)

    def top_hi(P_):
        fr = front(P_)
        cup = np.exp(-((np.abs(P_[:, 2]) - bust_z) / 0.03) ** 2)
        return (bust_y + 0.004 + 0.018 * cup) * fr + (bust_y + 0.006) * (1 - fr)

    def brief_top(P_):
        side = 1 - front(P_) * (1 - front(P_)) * 4      # 0 at the side, 1 front/back
        return J["pelvis"][1] + 0.024 - 0.008 * side

    def brief_leg(P_):
        fr = front(P_)
        lat = np.clip((np.abs(P_[:, 2]) - 0.02) / 0.06, 0, 1) ** 1.3
        return crotch_y + lat * (0.062 * fr + 0.036 * (1 - fr))

    if swim and female:
        torso_m = lambda P_, W_: wsum(W_, ["torso"]) > 0.45
        low_m = lambda P_, W_: wsum(W_, ["torso", "hips", "legL", "legR"]) > 0.6
        cuts += [(lambda P_, W_: P_[:, 1] - top_lo(P_), torso_m), (lambda P_, W_: P_[:, 1] - top_hi(P_), torso_m),
                 (lambda P_, W_: P_[:, 1] - brief_top(P_), low_m), (lambda P_, W_: P_[:, 1] - brief_leg(P_), low_m)]
    for fn_, mk in cuts:
        P, Wu, T, part = cut_mesh(P, Wu, T, part, fn_(P, Wu), mk(P, Wu))
    N0 = vertex_normals(P, T)
    head_w = Wu[:, BONES.index("head")]

    def classify(p, w):
        b = BONES[int(np.argmax(w[:NB]))]
        if b in ("head", "torso", "hips"):
            if p[1] > neckline(p):
                return "skin"
            return "shirt" if p[1] > waist_y else "pants"
        if b in ("legL", "legR") and p[1] > waist_y - 0.02:
            return "shirt" if p[1] > waist_y else "pants"
        if b in ("armL", "armR"):
            sd = b[-1]
            t = proj_t(p, J["shoulder" + sd], J["elbow" + sd])
            if p[1] > J["shoulder" + sd][1] - 0.01 and t < 0.1:
                return "shirt"
            return "sleeve" if t < 0.42 else "upperArmLow"
        if b in ("elbowL", "elbowR"):
            sd = b[-1]
            return "forearm" if proj_t(p, J["elbow" + sd], J["hand" + sd]) < 0.93 else "skin"
        if b in ("legL", "legR"):
            sd = b[-1]
            return "pants" if proj_t(p, J["hip" + sd], J["knee" + sd]) < 0.45 else "thighLow"
        if b in ("kneeL", "kneeR", "footL", "footR"):
            sd = b[-1]
            return "shoes" if p[1] < J["ankle" + sd][1] + 0.012 else "shin"
        return "skin"

    def classify_swim(p, w):
        lab = classify(p, w)
        if lab == "skin" or not swim:
            return lab
        if not female:
            return "pants" if lab == "pants" else "skin"     # board shorts, bare chest and feet
        p1 = p[None, :]
        b = BONES[int(np.argmax(w[:NB]))]
        if b == "torso" and top_lo(p1)[0] < p[1] < top_hi(p1)[0]:
            return "shirt"
        if b in ("hips", "torso", "legL", "legR") and brief_leg(p1)[0] < p[1] < brief_top(p1)[0]:
            return "pants"
        return "skin"

    flab = np.empty(len(T), dtype=object)
    for fi, (t, pn) in enumerate(zip(T, part)):
        if pn == "body":
            flab[fi] = classify_swim(P[t].mean(axis=0), Wu[t].mean(axis=0))
        else:
            flab[fi] = {"eyeL": "eyes", "eyeR": "eyes", "teeth": "teeth", "tongue": "teeth", "lashes": "lashes"}[pn]
    region = np.full(len(P), "skin", dtype=object)
    for fi, t in enumerate(T):
        if flab[fi] != "skin":
            region[t] = flab[fi]
    # border vertices: touched by faces of more than one label
    lab_sets = [set() for _ in range(len(P))]
    for fi, t in enumerate(T):
        for v in t:
            lab_sets[v].add(flab[fi])
    multi = np.array([len(x) > 1 for x in lab_sets])

    EUV = np.zeros((len(P), 2))
    EYE = np.zeros(len(P), dtype=bool)
    # vertex colours: eyes (sclera / limbal ring / iris / pupil), brows, lips, cheeks, teeth, lashes
    C = np.ones((len(P), 4))
    rng = np.random.default_rng(7 if female else 3)
    iris_a = np.array([0.36, 0.22, 0.11]) if not female else np.array([0.3, 0.2, 0.1])
    iris_b = np.array([0.46, 0.31, 0.15])
    for pname in ("eyeL", "eyeR"):
        ids = np.unique(T[part == pname])
        c = P[ids].mean(axis=0)
        d = (P[ids] - c) / np.linalg.norm(P[ids] - c, axis=1, keepdims=True)
        f = d[:, 0]   # forward
        col = np.zeros((len(ids), 4)); col[:, 3] = 1
        sclera = np.array([0.95, 0.93, 0.9])
        edge = np.array([0.9, 0.78, 0.76])
        k = np.clip((0.5 - f) / 0.7, 0, 1)[:, None]
        col[:, :3] = sclera * (1 - k) + edge * k
        ring = (f > 0.76) & (f <= 0.8)
        iris = (f > 0.8) & (f <= 0.955)
        t = np.clip((f - 0.8) / 0.155, 0, 1)[:, None]
        col[ring, :3] = [0.12, 0.08, 0.05]
        col[iris, :3] = (iris_a * (1 - t) + iris_b * t)[iris]
        col[f > 0.955, :3] = [0.02, 0.02, 0.02]
        # textures carry the colour (iris_*.png); vertex colour = eyelid shadow + darker corners
        shade = 1 - 0.55 * np.clip((d[:, 1] - 0.15) / 0.55, 0, 1) - 0.25 * np.clip((0.55 - f) / 0.5, 0, 1)
        col[:, :3] = np.clip(shade, 0.25, 1)[:, None]
        C[ids] = col
        EUV[ids, 0] = 0.5 + d[:, 2] * 0.5 * (1 if pname == "eyeL" else -1)
        EUV[ids, 1] = 0.5 - d[:, 1] * 0.5
        EYE[ids] = True
        region[ids] = "eyes"
    eye_y = J["eyeL"][1]
    eye_x = J["eyeL"][0]
    not_eye = np.array([r != "eyes" for r in region])
    skin_head = (head_w > 0.5) & not_eye & (part_of_vertex(T, part, len(P)) == "body")

    def blend(mask_w, colr):
        w = np.clip(mask_w, 0, 1)[:, None]
        C[:, :3] = C[:, :3] * (1 - w) + np.array(colr) * w

    # skin colour zones (brows, lips, flushes, under-eyes, stubble, mottling) live in the baked skin atlas
    # (tools/bake_skin.py); vertex colour keeps eyes, teeth, lashes, the hairline and the cavity AO
    if hero:
        for pname, colr, reg in (("teeth", [0.92, 0.9, 0.84], "teeth"), ("tongue", [0.75, 0.38, 0.38], "teeth"),
                                 ("lashes", [0.9, 0.9, 0.9], "lashes")):
            ids = np.unique(T[part == pname])
            C[ids, :3] = colr
            region[ids] = reg
    # hairline density falloff: skin just under the hairline darkens like thinning hair
    hfp = hair_field(P)
    w = np.exp(-(np.minimum(hfp, 0) / 0.0035) ** 2) * (hfp > -0.012) * skin_head
    C[:, :3] *= (1 - 0.32 * w[:, None])

    # ---- simplify (body only; eyes and hair keep their topology), face 6x more important
    imp = np.ones(len(P))
    imp[head_w > 0.5] = 12.0
    hands = (Wu[:, BONES.index("elbowL")] + Wu[:, BONES.index("elbowR")]) > 0.5
    imp[hands] = 2.0
    body_mask = part == "body"
    if hero:
        Tb, Fb = T[body_mask], flab[body_mask]
    else:
        Tb, idx = simplify(P, T[body_mask], target=target, importance=imp, protect=multi)
        Fb = flab[body_mask][idx]
    T2 = np.concatenate([Tb, T[~body_mask]])
    F2 = np.concatenate([Fb, flab[~body_mask]])
    keep = np.unique(T2)
    rm = -np.ones(len(P), dtype=np.int64)
    rm[keep] = np.arange(len(keep))
    T2 = rm[T2]
    P2, W2, C2, R2, M2 = P[keep].copy(), Wu[keep], C[keep], region[keep], multi[keep]
    Pref = P2.copy()   # on the skin surface (before shoe smoothing and cloth offsets): for texture projection
    EUV2, EYE2 = EUV[keep], EYE[keep]
    N2 = vertex_normals(P2, T2)
    # make every triangle wind counter-clockwise around its outward vertex normal
    fn = tri_normals(P2, T2)
    avgn = N2[T2].sum(axis=1)
    flip = (fn * avgn).sum(axis=1) < 0
    T2[flip] = T2[flip][:, [0, 2, 1]]

    # shoes: melt the toes into one smooth shoe shape (Laplacian smoothing inside the shoe region)
    nb = [set() for _ in range(len(P2))]
    for t in T2[F2 != "eyes"]:
        for i in range(3):
            nb[t[i]].update((t[(i + 1) % 3], t[(i + 2) % 3]))
    shoe_v = np.unique(T2[F2 == "shoes"])
    inner = [v for v in shoe_v if not M2[v]]
    for _ in range(14):
        newp = {v: P2[list(nb[v])].mean(axis=0) for v in inner if nb[v]}
        for v, q in newp.items():
            P2[v] = P2[v] * 0.4 + q * 0.6
    N2 = vertex_normals(P2, T2)
    # cloth has thickness: push garments off the skin (borders take the larger offset -> a hem step)
    off = np.zeros(len(P2))
    offs = (("shirt", 0.0034), ("sleeve", 0.0034), ("pants", 0.003), ("shoes", 0.0075))
    if swim:
        offs = (("shirt", 0.0014), ("pants", 0.0015 if female else 0.0042))
    for lab, d in offs:
        ids = T2[F2 == lab].ravel()
        np.maximum.at(off, ids, d)
    P2 += N2 * off[:, None]
    # baked ambient occlusion (vertex alpha): multi-scale cavity from Laplacian smoothing - eye sockets,
    # nostrils, lips, ears, armpits, between the legs and garment hems darken under sky light
    C2[:, 3] *= cavity_ao(P2, T2[F2 != "eyes"], N2, EYE2)
    if os.environ.get("DEBUG_NPZ"):
        np.savez(os.environ["DEBUG_NPZ"], P=P2, T=T2, F=F2.astype(str), N=N2, W=W2, eye=J["eyeL"], neck=J["neck"], head=J["head"])

    # hair: the scalp above the hairline copied and lifted off the head, thicker toward the crown
    hf = hair_field(P2)
    scalp = (W2[:, BONES.index("head")] > 0.3) & (hf >= -1e-6) & np.array([r not in ("eyes", "teeth", "lashes") for r in R2])
    body_face = np.isin(F2, ["skin"])
    cap_tris = T2[body_face & scalp[T2].all(axis=1)]
    cap_ids = np.unique(cap_tris)
    cmap = -np.ones(len(P2), dtype=np.int64)
    cmap[cap_ids] = np.arange(len(cap_ids)) + len(P2)
    crown = (0.011 if female else 0.0065)
    dyc = P2[cap_ids, 1] - eye_c[1]
    thick = 0.0016 + crown * np.clip((dyc - 0.01) / 0.045, 0, 1) ** 1.2 * np.clip(hf[cap_ids] / 0.008, 0, 1)
    # hug the skin near the hairline (distance to the cap border, so vertical and horizontal edges both close)
    edge_cnt = {}
    for t in cap_tris:
        for i in range(3):
            e = (min(t[i], t[(i + 1) % 3]), max(t[i], t[(i + 1) % 3]))
            edge_cnt[e] = edge_cnt.get(e, 0) + 1
    bverts = np.unique([v for e, c in edge_cnt.items() if c == 1 for v in e])
    if len(bverts):
        bp = P2[bverts]
        dist = np.array([np.sqrt(((bp - P2[v]) ** 2).sum(axis=1)).min() for v in cap_ids])
        thick *= np.clip(dist / 0.009, 0.18, 1.0) ** 0.8
    hrng = np.random.default_rng(11)
    hc = np.ones((len(cap_ids), 4))
    hc[:, :3] *= (0.86 + 0.14 * hrng.random((len(cap_ids), 1)))
    P2 = np.concatenate([P2, P2[cap_ids] + N2[cap_ids] * thick[:, None]])
    N2 = np.concatenate([N2, N2[cap_ids]])
    W2 = np.concatenate([W2, W2[cap_ids]])
    C2 = np.concatenate([C2, hc])
    R2 = np.concatenate([R2, np.array(["hair"] * len(cap_ids), dtype=object)])
    T2 = np.concatenate([T2, cmap[cap_tris]])
    F2 = np.concatenate([F2, np.array(["hair"] * len(cap_tris), dtype=object)])
    cap_layer = np.arange(len(P2) - len(cap_ids), len(P2))
    cap_tris_local = cmap[cap_tris] - cap_layer[0]
    # ---- shell hair: stacked offset copies of the cap; the shader keeps, per layer, only the strands long enough to
    # reach it (alpha test against a strand-length texture), combed back and down with height -> a dense hair volume
    NL = 10 if female else 14
    shell_len = (0.003 if female else 0.0046) * np.clip(dist / 0.009, 0.25, 1.0) ** 0.7 if len(bverts) else np.full(len(cap_ids), 0.004)
    c0 = P2[cap_layer].mean(axis=0)
    rel = P2[cap_layer] - c0
    shell_uv0 = np.stack([np.arctan2(rel[:, 2], rel[:, 0]) * 0.075, P2[cap_layer, 1]], 1)
    shell_start = len(P2)
    sP, sN, sW, sC, sT, sUV = [], [], [], [], [], []
    for li in range(NL):
        h = (li + 1) / NL
        sP.append(P2[cap_layer] + N2[cap_layer] * (shell_len * h)[:, None])
        sN.append(N2[cap_layer]); sW.append(W2[cap_layer])
        cc = np.ones((len(cap_layer), 4)); cc[:, 3] = h
        sC.append(cc)
        sT.append(cap_tris_local + shell_start + li * len(cap_layer))
        sUV.append(shell_uv0)
    P2 = np.concatenate([P2] + sP); N2 = np.concatenate([N2] + sN); W2 = np.concatenate([W2] + sW)
    C2 = np.concatenate([C2] + sC)
    R2 = np.concatenate([R2, np.array(["hair"] * (NL * len(cap_layer)), dtype=object)])
    T2 = np.concatenate([T2] + sT)
    F2 = np.concatenate([F2, np.array(["hairShell"] * (NL * len(cap_tris_local)), dtype=object)])
    shell_uv = np.concatenate(sUV)
    pony_rings, pony_ids = [], np.zeros(0, dtype=np.int64)
    if female:
        # ponytail: a tapered tube from the back of the head down over the upper back
        body_pts = P2[:len(keep)]
        def back_x(y):
            m = (np.abs(body_pts[:, 1] - y) < 0.006) & (np.abs(body_pts[:, 2]) < 0.015)
            return body_pts[m, 0].min() if m.any() else None
        y0 = eye_c[1] + 0.012
        segs, rings = 12, 16
        path = []
        for k in range(rings):
            t = k / (rings - 1)
            y = y0 - 0.17 * t
            bx = back_x(y)
            bx = (eye_c[0] - 0.105) if bx is None else bx
            path.append(np.array([bx - 0.016 - 0.012 * math.sin(t * math.pi * 0.8), y, 0.0]))
        base = len(P2)
        newP, newN = [], []
        for k, c in enumerate(path):
            t = k / (rings - 1)
            r = (0.019 if k > 0 else 0.012) * (1 - 0.75 * t ** 1.4) + 0.002
            if k == 1:
                r = 0.011          # hair tie pinch
            pony_rings.append((c, r))
            for j in range(segs):
                a = j / segs * 2 * math.pi
                nn = np.array([math.cos(a) * 0.9, 0.0, math.sin(a)])
                newP.append(c + nn * r * np.array([0.9, 1, 1.15]))
                newN.append(nn / np.linalg.norm(nn))
        tip = len(newP)
        newP.append(path[-1] + np.array([0, -0.01, 0])); newN.append(np.array([0, -1.0, 0]))
        tris = []
        for k in range(rings - 1):
            for j in range(segs):
                a0, a1 = base + k * segs + j, base + k * segs + (j + 1) % segs
                b0, b1 = a0 + segs, a1 + segs
                tris += [(a0, b0, b1), (a0, b1, a1)]
        for j in range(segs):
            tris.append((base + (rings - 1) * segs + j, base + tip, base + (rings - 1) * segs + (j + 1) % segs))
        tris = np.array(tris)
        nP = np.array(newP)
        hw = np.zeros((len(nP), W2.shape[1])); hw[:, BONES.index("head")] = 1
        # hair simulation chain: head -> pony1 (tie) -> pony2 -> pony3 (tip)
        nodes = [(0, "head"), (1, "pony1"), (6, "pony2"), (11, "pony3")]
        for k in (1, 2, 3):
            J["pony%d" % k] = path[nodes[k][0]].copy()
        ring_k = [k for k in range(rings) for _ in range(segs)] + [rings - 1]
        for vi, k in enumerate(ring_k):
            for (k0, b0), (k1, b1) in zip(nodes[:-1], nodes[1:]):
                if k0 <= k <= k1:
                    t = (k - k0) / (k1 - k0)
                    hw[vi, NB + FULL.index(b0)] += 1 - t
                    hw[vi, NB + FULL.index(b1)] += t
                    break
            else:
                hw[vi, NB + FULL.index("pony3")] = 1
        pony_ids = np.arange(len(P2), len(P2) + len(nP))
        P2 = np.concatenate([P2, nP]); N2 = np.concatenate([N2, np.array(newN)])
        W2 = np.concatenate([W2, hw])
        pc = np.ones((len(nP), 4)); pc[:, :3] *= (0.86 + 0.14 * hrng.random((len(nP), 1)))
        C2 = np.concatenate([C2, pc])
        R2 = np.concatenate([R2, np.array(["hair"] * len(nP), dtype=object)])
        # wind so normals point outward
        fn = tri_normals(P2, tris)
        flip = (fn * N2[tris].sum(axis=1)).sum(axis=1) < 0
        tris[flip] = tris[flip][:, [0, 2, 1]]
        T2 = np.concatenate([T2, tris])
        F2 = np.concatenate([F2, np.array(["hair"] * len(tris), dtype=object)])

    # ---- hair cards over the cap (and around the ponytail)
    card_uv, card_start = None, len(P2)
    if rig == "full":
        C2[cap_layer, :3] *= 0.6     # the cap becomes the dark under-layer between cards
        donors = np.concatenate([cap_layer, pony_ids])
        cP, cN, cW, cUV, cC, cT = grow_hair_cards(P2[cap_layer], N2[cap_layer], cap_tris_local, P2[donors], W2[donors],
                                                  female, hero, eye_c, J.get("pony1"), pony_rings,
                                                  np.random.default_rng(29 if female else 17))
        cc = np.ones((len(cP), 4))
        cc[:, :3] = cC[:, None]
        P2 = np.concatenate([P2, cP]); N2 = np.concatenate([N2, cN]); W2 = np.concatenate([W2, cW])
        C2 = np.concatenate([C2, cc])
        R2 = np.concatenate([R2, np.array(["hair"] * len(cP), dtype=object)])
        T2 = np.concatenate([T2, cT + card_start])
        F2 = np.concatenate([F2, np.array(["hairCards"] * len(cT), dtype=object)])
        card_uv = cUV
    sec_of_face = np.array([SECTIONS.index(x) for x in F2])

    # 4 strongest bones per vertex
    MD = W2[:, MB:].reshape(len(W2), -1, 3).transpose(1, 0, 2)      # (morphs, verts, 3)
    morphs = []
    for k in range(len(MD)):
        dn = vertex_normals(P2 + MD[k], T2) - N2
        if card_uv is not None and len(card_uv):
            dn[card_start:card_start + len(card_uv)] = 0   # strand cards keep their scalp-outward shading normals
        dn[shell_start:shell_start + len(shell_uv)] = 0
        morphs.append((MD[k], dn))

    # MakeHuman UV atlas on the body (skin textures): project every body face onto the base mesh charts and
    # split vertices on chart seams (normals and blend shapes were computed on the welded mesh, so no seams show)
    refP = to_game(V)
    refTri, refUVc, refIsl = [], [], []
    isl_of_face = uv_islands(uvfaces, len(VTx))
    for fi, (vi, ti) in enumerate(uvfaces):
        for kq in range(1, len(vi) - 1):
            refTri.append((vi[0], vi[kq], vi[kq + 1]))
            refUVc.append([VTx[ti[0]], VTx[ti[kq]], VTx[ti[kq + 1]]])
            refIsl.append(isl_of_face[fi])
    refTri, refUVc, refIsl = np.array(refTri), np.array(refUVc), np.array(refIsl)
    refUVc[..., 1] = 1.0 - refUVc[..., 1]          # image rows top-down
    body_secs = [x for x in SECTIONS if x not in ("eyes", "hair", "teeth", "lashes", "hairCards", "hairShell")]
    fmask = np.isin(F2, body_secs)
    Pproj = np.concatenate([Pref, P2[len(Pref):]])
    fids, uk, inv, kuv = project_mh_uv(Pproj, T2, fmask, refP, refUVc, refTri, refIsl)
    first = {}
    newid = np.zeros(len(uk), dtype=np.int64)
    extra = []
    for i, v in enumerate(uk):
        if v not in first:
            first[v] = i
            newid[i] = v
        else:
            newid[i] = len(P2) + len(extra)
            extra.append(v)
    extra = np.array(extra, dtype=np.int64)
    T2[fids] = newid[inv].reshape(-1, 3)
    if len(extra):
        P2 = np.concatenate([P2, P2[extra]]); N2 = np.concatenate([N2, N2[extra]])
        W2 = np.concatenate([W2, W2[extra]]); C2 = np.concatenate([C2, C2[extra]])
        morphs = [(np.concatenate([dp, dp[extra]]), np.concatenate([dn, dn[extra]])) for dp, dn in morphs]
    mhuv = np.full((len(P2), 2), -1.0)
    mhuv[newid] = kuv
    print("  uv atlas: %d body faces, %d seam splits" % (len(fids), len(extra)))
    W2 = W2[:, NB:MB] if rig == "full" else W2[:, :NB]
    bi = np.argsort(-W2, axis=1)[:, :4]
    bw = np.take_along_axis(W2, bi, axis=1)
    bw /= np.maximum(bw.sum(axis=1, keepdims=True), 1e-9)

    # cylindrical UVs (fabric detail) around the vertical axis
    ang = np.arctan2(P2[:, 2], P2[:, 0]) / (2 * math.pi) + 0.5
    uv = np.stack([ang * 3.0, P2[:, 1] * 6.0], axis=1)
    ne = len(EYE2)
    uv[:ne][EYE2] = EUV2[EYE2]
    uv = np.concatenate([uv, np.zeros((len(P2) - len(uv), 2))]) if len(uv) < len(P2) else uv
    if card_uv is not None and len(card_uv):
        uv[card_start:card_start + len(card_uv)] = card_uv
    uv[shell_start:shell_start + len(shell_uv)] = shell_uv
    # body: MakeHuman atlas (skin textures); garments get their tiling fabric UVs in the shader (uvMode 4)
    hasuv = mhuv[:, 0] >= 0
    uv[hasuv] = mhuv[hasuv]

    joints = {k: [round(float(x), 5) for x in v] for k, v in J.items()}
    header = {
        "bones": FULL if rig == "full" else BONES, "parents": FULL_PARENT if rig == "full" else None, "sections": SECTIONS, "morphs": ["heavy", "thin", "muscle"] + FACE_MORPHS + [e[0] for e in EXPR_MORPHS] if rig == "full" else [], "joints": joints, "vertexCount": int(len(P2)),
        "sectionCounts": [int((sec_of_face == k).sum() * 3) for k in range(len(SECTIONS))],
        "female": female,
    }
    print(("female" if female else "male"), "verts", len(P2), "tris", len(T2), {s: header["sectionCounts"][i] // 3 for i, s in enumerate(SECTIONS)})
    if rig == "full":
        header["_morphs"] = morphs
    return header, P2, N2, uv, C2, bi, bw, T2, sec_of_face


def write(path, header, P, N, uv, C, bi, bw, T, sec):
    morphs = header.pop("_morphs", [])
    hj = json.dumps(header).encode()
    with open(path, "wb") as f:
        f.write(b"NLHM")
        f.write(struct.pack("<I", len(hj)))
        f.write(hj)
        f.write(P.astype("<f4").tobytes())
        f.write(N.astype("<f4").tobytes())
        f.write(uv.astype("<f4").tobytes())
        f.write(C.astype("<f4").tobytes())
        f.write(bi.astype("<u2").tobytes())
        f.write(bw.astype("<f4").tobytes())
        for k in range(len(header["sections"])):
            f.write(T[sec == k].astype("<u4").tobytes())
        for dp, dn in morphs:     # blend shapes: position and normal deltas
            f.write(dp.astype("<f4").tobytes())
            f.write(dn.astype("<f4").tobytes())


PARENT = {"hips": None, "torso": "hips", "head": "torso", "armL": "torso", "elbowL": "armL", "armR": "torso",
          "elbowR": "armR", "legL": "hips", "kneeL": "legL", "footL": "kneeL", "legR": "hips", "kneeR": "legR",
          "footR": "kneeR"}


def joint_world(J):
    p = J["pelvis"]
    return {"hips": p, "torso": p + np.array([0, 0.06, 0]), "head": J["neck"],
            "armL": J["shoulderL"], "elbowL": J["elbowL"], "armR": J["shoulderR"], "elbowR": J["elbowR"],
            "legL": J["hipL"], "kneeL": J["kneeL"], "footL": J["ankleL"],
            "legR": J["hipR"], "kneeR": J["kneeR"], "footR": J["ankleR"]}


def write_glb(path, header, P, N, uv, C, bi, bw, T, sec):
    """glTF 2.0 binary: one skinned mesh (a primitive per clothing section) + 13-joint skeleton."""
    Jw = {k: np.array(v) for k, v in header["joints"].items()}
    jw = joint_world(Jw)
    blobs = []
    views, accessors = [], []

    def add(arr, target=None, comp=5126, typ="VEC3", minmax=False):
        data = arr.tobytes()
        off = sum(len(b) for b in blobs)
        pad = (-len(data)) % 4
        blobs.append(data + b"\0" * pad)
        v = {"buffer": 0, "byteOffset": off, "byteLength": len(data)}
        if target:
            v["target"] = target
        views.append(v)
        cnt = arr.shape[0]
        a = {"bufferView": len(views) - 1, "componentType": comp, "count": int(cnt), "type": typ}
        if minmax:
            a["min"] = [float(x) for x in arr.min(axis=0)]
            a["max"] = [float(x) for x in arr.max(axis=0)]
        accessors.append(a)
        return len(accessors) - 1

    pos = add(P.astype("<f4"), 34962, minmax=True)
    nrm = add(N.astype("<f4"), 34962)
    tex = add(uv.astype("<f4"), 34962, typ="VEC2")
    col = add(C.astype("<f4"), 34962, typ="VEC4")
    jnt = add(bi.astype("<u2"), 34962, comp=5123, typ="VEC4")
    wgt = add(bw.astype("<f4"), 34962, typ="VEC4")
    prims, mats = [], []
    for k, name in enumerate(header["sections"]):
        tris = T[sec == k]
        if len(tris) == 0:
            continue
        ind = add(tris.reshape(-1).astype("<u4"), 34963, comp=5125, typ="SCALAR")
        mats.append({"name": name, "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 0.6}})
        prims.append({"attributes": {"POSITION": pos, "NORMAL": nrm, "TEXCOORD_0": tex, "COLOR_0": col,
                                     "JOINTS_0": jnt, "WEIGHTS_0": wgt}, "indices": ind, "material": len(mats) - 1})
    # joints: identity rotations, translations relative to the parent
    nodes = []
    idx = {b: i for i, b in enumerate(BONES)}
    for b in BONES:
        par = PARENT[b]
        t = jw[b] - (jw[par] if par else 0)
        n = {"name": b, "translation": [float(x) for x in t]}
        kids = [idx[c] for c in BONES if PARENT[c] == b]
        if kids:
            n["children"] = kids
        nodes.append(n)
    ibm = []
    for b in BONES:
        m = np.eye(4)
        m[:3, 3] = -jw[b]
        ibm.append(m.T.reshape(-1))   # column-major
    ibm_acc = add(np.array(ibm, dtype="<f4"), None, typ="MAT4")
    mesh_node = len(nodes)
    nodes.append({"name": "Body", "mesh": 0, "skin": 0})
    root = len(nodes)
    nodes.append({"name": "Human", "children": [idx["hips"], mesh_node]})
    gl = {"asset": {"version": "2.0", "generator": "NEON LEGACY make_human.py (MakeHuman CC0 assets)"},
          "scene": 0, "scenes": [{"nodes": [root]}], "nodes": nodes,
          "meshes": [{"name": "Body", "primitives": prims}], "materials": mats,
          "skins": [{"joints": list(range(len(BONES))), "skeleton": idx["hips"], "inverseBindMatrices": ibm_acc}],
          "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": sum(len(b) for b in blobs)}]}
    js = json.dumps(gl).encode()
    js += b" " * ((-len(js)) % 4)
    binb = b"".join(blobs)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(binb)))
        f.write(struct.pack("<II", len(js), 0x4E4F534A))
        f.write(js)
        f.write(struct.pack("<II", len(binb), 0x004E4942))
        f.write(binb)


if __name__ == "__main__":
    data, out = sys.argv[1], sys.argv[2]
    glb_dir = os.environ.get("GLB_OUT")
    for fem in (False, True):
        for hero in (False, True):
            res = build(data, fem, hero=hero, target=int(sys.argv[3]) if len(sys.argv) > 3 else 5200)
            name = "human_%s%s" % ("female" if fem else "male", "_hero" if hero else "")
            if glb_dir:
                write_glb(os.path.join(glb_dir, name + ".glbdata"), *res)
            write(os.path.join(out, name + ".bin"), *res)
        res = build(data, fem, hero=False, target=int(sys.argv[3]) if len(sys.argv) > 3 else 5200, outfit="swim")
        write(os.path.join(out, "human_%s_swim.bin" % ("female" if fem else "male")), *res)
