"""USD(C) -> GLB with world-baked meshes, one node per mesh (named after its part), PBR materials with textures.
Lamps and lamp glass are split into front / rear materials (by z) so the game can tell head from tail lamps.
usage: usd2glb.py <stage.usdc> <out.glb>"""
import io, json, os, struct, sys
import numpy as np
from PIL import Image
from pxr import Usd, UsdGeom, UsdShade, Gf

src, dst = sys.argv[1], sys.argv[2]
base = os.path.dirname(os.path.abspath(src))
st = Usd.Stage.Open(src)
mpu = UsdGeom.GetStageMetersPerUnit(st)
cache = UsdGeom.XformCache(0)

def shader_inputs(mat):
    out = {}
    sh = mat.ComputeSurfaceSource()[0]
    if not sh: return out
    for i in sh.GetInputs():
        nm = i.GetBaseName()
        if i.HasConnectedSource():
            s = i.GetConnectedSources()[0][0]
            t = UsdShade.Shader(s.source.GetPrim())
            f = t.GetInput("file")
            if f and f.Get():
                out[nm] = ("tex", f.Get().path)
                continue
        out[nm] = ("val", i.Get())
    return out

parts = []   # (name, matname, P, N, UV)
for p in st.Traverse():
    if not p.IsA(UsdGeom.Mesh): continue
    if UsdGeom.Imageable(p).ComputeVisibility() == "invisible": continue
    m = UsdGeom.Mesh(p)
    pts = np.array(m.GetPointsAttr().Get() or [], np.float64)
    if len(pts) == 0: continue
    cnt = np.array(m.GetFaceVertexCountsAttr().Get(), np.int64)
    idx = np.array(m.GetFaceVertexIndicesAttr().Get(), np.int64)
    W = np.array(cache.GetLocalToWorldTransform(p), np.float64).T   # column vectors
    P = (np.c_[pts, np.ones(len(pts))] @ W.T)[:, :3] * mpu
    if np.ptp(P, axis=0).max() < 1e-4: continue
    nrm = m.GetNormalsAttr().Get(); ninterp = m.GetNormalsInterpolation()
    pv = UsdGeom.PrimvarsAPI(p)
    stp = None
    for pr in pv.GetPrimvars():
        if pr.GetTypeName().role == "TextureCoordinate" or pr.GetName() in ("primvars:st", "primvars:st0", "primvars:UVMap"):
            stp = pr; break
    # per-corner arrays
    corners = np.arange(len(idx))
    def corner_vals(vals, interp, ind=None):
        vals = np.array(vals, np.float64)
        if ind is not None and len(ind): vals = vals[np.array(ind)]
        if interp in ("vertex", "varying"): return vals[idx]
        if interp == "faceVarying": return vals
        if interp == "uniform": return np.repeat(vals, cnt, axis=0)
        return np.repeat(vals[:1], len(idx), axis=0)
    CP = P[idx]
    NM = np.linalg.inv(W[:3, :3]).T
    if nrm is not None and len(nrm):
        CN = corner_vals(nrm, ninterp) @ NM.T
    else:
        CN = None
    if stp is not None and stp.Get() is not None:
        CUV = corner_vals(stp.Get(), stp.GetInterpolation(), stp.GetIndices())
        CUV[:, 1] = 1.0 - CUV[:, 1]
    else:
        CUV = np.zeros((len(idx), 2))
    # fan triangulation
    tris = []
    o = 0
    for c in cnt:
        for k in range(1, c - 1): tris.append((o, o + k, o + k + 1))
        o += c
    F = np.array(tris, np.int64)
    if m.GetOrientationAttr().Get() == "leftHanded": F = F[:, [0, 2, 1]]
    if np.linalg.det(W[:3, :3]) < 0: F = F[:, [0, 2, 1]]
    if CN is None:
        fn = np.cross(CP[F[:, 1]] - CP[F[:, 0]], CP[F[:, 2]] - CP[F[:, 0]])
        CN = np.zeros_like(CP)
        for k in range(3): CN[F[:, k]] = fn
    CN /= np.maximum(1e-9, np.linalg.norm(CN, axis=1))[:, None]
    mat = UsdShade.MaterialBindingAPI(p).ComputeBoundMaterial()[0]
    mname = mat.GetPrim().GetName() if mat else "default"
    # part name: the path below the scene root, without the Object_N wrappers
    comps = [c for c in str(p.GetPath()).split("/") if c and not c.startswith("Object_")]
    name = "/".join(comps[comps.index("GLTF_SceneRootNode") + 1:]) if "GLTF_SceneRootNode" in comps else comps[-1]
    P3, N3, U3 = CP[F.reshape(-1)], CN[F.reshape(-1)], CUV[F.reshape(-1)]
    lname = name.lower()
    if mname in ("lights", "glass") and ("light" in lname or "signal" in lname):
        cz = P3.reshape(-1, 3, 3)[:, :, 2].mean(1)
        for sel, suf in ((cz >= 0, "_front"), (cz < 0, "_rear")):
            if sel.any():
                s3 = np.repeat(sel, 3)
                parts.append((name, mname + suf, P3[s3], N3[s3], U3[s3], mat))
    else:
        parts.append((name, mname, P3, N3, U3, mat))

