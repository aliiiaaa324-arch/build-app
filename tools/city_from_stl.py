# A 3D-printable city model (.stl: terrain, raised streets, extruded buildings, sunken water; e.g. a TerraPrinter
# export, map data (c) OpenStreetMap contributors) -> the game's city JSON (same format as godot/assets/data/*.json).
#
# The model is rasterised into a height map (top surface). Each feature sits at its own height in these prints:
# ground 5.0 mm, water ~5.15, footpaths ~5.59, streets 5.62 / 5.67 / 5.72 / 5.75 (by class), buildings above.
# Streets are skeletonised and traced into polylines; buildings become footprint polygons with a height; the river
# becomes "ocean" areas (boats, swimming).
#
# usage: python3 -I city_from_stl.py model.stl out.json [--mpp 12.5] [--name FortLauderdale]
import argparse, json, math, struct
import numpy as np
import cv2
from skimage.morphology import skeletonize

ap = argparse.ArgumentParser()
ap.add_argument("stl")
ap.add_argument("out")
ap.add_argument("--mpp", type=float, default=12.5, help="metres per model millimetre (horizontal)")
ap.add_argument("--vscale", type=float, default=9.2, help="metres per model millimetre (building height)")
ap.add_argument("--cell", type=float, default=0.2, help="raster cell in model mm")
ap.add_argument("--name", default="FortLauderdale")
ap.add_argument("--display", default="Downtown Fort Lauderdale")
ap.add_argument("--anchor", default="-280,112.7", help="local metres where the south end of the main north-south road goes")
A = ap.parse_args()

# ---------------------------------------------------------------- raster
b = open(A.stl, "rb").read()
n = struct.unpack("<I", b[80:84])[0]
dt = np.dtype([("n", "<3f4"), ("v", "<9f4"), ("a", "<u2")])
V = np.frombuffer(b, dt, count=n, offset=84)["v"].reshape(-1, 3, 3).astype(np.float64)
mn = V.reshape(-1, 3).min(0)
mx = V.reshape(-1, 3).max(0)
cell = A.cell
NX = int((mx[0] - mn[0]) / cell) + 1
NY = int((mx[1] - mn[1]) / cell) + 1
H = np.full((NY, NX), -1.0, np.float32)
for a, bb, c in V:
    x0 = max(int((min(a[0], bb[0], c[0]) - mn[0]) / cell), 0); x1 = min(int((max(a[0], bb[0], c[0]) - mn[0]) / cell) + 1, NX - 1)
    y0 = max(int((min(a[1], bb[1], c[1]) - mn[1]) / cell), 0); y1 = min(int((max(a[1], bb[1], c[1]) - mn[1]) / cell) + 1, NY - 1)
    d = (bb[1] - c[1]) * (a[0] - c[0]) + (c[0] - bb[0]) * (a[1] - c[1])
    if abs(d) < 1e-12:
        continue
    xs = mn[0] + (np.arange(x0, x1 + 1) + 0.5) * cell
    ys = mn[1] + (np.arange(y0, y1 + 1) + 0.5) * cell
    X, Y = np.meshgrid(xs, ys)
    l1 = ((bb[1] - c[1]) * (X - c[0]) + (c[0] - bb[0]) * (Y - c[1])) / d
    l2 = ((c[1] - a[1]) * (X - c[0]) + (a[0] - c[0]) * (Y - c[1])) / d
    l3 = 1 - l1 - l2
    m = (l1 >= -1e-4) & (l2 >= -1e-4) & (l3 >= -1e-4)
    if not m.any():
        continue
    Z = (l1 * a[2] + l2 * bb[2] + l3 * c[2]).astype(np.float32)
    sub = H[y0:y1 + 1, x0:x1 + 1]
    np.maximum(sub, np.where(m, Z, -1.0), out=sub)
H = H[::-1]        # row 0 = north (max model y)
mpx = cell * A.mpp  # metres per pixel


def near(v, tol=0.006):
    return np.abs(H - v) < tol


