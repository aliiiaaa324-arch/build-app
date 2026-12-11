# Sign letters in miami_kit.glb: some letters (I, L, E...) map to a dark texel of the atlas and vanish on the dark board.
# Remap every letter vertex whose UV is off the letters' common (light) UV to that UV. Writes the GLB in place.
import sys, json, struct, io, numpy as np
from PIL import Image
from collections import Counter
path = sys.argv[1]
b = bytearray(open(path, 'rb').read())
jl = struct.unpack('<I', b[12:16])[0]; js = json.loads(b[20:20 + jl]); b0 = 20 + jl + 8
def view(i):
    a = js['accessors'][i]; bv = js['bufferViews'][a['bufferView']]; o = b0 + bv.get('byteOffset', 0) + a.get('byteOffset', 0)
    n = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[a['type']]; dt = {5126: np.float32, 5123: np.uint16, 5125: np.uint32}[a['componentType']]
    arr = np.frombuffer(b, dt, a['count'] * n, o)
    return arr.reshape(a['count'], n) if n > 1 else arr
def atlas(mat):
    m = js['materials'][mat]; t = m.get('pbrMetallicRoughness', {}).get('baseColorTexture')
    if t is None: return None
    im = js['images'][js['textures'][t['index']]['source']]; bv = js['bufferViews'][im['bufferView']]; o = b0 + bv.get('byteOffset', 0)
    return np.asarray(Image.open(io.BytesIO(bytes(b[o:o + bv['byteLength']]))).convert('L'), np.float32) / 255
total = 0
for nd in js['nodes']:
    if 'mesh' not in nd: continue
    for pr in js['meshes'][nd['mesh']]['primitives']:
        if 'TEXCOORD_0' not in pr['attributes'] or 'indices' not in pr: continue
        P = view(pr['attributes']['POSITION']); UV = view(pr['attributes']['TEXCOORD_0']); I = view(pr['indices']).reshape(-1, 3)
        T = P[I]; nr = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); ar = np.linalg.norm(nr, axis=1) / 2
        nz = nr[:, 2] / (2 * ar + 1e-12); c = T.mean(1)
        # letter front faces: many tiny +z faces sharing one z in the shopfront band
        cand = (nz > 0.99) & (ar < 0.01) & (c[:, 1] > 2.0) & (c[:, 1] < 7.5) & (np.ptp(T[:, :, 2], axis=1) < 1e-3)
        if cand.sum() < 100: continue
        zc = Counter(np.round(c[cand, 2], 3)); zf, k = zc.most_common(1)[0]
        if k < 100: continue
        front = cand & (np.abs(c[:, 2] - zf) < 0.0015)
        ys, xs = c[front, 1], c[front, 0]
        lo = np.array([xs.min() - 0.05, ys.min() - 0.05]); hi = np.array([xs.max() + 0.05, ys.max() + 0.05])
        # the whole letters: faces inside that box between the letters' back and front planes (sides included)
        inbox = (T[:, :, 0].min(1) > lo[0]) & (T[:, :, 0].max(1) < hi[0]) & (T[:, :, 1].min(1) > lo[1]) & (T[:, :, 1].max(1) < hi[1]) \
                & (T[:, :, 2].min(1) > zf - 0.03) & (T[:, :, 2].max(1) < zf + 0.002) & (ar < 0.01)
        vids = np.unique(I[front])   # the faces a passer-by reads
        A = atlas(pr['material'])
        if A is None: continue
        h, w = A.shape
        uvs = UV[vids]
        lum = A[np.clip((uvs[:, 1] * h).astype(int), 0, h - 1), np.clip((uvs[:, 0] * w).astype(int), 0, w - 1)]
        print(nd.get('name'), 'lum quantiles', np.round(np.quantile(lum, [0.05, 0.25, 0.5, 0.75, 0.95]), 2))
        top = float(np.quantile(lum, 0.9))
        if (lum > 0.6 * top).mean() < 0.5: print(nd.get('name'), 'letters mostly dark, left alone'); continue
        light = uvs[lum > 0.6 * top]
        good = np.array(Counter(map(tuple, np.round(light, 3))).most_common(1)[0][0], np.float32)
        bad = vids[lum < 0.45 * top]
        other = set(np.unique(I[~inbox]).tolist())
        bad = np.array([v for v in bad if v not in other], dtype=np.int64)
        if len(bad): UV[bad] = good
        key = (round(float(good[0]), 3), round(float(good[1]), 3), 'light share', round(float((lum > 0.6 * top).mean()), 2))
        print(nd.get('name'), 'z', zf, 'letters', int(front.sum()), 'remapped', len(bad), 'to', key)
        total += len(bad)
open(path, 'wb').write(bytes(b))
print('total', total)
