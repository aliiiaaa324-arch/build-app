"""Remove a maker's badge from a glb: triangles of one mesh/material whose centroids fall in a box are
collapsed (all three indices set to the first), leaving the grille or panel behind it.
usage: python3 -I tools/remove_badge.py in.glb out.glb mesh material x0 x1 y0 y1 z0 z1"""
import json, struct, sys
import numpy as np

src, dst, mesh, mat = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
x0, x1, y0, y1, z0, z1 = map(float, sys.argv[5:11])
b = bytearray(open(src, 'rb').read())
n = struct.unpack('<I', b[12:16])[0]
J = json.loads(bytes(b[20:20 + n]))
off = 20 + n + 8

def view(i):
    a = J['accessors'][i]; bv = J['bufferViews'][a['bufferView']]
    ct = {5126: np.float32, 5123: np.uint16, 5125: np.uint32, 5121: np.uint8}[a['componentType']]
    k = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[a['type']]
    o = off + bv.get('byteOffset', 0) + a.get('byteOffset', 0)
    return np.frombuffer(b, dtype=ct, count=a['count'] * k, offset=o).reshape(-1, k), o, ct

m = [m for m in J['meshes'] if m.get('name') == mesh][0]
total = 0
for p in m['primitives']:
    if p.get('material') != mat:
        continue
    P, _, _ = view(p['attributes']['POSITION'])
    I, o, ct = view(p['indices'])
    T = I.reshape(-1, 3).copy()
    C = P[T].mean(1)
    sel = (C[:, 0] > x0) & (C[:, 0] < x1) & (C[:, 1] > y0) & (C[:, 1] < y1) & (C[:, 2] > z0) & (C[:, 2] < z1)
    T[sel] = T[sel][:, :1]
    b[o:o + T.nbytes] = T.astype(ct).tobytes()
    total += int(sel.sum())
open(dst, 'wb').write(bytes(b))
print('collapsed', total, 'triangles')