# ---------------------------------------------------------------- classes
ROAD_LEVELS = [(5.62, "street", 9.0, 2), (5.67, "street", 11.0, 2), (5.72, "avenue", 16.0, 4), (5.75, "avenue", 22.0, 4)]
road_any = np.zeros(H.shape, bool)
for lv, _, _, _ in ROAD_LEVELS:
    road_any |= near(lv)
path = near(5.59) | near(5.57)
water = np.abs(H - 5.15) < 0.04
# a street level pixel inside a wide blob is a roof at that height, not a street
k = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (9, 9))
blob = cv2.morphologyEx(road_any.astype(np.uint8), cv2.MORPH_OPEN, k).astype(bool)
road_any &= ~blob
any_level = np.zeros(H.shape, bool)
for lv, _, _, _ in ROAD_LEVELS:
    any_level |= near(lv)
build = (H > 5.42) & ~any_level & ~path & ~water

# ---------------------------------------------------------------- frame: pixel -> local metres (x east, z south)
cx, cy = NX * 0.5, NY * 0.5


def to_m(px, py):
    return ((px - cx) * mpx, (py - cy) * mpx)


# ---------------------------------------------------------------- roads: skeleton -> polylines
NB = [(-1, -1), (-1, 0), (-1, 1), (0, -1), (0, 1), (1, -1), (1, 0), (1, 1)]


def trace(mask):
    sk = skeletonize(mask)
    pts = set(zip(*np.nonzero(sk)))
    deg = {p: sum((p[0] + dy, p[1] + dx) in pts for dy, dx in NB) for p in pts}
    seen = set()
    lines = []
    nodes = [p for p in pts if deg[p] != 2]
    for s in nodes:
        for dy, dx in NB:
            q = (s[0] + dy, s[1] + dx)
            if q not in pts or (s, q) in seen:
                continue
            line = [s, q]
            seen.add((s, q)); seen.add((q, s))
            prev, cur = s, q
            while deg[cur] == 2:
                nxt = None
                for ey, ex in NB:
                    r = (cur[0] + ey, cur[1] + ex)
                    if r in pts and r != prev and (cur, r) not in seen:
                        nxt = r
                        break
                if nxt is None:
                    break
                seen.add((cur, nxt)); seen.add((nxt, cur))
                prev, cur = cur, nxt
                line.append(cur)
            lines.append(line)
    # loops with no node
    return lines


roads = []
for lv, kind, width, lanes in ROAD_LEVELS:
    m = near(lv) & ~blob
    # dual carriageways (two strips with a median) close into one wide road before tracing
    ks = 7 if kind == "avenue" else 3
    m = cv2.morphologyEx(m.astype(np.uint8), cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (ks, ks))).astype(bool)
    for line in trace(m):
        if len(line) < 6:
            continue
        arr = np.array([[p[1], p[0]] for p in line], np.float32).reshape(-1, 1, 2)
        simp = cv2.approxPolyDP(arr, 1.2, False).reshape(-1, 2)
        length = sum(math.dist(simp[i], simp[i + 1]) for i in range(len(simp) - 1)) * mpx
        if length < 25:
            continue
        roads.append({"kind": kind, "w": width, "lanes": lanes, "pts": [to_m(float(x), float(y)) for x, y in simp]})

