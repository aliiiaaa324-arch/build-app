# rig an unrigged, posed character scan with the skeleton and animations of an already rigged character:
#   1. the scan is stood up, scaled and centred like the rigged body
#   2. the rigged body's limbs are posed (shoulders, arms, forearms, hands, legs, spine, neck, head) to match the scan
#      by minimising the two-way nearest-point distance between the two surfaces
#   3. every scan vertex takes the skin weights of the posed body under it (normal-aware nearest points, then smoothed
#      over the scan's own surface)
#   4. that pose becomes the new bind pose (rest transforms + inverse bind matrices); the rigged file's animations are
#      kept, so the scan walks, runs and sits like the original
# usage: autorig.py rigged.glb scan.glb out.glb
import json, struct, sys, io, numpy as np
from scipy.spatial import cKDTree
from scipy.optimize import minimize
from scipy.spatial.transform import Rotation as Rot

rig_f, scan_f, out_f = sys.argv[1:4]
CT = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
NC = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}

def load(f):
    d = open(f, 'rb').read(); L = struct.unpack('<I', d[12:16])[0]; J = json.loads(d[20:20 + L]); bl = struct.unpack('<I', d[20 + L:24 + L])[0]
    return J, bytearray(d[28 + L:28 + L + bl])

def acc(J, B, i):
    a = J['accessors'][i]; bv = J['bufferViews'][a['bufferView']]; n = NC[a['type']]; t = CT[a['componentType']]
    st = bv.get('byteStride'); off = bv.get('byteOffset', 0) + a.get('byteOffset', 0); isz = np.dtype(t).itemsize * n
    if st and st != isz: arr = np.frombuffer(bytes(B), np.uint8, a['count'] * st, off).reshape(a['count'], st)[:, :isz].copy().view(t).reshape(a['count'], n)
    else: arr = np.frombuffer(bytes(B), t, a['count'] * n, off).reshape(a['count'], n).copy()
    if a.get('normalized') and t != np.float32: arr = arr.astype(np.float32) / np.iinfo(t).max
    return arr if n > 1 else arr[:, 0]

def trs(nd):
    if 'matrix' in nd: return np.array(nd['matrix'], np.float64).reshape(4, 4).T
    M = np.eye(4)
    q = nd.get('rotation', [0, 0, 0, 1]); M[:3, :3] = Rot.from_quat(q).as_matrix()
    M[:3, :3] *= np.array(nd.get('scale', [1, 1, 1]))[None, :]
    M[:3, 3] = nd.get('translation', [0, 0, 0])
    return M

# ---------------------------------------------------------------- rigged body
RJ, RB = load(rig_f)
skin = RJ['skins'][0]; joints = skin['joints']; jn = [RJ['nodes'][j]['name'] for j in joints]
IBM = acc(RJ, RB, skin['inverseBindMatrices']).reshape(-1, 4, 4).transpose(0, 2, 1).astype(np.float64)
parent = {c: i for i, n in enumerate(RJ['nodes']) for c in n.get('children', [])}
LOC0 = {j: trs(RJ['nodes'][j]) for j in range(len(RJ['nodes']))}

def world_all(extra):
    # extra: {node index: 3x3 rotation applied in the joint's own frame}
    W = {}
    def w(n):
        if n in W: return W[n]
        L = LOC0[n]
        if n in extra: L = L.copy(); L[:3, :3] = L[:3, :3] @ extra[n]
        W[n] = (w(parent[n]) @ L) if n in parent else L
        return W[n]
    return np.stack([w(j) for j in joints])

BODY = ('Std_Skin_Head', 'Std_Skin_Body', 'Std_Skin_Arm', 'Std_Skin_Leg', 'Boxers', 'Std_Nails')
mesh = RJ['meshes'][0]
bp, bn, bj, bw = [], [], [], []
for p in mesh['primitives']:
    if RJ['materials'][p['material']]['name'] not in BODY: continue
    a = p['attributes']; u = np.unique(acc(RJ, RB, p['indices']))
    bp.append(acc(RJ, RB, a['POSITION'])[u]); bn.append(acc(RJ, RB, a['NORMAL'])[u]); bj.append(acc(RJ, RB, a['JOINTS_0'])[u]); bw.append(acc(RJ, RB, a['WEIGHTS_0'])[u])