# materials
mats, mat_index, images, textures, blobs, views, accs = [], {}, [], [], [], [], []
def view(data, target=None):
    off = sum(len(x) for x in blobs)
    blobs.append(data + b"\0" * ((-len(data)) % 4))
    v = {"buffer": 0, "byteOffset": off, "byteLength": len(data)}
    if target: v["target"] = target
    views.append(v); return len(views) - 1
tex_cache = {}
def tex_from(img, key):
    if key in tex_cache: return tex_cache[key]
    if max(img.size) > 2048:
        r = 2048 / max(img.size); img = img.resize((int(img.size[0] * r), int(img.size[1] * r)), Image.LANCZOS)
    o = io.BytesIO(); img.convert("RGB").save(o, "JPEG", quality=90)
    images.append({"bufferView": view(o.getvalue()), "mimeType": "image/jpeg"})
    textures.append({"source": len(images) - 1})
    tex_cache[key] = len(textures) - 1
    return tex_cache[key]
def load_img(path): return Image.open(os.path.join(base, path))

def material(mname, usdmat):
    if mname in mat_index: return mat_index[mname]
    ins = shader_inputs(usdmat) if usdmat else {}
    pbr = {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 1.0, "roughnessFactor": 1.0}
    m = {"name": mname, "pbrMetallicRoughness": pbr, "doubleSided": False}
    if "diffuseColor" in ins:
        k, v = ins["diffuseColor"]
        if k == "tex": pbr["baseColorTexture"] = {"index": tex_from(load_img(v), v)}
        elif v is not None: pbr["baseColorFactor"] = [v[0], v[1], v[2], 1]
    r, mt = ins.get("roughness"), ins.get("metallic")
    if (r and r[0] == "tex") or (mt and mt[0] == "tex"):
        ri = load_img(r[1]).convert("L") if r and r[0] == "tex" else None
        mi = load_img(mt[1]).convert("L") if mt and mt[0] == "tex" else None
        size = (ri or mi).size
        if ri is None: ri = Image.new("L", size, int(255 * float(r[1] if r and r[1] is not None else 0.5)))
        if mi is None: mi = Image.new("L", size, int(255 * float(mt[1] if mt and mt[1] is not None else 0.0)))
        if mi.size != size: mi = mi.resize(size)
        mr = Image.merge("RGB", (Image.new("L", size, 255), ri, mi))
        pbr["metallicRoughnessTexture"] = {"index": tex_from(mr, (r and r[1], mt and mt[1]))}
    else:
        if r and r[1] is not None: pbr["roughnessFactor"] = float(r[1])
        pbr["metallicFactor"] = float(mt[1]) if mt and mt[1] is not None else 0.0
    if "normal" in ins and ins["normal"][0] == "tex":
        m["normalTexture"] = {"index": tex_from(load_img(ins["normal"][1]), ins["normal"][1])}
    if "emissiveColor" in ins and ins["emissiveColor"][0] == "tex":
        m["emissiveTexture"] = {"index": tex_from(load_img(ins["emissiveColor"][1]), ins["emissiveColor"][1])}
        m["emissiveFactor"] = [1, 1, 1]
    if "opacity" in ins and ins["opacity"][0] == "val" and ins["opacity"][1] is not None and float(ins["opacity"][1]) < 0.99:
        m["alphaMode"] = "BLEND"; pbr["baseColorFactor"][3] = float(ins["opacity"][1])
        m["extensions"] = {"KHR_materials_transmission": {"transmissionFactor": 1.0 - float(ins["opacity"][1])}}
    mats.append(m); mat_index[mname] = len(mats) - 1
    return mat_index[mname]

meshes, nodes = [], []
def addacc(arr, comp, typ, target=None, minmax=False):
    a = {"bufferView": view(arr.tobytes(), target), "componentType": comp, "count": int(arr.shape[0]), "type": typ}
    if minmax: a["min"] = arr.min(0).tolist(); a["max"] = arr.max(0).tolist()
    accs.append(a); return len(accs) - 1
for (name, mname, P, N, UV, usdmat) in parts:
    mi = material(mname, usdmat)
    n = len(P)
    pa = addacc(P.astype("<f4"), 5126, "VEC3", 34962, True)
    na = addacc(N.astype("<f4"), 5126, "VEC3", 34962)
    ua = addacc(UV.astype("<f4"), 5126, "VEC2", 34962)
    ia = addacc(np.arange(n, dtype="<u4"), 5125, "SCALAR", 34963)
    meshes.append({"name": name, "primitives": [{"attributes": {"POSITION": pa, "NORMAL": na, "TEXCOORD_0": ua}, "indices": ia, "material": mi}]})
    nodes.append({"name": name, "mesh": len(meshes) - 1})
binb = b"".join(blobs)
j = {"asset": {"version": "2.0", "generator": "usd2glb"}, "scene": 0, "scenes": [{"nodes": list(range(len(nodes)))}],
     "nodes": nodes, "meshes": meshes, "materials": mats, "textures": textures, "images": images,
     "accessors": accs, "bufferViews": views, "buffers": [{"byteLength": len(binb)}],
     "extensionsUsed": ["KHR_materials_transmission"]}
js = json.dumps(j).encode(); js += b" " * ((-len(js)) % 4)
out = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(binb)) + struct.pack("<II", len(js), 0x4E4F534A) + js + struct.pack("<II", len(binb), 0x004E4942) + binb
open(dst, "wb").write(out)
print("parts", len(parts), "materials", [m["name"] for m in mats], "MB", len(out) // 1000000)