# ---------------------------------------------------------------- buildings
rng = np.random.default_rng(1951)
buildings = []
parks = []
water_d = cv2.dilate(water.astype(np.uint8), np.ones((5, 5), np.uint8)).astype(bool)
bridges = []
num, lab, stats, _ = cv2.connectedComponentsWithStats(build.astype(np.uint8), 4)
for i in range(1, num):
    x, y, w, h, area = stats[i]
    if area < 6:
        continue
    sub = (lab[y:y + h, x:x + w] == i).astype(np.uint8)
    cs, _ = cv2.findContours(sub, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
    if not cs:
        continue
    c = max(cs, key=cv2.contourArea)
    poly = cv2.approxPolyDP(c, 1.4, True).reshape(-1, 2)
    if area * mpx * mpx < 45:
        continue   # sheds, pool houses
    # houses and small blocks: their oriented box (4 corners: cheap, and they get the tiled hip roofs)
    if len(poly) < 3 or len(poly) > 10 or area * mpx * mpx < 450:
        r = cv2.minAreaRect(c)
        poly = cv2.boxPoints(r)
    tops = H[y:y + h, x:x + w][sub.astype(bool)]
    wet = water_d[y:y + h, x:x + w][sub.astype(bool)].mean()
    (rx, ry), (rw, rh), ang = cv2.minAreaRect(c)
    if wet > 0.5 and max(rw, rh) < 14:
        continue   # a dock or a moored boat
    def crosses():
        # along the long axis: dry at both ends, water in the middle (a promenade along the bank is wet all along)
        aa = math.radians(ang if rw >= rh else ang + 90)
        L0 = max(rw, rh) * 0.5
        ws = []
        for t in np.linspace(-1, 1, 41):
            qx, qy = int(rx + x + math.cos(aa) * L0 * t), int(ry + y + math.sin(aa) * L0 * t)
            ws.append(bool(water[min(max(qy, 0), NY - 1), min(max(qx, 0), NX - 1)]) or bool(water_d[min(max(qy, 0), NY - 1), min(max(qx, 0), NX - 1)]))
        return not ws[0] and not ws[-1] and sum(ws[3:38]) >= 2 and sum(ws) < 28
    if wet > 0.04 and max(rw, rh) >= 14 and max(rw, rh) > 2.5 * min(rw, rh) and crosses():
        # a bridge: a long raised deck across the river -> an avenue along its long axis
        L = max(rw, rh) * 0.5 + 3
        a = math.radians(ang if rw >= rh else ang + 90)
        p0 = to_m(rx + x - math.cos(a) * L, ry + y - math.sin(a) * L)
        p1 = to_m(rx + x + math.cos(a) * L, ry + y + math.sin(a) * L)
        bridges.append({"kind": "avenue", "w": max(10.0, min(rw, rh) * mpx * 0.8), "lanes": 2, "pts": [p0, p1], "bridge": 1})
        continue
    hm = max(3.5, (float(np.percentile(tops, 60)) - 5.0) * A.vscale)
    if area * mpx * mpx > 25000 and hm < 14:
        # a huge low flat block is open ground (fields, a park), not one building
        parks.append({"type": "park", "name": "Holiday Park", "pts": [to_m(float(px + x), float(py + y)) for px, py in cv2.approxPolyDP(c, 1.5, True).reshape(-1, 2)]})
        continue
    if hm < 4.0 and area * mpx * mpx < 60:
        continue
    pts = [to_m(float(px + x), float(py + y)) for px, py in poly]
    tiers = [[1.0, round(hm * 100)]]
    # tall towers step back near the top
    if hm > 60:
        tiers = [[1.0, round(hm * 70)], [0.82, round(hm * 100)]]
    buildings.append({"h": round(hm * 100), "pts": pts, "c": [round(float(v), 2) for v in rng.uniform(0.75, 0.95, 3)], "tiers": tiers, "crown": ""})

roads += bridges
# ---------------------------------------------------------------- water and trees
areas = list(parks)
cs, _ = cv2.findContours(cv2.morphologyEx(water.astype(np.uint8), cv2.MORPH_OPEN, np.ones((3, 3), np.uint8)), cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
for c in cs:
    if cv2.contourArea(c) < 40:
        continue
    poly = cv2.approxPolyDP(c, 1.0, True).reshape(-1, 2)
    areas.append({"type": "ocean", "name": "New River", "pts": [to_m(float(px), float(py)) for px, py in poly]})
# trees: along footpaths (riverwalk, parks) and scattered in open ground between houses
trees = []
py_, px_ = np.nonzero(path)
for j in rng.choice(len(py_), size=min(len(py_), 500), replace=False):
    trees.append([round(to_m(px_[j] + rng.uniform(-2, 2), py_[j] + rng.uniform(-2, 2))[0] * 100), round(to_m(px_[j], py_[j] + rng.uniform(-2, 2))[1] * 100), int(rng.integers(0, 3))])
free = (H > 4.9) & (H < 5.05)
free = cv2.erode(free.astype(np.uint8), np.ones((5, 5), np.uint8)).astype(bool)
fy, fx = np.nonzero(free)
for j in rng.choice(len(fy), size=min(len(fy), 900), replace=False):
    x, z = to_m(fx[j], fy[j])
    trees.append([round(x * 100), round(z * 100), int(rng.integers(0, 3))])

# ---------------------------------------------------------------- anchor: the south end of the longest north-south avenue
ax, az = (float(v) for v in A.anchor.split(","))
best = None
for r in roads:
    if r["kind"] != "avenue":
        continue
    for p in (r["pts"][0], r["pts"][-1]):
        if best is None or p[1] > best[1]:
            best = p
dx, dz = ax - best[0], az - best[1]


def cm(p):
    return [round((p[0] + dx) * 100, 1), round((p[1] + dz) * 100, 1)]


for r in roads:
    r["pts"] = [cm(p) for p in r["pts"]]
for bd in buildings:
    bd["pts"] = [cm(p) for p in bd["pts"]]
for a in areas:
    a["pts"] = [cm(p) for p in a["pts"]]
trees = [[t[0] + round(dx * 100), t[1] + round(dz * 100), t[2]] for t in trees]
allx = [p[0] for r in roads for p in r["pts"]]
allz = [p[1] for r in roads for p in r["pts"]]
bounds = [min(allx), min(allz), max(allx), max(allz)]


def road_point(fx, fz):
    # a point on a street near a fraction of the bounds
    tx = bounds[0] + (bounds[2] - bounds[0]) * fx
    tz = bounds[1] + (bounds[3] - bounds[1]) * fz
    best = min((p for r in roads for p in r["pts"]), key=lambda p: (p[0] - tx) ** 2 + (p[1] - tz) ** 2)
    return best


names_ns = ["Andrews Avenue", "3rd Avenue", "Federal Highway", "7th Avenue", "9th Avenue", "4th Avenue", "1st Avenue", "Flagler Drive"]
names_ew = ["Las Olas Boulevard", "Broward Boulevard", "Sunrise Boulevard", "2nd Street", "6th Street", "Davie Boulevard", "4th Street", "17th Street"]
ns = ew = 0
for r in roads:
    p, q = r["pts"][0], r["pts"][-1]
    if abs(q[1] - p[1]) > abs(q[0] - p[0]):
        r["name"] = names_ns[ns % len(names_ns)]; ns += 1
    else:
        r["name"] = names_ew[ew % len(names_ew)]; ew += 1
    r["oneway"] = 0
out = {
    "city": A.name, "displayName": A.display, "style": "Miami", "ground": "grass", "bounds": bounds,
    "spawn": road_point(0.58, 0.6), "hospital": road_point(0.7, 0.3), "travel": road_point(0.35, 0.95),
    "police": road_point(0.3, 0.35), "roads": roads, "buildings": buildings, "areas": areas, "trees": trees,
    "billboards": [], "districts": [{"name": "Las Olas", "p": road_point(0.6, 0.62), "r": 30000.0},
                                    {"name": "Downtown", "p": road_point(0.5, 0.45), "r": 40000.0},
                                    {"name": "Flagler Village", "p": road_point(0.55, 0.15), "r": 30000.0},
                                    {"name": "Sailboat Bend", "p": road_point(0.15, 0.7), "r": 30000.0},
                                    {"name": "Rio Vista", "p": road_point(0.8, 0.85), "r": 30000.0}],
    "props": [],
    "pois": [{"type": "hospital", "name": "Broward Health Downtown", "p": road_point(0.7, 0.3)},
             {"type": "police", "name": "Fort Lauderdale PD", "p": road_point(0.3, 0.35)},
             {"type": "ammo", "name": "Riverside Arms", "p": road_point(0.2, 0.55)}],
}
json.dump(out, open(A.out, "w"), separators=(",", ":"))
print("cells %dx%d, %.2f m/px; roads %d, buildings %d, water areas %d, trees %d; bounds m %.0f x %.0f; shift %.0f,%.0f" % (
    NX, NY, mpx, len(roads), len(buildings), len(areas), len(trees), (bounds[2] - bounds[0]) / 100, (bounds[3] - bounds[1]) / 100, dx, dz))