bp, bn, bj, bw = [np.concatenate(x).astype(np.float64) for x in (bp, bn, bj, bw)]
bj = bj.astype(np.int64); bw /= np.maximum(bw.sum(1, keepdims=True), 1e-9)
print('rigged body verts', len(bp), 'height', bp[:, 1].min(), bp[:, 1].max())

def lbs(Wm, P, N=None):
    S = Wm @ IBM
    Ph = np.c_[P, np.ones(len(P))]
    out = np.zeros((len(P), 3)); on = np.zeros((len(P), 3)) if N is not None else None
    for k in range(4):
        M = S[bj_s[:, k]] if P is bp_s else S[bj[:, k]]
        ww = (bw_s if P is bp_s else bw)[:, k:k + 1]
        out += ww * np.einsum('nij,nj->ni', M[:, :3, :], Ph)
        if N is not None: on += ww * np.einsum('nij,nj->ni', M[:, :3, :3], N)
    return out, on

# ---------------------------------------------------------------- scan
SJ, SB = load(scan_f)
sp_l, sn_l, suv_l, si_l, tm_l = [], [], [], [], []
def walk(n, M):
    nd = SJ['nodes'][n]; M = M @ trs(nd)
    if 'mesh' in nd:
        for p in SJ['meshes'][nd['mesh']]['primitives']:
            a = p['attributes']; P = acc(SJ, SB, a['POSITION']).astype(np.float64); N = acc(SJ, SB, a['NORMAL']).astype(np.float64)
            P = (np.c_[P, np.ones(len(P))] @ M.T)[:, :3]; N = N @ np.linalg.inv(M[:3, :3])
            base = sum(len(x) for x in sp_l)
            sp_l.append(P); sn_l.append(N); suv_l.append(acc(SJ, SB, a['TEXCOORD_0']).astype(np.float32)); si_l.append(acc(SJ, SB, p['indices']).astype(np.int64) + base); tm_l.append(np.full(len(si_l[-1]) // 3, p.get('material', 0)))
    for c in nd.get('children', []): walk(c, M)
for n in SJ['scenes'][SJ.get('scene', 0)]['nodes']: walk(n, np.eye(4))
SP, SN, SUV, SI = np.concatenate(sp_l), np.concatenate(sn_l), np.concatenate(suv_l), np.concatenate(si_l)
TM = np.concatenate(tm_l)
SN /= np.maximum(np.linalg.norm(SN, axis=1, keepdims=True), 1e-9)
# stand it on the ground, same height as the rigged body (to the top of the head), centred over the feet
lo, hi = SP.min(0), SP.max(0)
sc = (bp[:, 1].max() - bp[:, 1].min()) / (hi[1] - lo[1])
SP = (SP - np.array([(lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2])) * sc
SP[:, 1] += bp[:, 1].min()
bc = (bp.min(0) + bp.max(0)) / 2; SP[:, 0] += bc[0]; SP[:, 2] += bc[2]
print('scan verts', len(SP), 'tris', len(SI) // 3, 'scale', sc)

# ---------------------------------------------------------------- pose fit
rng = np.random.default_rng(1)
sub = rng.choice(len(bp), min(7000, len(bp)), replace=False)
bp_s, bj_s, bw_s = bp[sub], bj[sub], bw[sub]
ssub = rng.choice(len(SP), min(9000, len(SP)), replace=False); SPs = SP[ssub]; stree = cKDTree(SPs)
FIT = ['LeftShoulder', 'RightShoulder', 'LeftArm', 'RightArm', 'LeftForeArm', 'RightForeArm', 'LeftHand', 'RightHand',
       'LeftUpLeg', 'RightUpLeg', 'LeftLeg', 'RightLeg', 'Spine1', 'Neck', 'Head']
fit_nodes = [joints[jn.index(n)] for n in FIT]
def extra_of(x):
    return {nd: Rot.from_rotvec(x[3 * i:3 * i + 3]).as_matrix() for i, nd in enumerate(fit_nodes)}
def cost(x):
    P, _ = lbs(world_all(extra_of(x[:-3])), bp_s); P = P + x[-3:]
    d1 = stree.query(P)[0]; d2 = cKDTree(P).query(SPs)[0]
    return np.mean(np.minimum(d1, 0.15) ** 2) + np.mean(np.minimum(d2, 0.15) ** 2) + 0.0005 * np.sum(x[:-3] ** 2)
x0 = np.zeros(3 * len(FIT) + 3)
print('cost before', cost(x0))
import time; t0 = time.time(); cost(x0); print('eval ms', (time.time() - t0) * 1000)
# coarse to fine: limbs first with a looser fit, then everything
res = minimize(cost, x0, method='L-BFGS-B', options={'maxiter': 80, 'eps': 2e-3})
print('pass 1', res.fun, res.nfev)
res = minimize(cost, res.x, method='L-BFGS-B', options={'maxiter': 80, 'eps': 5e-4})
x = res.x
print('cost after', cost(x), res.nfev)
EX = extra_of(x[:-3]); T = x[-3:]
SP -= T     # move the scan onto the body rather than the body onto the scan (the skeleton keeps its root)
Wfit = world_all(EX)
PB, NB = lbs(Wfit, bp, bn); NB /= np.maximum(np.linalg.norm(NB, axis=1, keepdims=True), 1e-9)
print('fit mean dist', cKDTree(PB).query(SP)[0].mean())

# ---------------------------------------------------------------- skin weights
K = 10
btree = cKDTree(PB)
dist, ii = btree.query(SP, k=K)
cosn = np.einsum('nkj,nj->nk', NB[ii], SN)
ok = (dist <= dist[:, :1] * 1.6 + 0.012) & (cosn > -0.2)
ok[:, 0] = True
wk = ok / np.maximum(dist, 2e-3)
nj = len(joints)
WD = np.zeros((len(SP), nj))
for k in range(K):
    for c in range(4):
        np.add.at(WD, (np.arange(len(SP)), bj[ii[:, k], c]), wk[:, k] * bw[ii[:, k], c])
WD /= WD.sum(1, keepdims=True)
# clothes above the crotch (jacket and shirt hems, the waistband) follow the pelvis, not the thighs
legb = [i for i, n in enumerate(jn) if any(t in n for t in ('UpLeg', 'ThighTwist'))]
crotch = Wfit[jn.index('LeftUpLeg')][1, 3]
up = np.clip((SP[:, 1] - (crotch - 0.02)) / 0.08, 0, 1)
hips = jn.index('Hips')
moved = WD[:, legb].sum(1) * up
WD[:, legb] *= (1 - up)[:, None]; WD[:, hips] += moved
# welded topology: vertices split at texture seams share one position and must share one weight (or the seams open)
key = np.round(SP / 2e-4).astype(np.int64)
_, gid = np.unique(key, axis=0, return_inverse=True); gid = gid.reshape(-1); ng = gid.max() + 1
def weld(Wv):
    G = np.zeros((ng, Wv.shape[1])); np.add.at(G, gid, Wv); c = np.bincount(gid, minlength=ng)
    return G / np.maximum(c, 1)[:, None]
G = weld(WD)
def group(n):
    for side, tag in (('Left', 'L_'), ('Right', 'R_')):
        if n.startswith(side + 'Hand') or n == side + 'ForeArm' or ('CC_Base_' + tag + 'Forearm') in n or ('CC_Base_' + tag + 'Elbow') in n: return 1 if side == 'Left' else 2
    if n.endswith('Arm') or 'Upperarm' in n or n.endswith('Shoulder'): return 3
    return 0
gj = np.array([group(n) for n in jn])
# a hand resting against the jacket or a thigh is one surface in the scan: cut the triangles joining a forearm / hand
# to the torso or legs before the weights are smoothed, so the weights do not bleed across the cut
gdom = gj[np.argmax(G, axis=1)]
t3 = SI.reshape(-1, 3); g3 = gdom[gid[t3]]
handv = (g3 == 1) | (g3 == 2); bodyv = g3 == 0
bad = handv.any(1) & bodyv.any(1)
print('hand-to-body triangles cut', int(bad.sum()), 'of', len(t3))
tri = gid[t3[~bad]]
for _ in range(8):
    acc_ = np.zeros_like(G); cnt = np.zeros(ng)
    for a, b in ((0, 1), (1, 2), (2, 0)):
        np.add.at(acc_, tri[:, a], G[tri[:, b]]); np.add.at(cnt, tri[:, a], 1)
        np.add.at(acc_, tri[:, b], G[tri[:, a]]); np.add.at(cnt, tri[:, b], 1)
    G = G * 0.5 + 0.5 * acc_ / np.maximum(cnt, 1)[:, None]
WD = G[gid]
top = np.argsort(-WD, axis=1)[:, :4]
TW = np.take_along_axis(WD, top, 1); TW /= TW.sum(1, keepdims=True)
JOI = top.astype(np.uint16)
# the cut leaves the cloth behind the hand open: close it with copies of the cut triangles whose hand corners are
# re-weighted (and re-textured) like the triangle's body corner, so the patch stays on the jacket and looks like it
extraP, extraN, extraUV, extraJ, extraW, newtri = [], [], [], [], [], []
nv = len(SP)
for t, gg in zip(t3[bad], g3[bad]):
    b = t[np.argmax(gg == 0)]
    row = []
    for v, g in zip(t, gg):
        if g in (1, 2):
            extraP.append(SP[v]); extraN.append(SN[v]); extraUV.append(SUV[b]); extraJ.append(JOI[b]); extraW.append(TW[b])
            row.append(nv); nv += 1
        else: row.append(v)
    newtri.append(row)
if extraP:
    SP = np.vstack([SP, extraP]); SN = np.vstack([SN, extraN]); SUV = np.vstack([SUV, extraUV]).astype(np.float32)
    JOI = np.vstack([JOI, extraJ]).astype(np.uint16); TW = np.vstack([TW, extraW])
SI = np.concatenate([t3[~bad].reshape(-1), np.array(newtri, np.int64).reshape(-1)])
TM = np.concatenate([TM[~bad], TM[bad]])
print('patched', len(newtri), 'triangles')

# ---------------------------------------------------------------- write: the rigged file with the scan as its mesh
OJ, OB = RJ, RB
for i, nd in enumerate(fit_nodes):
    L = LOC0[nd].copy(); L[:3, :3] = L[:3, :3] @ EX[nd]
    q = Rot.from_matrix(L[:3, :3] / np.linalg.norm(L[:3, :3], axis=0)).as_quat()
    OJ['nodes'][nd]['rotation'] = [float(v) for v in q]
newIBM = np.linalg.inv(Wfit).transpose(0, 2, 1).astype(np.float32)
def add_view(data, target=None):
    while len(OB) % 4: OB.append(0)
    off = len(OB); OB.extend(data); v = {'buffer': 0, 'byteOffset': off, 'byteLength': len(data)}
    if target: v['target'] = target
    OJ['bufferViews'].append(v); return len(OJ['bufferViews']) - 1
def add_acc(arr, ct, typ, target=None, mm=False):
    a = {'bufferView': add_view(np.ascontiguousarray(arr).tobytes(), target), 'componentType': ct, 'count': int(arr.shape[0]), 'type': typ}
    if mm: a['min'] = arr.min(0).tolist(); a['max'] = arr.max(0).tolist()
    OJ['accessors'].append(a); return len(OJ['accessors']) - 1
skin['inverseBindMatrices'] = add_acc(newIBM.reshape(-1, 16), 5126, 'MAT4')
# textures: base colour and normal map of the scan
OJ['images'] = []; OJ['textures'] = []; OJ['samplers'] = [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 10497, 'wrapT': 10497}]
def copy_tex(ti):
    img = SJ['images'][SJ['textures'][ti]['source']]; bv = SJ['bufferViews'][img['bufferView']]
    OJ['images'].append({'bufferView': add_view(SB[bv.get('byteOffset', 0):bv.get('byteOffset', 0) + bv['byteLength']]), 'mimeType': img.get('mimeType', 'image/png')})
    OJ['textures'].append({'source': len(OJ['images']) - 1, 'sampler': 0}); return len(OJ['textures']) - 1
import os
RENAME = dict(x.split('=') for x in os.environ.get('RENAME', '').split(',') if '=' in x)
OJ['materials'] = []; mmap = {}
for mi in sorted(set(TM.tolist())):
    sm = SJ['materials'][mi]; pbr = sm.get('pbrMetallicRoughness', {})
    m = {'name': RENAME.get(sm.get('name', f'm{mi}'), sm.get('name', f'm{mi}')), 'pbrMetallicRoughness': {'metallicFactor': 0.0, 'roughnessFactor': pbr.get('roughnessFactor', 0.8)}}
    if 'baseColorFactor' in pbr: m['pbrMetallicRoughness']['baseColorFactor'] = pbr['baseColorFactor']
    if 'baseColorTexture' in pbr: m['pbrMetallicRoughness']['baseColorTexture'] = {'index': copy_tex(pbr['baseColorTexture']['index'])}
    if 'metallicRoughnessTexture' in pbr: m['pbrMetallicRoughness']['metallicRoughnessTexture'] = {'index': copy_tex(pbr['metallicRoughnessTexture']['index'])}
    if 'normalTexture' in sm: m['normalTexture'] = {'index': copy_tex(sm['normalTexture']['index'])}
    for k in ('alphaMode', 'alphaCutoff', 'doubleSided'):
        if k in sm: m[k] = sm[k]
    OJ['materials'].append(m); mmap[mi] = len(OJ['materials']) - 1
attrs = {'POSITION': add_acc(SP.astype(np.float32), 5126, 'VEC3', 34962, True), 'NORMAL': add_acc(SN.astype(np.float32), 5126, 'VEC3', 34962),
         'TEXCOORD_0': add_acc(SUV.astype(np.float32), 5126, 'VEC2', 34962), 'JOINTS_0': add_acc(JOI, 5123, 'VEC4', 34962),
         'WEIGHTS_0': add_acc(TW.astype(np.float32), 5126, 'VEC4', 34962)}
t3o = SI.reshape(-1, 3); prims = []
for mi, oi in mmap.items():
    prims.append({'attributes': dict(attrs), 'indices': add_acc(t3o[TM == mi].reshape(-1).astype(np.uint32), 5125, 'SCALAR', 34963), 'material': oi})
mesh['primitives'] = prims; mesh.pop('weights', None); mesh.pop('extras', None)
# drop the old mesh data: rebuild the buffer with only what is still referenced
used = set()
for a in OJ['accessors']: used.add(a['bufferView'])
for im in OJ['images']: used.add(im['bufferView'])
NB2 = bytearray(); remap = {}
for i, v in enumerate(OJ['bufferViews']):
    if i not in used: continue
    while len(NB2) % 4: NB2.append(0)
    d = OB[v.get('byteOffset', 0):v.get('byteOffset', 0) + v['byteLength']]
    nv = dict(v); nv['byteOffset'] = len(NB2); NB2.extend(d); remap[i] = nv
order = sorted(remap); idx = {o: k for k, o in enumerate(order)}
OJ['bufferViews'] = [remap[o] for o in order]
for a in OJ['accessors']: a['bufferView'] = idx[a['bufferView']]
for im in OJ['images']: im['bufferView'] = idx[im['bufferView']]
while len(NB2) % 4: NB2.append(0)
OJ['buffers'] = [{'byteLength': len(NB2)}]
OJ.pop('extensionsUsed', None); OJ.pop('extensionsRequired', None)
js = json.dumps(OJ, separators=(',', ':')).encode()
while len(js) % 4: js += b' '
open(out_f, 'wb').write(struct.pack('<III', 0x46546C67, 2, 28 + len(js) + len(NB2)) + struct.pack('<II', len(js), 0x4E4F534A) + js + struct.pack('<II', len(NB2), 0x004E4942) + NB2)
print('wrote', out_f, len(NB2) // 1024, 'KB')
